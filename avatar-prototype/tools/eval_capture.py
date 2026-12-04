"""Scores fitting methods on a REAL capture, using its TrueDepth maps as the reference.

    eval_capture.py <capture folder>

For each method the fitted head is rigidly aligned to every shot's depth map and
the distance between the two surfaces is measured (point-to-plane, mm, relief
only: a constant depth offset per shot is removed). The photo-only methods never
see the depth, so for them this is an independent check. The depth method is
also scored "held out": fitted with depth from the other shots only.
"""
from __future__ import annotations

import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.capture import load_capture  # noqa: E402
from avatarproto.fit import (View, _depth_residuals, _LocalNormals, _refine_pose, fit_identity,  # noqa: E402
                             refine_surface_with_depth)
from avatarproto.landmarks import skin_mask  # noqa: E402
from avatarproto.normals import estimate_normals  # noqa: E402
from avatarproto.templates import binding_cache, get_template  # noqa: E402


def surface_gap(tpl, binding, points, views, region, only=None):
    """Mean |distance| in mm between the fitted skin and each shot's measured depth."""
    local = _LocalNormals(tpl.tris, region, len(points))
    normals = local(points)
    X = binding.positions(tpl, points)
    out = []
    for i, v in enumerate(views):
        if only is not None and i != only:
            continue
        _refine_pose(v, X, points[region], normals, False, 2.0, steps=8)
        r, w, _ = _depth_residuals(v, points[region] @ v.R.T + v.t, normals @ v.R.T, False)
        ok = w > 0
        out.append((float(np.abs(r[ok]).mean()), float(np.median(np.abs(r[ok]))), int(ok.sum())))
    return out


def main():
    folder = Path(sys.argv[1])
    old = "--include-hidden" in sys.argv      # the depth term as it was before hidden skin was kept out of it
    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    shots = load_capture(folder)
    extras = []
    for s in shots:
        n, m = estimate_normals(s.image, s.obs)
        extras.append((n, m * skin_mask(s.image)))
    skin = tpl.subset_vertices(tpl.skin)
    lm = binding.positions(tpl)[binding.valid]
    # Scored on skin the sensor can actually see (not inside the nostrils or behind the lips).
    from avatarproto.templates import measurable
    region = skin[(np.linalg.norm(tpl.points[skin][:, None] - lm[None], axis=2).min(1) < 0.02) & measurable(tpl.name)[skin]]

    def views(depth_for=None):
        out = []
        for i, (s, (n, m)) in enumerate(zip(shots, extras)):
            use = depth_for is None or i in depth_for
            out.append(View(s.image, s.obs, s.fov_y_deg, intr=s.K, normals=n, normal_mask=m,
                            depth=s.depth if use else None, depth_K=s.depth_K if use else None))
        return out

    def scored(fit_views, points, only=None):
        ref = views()                                # every shot's depth, for scoring
        for a, b in zip(ref, fit_views):
            a.R, a.t, a.K, a.weights = b.R, b.t, b.K, b.weights
        return surface_gap(tpl, binding, points, ref, region, only)

    rows = []
    for label, kw in (("average template (no fit)", dict(prior_weight=1e12)), ("landmarks only", {}),
                      ("landmarks + normals", dict(normal_weight=2.0)),
                      ("+ depth (all shots)", dict(normal_weight=2.0, depth_weight=1.0))):
        v = views() if "depth" in label else views(depth_for=())
        fit = fit_identity(tpl, binding, v, measurable_only=not old, **kw)
        rows.append((label, scored(v, fit.points)))
    held = []
    refined = {8.0: [], 30.0: [], 100.0: []}
    for i in range(len(shots)):                       # depth from the other shots only, scored on shot i
        v = views(depth_for=[j for j in range(len(shots)) if j != i])
        fit = fit_identity(tpl, binding, v, normal_weight=2.0, depth_weight=1.0, measurable_only=not old)
        held += scored(v, fit.points, only=i)
        for smooth in refined:                        # the free surface step, also never shown shot i's depth
            better = refine_surface_with_depth(tpl, binding, fit, smoothness=smooth, measurable_only=not old)
            refined[smooth] += scored(v, better.points, only=i)
    rows.append(("+ depth (held-out shot)", held))
    for smooth, res in refined.items():
        rows.append((f"  + free surface, smooth {smooth:g}", res))

    print(f"{folder.name}: {len(shots)} shots; distance between fitted skin and measured depth, mm (mean / median per shot)")
    for label, res in rows:
        cells = "   ".join(f"{a:.2f} / {m:.2f}" for a, m, _ in res)
        print(f"  {label:28s} {cells}    average {np.mean([a for a, _, _ in res]):.2f}")
    print(f"  ({rows[0][1][0][2]} skin points per shot near the face)")


if __name__ == "__main__":
    main()
