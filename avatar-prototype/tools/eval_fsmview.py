"""Scores the fit on REAL photographs of real people (FaceScape multi-view data).

    eval_fsmview.py <fsmview images folder> [--shapes <fsmview shape folder>] [--subjects 1 2]

For every person the three studio photographs closest to a phone capture
(front, about 35 degrees left and right; chosen by tools/fsmview.py) are fed to
the fit exactly like phone photos, with the cameras' own intrinsics.

What is measured:

* CAMERA POSE. The rig's calibration says how the three cameras are really
  turned relative to each other; the fit has to work that out from the face
  alone. The difference, in degrees, checks the pose step on real photographs.
* With --shapes (the scan meshes, a separate download): SHAPE. The distance
  between the fitted face and the person's scan after a similarity alignment,
  and how much of the unfitted template's distance each method removes. The
  depth methods get a depth map made from the scan, seen from the same three
  cameras (a third of the photo's resolution, with noise): the photographs are
  real, the depth is simulated.

The rig's coordinates have no physical unit. Millimetres here assume the
person's pupils are 63 mm apart (the adult average), so each person's numbers
can be a few percent off; the percentages do not depend on it.
"""
from __future__ import annotations

import argparse
import json
import sys
import time
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.fit import View, fit_identity  # noqa: E402
from avatarproto.landmarks import detect_face, skin_mask  # noqa: E402
from avatarproto.normals import estimate_normals, normals_from_depth  # noqa: E402
from avatarproto.templates import binding_cache, get_template  # noqa: E402
from avatarproto.fit import refine_surface_with_depth  # noqa: E402
from avatarproto.render import DrawItem, render  # noqa: E402
from tools.eval_facescape import Scan, scored_region, vertex_normals  # noqa: E402
from tools.fsmview import EXPRESSION, choose_views, load_view, read_params  # noqa: E402

ORDER = ("front", "left", "right")
PUPIL_DISTANCE = 0.063          # metres; sets the scale of the rig's unitless coordinates
PUPILS = (468, 473)             # MediaPipe iris centres


def read_ply(path: Path):
    """Vertices (N,3) and triangles (T,3) of a binary little-endian PLY with plain x y z vertices."""
    with open(path, "rb") as f:
        n_vert = n_face = 0
        props = []
        while True:
            line = f.readline().decode("ascii").strip()
            if line.startswith("element vertex"):
                n_vert = int(line.split()[-1])
            elif line.startswith("element face"):
                n_face = int(line.split()[-1])
            elif line.startswith("property") and n_face == 0:
                props.append(line.split()[1:])
            elif line == "end_header":
                break
        kinds = {"float": "<f4", "double": "<f8", "uchar": "u1", "int": "<i4", "uint": "<u4", "short": "<i2", "ushort": "<u2"}
        vert = np.fromfile(f, dtype=[(name, kinds[kind]) for kind, name in props], count=n_vert)
        face = np.fromfile(f, dtype=[("n", "u1"), ("v", "<i4", 3)], count=n_face)
    if not (face["n"] == 3).all():
        raise ValueError(f"{path}: not a triangle mesh")
    return np.stack([vert["x"], vert["y"], vert["z"]], axis=1).astype(np.float64), face["v"].astype(np.int64)


def triangulate(shots: list[dict], index: int) -> np.ndarray:
    """One landmark's position in the rig, from the three calibrated photographs."""
    rows = []
    for s in shots:
        P = s["K"] @ np.c_[s["R"], s["t"]]
        u, v = s["obs"].points[index]
        rows += [u * P[2] - P[0], v * P[2] - P[1]]
    X = np.linalg.svd(np.array(rows))[2][-1]
    return X[:3] / X[3]


