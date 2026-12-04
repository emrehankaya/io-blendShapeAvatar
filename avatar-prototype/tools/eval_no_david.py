"""On real iPhone captures (photos + TrueDepth): does the fit need the predicted normals (DAViD)?

    eval_no_david.py <folder with capture_* sessions, or one session> [--out out/no_david/captures]

Three ways of fitting a capture that has depth maps are compared:

    david    landmarks + depth + normals predicted from each photo by DAViD   (what the phone does today)
    none     landmarks + depth, no normals at all
    depth    landmarks + depth + normals worked out from the depth map itself (avatarproto.normals.normals_from_depth)

each followed by the free surface step, as on the phone. There is no scan of these people, so two
things are measured instead:

* HELD OUT. Each shot in turn is fitted WITHOUT its own depth map (and, for "depth", without the
  normals that would come from it), and the result is scored against that depth map: the distance
  between the fitted skin and what the sensor measured there, in mm. The sensor's map of that shot is
  then an independent measurement the fit never saw.
* THE AVATARS THEMSELVES. With every depth map in use, as on the phone: how far the surface of the
  "none" and "depth" heads is from the surface of the "david" head over the face. The two heads are
  first laid on each other (rotation and shift only; each fit is free to place the head a little
  differently), then each vertex's distance is measured along the surface normal, so that skin
  sliding along the surface, which changes nothing one can see, does not count.

Times are for the Python reference on this Mac; tools/compare_core.py relates them to the phone.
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
from avatarproto.capture import load_capture  # noqa: E402
from avatarproto.fit import View, _LocalNormals, fit_identity, refine_surface_with_depth  # noqa: E402
from avatarproto.landmarks import skin_mask  # noqa: E402
from avatarproto.normals import estimate_normals, normals_from_depth  # noqa: E402
from avatarproto.templates import binding_cache, get_template, measurable  # noqa: E402
from tools.eval_capture import surface_gap  # noqa: E402

WAYS = {"david": "normals from DAViD", "none": "no normals", "depth": "normals from the depth"}
REFINE = 8.0


def laid_on(points: np.ndarray, target: np.ndarray) -> np.ndarray:
    """`points` turned and shifted (not scaled) to lie on `target` as well as it can."""
    a, b = points - points.mean(0), target - target.mean(0)
    u, _, vt = np.linalg.svd(a.T @ b)
    turn = np.diag([1.0, 1.0, np.sign(np.linalg.det(u @ vt))])
    return a @ (u @ turn @ vt) + target.mean(0)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder")
    ap.add_argument("--out", default="out/no_david/captures")
    ap.add_argument("--smooth-mm", type=float, default=2.5)
    ap.add_argument("--only", nargs="*", help="session names to take (default: all)")
    ap.add_argument("--heads-only", action="store_true", help="skip the held-out fits; compare the finished heads only")
    args = ap.parse_args()
    src = Path(args.folder)
    sessions = [src] if (src / "01_on.jpg").exists() else sorted(p for p in src.iterdir() if (p / "01_on.jpg").exists())
    if args.only:
        sessions = [s for s in sessions if s.name in args.only]
    out = ROOT / args.out
    out.mkdir(parents=True, exist_ok=True)
    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    skin = tpl.subset_vertices(tpl.skin)
    lm = binding.positions(tpl)[binding.valid]
    # Scored on skin the sensor can see (not inside the nostrils or behind the lips), near the face.
    region = skin[(np.linalg.norm(tpl.points[skin][:, None] - lm[None], axis=2).min(1) < 0.02) & measurable(tpl.name)[skin]]

    results = {}
    for folder in sessions:
        began = time.time()
        try:
            shots = [s for s in load_capture(folder) if s.depth is not None][:3]
        except Exception as problem:  # a session whose photos cannot be read is reported, not fatal
            print(f"{folder.name}: skipped ({problem})", flush=True)
            continue
        if len(shots) < 3:
            print(f"{folder.name}: skipped (fewer than three shots with depth)", flush=True)
            continue
        masks = [skin_mask(s.image) for s in shots]
        clock = time.time()
        david = [estimate_normals(s.image, s.obs) for s in shots]
        seconds_david = time.time() - clock
        clock = time.time()
        from_depth = [normals_from_depth(s.depth, s.depth_K, s.image.shape[:2], s.K, args.smooth_mm) for s in shots]
        seconds_depth = time.time() - clock

        def views(way: str, depth_for=None):
            made = []
            for i, s in enumerate(shots):
                use = depth_for is None or i in depth_for
                normals = mask = None
                if way == "david":
                    normals, mask = david[i][0], david[i][1] * masks[i]
                elif way == "depth" and use:          # no depth map, no normals from it
                    normals, mask = from_depth[i][0], from_depth[i][1] * masks[i]
                made.append(View(s.image, s.obs, s.fov_y_deg, intr=s.K, normals=normals, normal_mask=mask,
                                 depth=s.depth if use else None, depth_K=s.depth_K if use else None))
            return made

        def settings(way: str) -> dict:
            return dict(depth_weight=1.0, normal_weight=0.0 if way == "none" else 2.0)

        def scored(fit_views, points, only):
            reference = views("none")                 # every shot's depth, for scoring
            for a, b in zip(reference, fit_views):
                a.R, a.t, a.K, a.weights = b.R, b.t, b.K, b.weights
            return surface_gap(tpl, binding, points, reference, region, only)[0][0]

        row = {"shots": len(shots), "seconds_david": seconds_david, "seconds_normals_from_depth": seconds_depth}
        heads = {}
        for way in WAYS:
            clock = time.time()
            v = views(way)
            fit = fit_identity(tpl, binding, v, **settings(way))
            seconds_fit = time.time() - clock
            better = refine_surface_with_depth(tpl, binding, fit, smoothness=REFINE)
            heads[way] = (fit.points, better.points)
            held_fit, held_refined = [], []
            for i in range(0 if args.heads_only else len(shots)):
                hv = views(way, depth_for=[j for j in range(len(shots)) if j != i])
                hfit = fit_identity(tpl, binding, hv, **settings(way))
                held_fit.append(scored(hv, hfit.points, i))
                held_refined.append(scored(hv, refine_surface_with_depth(tpl, binding, hfit, smoothness=REFINE).points, i))
            row[way] = {"held_out_fit_mm": held_fit, "held_out_refined_mm": held_refined, "seconds_fit": seconds_fit,
                        "coefficient_rms": float(np.sqrt((np.asarray(fit.identity) ** 2).mean())) if fit.identity is not None else None}
        local = _LocalNormals(tpl.tris, region, len(tpl.points))
        for way in ("none", "depth"):
            for stage, k in (("fit", 0), ("refined", 1)):
                reference = heads["david"][k]
                moved = laid_on(heads[way][k][region], reference[region])
                apart = np.abs(((moved - reference[region]) * local(reference)).sum(1)) * 1000
                vertex = np.linalg.norm(heads[way][k][region] - reference[region], axis=1) * 1000
                row[way][f"from_david_{stage}_mm"] = {"mean": float(apart.mean()), "p95": float(np.percentile(apart, 95)), "max": float(apart.max()),
                                                      "vertex_mean": float(vertex.mean())}
        results[folder.name] = row
        (out / "results.json").write_text(json.dumps(results, indent=1))
        print(f"{folder.name}: " + ("" if args.heads_only else "held out, after the free surface step, mm: " +
              "  ".join(f"{way} {np.mean(row[way]['held_out_refined_mm']):.2f}" for way in WAYS) + "   | ") +
              f"surface differs from david's by mean {row['none']['from_david_refined_mm']['mean']:.2f} (none), "
              f"{row['depth']['from_david_refined_mm']['mean']:.2f} (depth)   ({time.time() - began:.0f} s)", flush=True)

    if not results:
        sys.exit("no capture could be used")
    rows = list(results.values())
    print(f"\n{len(rows)} captures, real TrueDepth")
    if not args.heads_only:
        print("  distance between the fitted skin and the depth map of a shot the fit did not see, mm (mean over captures; median; worst capture)")
        for stage, key in (("identity fit", "held_out_fit_mm"), ("+ free surface", "held_out_refined_mm")):
            for way, label in WAYS.items():
                per = np.array([np.mean(r[way][key]) for r in rows])
                print(f"  {stage:15s} {label:24s} {per.mean():.3f}   {np.median(per):.3f}   {per.max():.3f}")
        base = np.array([np.mean(r["david"]["held_out_refined_mm"]) for r in rows])
        for way in ("none", "depth"):
            per = np.array([np.mean(r[way]["held_out_refined_mm"]) for r in rows])
            print(f"  {WAYS[way]}: better than DAViD in {int((per < base).sum())} of {len(rows)} captures; mean difference {np.mean(per - base):+.3f} mm")
    print("  the finished head's surface (all depth maps used) against the one made with DAViD, mm over the face (mean of means; mean of 95th percentiles; largest anywhere)")
    for way in ("none", "depth"):
        d = [r[way]["from_david_refined_mm"] for r in rows]
        print(f"  {WAYS[way]:24s} {np.mean([x['mean'] for x in d]):.3f}   {np.mean([x['p95'] for x in d]):.3f}   {np.max([x['max'] for x in d]):.3f}")
    print("  seconds on this Mac (mean per capture): DAViD for three photos "
          f"{np.mean([r['seconds_david'] for r in rows]):.2f}; normals from three depth maps {np.mean([r['seconds_normals_from_depth'] for r in rows]):.2f}; "
          + "; ".join(f"fit with {WAYS[w]} {np.mean([r[w]['seconds_fit'] for r in rows]):.2f}" for w in WAYS))


if __name__ == "__main__":
    main()
