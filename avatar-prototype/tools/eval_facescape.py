"""Scores the fit on scanned heads of real people (FaceScape "TU models").

    eval_facescape.py <facescape folder> [--subjects 801 802] [--limit 10] [--refine 8] [--sheet]

The folder holds one directory per person with models_reg/1_neutral.obj + .jpg
(a registered scan in millimetres with a 4096 px texture). FaceScape's raw
photos are a separate download; here every head is PHOTOGRAPHED BY OUR OWN
RENDERER the way the phone would: front, about 35 degrees left and right, at
selfie distance, with a depth map at a third of the resolution plus noise.
So the shape and skin are a real person's, the camera is simulated.

The scans have open eye sockets and a mosaic over the eye area (the dataset's
anonymisation); plain eyeballs are put in so the face detector sees eyes.

Score: mean distance in mm between the fitted face and the scan's surface
after a similarity alignment, and how much of the unfitted template's distance
each method removes.
"""
from __future__ import annotations

import argparse
import json
import sys
import time
from collections import defaultdict
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.spatial import cKDTree

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.fit import View, _similarity, fit_identity, intrinsics, refine_surface_with_depth  # noqa: E402
from avatarproto.landmarks import detect_face, skin_mask  # noqa: E402
from avatarproto.normals import estimate_normals  # noqa: E402
from avatarproto.render import DrawItem, orbit_camera, render  # noqa: E402
from avatarproto.scene import head_center, template_items  # noqa: E402
from avatarproto.templates import binding_cache, get_template  # noqa: E402

W, H, FOV, DIST = 1080, 1440, 52.0, 0.36      # portrait photo at selfie distance, as the capture app takes it
EYE_RADIUS = 0.012
FLIP = np.diag([1.0, -1.0, -1.0])             # renderer camera axes <-> OpenCV camera axes


def scored_region(tpl, binding, radius: float = 0.015) -> np.ndarray:
    """The template vertices the score is measured on: skin near the face landmarks that a
    camera can measure.

    The template's skin continues into the nostrils, behind the lips and around the eye
    sockets. A scan has no surface there (it closes those cavities with a shallow dent), so
    those vertices would always show a distance of a few millimetres however good the fit
    is. See avatarproto/visibility.py."""
    from avatarproto.templates import measurable
    skin = tpl.subset_vertices(tpl.skin)
    lm = binding.positions(tpl)[binding.valid]
    near = np.linalg.norm(tpl.points[skin][:, None] - lm[None], axis=2).min(1) < radius
    return skin[near & measurable(tpl.name)[skin]]


def load_head(folder: Path):
    """points (N,3) metres, Z up, facing -Y; triangles as vertex and uv indices; uv; texture."""
    v, vt, fv, ft = [], [], [], []
    for line in open(folder / "models_reg" / "1_neutral.obj"):
        if line.startswith("v "):
            v.append(line.split()[1:4])
        elif line.startswith("vt "):
            vt.append(line.split()[1:3])
        elif line.startswith("f "):
            c = [x.split("/") for x in line.split()[1:]]
            for k in range(1, len(c) - 1):
                fv.append([c[0][0], c[k][0], c[k + 1][0]])
                ft.append([c[0][1], c[k][1], c[k + 1][1]])
    v = np.array(v, dtype=np.float64)
    points = np.stack([v[:, 0], -v[:, 2], v[:, 1]], axis=1) / 1000.0
    texture = np.asarray(Image.open(folder / "models_reg" / "1_neutral.jpg").convert("RGB"))
    return points, np.array(fv, dtype=np.int64) - 1, np.array(ft, dtype=np.int64) - 1, np.array(vt, dtype=np.float64), texture


