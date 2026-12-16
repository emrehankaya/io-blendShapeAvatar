"""The cartoon lab: helpers to build the game-hero character as plain meshes and draw it with the lab's Filament viewer."""
from __future__ import annotations
import subprocess, sys
from pathlib import Path
import numpy as np
from PIL import Image
from scipy.sparse import coo_matrix, diags
from scipy.spatial import cKDTree

HERE = Path(__file__).resolve().parent; ROOT = HERE.parent; OUT = HERE / "out"
sys.path.insert(0, str(ROOT))
from avatarproto.pack import read_pack  # noqa: E402

# Multi-PIE 68 landmarks on the ICT template (its README), template vertex numbers.
LM68 = [1225, 1888, 1052, 367, 1719, 1722, 2199, 1447, 966, 3661, 4390, 3927, 3924, 2608, 3272, 4088, 3443, 268, 493, 1914, 2044, 1401, 3615, 4240, 4114, 2734, 2509,
        978, 4527, 4942, 4857, 1140, 2075, 1147, 4269, 3360, 1507, 1542, 1537, 1528, 1518, 1511, 3742, 3751, 3756, 3721, 3725, 3732, 5708, 5695, 2081, 0, 4275, 6200,
        6213, 6346, 6461, 5518, 5957, 5841, 5702, 5711, 5533, 6216, 6207, 6470, 5517, 59]


def yup(p): return np.stack([p[..., 0], p[..., 2], -p[..., 1]], -1)


def ease(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)


def unit(v): return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


def vertex_normals(p, tris, n=None):
    f = np.cross(p[tris[:, 1]] - p[tris[:, 0]], p[tris[:, 2]] - p[tris[:, 0]]); out = np.zeros((len(p) if n is None else n, 3))
    for k in range(3): np.add.at(out, tris[:, k], f)
    return unit(out)


class Template:
    """The head's layout: the template's own vertices (26,719), so that seams do not double them."""
    def __init__(self):
        p = read_pack(ROOT / "assets/core/template_ict.pack")
        self.mean = yup(p["points"].astype(np.float64)); self.tris = p["tris"]; self.corners = p["tri_corners"]; self.uv = p["uv"].astype(np.float64)
        self.src = p["render_src_v"]; self.basis = p["basis"]; self.n = len(self.mean)
        self.mp = (p["binding_tri"], p["binding_bary"], p["binding_valid"])
        static = ROOT / "assets/core/render_ict"
        self.names = (static / "blendshapes.txt").read_text().split()
        d = np.fromfile(static / "deltas.f32", "<f4").reshape(len(self.names), -1, 3)
        self.deltas = np.zeros((len(self.names), self.n, 3)); self.deltas[:, self.src] = d
        t = self.tris
        r = lambda a, b: t[((t >= a) & (t <= b)).all(1)]
        self.face = r(0, 9408); self.skin = r(0, 11247); self.mouth = r(11248, 13293); self.socket = r(13294, 14061)
        self.gums = r(14062, 17038); self.teeth = r(17039, 21450); self.eyes = (r(21451, 22220), r(23021, 23790))

    def person(self, folder):
        drawn = np.fromfile(Path(folder) / "positions.f32", "<f4").reshape(-1, 3).astype(np.float64)
        out = self.mean.copy(); out[self.src] = drawn; return out


def laplace(tris, n):
    """Row-normalised neighbour averaging."""
    i = np.concatenate([tris[:, 0], tris[:, 1], tris[:, 2], tris[:, 1], tris[:, 2], tris[:, 0]]); j = np.concatenate([tris[:, 1], tris[:, 2], tris[:, 0], tris[:, 0], tris[:, 1], tris[:, 2]])
    a = coo_matrix((np.ones(len(i)), (i, j)), (n, n)).tocsr(); a.data[:] = 1
    s = np.asarray(a.sum(1)).ravel(); return diags(1 / np.maximum(s, 1)) @ a


def smooth(v, A, times, share=1.0, by=0.5):
    for _ in range(times): v = v + (A @ v - v) * by * (share if np.ndim(share) == 0 else share[:, None] if v.ndim > 1 else share)
    return v