def scan_depth(mesh_item, shot: dict, factor: int, noise_mm: float, rng):
    """What a depth sensor at this camera would measure of the scan (metres along the optical axis)."""
    h, w = shot["image"].shape[:2]
    cam = View(shot["image"], shot["obs"], shot["fov"], K=shot["K"], R=shot["R"], t=shot["t"]).camera(near=0.1, far=20.0)
    r = render([mesh_item], cam)
    pos = r.position.reshape(-1, 3).astype(np.float64)
    z = (pos @ shot["R"].T + shot["t"])[:, 2].reshape(h, w)
    z[~r.mask] = np.nan
    hh, ww = h // factor * factor, w // factor * factor
    low = z[:hh, :ww].reshape(hh // factor, factor, ww // factor, factor).mean(axis=(1, 3))
    K = shot["K"].copy()
    K[:2] /= factor
    return (low + rng.normal(0, noise_mm / 1000.0, low.shape)).astype(np.float32), K


def angle_deg(R: np.ndarray) -> float:
    return float(np.degrees(np.arccos(np.clip((np.trace(R) - 1) / 2, -1, 1))))


def load_shots(folder: Path, chosen: dict, max_side: int = 1600):
    """The three photographs, undistorted and upright, with landmarks, normals and the rig's calibration."""
    cams = read_params(folder)
    shots = []
    for key in ORDER:
        cam = dict(cams[chosen["views"][key]], turns=chosen["turns"][key])
        img, K, R, t = load_view(folder, chosen["views"][key], cam, max_side=max_side)
        obs = detect_face(img)
        if obs is None:
            return None
        n, m = estimate_normals(img, obs)
        fov = float(np.degrees(2 * np.arctan(img.shape[0] / 2 / K[1, 1])))
        shots.append(dict(image=img, obs=obs, K=K, fov=fov, normals=n, mask=m * skin_mask(img), R=R, t=t))
    return shots


def pose_errors(views: list[View], shots: list[dict]) -> list[float]:
    """How far off (degrees) the fitted turn between the front photo and each side photo is."""
    out = []
    for i in (1, 2):
        fitted = views[i].R @ views[0].R.T
        true = shots[i]["R"] @ shots[0]["R"].T
        out.append(angle_deg(fitted.T @ true))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder")
    ap.add_argument("--shapes", help="folder with <id>/1_neutral.ply (fsmview_trainset_shape_*.zip)")
    ap.add_argument("--subjects", nargs="*")
    ap.add_argument("--noise-mm", type=float, default=0.7)
    ap.add_argument("--factor", type=int, default=3)
    ap.add_argument("--refine", type=float, default=8.0, help="smoothness of the free surface step (0 = skip)")
    ap.add_argument("--out", default="out/fsmview")
    ap.add_argument("--no-david-study", action="store_true",
                    help="with --shapes: compare, for a phone with a depth sensor, the predicted normals (DAViD) with none at all and with normals worked out from the depth map")
    ap.add_argument("--smooth-mm", type=float, default=2.5, help="how far the depth is averaged before normals are taken from it")
    args = ap.parse_args()
    src = Path(args.folder)
    shapes = Path(args.shapes) if args.shapes else None
    out = ROOT / args.out
    out.mkdir(parents=True, exist_ok=True)
    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    region = scored_region(tpl, binding)
    # Around the face: skin a camera can measure that lies 1.5 to 6 cm from the nearest landmark (temples, the
    # sides of the cheeks, ears, under the chin). Neither the normal term nor the depth term looks there.
    from avatarproto.templates import measurable
    all_skin = tpl.subset_vertices(tpl.skin)
    to_landmark = np.linalg.norm(tpl.points[all_skin][:, None] - binding.positions(tpl)[binding.valid][None], axis=2).min(1)
    around = all_skin[(to_landmark >= 0.015) & (to_landmark < 0.06) & measurable(tpl.name)[all_skin]]
    cache = out / "views.json"
    chosen = json.loads(cache.read_text()) if cache.exists() else {}
    subjects = args.subjects or sorted((p.name for p in src.iterdir() if (p / EXPRESSION / "params.json").exists()), key=int)
    methods = [("average template (no fit)", dict(prior_weight=1e12), False),
               ("landmarks only", {}, False),
               ("landmarks + normals", dict(normal_weight=2.0), False)]
    if shapes:
        methods.append(("+ depth", dict(normal_weight=2.0, depth_weight=1.0), True))
    if args.no_david_study:
        if not shapes:
            sys.exit("--no-david-study needs --shapes")
        # Label, fit settings, depth used, where the normals come from ("david", "depth" or None).
        methods = [("average template (no fit)", dict(prior_weight=1e12), False),
                   ("landmarks + depth, normals from DAViD", dict(normal_weight=2.0, depth_weight=1.0), True, "david"),
                   ("landmarks + depth, no normals", dict(depth_weight=1.0), True, None),
                   ("landmarks + depth, normals from the depth", dict(normal_weight=2.0, depth_weight=1.0), True, "depth")]
    results = {}
    for sid in subjects:
        t0 = time.time()
        folder = src / sid / EXPRESSION
        if sid not in chosen:
            chosen[sid] = choose_views(folder, tpl, binding)
            cache.write_text(json.dumps(chosen, indent=1))
        if not chosen[sid]:
            print(f"{sid}: no usable photographs")
            continue
        shots = load_shots(folder, chosen[sid])
        if shots is None:
            print(f"{sid}: face not found in a chosen photograph")
            continue
        scan = None
        if shapes and (shapes / sid / f"{EXPRESSION}.ply").exists():
            rng = np.random.default_rng(int(sid))
            V, F = read_ply(shapes / sid / f"{EXPRESSION}.ply")
            pupils = [triangulate(shots, i) for i in PUPILS]
            unit = PUPIL_DISTANCE / np.linalg.norm(pupils[0] - pupils[1])      # metres per rig unit
            nose = triangulate(shots, 1) * unit
            V *= unit
            for s in shots:
                s["t"] = s["t"] * unit
            n = vertex_normals(V, F)
            item = DrawItem(V[F], n[F], np.zeros((len(F), 3, 2)), np.arange(len(F)))
            for s in shots:
                s["depth"], s["depth_K"] = scan_depth(item, s, args.factor, args.noise_mm, rng)
                if args.no_david_study:
                    n, m = normals_from_depth(s["depth"], s["depth_K"], s["image"].shape[:2], s["K"], args.smooth_mm)
                    s["depth_normals"], s["depth_normal_mask"] = n, m * skin_mask(s["image"])
            scan = Scan(V, F, rng, keep=np.linalg.norm(V[F].mean(1) - nose, axis=1) < 0.14)
            px = (shots[0]["obs"].points[binding.valid] / args.factor).astype(int)
            d0 = shots[0]["depth"]
            inside = (px[:, 0] >= 0) & (px[:, 0] < d0.shape[1]) & (px[:, 1] >= 0) & (px[:, 1] < d0.shape[0])
            z_true = float(np.nanmedian(d0[px[inside, 1], px[inside, 0]]))

        def shape_error(fitted, view):
            """Bring the fit into the rig through the first camera, lay it on the scan and measure (mm)."""
            z_fit = np.median((binding.positions(tpl, fitted)[binding.valid] @ view.R.T + view.t)[:, 2])
            cam_pts = (fitted[region] @ view.R.T + view.t) * (z_true / z_fit)     # a photo cannot tell size from distance
            moved, _ = scan.align((cam_pts - shots[0]["t"]) @ shots[0]["R"])
            if not args.no_david_study:
                return float(np.abs(scan.gap(moved)[0]).mean() * 1000)
            # The same similarity for the skin around the face (worked out from where the face went), scored where the scan has a surface.
            a, b = cam_pts - cam_pts.mean(0), moved - moved.mean(0)
            u, sv, vt = np.linalg.svd(a.T @ b)
            turn = u @ np.diag([1.0, 1.0, np.sign(np.linalg.det(u @ vt))]) @ vt
            size = np.sqrt((b ** 2).sum() / (a ** 2).sum())
            outer = ((fitted[around] @ view.R.T + view.t) * (z_true / z_fit) - cam_pts.mean(0)) @ turn * size + moved.mean(0)
            g, d, _ = scan.gap(outer)
            near = d < 0.008
            shape_error.around = (float(np.abs(g[near]).mean() * 1000) if near.sum() > 50 else float("nan"), int(near.sum()))
            return float(np.abs(scan.gap(moved)[0]).mean() * 1000)

        row = {"true_turn": [angle_deg(shots[i]["R"] @ shots[0]["R"].T) for i in (1, 2)]}
        for label, kw, with_depth, *rest in methods:
            if with_depth and scan is None:
                continue
            source = rest[0] if rest else "david"
            maps = {"david": ("normals", "mask"), "depth": ("depth_normals", "depth_normal_mask")}.get(source)
            views = [View(s["image"], s["obs"], s["fov"], intr=s["K"], normals=s[maps[0]] if maps else None,
                          normal_mask=s[maps[1]] if maps else None,
                          depth=s["depth"] if with_depth else None, depth_K=s["depth_K"] if with_depth else None) for s in shots]
            began = time.time()
            fit = fit_identity(tpl, binding, views, **kw)
            row[label] = {"pose_err": pose_errors(views, shots), "fit_seconds": time.time() - began}
            if scan is not None:
                row[label]["mm"] = shape_error(fit.points, views[0])
                if args.no_david_study:
                    row[label]["around_mm"], row[label]["around_points"] = shape_error.around
                if with_depth and args.refine > 0:
                    better = refine_surface_with_depth(tpl, binding, fit, smoothness=args.refine)
                    name = f"{label} + free surface" if args.no_david_study else f"+ depth + free surface (smooth {args.refine:g})"
                    row[name] = {"pose_err": row[label]["pose_err"], "mm": shape_error(better.points, views[0])}
                    if args.no_david_study:
                        row[name]["around_mm"], row[name]["around_points"] = shape_error.around
        results[sid] = row
        labels = [k for k in row if k != "true_turn"]
        print(f"{sid:>3}: " + ("mm " + "  ".join(f"{row[k]['mm']:.2f}" for k in labels) + "   " if scan is not None else "")
              + "turn off by " + "  ".join(f"{np.mean(row[k]['pose_err']):.1f}" for k in labels[:4]) + f" deg   ({time.time() - t0:.0f} s)", flush=True)
        (out / "results.json").write_text(json.dumps(results, indent=1))
    if not results:
        return
    labels = [k for k in next(iter(results.values())) if k != "true_turn"]
    scored = [r for r in results.values() if all("mm" in r.get(k, {}) for k in labels)]
    print(f"\n{len(results)} people, real photographs")
    if scored:
        base = np.array([r[labels[0]]["mm"] for r in scored])
        print(f"  distance between fitted face and scan, mm ({len(scored)} people)")
        print(f"  {'':44s}  mean  median   removed   better than template")
        for k in labels:
            e = np.array([r[k]["mm"] for r in scored])
            print(f"  {k:44s}  {e.mean():.2f}   {np.median(e):.2f}    {100 * (1 - e.mean() / base.mean()):3.0f}%      {int((e < base).sum()):2d} / {len(e)}")
        if args.no_david_study:
            print(f"  the skin around the face (1.5 to 6 cm from the landmarks: temples, sides, ears, under the chin), mm, where the scan has a surface")
            for k in labels:
                e = np.array([r[k].get("around_mm", np.nan) for r in scored])
                n = np.array([r[k].get("around_points", 0) for r in scored])
                print(f"  {k:56s}  {np.nanmean(e):.2f}   {np.nanmedian(e):.2f}    ({int(n.mean())} of {len(around)} points on average)")
    else:
        print("  (no --shapes folder given: the shape itself cannot be scored without the scan meshes)")
    print("  error of the fitted turn between front and side photographs, degrees")
    for k in labels:
        if "free surface" in k:
            continue
        e = np.array([r[k]["pose_err"] for r in results.values() if k in r]).ravel()
        print(f"  {k:44s}  mean {e.mean():.2f}   median {np.median(e):.2f}   worst {e.max():.2f}")


if __name__ == "__main__":
    main()