def boundary_loops(tris: np.ndarray) -> list[list[int]]:
    count = defaultdict(int)
    for a, b in np.concatenate([tris[:, [0, 1]], tris[:, [1, 2]], tris[:, [2, 0]]]):
        count[(min(a, b), max(a, b))] += 1
    adj = defaultdict(list)
    for (a, b), c in count.items():
        if c == 1:
            adj[a].append(b)
            adj[b].append(a)
    seen, loops = set(), []
    for start in adj:
        if start in seen:
            continue
        loop, cur = [start], start
        seen.add(start)
        while True:
            nxt = [n for n in adj[cur] if n not in seen]
            if not nxt:
                break
            cur = nxt[0]
            seen.add(cur)
            loop.append(cur)
        loops.append(loop)
    return loops


def vertex_normals(points, tris):
    n = np.cross(points[tris[:, 1]] - points[tris[:, 0]], points[tris[:, 2]] - points[tris[:, 0]])
    out = np.zeros_like(points)
    for k in range(3):
        np.add.at(out, tris[:, k], n)
    return out / np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-12)


def _sphere(center, radius, rings=24, segs=32):
    th = np.linspace(0, np.pi, rings + 1)                       # angle from the gaze axis (-Y)
    ph = np.linspace(0, 2 * np.pi, segs + 1)
    T, P = np.meshgrid(th, ph, indexing="ij")
    d = np.stack([np.sin(T) * np.cos(P), -np.cos(T), np.sin(T) * np.sin(P)], axis=-1)
    quads = np.stack([d[:-1, :-1], d[1:, :-1], d[1:, 1:], d[:-1, 1:]], axis=2).reshape(-1, 4, 3)
    tri_dirs = np.concatenate([quads[:, [0, 1, 2]], quads[:, [0, 2, 3]]])
    angle = np.degrees(np.arccos(np.clip(-tri_dirs.mean(1)[:, 1] / np.linalg.norm(tri_dirs.mean(1), axis=1), -1, 1)))
    return center + radius * tri_dirs, tri_dirs, angle


def eye_and_mouth_items(points, loops, first_id):
    """Eyeballs behind the two eye openings and a dark patch behind the lips."""
    items, tid = [], first_id
    for loop in loops:
        q = points[loop]
        per = np.linalg.norm(np.diff(np.r_[q, q[:1]], axis=0), axis=1).sum()
        c = q.mean(0)
        if 0.05 < per < 0.13 and abs(c[0]) > 0.015:               # an eye opening
            back = np.linspace(0.0, 0.03, 61)
            cost = [np.abs(np.linalg.norm(q - (c + [0, b, 0]), axis=1) - EYE_RADIUS - 0.0005).mean() for b in back]
            pos, dirs, angle = _sphere(c + [0, back[int(np.argmin(cost))], 0], EYE_RADIUS)
            for sel, color in ((angle >= 28, (0.86, 0.84, 0.82)), ((angle < 28) & (angle >= 10), (0.30, 0.20, 0.13)),
                               (angle < 10, (0.03, 0.03, 0.03))):
                n = int(sel.sum())
                items.append(DrawItem(pos[sel], dirs[sel], np.zeros((n, 3, 2)), np.arange(tid, tid + n), color=color))
                tid += n
        elif per < 0.2 and abs(c[0]) < 0.015:                      # the lips
            inner = c + [0, 0.006, 0]
            tri = np.stack([np.broadcast_to(inner, q.shape), q, np.roll(q, -1, axis=0)], axis=1)
            nrm = np.broadcast_to([0.0, -1.0, 0.0], tri.shape).copy()
            items.append(DrawItem(tri, nrm, np.zeros((len(q), 3, 2)), np.arange(tid, tid + len(q)), color=(0.12, 0.04, 0.04)))
            tid += len(q)
    return items


