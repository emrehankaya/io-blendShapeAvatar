"""How good could the fit get? Separates what limits the result on real people.

    eval_ceiling.py <fsmview images folder> --shapes <fsmview shape folder> [--subjects 1 2]

Same people, photographs, scans and score as tools/eval_fsmview.py (mean distance
in mm between the fitted face and the person's scan). On top of the normal
pipeline it runs three kinds of "what if":

* IDEAL SENSOR: the same pipeline, but the depth map is full resolution and
  noise-free. The gap to the normal run is what the depth sensor's quality costs.
* DIRECT REGISTRATION, IDENTITY BASIS ONLY: the template's identity basis is
  fitted straight to the scan (no photos, no landmarks, no cameras). This is the
  best any method could do while staying inside the basis.
* DIRECT REGISTRATION + FREE SURFACE: the same, then every vertex may also move
  along its normal with a smoothness term, for several smoothness values. With
  smoothness 0 each vertex simply snaps to the scan: that shows whether the
  score itself has a floor.

It also splits the error of the normal run by face region.
"""
from __future__ import annotations

import argparse
import json
import sys
import time
from pathlib import Path

import numpy as np
from scipy.sparse import coo_matrix, identity
from scipy.sparse.linalg import spsolve

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.fit import View, _similarity, fit_identity, refine_surface_with_depth  # noqa: E402
from avatarproto.render import DrawItem  # noqa: E402
from avatarproto.templates import binding_cache, get_template  # noqa: E402
from tools.eval_facescape import Scan, scored_region, vertex_normals  # noqa: E402
from tools.eval_fsmview import PUPIL_DISTANCE, PUPILS, load_shots, read_ply, scan_depth, triangulate  # noqa: E402
from tools.fsmview import EXPRESSION  # noqa: E402

# MediaPipe landmarks that name the parts of the face; every scored vertex goes to the nearest one.
PARTS = {
    "nose": [1, 2, 4, 5, 6, 19, 94, 97, 98, 326, 327, 168, 195, 197, 48, 278, 64, 294],
    "mouth": [0, 13, 14, 17, 61, 291, 37, 267, 84, 314, 78, 308],
    "eyes": [33, 133, 159, 145, 362, 263, 386, 374, 130, 359],
    "forehead": [10, 67, 297, 109, 338, 70, 300, 105, 334, 107, 336, 9, 151],
    "cheeks": [50, 280, 205, 425, 117, 346, 123, 352, 187, 411, 101, 330],
    "jaw": [152, 148, 377, 172, 397, 136, 365, 58, 288, 132, 361, 175, 199, 200],
}
SMOOTH = (8.0, 2.0, 0.5, 0.0)


def part_of_vertices(tpl, binding, region):
    lm = binding.positions(tpl)
    names, pts = [], []
    for name, idx in PARTS.items():
        for i in idx:
            if binding.valid[i]:
                names.append(name)
                pts.append(lm[i])
    nearest = np.linalg.norm(tpl.points[region][:, None] - np.array(pts)[None], axis=2).argmin(1)
    return np.array(names)[nearest]


def laplacian(tris, verts, n_points):
    """Graph Laplacian over the given vertices (vertices outside are held at zero)."""
    slot = np.full(n_points, -1)
    slot[verts] = np.arange(len(verts))
    tri = tris[np.isin(tris, verts).any(1)]
    edges = np.unique(np.sort(np.concatenate([tri[:, [0, 1]], tri[:, [1, 2]], tri[:, [2, 0]]]), axis=1), axis=0)
    a, b = slot[edges[:, 0]], slot[edges[:, 1]]
    rows, cols, vals = [], [], []
    for i, j in ((a, b), (b, a)):
        m = i >= 0
        rows.append(i[m]); cols.append(i[m]); vals.append(np.ones(m.sum()))
        both = m & (j >= 0)
        rows.append(i[both]); cols.append(j[both]); vals.append(-np.ones(both.sum()))
    n = len(verts)
    return coo_matrix((np.concatenate(vals), (np.concatenate(rows), np.concatenate(cols))), shape=(n, n)).tocsr()


