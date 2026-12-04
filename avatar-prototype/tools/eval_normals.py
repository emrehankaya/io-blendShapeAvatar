"""Does adding surface normals to the fit recover more of the face, especially its depth?

    eval_normals.py [--seeds 6] [--source oracle|david] [--weights 0 0.3 1 3]

Synthetic people on the ICT template (true shape known), three renders each,
MediaPipe landmarks as always. The normal maps come either from the renderer
itself ("oracle": the best any estimator could do) or from a normal-estimation
network run on the renders ("david"). Scores are the share of the difference
between the template and the true face that the fit removes, overall and along
each axis (X left-right, Y depth, Z up-down).
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.fit import View, _similarity, fit_identity  # noqa: E402
from avatarproto.landmarks import detect_face  # noqa: E402
from avatarproto.render import orbit_camera, render  # noqa: E402
from avatarproto.scene import head_center, template_items  # noqa: E402
from avatarproto.templates import binding_cache, get_template  # noqa: E402
from tools.eval_templates import DIST, FOV, SIZE, bumps  # noqa: E402

GL_TO_CV = np.diag([1.0, -1.0, -1.0])       # renderer camera axes -> photo camera axes


def shoot(tpl, truth, rng):
    """[(image, landmarks, true normal map in camera axes, skin mask)] for three views."""
    tone = (np.array([205, 160, 135]) * rng.uniform([0.6, 0.6, 0.6], [1.1, 1.05, 1.05])).clip(0, 255).astype(np.uint8)
    flat = np.broadcast_to(tone, (4, 4, 3)).copy()
    textures = {s: flat for s in (tpl.skin, *tpl.skin_extra)}
    center = head_center(tpl, truth)
    skin_id = tpl.subset_id(tpl.skin)
    out = []
    for yaw, pitch in [(rng.uniform(-5, 5), rng.uniform(-4, 4)), (rng.uniform(28, 40), rng.uniform(-4, 4)), (rng.uniform(-40, -28), rng.uniform(-4, 4))]:
        cam = orbit_camera(center + rng.normal(0, 0.004, 3), yaw, pitch, DIST, FOV, SIZE, SIZE)
        r = render(template_items(tpl, truth, textures=textures), cam,
                   light_dir=(rng.uniform(-0.5, 0.5), -1.0, rng.uniform(0.2, 0.8)), ambient=0.5,
                   background=tuple(rng.uniform(0.25, 0.8, 3)))
        obs = detect_face(r.color)
        if obs is None:
            return None
        normals = r.normal.astype(np.float64) @ (GL_TO_CV @ cam.view[:3, :3]).T
        mask = (r.mask & (tpl.tri_subset[np.maximum(r.tri_id, 0)] == skin_id)).astype(np.float32)
        out.append((r.color, obs, normals, mask))
    return out


def errors(points, truth, base, region):
    """Overall mean error (mm) and per-axis RMS (mm) after similarity alignment."""
    s, R, t = _similarity(points[region], truth[region], np.ones(len(region)))
    d = (s * points[region] @ R.T + t - truth[region]) * 1000
    return float(np.linalg.norm(d, axis=1).mean()), np.sqrt((d ** 2).mean(0))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seeds", type=int, default=6)
    ap.add_argument("--source", choices=("oracle", "david"), default="oracle")
    ap.add_argument("--weights", type=float, nargs="+", default=[0.0, 0.3, 1.0, 3.0])
    ap.add_argument("--prior", type=float, default=10.0)
    args = ap.parse_args()
    estimate = None
    if args.source == "david":
        from avatarproto.normals import estimate_normals
        estimate = estimate_normals

    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    skin = tpl.subset_vertices(tpl.skin)
    lm = binding.positions(tpl)[binding.valid]
    region = skin[np.linalg.norm(tpl.points[skin][:, None] - lm[None], axis=2).min(1) < 0.015]
    for kind in ("model", "bumps"):
        base, rows, angles = [], {w: [] for w in args.weights}, []
        for seed in range(1, args.seeds + 1):
            rng = np.random.default_rng(1000 * (kind == "model") + seed)
            truth = (tpl.points + np.einsum("m,mnd->nd", rng.normal(0, 1, 100), tpl.identity_modes)) if kind == "model" else bumps(tpl, rng)
            shots = shoot(tpl, truth, rng)
            if shots is None:
                continue
            if estimate is not None:      # replace the true normals by the network's, and score them
                new = []
                for img, obs, true_n, mask in shots:
                    est_n, est_mask = estimate(img)
                    m = (mask > 0.5) & (est_mask > 0.5)
                    cos = np.clip((est_n[m] * true_n[m]).sum(1), -1, 1)
                    angles.append(float(np.degrees(np.arccos(cos)).mean()))
                    new.append((img, obs, est_n, est_mask * mask))
                shots = new
            base.append(errors(tpl.points, truth, None, region))
            for w in args.weights:
                views = [View(img, obs, FOV, normals=n, normal_mask=m) for img, obs, n, m in shots]
                rows[w].append(errors(fit_identity(tpl, binding, views, prior_weight=args.prior, normal_weight=w).points, truth, None, region))
        b_all = np.mean([b[0] for b in base]); b_axis = np.mean([b[1] for b in base], axis=0)
        print(f"\n'{kind}' people ({len(base)}), normals: {args.source}" + (f" (mean angular error {np.mean(angles):.1f} deg)" if angles else ""))
        print(f"  unfitted template: {b_all:.2f} mm   per axis rms X {b_axis[0]:.2f}  Y(depth) {b_axis[1]:.2f}  Z {b_axis[2]:.2f}")
        for w in args.weights:
            a_all = np.mean([r[0] for r in rows[w]]); a_axis = np.mean([r[1] for r in rows[w]], axis=0)
            rec = 100 * (1 - a_axis / b_axis)
            print(f"  normal weight {w:<4g}: {a_all:.2f} mm  {100 * (1 - a_all / b_all):3.0f}% recovered   "
                  f"per axis X {rec[0]:3.0f}%  Y(depth) {rec[1]:3.0f}%  Z {rec[2]:3.0f}%")


if __name__ == "__main__":
    main()