def simulated_depth(r, cam, factor, noise_mm, rng):
    pos = r.position.reshape(-1, 3).astype(np.float64)
    z = -(pos @ cam.view[:3, :3].T + cam.view[:3, 3])[:, 2].reshape(r.mask.shape)
    z[~r.mask] = np.nan
    h, w = z.shape
    low = z.reshape(h // factor, factor, w // factor, factor).mean(axis=(1, 3))
    K = intrinsics(w, h, FOV)
    K[:2] /= factor
    return (low + rng.normal(0, noise_mm / 1000.0, low.shape)).astype(np.float32), K


class Scan:
    """Dense samples of the scan's surface, for measuring distances to it."""

    def __init__(self, points, tris, rng, count=400_000, keep=None):
        tri = points[tris]
        if keep is None:
            keep = tri.mean(1)[:, 1] < np.median(points[:, 1]) + 0.02      # the front of the head is enough
        tri = tri[keep]
        cross = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
        area = np.linalg.norm(cross, axis=1)
        pick = rng.choice(len(tri), count, p=area / area.sum())
        u, v = rng.random(count), rng.random(count)
        swap = u + v > 1
        u[swap], v[swap] = 1 - u[swap], 1 - v[swap]
        self.pts = tri[pick, 0] + u[:, None] * (tri[pick, 1] - tri[pick, 0]) + v[:, None] * (tri[pick, 2] - tri[pick, 0])
        self.nrm = cross[pick] / area[pick, None]
        self.tree = cKDTree(self.pts)

    def gap(self, p):
        """Signed point-to-plane distance of each point to the nearest piece of the scan."""
        d, i = self.tree.query(p)
        return ((p - self.pts[i]) * self.nrm[i]).sum(1), d, i

    def align(self, p, steps=150):
        """Similarity transform that lays p on the scan; returns the moved points and the scale used."""
        scale_total = 1.0
        for k in range(steps):
            g, d, i = self.gap(p)
            limit = 0.02 if k < 10 else 0.008
            ok = d < limit
            if ok.sum() < 50:
                break
            target = p[ok] - g[ok, None] * self.nrm[i[ok]]
            s, R, t = _similarity(p[ok], target, np.ones(int(ok.sum())))
            moved = s * p @ R.T + t
            step = float(np.abs(moved - p).max())
            p = moved
            scale_total *= s
            if k > 10 and step < 2e-6:                 # 2 micrometres: converged
                break
        return p, scale_total


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder")
    ap.add_argument("--subjects", nargs="*")
    ap.add_argument("--limit", type=int)
    ap.add_argument("--noise-mm", type=float, default=0.7)
    ap.add_argument("--factor", type=int, default=3)
    ap.add_argument("--refine", type=float, default=8.0, help="smoothness of the free surface step (0 = skip)")
    ap.add_argument("--sheet", action="store_true", help="save the three renders of every person to out/facescape_eval/")
    ap.add_argument("--out", default="out/facescape_eval")
    args = ap.parse_args()
    src = Path(args.folder)
    out = ROOT / args.out
    out.mkdir(parents=True, exist_ok=True)
    subjects = args.subjects or sorted(p.name for p in src.iterdir() if (p / "models_reg" / "1_neutral.obj").exists())
    if args.limit:
        subjects = subjects[:args.limit]

    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    region = scored_region(tpl, binding)

    methods = [("average template (no fit)", dict(prior_weight=1e12), False),
               ("landmarks only", {}, False),
               ("landmarks + normals", dict(normal_weight=2.0), False),
               ("+ depth", dict(normal_weight=2.0, depth_weight=1.0), True)]
    results, skipped, loops = {}, [], None
    for sid in subjects:
        t0 = time.time()
        rng = np.random.default_rng(int(sid))
        points, fv, ft, uv, texture = load_head(src / sid)
        if loops is None:
            loops = boundary_loops(fv)                 # every FaceScape head shares one topology
        nrm = vertex_normals(points, fv)
        items = [DrawItem(points[fv], nrm[fv], uv[ft], np.arange(len(fv)), texture=texture)]
        items += eye_and_mouth_items(points, loops, len(fv))
        face = points[points[:, 1] < np.percentile(points[:, 1], 30)]
        center = np.array([face[:, 0].mean(), points[:, 1].mean(), face[:, 2].mean()])
        shots, cams, tiles = [], [], []
        for yaw in (rng.uniform(-5, 5), rng.uniform(28, 38), rng.uniform(-38, -28)):
            cam = orbit_camera(center + rng.normal(0, 0.003, 3), yaw, rng.uniform(-4, 4), DIST, FOV, W, H)
            r = render(items, cam, light_dir=(rng.uniform(-0.5, 0.5), -1.0, rng.uniform(0.2, 0.8)), ambient=0.8,
                       background=tuple(rng.uniform(0.25, 0.8, 3)))
            obs = detect_face(r.color)
            if obs is None:
                break
            n, m = estimate_normals(r.color, obs)
            depth, depth_K = simulated_depth(r, cam, args.factor, args.noise_mm, rng)
            shots.append((r.color, obs, n, m * skin_mask(r.color), depth, depth_K))
            cams.append(cam)
            tiles.append(Image.fromarray(r.color).resize((W // 3, H // 3)))
        if len(shots) < 3:
            skipped.append(sid)
            print(f"{sid}: face not found in a render, skipped")
            continue
        if args.sheet:
            sheet = Image.new("RGB", (W, H // 3))
            for i, tile in enumerate(tiles):
                sheet.paste(tile, (i * (W // 3), 0))
            sheet.save(out / f"{sid}.jpg", quality=88)
        scan = Scan(points, fv, rng)
        # True distance of the face from the first camera, read at the landmark pixels.
        px = (shots[0][1].points[binding.valid] / args.factor).astype(int)
        depth0 = shots[0][4]
        inside = (px[:, 0] >= 0) & (px[:, 0] < depth0.shape[1]) & (px[:, 1] >= 0) & (px[:, 1] < depth0.shape[0])
        z_true = float(np.nanmedian(depth0[px[inside, 1], px[inside, 0]]))

        def score(fitted, view):
            """Bring the fit into the scan's frame through the first camera, then align and measure."""
            z_fit = np.median((binding.positions(tpl, fitted)[binding.valid] @ view.R.T + view.t)[:, 2])
            first_scale = z_true / z_fit                                      # a photo cannot tell size from distance
            cam_pts = (fitted[region] @ view.R.T + view.t) * first_scale
            world = (cam_pts @ FLIP - cams[0].view[:3, 3]) @ cams[0].view[:3, :3]
            moved, s = scan.align(world)
            g, _, _ = scan.gap(moved)
            return float(np.abs(g).mean() * 1000), float(first_scale * s)

        row = {}
        for label, kw, with_depth in methods:
            views = [View(img, obs, FOV, normals=n, normal_mask=m, depth=d if with_depth else None,
                          depth_K=dk if with_depth else None) for img, obs, n, m, d, dk in shots]
            fit = fit_identity(tpl, binding, views, **kw)
            row[label] = score(fit.points, views[0])
            if with_depth and args.refine > 0:
                better = refine_surface_with_depth(tpl, binding, fit, smoothness=args.refine)
                row[f"+ depth + free surface (smooth {args.refine:g})"] = score(better.points, views[0])
        results[sid] = row
        print(f"{sid}: " + "   ".join(f"{v[0]:.2f}" for v in row.values()) + f"   ({time.time() - t0:.0f} s)", flush=True)
        (out / "results.json").write_text(json.dumps({"skipped": skipped, "results": results}, indent=1))

    if not results:
        return
    labels = list(next(iter(results.values())))
    base = np.array([r[labels[0]][0] for r in results.values()])
    print(f"\n{len(results)} people ({len(skipped)} skipped); distance between fitted face and scan, mm")
    print(f"  {'':44s}  mean  median   removed   better than template   size error")
    for label in labels:
        e = np.array([r[label][0] for r in results.values()])
        s = np.array([r[label][1] for r in results.values()])
        print(f"  {label:44s}  {e.mean():.2f}   {np.median(e):.2f}    {100 * (1 - e.mean() / base.mean()):3.0f}%      "
              f"{int((e < base).sum()):2d} / {len(e)}              {100 * (1 / s - 1).mean():+.1f}% (spread {100 * (1 / s).std():.1f})")
    print("  size error: how much bigger (+) or smaller (-) the fitted head is than the scan")


if __name__ == "__main__":
    main()