def register_basis(tpl, scan, start_world, fit_on, rounds=25, prior=0.0005 ** 2):
    """Fits scale, pose and identity coefficients straight to the scan. Returns all points in the rig."""
    modes = tpl.identity_modes.astype(np.float64)
    c = np.zeros(len(modes))
    s, R, t = _similarity(tpl.points[fit_on], start_world, np.ones(len(fit_on)))
    M = modes[:, fit_on, :]                                           # (K,n,3)
    for k in range(rounds):
        limit = 0.015 if k < 5 else 0.008
        local = tpl.points[fit_on] + np.einsum("m,mnd->nd", c, M)
        W = s * local @ R.T + t
        g, d, i = scan.gap(W)
        ok = d < limit
        s2, R2, t2 = _similarity(W[ok], (W - g[:, None] * scan.nrm[i])[ok], np.ones(int(ok.sum())))
        s, R, t = s2 * s, R2 @ R, s2 * R2 @ t + t2
        W = s * local @ R.T + t
        g, d, i = scan.gap(W)
        ok = d < limit
        A = s * np.einsum("nd,mnd->nm", scan.nrm[i[ok]] @ R, M[:, ok, :])      # d(gap)/d(coefficient)
        c = c - np.linalg.solve(A.T @ A + prior * np.eye(len(c)), A.T @ g[ok] + prior * c)
    return s * (tpl.points + np.einsum("m,mnd->nd", c, modes)) @ R.T + t, c


