"""The designed parts: brows, lash lines, the beard's body, the hair in locks, the jacket. All meshes; what moves with the
face is tied to the skin (Tied)."""
from paint import *


class Tied:
    """Points on the skin mesh (triangle + shares) with their offset in the local frame there: they move as the skin moves."""
    def __init__(self, pts, rest, tris, normals):
        c = rest[tris].mean(1); _, cand = cKDTree(c).query(pts, 12)
        best = np.full(len(pts), 1e9); self.t = np.zeros(len(pts), int); self.w = np.zeros((len(pts), 3))
        for k in range(12):
            t = cand[:, k]; a, b, d = rest[tris[t, 0]], rest[tris[t, 1]], rest[tris[t, 2]]; v0, v1, v2 = b - a, d - a, pts - a
            d00, d01, d11, d20, d21 = (v0 * v0).sum(1), (v0 * v1).sum(1), (v1 * v1).sum(1), (v2 * v0).sum(1), (v2 * v1).sum(1)
            de = np.maximum(d00 * d11 - d01 * d01, 1e-20); v = (d11 * d20 - d01 * d21) / de; w = (d00 * d21 - d01 * d20) / de
            b3 = np.clip(np.stack([1 - v - w, v, w], 1), 0, 1); b3 /= b3.sum(1, keepdims=True)
            q = a * b3[:, :1] + b * b3[:, 1:2] + d * b3[:, 2:]; e = np.linalg.norm(q - pts, axis=1)
            m = e < best; best[m] = e[m]; self.t[m] = t[m]; self.w[m] = b3[m]
        self.tris = tris; self.off = np.einsum("nij,nj->ni", self.frame(rest, normals), pts - self.base(rest))

    def base(self, p): return np.einsum("nk,nkd->nd", self.w, p[self.tris[self.t]])

    def frame(self, p, n):
        N = unit(np.einsum("nk,nkd->nd", self.w, n[self.tris[self.t]])); e = p[self.tris[self.t, 1]] - p[self.tris[self.t, 0]]
        X = unit(e - N * (e * N).sum(1, keepdims=True)); return np.stack([X, np.cross(N, X), N], 1)

    def at(self, p, n): return self.base(p) + np.einsum("nji,nj->ni", self.frame(p, n), self.off)


def surface(pts, rest, normals, lift=0.0, k=14):
    """The nearest places on the (smooth) skin, raised by `lift`, with the skin's normals there."""
    d, i = cKDTree(rest).query(pts, k); w = np.exp(-(d / (d[:, 2:3] + 1e-5)) ** 2); w /= w.sum(1, keepdims=True)
    n = unit((normals[i] * w[..., None]).sum(1)); c = (rest[i] * w[..., None]).sum(1)
    q = pts - n * ((pts - c) * n).sum(1, keepdims=True); return q + n * np.asarray(lift).reshape(-1, 1), n


def grid(nu, nv):
    u, v = np.meshgrid(np.arange(nu - 1), np.arange(nv - 1), indexing="ij"); a = u * nv + v; b = a + nv
    return np.concatenate([np.stack([a, b, a + 1], -1).reshape(-1, 3), np.stack([b, b + 1, a + 1], -1).reshape(-1, 3)])


def curve(pts, n):
    pts = np.asarray(pts, float); pts = pts[np.r_[True, np.linalg.norm(np.diff(pts, axis=0), axis=1) > 1e-6]]; d = np.r_[0, np.cumsum(np.linalg.norm(np.diff(pts, axis=0), axis=1))]
    t, _ = splprep(pts.T, u=d / d[-1], s=0, k=min(3, len(pts) - 1)); return np.stack(splev(np.linspace(0, 1, n), t), 1)


class Bag:
    """Meshes gathered into one."""
    def __init__(self): self.v, self.i, self.uv, self.c, self.t, self.n = [], [], [], [], [], 0

    def add(self, v, i, uv, c, t):
        self.v.append(v); self.i.append(np.asarray(i) + self.n); self.uv.append(uv); self.c.append(c); self.t.append(t); self.n += len(v)

    def all(self): return (np.concatenate(self.v), np.concatenate(self.i), np.concatenate(self.uv), np.clip(np.concatenate(self.c), 0, 1), unit(np.concatenate(self.t)))


def strand_picture(base, w=256, h=512, seed=0, streaks=1.0, tip=1.35, root=.62, high=2.2):
    """A lock's picture: u across, v from root (0) to tip (1); fine streaks run along it. Alpha shifts the highlight per strand."""
    r = np.random.default_rng(seed); x = np.linspace(0, 1, w); v = np.linspace(0, 1, h)[:, None]
    rows = lambda n: np.interp(x * n, np.arange(n + 3), r.uniform(0, 1, n + 3))
    s = rows(9) * .45 + rows(26) * .33 + rows(70) * .22; s = (s - s.mean()) / s.std()
    wob = np.stack([np.roll(s, int(3 * np.sin(q * 5 + seed))) for q in np.linspace(0, 1, h)]); val = 1 + .20 * streaks * wob
    grad = root + (1 - root) * ease(0, .45, v) + (tip - 1) * ease(.55, 1, v); edge = .72 + .28 * ease(0, .16, np.minimum(x, 1 - x))[None]
    col = np.array(base)[None, None] * (val * grad * edge)[..., None]; light = ease(1.1, 2.3, wob) * ease(.1, .4, v) * (1 - .5 * ease(.8, 1, v))
    col = col * (1 + light[..., None] * (high - 1) * .55 * np.array([1.05, .95, .85]))
    return np.dstack([np.round(np.clip(col, 0, 1) * 255), np.round(np.clip(.5 + .16 * wob, 0, 1) * 255)]).astype(np.uint8)


