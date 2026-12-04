"""Does measured depth (iPhone TrueDepth) recover more of the face?

    eval_depth.py [--seeds 6] [--noise-mm 0.7]

Synthetic people on the ICT template, three renders each. For every render a
depth map is simulated the way the sensor delivers it: about a third of the
photo's resolution, Gaussian noise, nothing outside the head. MediaPipe
landmarks and DAViD normals are computed on the renders as in the real
pipeline. Scores are the share of the difference between the template and
the true face that the fit removes, overall and per axis.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.fit import View, fit_identity, intrinsics, refine_surface_with_depth  # noqa: E402
from avatarproto.landmarks import detect_face  # noqa: E402
from avatarproto.normals import estimate_normals  # noqa: E402
from avatarproto.render import orbit_camera, render  # noqa: E402
from avatarproto.scene import head_center, template_items  # noqa: E402
from avatarproto.templates import binding_cache, get_template  # noqa: E402
from scipy.spatial import cKDTree  # noqa: E402

from avatarproto.fit import _similarity  # noqa: E402
from tools.eval_normals import errors  # noqa: E402
from tools.eval_templates import DIST, FOV, SIZE, bumps  # noqa: E402


def simulated_depth(r, cam, factor: int, noise_mm: float, rng):
    """Depth along the optical axis at 1/factor of the render's resolution, with sensor noise."""
    pos = r.position.reshape(-1, 3).astype(np.float64)
    z = -(pos @ cam.view[:3, :3].T + cam.view[:3, 3])[:, 2].reshape(r.mask.shape)
    z[~r.mask] = np.nan
    h, w = z.shape
    blocks = z[:h // factor * factor, :w // factor * factor].reshape(h // factor, factor, w // factor, factor)
    low = blocks.mean(axis=(1, 3))                       # NaN wherever the block touches the background
    low = low + rng.normal(0, noise_mm / 1000.0, low.shape)
    K = intrinsics(w, h, FOV)
    K[:2] /= factor
    return low, K


def surface_error(tpl, points, truth, region) -> float:
    """Mean distance (mm) from the true face to the fitted SURFACE, after alignment.

    Unlike the per-vertex error this does not care where along the surface each
    vertex ended up, only whether the shape is right.
    """
    s, R, t = _similarity(points[region], truth[region], np.ones(len(region)))
    fitted = s * points @ R.T + t
    normals = tpl.vertex_normals(fitted)
    skin = tpl.subset_vertices(tpl.skin)
    _, idx = cKDTree(fitted[skin]).query(truth[region])
    near = skin[idx]
    return float(np.abs(((truth[region] - fitted[near]) * normals[near]).sum(1)).mean() * 1000)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seeds", type=int, default=6)
    ap.add_argument("--noise-mm", type=float, default=0.7)
    ap.add_argument("--factor", type=int, default=3)
    ap.add_argument("--refine", type=float, nargs="*", help="also try the free surface refinement with these smoothness values")
    ap.add_argument("--weights", type=float, nargs="*", help="only run landmarks-only plus normals + these depth weights")
    args = ap.parse_args()
    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    skin = tpl.subset_vertices(tpl.skin)
    lm = binding.positions(tpl)[binding.valid]
    region = skin[np.linalg.norm(tpl.points[skin][:, None] - lm[None], axis=2).min(1) < 0.015]
    configs = [("landmarks only", 0.0, 0.0), ("+ normals (DAViD)", 2.0, 0.0), ("+ depth 0.3", 0.0, 0.3), ("+ depth 1", 0.0, 1.0),
               ("+ depth 3", 0.0, 3.0), ("+ normals + depth 1", 2.0, 1.0), ("+ normals + depth 3", 2.0, 3.0)]
    if args.weights:
        configs = [("landmarks only", 0.0, 0.0)] + [(f"+ normals + depth {w:g}", 2.0, w) for w in args.weights]
    for kind in ("model", "bumps"):
        base, rows = [], {c[0]: [] for c in configs}
        for seed in range(1, args.seeds + 1):
            rng = np.random.default_rng(1000 * (kind == "model") + seed)
            noise_rng = np.random.default_rng(7000 + seed)
            truth = (tpl.points + np.einsum("m,mnd->nd", rng.normal(0, 1, 100), tpl.identity_modes)) if kind == "model" else bumps(tpl, rng)
            tone = (np.array([205, 160, 135]) * rng.uniform([0.6, 0.6, 0.6], [1.1, 1.05, 1.05])).clip(0, 255).astype(np.uint8)
            flat = np.broadcast_to(tone, (4, 4, 3)).copy()
            center = head_center(tpl, truth)
            shots = []
            for yaw, pitch in [(rng.uniform(-5, 5), rng.uniform(-4, 4)), (rng.uniform(28, 40), rng.uniform(-4, 4)), (rng.uniform(-40, -28), rng.uniform(-4, 4))]:
                cam = orbit_camera(center + rng.normal(0, 0.004, 3), yaw, pitch, DIST, FOV, SIZE, SIZE)
                r = render(template_items(tpl, truth, textures={s: flat for s in (tpl.skin, *tpl.skin_extra)}), cam,
                           light_dir=(rng.uniform(-0.5, 0.5), -1.0, rng.uniform(0.2, 0.8)), ambient=0.5,
                           background=tuple(rng.uniform(0.25, 0.8, 3)))
                obs = detect_face(r.color)
                normals, nmask = estimate_normals(r.color, obs)
                depth, depth_K = simulated_depth(r, cam, args.factor, args.noise_mm, noise_rng)
                shots.append((r.color, obs, normals, nmask, depth, depth_K))
            base.append((*errors(tpl.points, truth, None, region), surface_error(tpl, tpl.points, truth, region)))
            for label, wn, wd in configs:
                views = [View(img, obs, FOV, normals=n, normal_mask=m, depth=d, depth_K=dk) for img, obs, n, m, d, dk in shots]
                fit = fit_identity(tpl, binding, views, normal_weight=wn, depth_weight=wd)
                rows[label].append((*errors(fit.points, truth, None, region), surface_error(tpl, fit.points, truth, region)))
                if wd > 0 and args.refine:
                    for lam in args.refine:
                        better = refine_surface_with_depth(tpl, binding, fit, smoothness=lam)
                        rows.setdefault(f"{label} + surface (smooth {lam:g})", []).append(
                            (*errors(better.points, truth, None, region), surface_error(tpl, better.points, truth, region)))
        b_all = np.mean([b[0] for b in base]); b_axis = np.mean([b[1] for b in base], axis=0); b_surf = np.mean([b[2] for b in base])
        print(f"\n'{kind}' people ({len(base)}); depth noise {args.noise_mm} mm at 1/{args.factor} resolution")
        print(f"  unfitted template: per-vertex {b_all:.2f} mm, surface {b_surf:.2f} mm   per axis rms X {b_axis[0]:.2f}  Y(depth) {b_axis[1]:.2f}  Z {b_axis[2]:.2f}")
        for label in rows:
            a_all = np.mean([r[0] for r in rows[label]]); rec = 100 * (1 - np.mean([r[1] for r in rows[label]], axis=0) / b_axis)
            a_surf = np.mean([r[2] for r in rows[label]])
            print(f"  {label:22s} per-vertex {a_all:.2f} mm {100 * (1 - a_all / b_all):3.0f}%  (X {rec[0]:3.0f}% depth {rec[1]:3.0f}% Z {rec[2]:3.0f}%)"
                  f"   surface {a_surf:.2f} mm {100 * (1 - a_surf / b_surf):3.0f}%")


if __name__ == "__main__":
    main()