def free_surface(tpl, scan, world, wide, lap, smoothness, rounds=3):
    """Shifts the vertices of `wide` along their normals towards the scan, with a smoothness term."""
    world = world.copy()
    for _ in range(rounds):
        n = tpl.vertex_normals(world)[wide]
        g, d, _ = scan.gap(world[wide])
        w = (d < 0.008).astype(np.float64)
        sys_m = (coo_matrix((w, (np.arange(len(wide)), np.arange(len(wide))))) + smoothness * lap + 1e-6 * identity(len(wide))).tocsc()
        shift = np.clip(spsolve(sys_m, -w * g), -0.006, 0.006)
        world[wide] += n * shift[:, None]
    return world


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder")
    ap.add_argument("--shapes", required=True)
    ap.add_argument("--subjects", nargs="*")
    ap.add_argument("--out", default="out/fsmview")
    args = ap.parse_args()
    src, shapes, out = Path(args.folder), Path(args.shapes), ROOT / args.out
    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    skin = tpl.subset_vertices(tpl.skin)
    lm = binding.positions(tpl)[binding.valid]
    near = np.linalg.norm(tpl.points[skin][:, None] - lm[None], axis=2).min(1)
    old_region, wide = skin[near < 0.015], skin[near < 0.03]
    region = scored_region(tpl, binding)
    print(f"scored vertices: {len(region)} seen from outside, of {len(old_region)} skin vertices near the landmarks")
    parts = part_of_vertices(tpl, binding, region)
    lap = laplacian(tpl.tris, wide, len(tpl.points))
    chosen = json.loads((out / "views.json").read_text())
    subjects = args.subjects or sorted(chosen, key=int)
    rows, by_part = {}, {}
    for sid in subjects:
        t0 = time.time()
        shots = load_shots(src / sid / EXPRESSION, chosen[sid])
        ply = shapes / sid / f"{EXPRESSION}.ply"
        if shots is None or not ply.exists():
            continue
        rng = np.random.default_rng(int(sid))
        V, F = read_ply(ply)
        pupils = [triangulate(shots, i) for i in PUPILS]
        unit = PUPIL_DISTANCE / np.linalg.norm(pupils[0] - pupils[1])
        nose = triangulate(shots, 1) * unit
        V *= unit
        for s in shots:
            s["t"] = s["t"] * unit
        item = DrawItem(V[F], vertex_normals(V, F)[F], np.zeros((len(F), 3, 2)), np.arange(len(F)))
        sensor = [scan_depth(item, s, 3, 0.7, rng) for s in shots]
        ideal = [scan_depth(item, s, 1, 0.0, rng) for s in shots]
        scan = Scan(V, F, rng, keep=np.linalg.norm(V[F].mean(1) - nose, axis=1) < 0.14)
        px = (shots[0]["obs"].points[binding.valid] / 3).astype(int)
        d0 = sensor[0][0]
        inside = (px[:, 0] >= 0) & (px[:, 0] < d0.shape[1]) & (px[:, 1] >= 0) & (px[:, 1] < d0.shape[0])
        z_true = float(np.nanmedian(d0[px[inside, 1], px[inside, 0]]))

        def in_rig(fitted, view):
            """The fit's scored vertices laid on the scan, and the transform that does it for all points."""
            z_fit = np.median((binding.positions(tpl, fitted)[binding.valid] @ view.R.T + view.t)[:, 2])
            cam_pts = (fitted[region] @ view.R.T + view.t) * (z_true / z_fit)
            moved, _ = scan.align((cam_pts - shots[0]["t"]) @ shots[0]["R"])
            return moved

        def gaps(world_region):
            return np.abs(scan.gap(world_region)[0]) * 1000

        def pipeline(depths, smooth_values):
            views = [View(s["image"], s["obs"], s["fov"], intr=s["K"], normals=s["normals"], normal_mask=s["mask"],
                          depth=d, depth_K=dk) for s, (d, dk) in zip(shots, depths)]
            fit = fit_identity(tpl, binding, views, normal_weight=2.0, depth_weight=1.0)
            res = {"basis": in_rig(fit.points, views[0])}
            for sm in smooth_values:
                res[sm] = in_rig(refine_surface_with_depth(tpl, binding, fit, smoothness=sm).points, views[0])
            return res

        row = {}
        normal = pipeline(sensor, (8.0,))
        row["pipeline: + depth"] = gaps(normal["basis"])
        row["pipeline: + depth + free surface 8"] = gaps(normal[8.0])
        best = pipeline(ideal, (8.0, 2.0))
        row["ideal sensor: + depth"] = gaps(best["basis"])
        row["ideal sensor: + free surface 8"] = gaps(best[8.0])
        row["ideal sensor: + free surface 2"] = gaps(best[2.0])
        # Direct registration: start where the normal run ended up.
        s0, R0, t0v = _similarity(tpl.points[region], normal[8.0], np.ones(len(region)))
        world, coeff = register_basis(tpl, scan, (s0 * tpl.points[wide] @ R0.T + t0v), wide)
        row["direct: identity basis only"] = gaps(scan.align(world[region], steps=20)[0])
        for sm in SMOOTH:
            moved = free_surface(tpl, scan, world, wide, lap, sm)
            row[f"direct: basis + free surface {sm:g}"] = gaps(moved[region])
        rows[sid] = {k: float(v.mean()) for k, v in row.items()}
        by_part[sid] = {k: {p: float(v[parts == p].mean()) for p in PARTS} for k, v in row.items()}
        print(f"{sid:>3}: " + "  ".join(f"{v:.2f}" for v in rows[sid].values())
              + f"   coefficient rms {np.sqrt((coeff ** 2).mean()):.2f}   ({time.time() - t0:.0f} s)", flush=True)
        (out / "ceiling.json").write_text(json.dumps({"mean": rows, "by_part": by_part}, indent=1))
    if not rows:
        return
    labels = list(next(iter(rows.values())))
    print(f"\n{len(rows)} people; mean distance to the scan, mm" + " " * 14 + "  ".join(f"{p:>8s}" for p in ("all", *PARTS)))
    for k in labels:
        allv = np.mean([r[k] for r in rows.values()])
        per = [np.mean([by_part[s][k][p] for s in rows]) for p in PARTS]
        print(f"  {k:40s}  {allv:8.2f}  " + "  ".join(f"{v:8.2f}" for v in per))
    share = {p: float((parts == p).mean()) for p in PARTS}
    print("  share of the scored vertices" + " " * 24 + "  ".join(f"{100 * share[p]:7.0f}%" for p in PARTS))


if __name__ == "__main__":
    main()