def brows(T, hero, rest, normals, tris):
    """Two strong, nearly straight brows on the brow bone: a low body with a few cut notches, thick inside, a point outside."""
    mm = 1e-3; H = hero[LM68]; N = 90; nv = 19; t = np.linspace(0, 1, N); a = np.linspace(-1, 1, nv); bag = Bag()
    line = curve([H[22] + [-.5 * mm, -3.6 * mm, 0], H[23] + [0, -4.4 * mm, 0], H[24] + [0, -5.4 * mm, 0], H[25] + [1.5 * mm, -5.4 * mm, 0], H[26] + [6.0 * mm, -6.2 * mm, 0]], N)
    wid = np.interp(t, [0, .05, .20, .55, .82, 1], [2.2, 4.4, 5.9, 5.7, 3.8, .25]) * mm; thick = np.interp(t, [0, .08, .4, .75, 1], [.3, 1.4, 2.3, 1.8, .3]) * mm; notch = np.zeros(N)
    for at, dep in ((.16, .5), (.31, .8), (.47, .6), (.62, .9), (.77, .6)): notch += dep * np.where(t < at, np.exp(-((t - at) / .055) ** 2), np.exp(-((t - at) / .012) ** 2))
    for sg in (1, -1):
        P = line[:, None] + np.array([0, 1, 0]) * (a[None] * wid[:, None] - (a[None] > 0) * (np.abs(a[None]) ** 5) * notch[:, None] * .26 * wid[:, None])[..., None] + np.array([1, 0, -.25]) * ((a[None] + 1) * .5 * 5.0 * mm * (1 - t[:, None]) ** 1.2)[..., None]
        ridge = .86 + .20 * np.sin(a[None] * 5.5 + t[:, None] * 34); h = np.sqrt(np.maximum(1 - a ** 2, 0))[None] ** .7 * thick[:, None] * ridge * (1 - .22 * notch[:, None] * (a[None] > -.2)) - .35 * mm
        q, _ = surface(P.reshape(-1, 3) * [sg, 1, 1], rest, normals, h.ravel())
        tn = np.gradient(q.reshape(N, nv, 3), axis=0) + np.array([0, 1, 0]) * (np.linalg.norm(np.gradient(line, axis=0), axis=1) * (.95 * (1 - t) ** 1.6 + .10))[:, None, None]
        g = grid(N, nv)
        if np.cross(q[g[:, 1]] - q[g[:, 0]], q[g[:, 2]] - q[g[:, 0]])[:, 2].sum() < 0: g = g[:, ::-1]
        slant = t[:, None] * 2.1 - (a[None] + 1) * .5 * .30; col = np.stack([np.tile(.62 + .38 * (1 - np.abs(a) ** 4), N), np.repeat(.5 + .12 * np.sin(t * 21), nv), np.repeat(t, nv)], 1)
        bag.add(q, g, np.stack([np.tile((a + 1) / 2, N), slant.ravel()], 1), col, tn.reshape(-1, 3))
    return bag.all()


def lid_edge(T, k):
    """The lids' visible edge, in order: from the mesh's open edge (inside the lid) outwards to the row the landmarks lie on."""
    l = lid_loop(T, k); t = T.skin; nb = {}
    for a, b in np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]]): nb.setdefault(a, set()).add(b); nb.setdefault(b, set()).add(a)
    lm = T.mean[[LM68[q] for q in (range(42, 48) if k == 0 else range(36, 42))]]; best, row, seen = None, list(l), set(l)
    for _ in range(6):
        e = cKDTree(T.mean[row]).query(lm)[0].mean()
        if best is None or e < best[0] - 1e-5: best = (e, np.array(row))
        nxt = []
        for v in row:
            c = [w for w in nb[v] if w not in seen]
            nxt.append(min(c, key=lambda w: np.linalg.norm(T.mean[w] - T.mean[v])) if c else v)
        seen |= set(nxt); row = nxt
    return best[1]


def lid_loop(T, k):
    """The eyelids' edge of eye k (0 the avatar's left, +x) on the skin mesh, in order, as template vertices."""
    t = T.skin; e = np.sort(np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]]), 1); u, c = np.unique(e, axis=0, return_counts=True); b = u[c == 1]
    b = b[np.linalg.norm(T.mean[b].mean(1) - T.mean[T.eyes[k]].reshape(-1, 3).mean(0), axis=1) < .03]; nb = {}
    for x, y in b: nb.setdefault(x, []).append(y); nb.setdefault(y, []).append(x)
    s = b[0, 0]; loop = [s]; prev = None
    while len(loop) < 2000:
        nx = [v for v in nb[loop[-1]] if v != prev]; prev = loop[-1]
        if not nx or nx[0] == s: break
        loop.append(nx[0])
    return np.array(loop)