class Scene:
    def __init__(self, name="scene"):
        self.dir = OUT / name; self.dir.mkdir(parents=True, exist_ok=True); self.lines = []
        for f in self.dir.glob("*.tan"): f.unlink()

    def add(self, name, material, pos, tris, uv=None, tex=None, normals=None, color=None, tangent=None, **params):
        """pos (N,3) or (K,N,3) for a moving mesh; tex: (H,W,3|4) uint8 or a colour 0..1; color: (N,3) 0..1."""
        pos = np.asarray(pos, np.float32); P = pos if pos.ndim == 3 else pos[None]; n = P.shape[1]
        if normals is None: normals = np.stack([vertex_normals(q.astype(np.float64), tris) for q in P])
        N = np.asarray(normals, np.float32); N = N if N.ndim == 3 else np.repeat(N[None], len(P), 0)
        uv = np.zeros((n, 2)) if uv is None else uv
        tex = np.asarray((0.8, 0.8, 0.8) if tex is None else tex)
        if tex.ndim == 1: tex = np.full((4, 4, 3), np.round(np.clip(tex, 0, 1) * 255), np.uint8)
        if tex.shape[2] == 3: tex = np.dstack([tex, np.full(tex.shape[:2], 255, np.uint8)])
        c = np.ones((n, 4)); c[:, 1:3] = 0
        if color is not None: c[:, :3] = color
        for ext, a in ((".pos", P), (".nrm", N), (".uv", np.asarray(uv, np.float32)), (".idx", np.asarray(tris, np.uint32)),
                       (".col", np.round(np.clip(c, 0, 1) * 255).astype(np.uint8)), (".tex", np.ascontiguousarray(tex, np.uint8))):
            np.ascontiguousarray(a).tofile(self.dir / (name + ext))
        if tangent is not None: np.asarray(tangent, np.float32).tofile(self.dir / (name + ".tan"))
        extra = " ".join(f"{k}=" + (",".join(f"{x:.4f}" for x in v) if np.ndim(v) else str(v)) for k, v in params.items())
        self.lines.append(f"mesh {name} {material} {n} {np.size(tris)} {len(P)} {tex.shape[1]} {tex.shape[0]} {extra}")

    def backdrop(self, shots, aspect):
        """A soft glow on a dark wall behind him, facing the camera in every shot."""
        P = []
        for v in shots:
            e, t = np.array(v[:3]), np.array(v[3:6]); f = unit(t - e); r = unit(np.cross(f, [0, 1, 0])); u = np.cross(r, f); c = e + f * 3.2; h = 3.2 * 12 / v[6] * 1.06; P.append([c + r * a * h * aspect + u * b * h for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))])
        g = np.linspace(-1, 1, 256); x, y = np.meshgrid(g, -g); d = np.hypot(x * .95, (y + .12) * .85); k = np.exp(-(d / .62) ** 2)[..., None]; im = np.array([.055, .075, .115]) * (1 - k) + np.array([.28, .40, .50]) * k; im = im + (np.random.default_rng(1).random((256, 256, 1)) - .5) / 255
        self.add("backdrop", "hero_flat", np.array(P), np.array([[0, 1, 2], [0, 2, 3]]), np.array([[0, 1], [1, 1], [1, 0], [0, 0.]]), np.round(np.clip(im, 0, 1) * 255).astype(np.uint8), normals=np.tile([0, 0, 1.], (len(P), 4, 1)), light=1.0, cast=0, receive=0, priority=0)

    def draw(self, shots, size=(900, 900), light="hero", over=1):
        """shots: (yaw, distance, target y[, pitch[, focal]]); returns (K,H,W,3)."""
        W, H = size[0] * over, size[1] * over; s = ROOT / "assets/core/scenes"; self.lines = [l for l in self.lines if not l.startswith("mesh backdrop")]
        head = [f"dir {self.dir}", f"materials {HERE / 'materials'}", f"size {W} {H} 4"] + LIGHTS[light](s)
        out = []
        for q in shots:
            yaw, dist, ty = q[:3]; pitch = q[3] if len(q) > 3 else 2.0; focal = q[4] if len(q) > 4 else 85.0; tz = q[5] if len(q) > 5 else 0.02; tx = q[6] if len(q) > 6 else 0.0
            a, b = np.radians(yaw), np.radians(pitch)
            out.append("shot %.5f %.5f %.5f %.5f %.5f %.5f %.2f" % (tx + dist * np.sin(a) * np.cos(b), ty + dist * np.sin(b), tz + dist * np.cos(a) * np.cos(b), tx, ty, tz, focal))
        if light != "clay": self.backdrop([[float(x) for x in l.split()[1:]] for l in out], W / H)
        f, raw = self.dir / "scene.txt", self.dir / "out.rgba"
        f.write_text("\n".join(head + self.lines + out) + "\n")
        r = subprocess.run([str(HERE / "viewer"), str(f), str(raw)], capture_output=True, text=True)
        if r.returncode: raise SystemExit((r.stdout + r.stderr)[-900:])
        px = np.fromfile(raw, np.uint8).reshape(len(shots), H, W, 4)[..., :3]; raw.unlink()
        if over > 1: px = px.reshape(len(shots), size[1], over, size[0], over, 3).mean((2, 4)).astype(np.uint8)
        return px


