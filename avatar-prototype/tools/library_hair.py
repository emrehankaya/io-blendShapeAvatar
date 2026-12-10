"""A trial: ready-made hair from MakeHuman's CC0 asset packs, fitted to a person's fitted head and drawn with the
phones' renderer (README, "Hazır saç kütüphanesi denemesi").

    library_hair.py <capture session folder> --avatar out/hair_phone/<name> [--hair short02 short04 ...] [--size 640]

The avatar folder is what tools/hair_avatar.py made for the session (avatar/ and result.pack). The hair models are
read from assets/makehuman/ (not in the repository): the packs makehuman_system_assets_cc0.zip and hair01_cc0.zip
from https://static.makehumancommunity.org/assets/assetpacks/, their hair/ and proxymeshes/male_generic folders
unpacked in place. Every asset used here states CC0 in its own files.

How a model gets onto the head. A MakeHuman hair model is not a mesh in space: its file (.mhclo) ties every vertex
of the hair to three vertices of MakeHuman's base body (weights, and an offset scaled by the head's width, height and
depth), so that the hair follows whatever head MakeHuman is given. Here the base head's vertices are carried over to
the person's fitted head first, and the hair's own rule is then applied to them:

1. MakeHuman's base head is found in the pack: the body mesh "male_generic" names, for most of its vertices, the
   base vertex it is (the rest of the base, a fifth, is not in the pack: a hair vertex tied to one of those is held by
   the others it is tied to; hair tied to the base's helper geometry, the long models, cannot be used this way).
2. The two heads are laid on each other by their face: MediaPipe's landmarks on a picture of MakeHuman's head, and
   the same landmarks on the fitted head, give a turn, a size and a place.
3. Round the skull the two differ in shape: each base vertex keeps its direction from the skull's middle and takes
   the fitted head's distance in that direction (as far out of MakeHuman's own surface there as it was). Below the
   ears this fades to the plain laying-on, since necks and shoulders do not share a middle.
4. The hair's vertices follow from its file, and its texture is tinted to the person's hair colour: the median
   colour of the pixels well inside the hair in the photos.

Written beside the session's avatar: hair_library_<name>.u8 and .rgba, in the layout of the renderer's `hair` lines.
The sheet (library_hair.jpg in the avatar folder's parent) has a row for the avatar's own photo-made hair and one for
each model: from the front, 35 degrees to either side, in profile and from behind.

Pictures of people stay under out/ (not in the repository).
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tools"))

import render_device_avatar  # noqa: E402
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.capture import load_capture  # noqa: E402
from avatarproto.landmarks import IRIS, class_masks, detect_face  # noqa: E402
from avatarproto.pack import read_pack  # noqa: E402
from avatarproto.render import DrawItem, orbit_camera, render  # noqa: E402
from avatarproto.templates import binding_cache, get_template  # noqa: E402

LIBRARY = ROOT / "assets" / "makehuman"
FRAMES = [(0.0, {}), (35.0, {}), (-35.0, {}), (90.0, {}), (180.0, {})]


def to_template(p: np.ndarray) -> np.ndarray:
    """MakeHuman's axes (X right, Y up, Z forward, decimetres) -> the template's (X right, Y back, Z up, metres)."""
    return np.stack([p[:, 0], -p[:, 2], p[:, 1]], 1) * 0.1


def read_obj(path: Path):
    """Vertices, texture coordinates, and the faces as triangles: vertex indices and texture-coordinate indices."""
    v, vt, tris, tri_uv = [], [], [], []
    for line in open(path, encoding="utf-8", errors="replace"):
        t = line.split()
        if not t:
            continue
        if t[0] == "v":
            v.append([float(x) for x in t[1:4]])
        elif t[0] == "vt":
            vt.append([float(x) for x in t[1:3]])
        elif t[0] == "f":
            corners = [c.split("/") for c in t[1:]]
            a = [int(c[0]) - 1 for c in corners]
            b = [int(c[1]) - 1 if len(c) > 1 and c[1] else 0 for c in corners]
            for k in range(1, len(a) - 1):
                tris.append([a[0], a[k], a[k + 1]])
                tri_uv.append([b[0], b[k], b[k + 1]])
    return np.array(v), np.array(vt) if vt else np.zeros((1, 2)), np.array(tris), np.array(tri_uv)


def read_binding(path: Path):
    """A .mhclo or .proxy file: per vertex three base vertices, three weights and an offset; and the three scales
    (two base vertices and their distance on the mesh the asset was made on)."""
    rows, scales, started = [], {}, False
    for line in open(path, encoding="utf-8", errors="replace"):
        t = line.split()
        if not t or t[0].startswith("#"):
            continue
        if t[0] in ("x_scale", "y_scale", "z_scale"):
            scales[t[0][0]] = (int(t[1]), int(t[2]), float(t[3]))
        elif t[0] == "verts":
            started = True
        elif started:
            try:
                if len(t) == 1:
                    rows.append((int(t[0]),) * 3 + (1.0, 0.0, 0.0, 0.0, 0.0, 0.0))
                elif len(t) >= 9:
                    rows.append(tuple(int(x) for x in t[:3]) + tuple(float(x) for x in t[3:9]))
            except ValueError:
                pass                    # a keyword line among the vertices
    return rows, scales


def base_head() -> tuple[dict, np.ndarray, np.ndarray]:
    """What the pack holds of MakeHuman's base mesh: the positions of the base vertices the body mesh "male_generic"
    names one for one (MakeHuman's axes), and that body mesh itself (vertices, triangles) as the head's surface."""
    folder = LIBRARY / "system_assets" / "proxymeshes" / "male_generic"
    v, _, tris, _ = read_obj(folder / "male_generic.obj")
    rows, _ = read_binding(folder / "male_generic.proxy")
    known = {r[0]: p for p, r in zip(v, rows) if r[0] == r[1] and r[3] == 1.0}
    return known, v, tris


def normals_of(v: np.ndarray, tris: np.ndarray) -> np.ndarray:
    fn = np.cross(v[tris[:, 1]] - v[tris[:, 0]], v[tris[:, 2]] - v[tris[:, 0]])
    n = np.zeros_like(v)
    for k in range(3):
        np.add.at(n, tris[:, k], fn)
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)


def landmarks_on(v: np.ndarray, tris: np.ndarray, size: int = 1280):
    """MediaPipe's landmarks on a head mesh (template axes), from a picture of it from the front: where each lies on
    the surface, and whether it fell on the mesh."""
    head = v[v[:, 2] > v[:, 2].max() - 0.30]
    centre = np.array([head[:, 0].mean(), head[:, 1].mean(), v[:, 2].max() - 0.12])
    cam = orbit_camera(centre, 0, 0, distance=0.7, fov_y_deg=22, width=size, height=size)
    n = normals_of(v, tris)
    item = DrawItem(positions=v[tris], normals=n[tris], uvs=np.zeros((len(tris), 3, 2)), tri_ids=np.arange(len(tris), dtype=np.float32),
                    color=(0.8, 0.62, 0.52))
    rr = render([item], cam)
    seen = detect_face(rr.color)
    if seen is None:
        raise SystemExit("MediaPipe found no face on the picture of MakeHuman's head")
    px = np.clip(np.round(seen.points).astype(int), 0, size - 1)
    return rr.position[px[:, 1], px[:, 0]].astype(np.float64), rr.mask[px[:, 1], px[:, 0]]


def similarity(a: np.ndarray, b: np.ndarray):
    """The turn R, size s and shift t that lay the points a on b: b ~ s * a @ R.T + t (Umeyama)."""
    ma, mb = a.mean(0), b.mean(0)
    u, d, vt = np.linalg.svd((b - mb).T @ (a - ma) / len(a))
    sign = np.diag([1.0, 1.0, np.sign(np.linalg.det(u @ vt))])
    R = u @ sign @ vt
    s = np.trace(np.diag(d) @ sign) / ((a - ma) ** 2).sum(1).mean()
    return R, s, mb - s * ma @ R.T


class Reach:
    """How far a surface reaches from a middle point, by direction: the furthest of its points in each direction."""

    def __init__(self, v: np.ndarray, tris: np.ndarray, centre: np.ndarray, down: int = 120, around: int = 240):
        self.centre, self.down, self.around = centre, down, around
        # Points all over the triangles, so that no direction falls between vertices.
        steps = 5
        weights = np.array([[i, j, steps - i - j] for i in range(steps + 1) for j in range(steps + 1 - i)], float) / steps
        p = np.einsum("wk,tkd->twd", weights, v[tris]).reshape(-1, 3)
        row, col, far = self._cell(p)
        grid = np.zeros((down, around))
        np.maximum.at(grid, (np.clip(np.round(row).astype(int), 0, down - 1), np.round(col).astype(int) % around), far)
        for _ in range(8):              # a direction nothing falls in takes its neighbours'
            if (grid > 0).all():
                break
            beside = np.maximum(np.roll(grid, 1, 1), np.roll(grid, -1, 1))
            above = np.maximum(np.vstack([grid[:1], grid[:-1]]), np.vstack([grid[1:], grid[-1:]]))
            grid = np.where(grid > 0, grid, np.maximum(beside, above))
        self.grid = grid

    def _cell(self, p: np.ndarray):
        d = p - self.centre
        far = np.linalg.norm(d, axis=1)
        row = np.arccos(np.clip(d[:, 2] / np.maximum(far, 1e-9), -1, 1)) / np.pi * (self.down - 1)
        col = (np.arctan2(d[:, 0], -d[:, 1]) + np.pi) / (2 * np.pi) * self.around
        return row, col, far

    def towards(self, p: np.ndarray) -> np.ndarray:
        """The surface's reach in the direction of each point p."""
        row, col, _ = self._cell(p)
        r0 = np.clip(np.floor(row).astype(int), 0, self.down - 2)
        c0 = np.floor(col).astype(int)
        fr, fc = row - r0, col - c0
        g = self.grid
        a, b = g[r0, c0 % self.around], g[r0, (c0 + 1) % self.around]
        c, d = g[r0 + 1, c0 % self.around], g[r0 + 1, (c0 + 1) % self.around]
        return (a * (1 - fc) + b * fc) * (1 - fr) + (c * (1 - fc) + d * fc) * fr


def hair_tone(shots) -> np.ndarray:
    """The person's hair colour, 0..255: the median of the pixels well inside the hair in the photos."""
    import cv2
    colours = []
    for s in shots:
        hair = class_masks(s.image, (1,))[0]
        deep = cv2.erode((hair > 0.9).astype(np.uint8), np.ones((15, 15), np.uint8)) > 0
        colours.append(s.image[deep][:, :3])
    colours = np.concatenate(colours)
    if len(colours) < 500:
        raise SystemExit("too little hair in the photos to take its colour from")
    return np.median(colours, axis=0)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("session", type=Path)
    ap.add_argument("--avatar", type=Path, required=True, help="the folder tools/hair_avatar.py made for this session")
    ap.add_argument("--hair", nargs="+", default=["short01", "short02", "short03", "short04", "afro01", "cortu_short_messy_hair"])
    ap.add_argument("--scene", default="ev")
    ap.add_argument("--size", type=int, default=640)
    args = ap.parse_args()
    avatar = args.avatar / "avatar"
    tpl = get_template("ict")
    points = read_pack(args.avatar / "result.pack")["points"].astype(np.float64)
    binding = load_or_build_binding(tpl, binding_cache("ict"))

    # MakeHuman's head, laid on the fitted head by the face's landmarks.
    known, body, body_tris = base_head()
    body = to_template(body)
    theirs, on_mesh = landmarks_on(body, body_tris)
    mine = binding.positions(tpl, points)
    use = on_mesh & binding.valid
    use[IRIS] = False
    R, s, t = similarity(theirs[use], mine[use])
    lay = lambda p: s * p @ R.T + t
    left = np.linalg.norm(lay(theirs[use]) - mine[use], axis=1) * 1000
    print("laid on by %d landmarks: size x %.3f, landmarks apart %.1f mm (median), %.1f mm (95 %%)" % (use.sum(), s, np.median(left), np.percentile(left, 95)))

    # The two skulls' reach from the fitted head's middle.
    head_tris = tpl.tris[np.isin(tpl.tri_subset, [tpl.subset_id(n) for n in (tpl.skin,) + tuple(tpl.skin_extra)])]
    on_head = np.unique(head_tris)
    mouth = mine[13, 2]
    centre = points[on_head][points[on_head, 2] > mouth].mean(0)
    laid = lay(body)
    upper = np.all(laid[body_tris][..., 2] > mouth - 0.12, axis=1)
    reach_mine, reach_theirs = Reach(points, head_tris, centre), Reach(laid, body_tris[upper], centre)

    def carry(p: np.ndarray) -> np.ndarray:
        """Points of MakeHuman's head (already laid on) to where they are on the fitted head."""
        d = p - centre
        far = np.linalg.norm(d, axis=1, keepdims=True)
        round_skull = centre + d / np.maximum(far, 1e-9) * (reach_mine.towards(p) * far[:, 0] / np.maximum(reach_theirs.towards(p), 1e-6))[:, None]
        share = np.clip((d[:, 2:3] / np.maximum(far, 1e-9) + 0.6) / 0.4, 0.0, 1.0)       # all of it from 12 degrees below level up, none from 37 down
        share = share * share * (3 - 2 * share)
        return share * round_skull + (1 - share) * p

    ids = np.array(sorted(known))
    carried = dict(zip(ids, carry(lay(to_template(np.array([known[i] for i in ids]))))))

    tone = hair_tone(load_capture(args.session)[:3])
    print("hair colour from the photos: %d %d %d" % tuple(tone))

    job = (avatar / "avatar.job").read_text()
    without = "".join(line + "\n" for line in job.splitlines() if not line.startswith("hair "))
    rows = [("fotoğraftan (bugünkü)", render_device_avatar.render(avatar, args.scene, args.size, FRAMES))]
    try:
        for name in args.hair:
            found = list(LIBRARY.glob(f"*/hair/{name}/{name}.mhclo"))
            if not found:
                print(f"{name}: not in {LIBRARY}")
                continue
            folder = found[0].parent
            bind, scales = read_binding(found[0])
            obj = next(folder.glob("*.obj"))
            _, vt, tris, tri_uv = read_obj(obj)
            # The offsets' scales: the fitted head's width, height and depth between MakeHuman's own two base vertices,
            # over what they were on the mesh the hair was made on. (MakeHuman's Y is up, its Z forward.)
            scale = {}
            for axis, mine_axis in (("x", 0), ("y", 2), ("z", 1)):
                a, b, was = scales[axis]
                if a in carried and b in carried:
                    scale[axis] = abs(carried[a][mine_axis] - carried[b][mine_axis]) / was
            for axis in "xyz":          # a scale whose base vertex the pack does not hold: the mean of the others
                scale.setdefault(axis, float(np.mean(list(scale.values()))) if scale else 0.1)
            v = np.zeros((len(bind), 3))
            held = np.ones(len(bind), bool)
            loose = 0
            for i, (a, b, c, wa, wb, wc, ox, oy, oz) in enumerate(bind):
                have = [(k, w) for k, w in ((a, wa), (b, wb), (c, wc)) if k in carried]
                if not have:
                    held[i] = False
                    continue
                loose += len(have) < 3
                total = sum(w for _, w in have)
                if abs(total) < 1e-6:
                    have, total = [(k, 1.0) for k, _ in have], float(len(have))
                v[i] = sum(w * carried[k] for k, w in have) / total + np.array([ox * scale["x"], -oz * scale["z"], oy * scale["y"]])
            keep = held[tris].all(1)
            tris, tri_uv = tris[keep], tri_uv[keep]
            if len(tris) < 20:
                print(f"{name}: tied to parts of the base mesh the pack does not hold ({(~held).sum()} of {len(bind)} vertices); left out")
                continue
            # Nowhere inside the head: at least a millimetre outside the fitted skull, in the skull's upper part.
            d = v - centre
            far = np.linalg.norm(d, axis=1)
            least = reach_mine.towards(v) + 0.001
            up = d[:, 2] / np.maximum(far, 1e-9) > -0.2
            v = np.where((up & (far < least))[:, None], centre + d / np.maximum(far, 1e-9)[:, None] * least[:, None], v)
            n = normals_of(v, tris)

            # One vertex for every pair of position and texture coordinate, in the renderer's layout.
            pairs, index = np.unique(np.stack([tris.ravel(), tri_uv.ravel()], 1), axis=0, return_inverse=True)
            pos, nrm, uv = v[pairs[:, 0]], n[pairs[:, 0]], vt[pairs[:, 1]]
            to_renderer = lambda a: np.stack([a[:, 0], a[:, 2], -a[:, 1]], 1).astype("<f4")
            mesh = b"".join([to_renderer(pos).tobytes(), to_renderer(nrm).tobytes(),
                             np.stack([uv[:, 0], 1 - uv[:, 1]], 1).astype("<f4").tobytes(),
                             np.full(len(pairs), -1, "<i4").tobytes(), index.astype("<u4").tobytes()])
            (avatar / f"hair_library_{name}.u8").write_bytes(mesh)

            # The texture its material file names (a few models have none: one plain colour, opaque).
            picture = None
            for material in folder.glob("*.mhmat"):
                for text in open(material, encoding="utf-8", errors="replace"):
                    if text.split()[:1] == ["diffuseTexture"] and (folder / text.split()[1]).exists():
                        picture = folder / text.split()[1]
            texture = (np.asarray(Image.open(picture).convert("RGBA").resize((1024, 1024), Image.LANCZOS)).astype(np.float64) if picture
                       else np.full((1024, 1024, 4), 255.0))
            solid = texture[..., 3] > 128
            light = texture[..., :3].mean(2)
            # The texture's own light and dark (its strands) on the person's colour: its lightest strands are the photos'
            # median colour and the rest darker. (Scaled so that its middle was the median, the lit side of the hair
            # came out grey on dark hair.)
            light = np.clip(light / max(float(np.percentile(light[solid], 90)) if solid.any() else 1.0, 1.0), 0.0, 1.15)
            tinted = np.clip(light[..., None] * tone[None, None, :], 0, 255)
            out = np.dstack([tinted, texture[..., 3]]).astype(np.uint8)
            (avatar / f"hair_library_{name}.rgba").write_bytes(out.tobytes())
            line = f"hair hair_library_{name}.u8 {len(pairs)} {index.size} hair_library_{name}.rgba 1024 1024\n"
            (avatar / "avatar.job").write_text(without + line)
            rows.append((name, render_device_avatar.render(avatar, args.scene, args.size, FRAMES)))
            print("%s: %d vertices, %d triangles; %d vertices held by fewer than their three base vertices, %d dropped; scales %.3f %.3f %.3f" % (
                name, len(pairs), len(tris), loose, (~held).sum(), scale["x"], scale["y"], scale["z"]))
    finally:
        (avatar / "avatar.job").write_text(job)
    sheet = np.concatenate([np.concatenate(list(frames), axis=1) for _, frames in rows])
    Image.fromarray(sheet).save(args.avatar / "library_hair.jpg", quality=90)
    print("rows:", ", ".join(name for name, _ in rows))
    print("wrote", args.avatar / "library_hair.jpg")


if __name__ == "__main__":
    main()