def _hero(s):
    return [f"ibl {s}/ofis_ibl.ktx 25000 0", "sky 0.050 0.066 0.095", "exposure 16 0.008 100", "look aces 1.0 0.98 1.0 0.05 0.9",
            "sun 0.50 -0.55 -0.75 1.0 0.95 0.88 82000",
            "spot -0.62 0.50 -0.95 0.62 -0.36 0.90 0.50 0.72 1.0 20000", "spot 0.80 0.35 -0.80 -0.80 -0.22 0.78 1.0 0.74 0.52 30000"]


def _clay(s): return [f"ibl {s}/ofis_ibl.ktx 26000 0", "sky 0.22 0.23 0.25", "exposure 16 0.008 100", "look pbrNeutral 1 1 1 0 0.8", "sun 0.6 -0.6 -0.6 1 1 1 60000"]


LIGHTS = {"hero": _hero, "clay": _clay}


def save(px, name, cols=None):
    cols = cols or len(px); rows = [np.concatenate(list(px[i:i + cols]), 1) for i in range(0, len(px), cols)]
    Image.fromarray(np.concatenate(rows)).save(OUT / name, quality=93)


class Subdivided:
    """One step of Loop subdivision as a matrix, so that moving meshes are refined alike; corner uv go along in halves."""
    def __init__(self, tris, n, corners=None, uv=None):
        e = np.sort(np.concatenate([tris[:, [0, 1]], tris[:, [1, 2]], tris[:, [2, 0]]]), 1)
        key, inv, cnt = np.unique(e, axis=0, return_inverse=True, return_counts=True); inv = inv.ravel(); ne = len(key); nt = len(tris)
        opp = np.concatenate([tris[:, 2], tris[:, 0], tris[:, 1]]); inner = cnt[inv] == 2
        r, c, v = [], [], []
        def put(a, b, w): r.append(np.broadcast_to(a, np.shape(b)).ravel()); c.append(np.ravel(b)); v.append(np.broadcast_to(w, np.shape(b)).ravel())
        ids = n + np.arange(ne); w = np.where(cnt == 2, 3 / 8, 1 / 2)
        put(ids, key[:, 0], w); put(ids, key[:, 1], w); put(n + inv[inner], opp[inner], 1 / 8)
        bd = key[cnt != 2]; onb = np.zeros(n, bool); onb[bd.ravel()] = True
        val = np.bincount(key.ravel(), minlength=n); beta = np.where(val == 3, 3 / 16, 3 / (8 * np.maximum(val, 1)))
        free = ~onb & (val > 0); ii = np.arange(n)
        put(ii[free], ii[free], 1 - val[free] * beta[free])
        for a, b in ((0, 1), (1, 0)): k = free[key[:, a]]; put(key[k, a], key[k, b], beta[key[k, a]])
        nb = np.bincount(bd.ravel(), minlength=n); reg = onb & (nb == 2)
        put(ii[reg], ii[reg], 3 / 4)
        for a, b in ((0, 1), (1, 0)): k = reg[bd[:, a]]; put(bd[k, a], bd[k, b], 1 / 8)
        rest = ~free & ~reg; put(ii[rest], ii[rest], 1.0)
        self.S = coo_matrix((np.concatenate(v), (np.concatenate(r), np.concatenate(c))), (n + ne, n)).tocsr(); self.n = n + ne
        m = n + inv.reshape(3, nt).T                                # midpoints of edges 01, 12, 20
        self.tris = np.concatenate([np.stack([tris[:, 0], m[:, 0], m[:, 2]], 1), np.stack([m[:, 0], tris[:, 1], m[:, 1]], 1), np.stack([m[:, 2], m[:, 1], tris[:, 2]], 1), m])
        if corners is not None:
            q = uv[corners]; h = np.stack([(q[:, 0] + q[:, 1]) / 2, (q[:, 1] + q[:, 2]) / 2, (q[:, 2] + q[:, 0]) / 2], 1)
            self.cuv = np.concatenate([np.stack([q[:, 0], h[:, 0], h[:, 2]], 1), np.stack([h[:, 0], q[:, 1], h[:, 1]], 1), np.stack([h[:, 2], h[:, 1], q[:, 2]], 1), h])


def unweld(tris, cuv):
    """Vertices split where their uv differ: (source vertex of each, triangles, uv of each)."""
    k = np.concatenate([tris.reshape(-1, 1).astype(np.float64), np.round(cuv.reshape(-1, 2) * 65536)], 1)
    u, inv = np.unique(k, axis=0, return_inverse=True); return u[:, 0].astype(int), inv.reshape(-1, 3), u[:, 1:] / 65536
