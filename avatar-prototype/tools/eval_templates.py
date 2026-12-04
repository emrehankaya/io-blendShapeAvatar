"""Compares fitting methods on synthetic people whose true shape is known.

    eval_templates.py [--seeds 6]

For each template it makes test people two ways: "model" (random identity
coefficients, only for templates with an identity basis) and "bumps" (random
smooth bumps plus anisotropic scale, a shape family no method assumes). Each
person is photographed from three jittered angles, MediaPipe is run on the
renders, and every method is scored by how much of the difference between the
template and the true face it recovers (per-vertex error after removing scale,
rotation and translation, over the part of the face the landmarks cover).
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.fit import View, _similarity, fit, fit_identity  # noqa: E402
from avatarproto.landmarks import detect_face  # noqa: E402
from avatarproto.render import load_image, orbit_camera, render  # noqa: E402
from avatarproto.scene import head_center, template_items  # noqa: E402
from avatarproto.templates import binding_cache, get_template  # noqa: E402

FOV, DIST, SIZE = 22.0, 0.7, 1280


def bumps(tpl, rng, bump_mm=2.2, n_bumps=30, scale_pct=6.0):
    skin = tpl.subset_vertices(tpl.skin)
    front = skin[tpl.points[skin, 1] < np.median(tpl.points[skin, 1])]
    centers = tpl.points[rng.choice(front, n_bumps, replace=False)]
    sigma = rng.uniform(0.012, 0.035, n_bumps)
    amp = rng.normal(0.0, bump_mm / 1000.0, (n_bumps, 3))
    scale = 1.0 + rng.uniform(-scale_pct, scale_pct, 3) / 100.0
    pivot = head_center(tpl)
    d2 = ((tpl.points[:, None, :] - centers[None]) ** 2).sum(-1)
    return pivot + (tpl.points - pivot) * scale + (np.exp(-d2 / (2 * sigma ** 2))[..., None] * amp[None]).sum(1)


def photograph(tpl, truth, rng):
    """Three renders of the true face with a random skin tone, light and background."""
    if tpl.skin in tpl.base_color:
        tex = load_image(tpl.base_color[tpl.skin]).astype(np.float32) * rng.uniform([0.72, 0.62, 0.55], [1.0, 0.92, 0.9])
        textures = {tpl.skin: np.clip(tex, 0, 255).astype(np.uint8)}
    else:
        tone = (np.array([205, 160, 135]) * rng.uniform([0.6, 0.6, 0.6], [1.1, 1.05, 1.05])).clip(0, 255).astype(np.uint8)
        flat = np.broadcast_to(tone, (4, 4, 3)).copy()
        textures = {s: flat for s in (tpl.skin, *tpl.skin_extra)}
    center = head_center(tpl, truth)
    shots = [(rng.uniform(-5, 5), rng.uniform(-4, 4)), (rng.uniform(28, 40), rng.uniform(-4, 4)), (rng.uniform(-40, -28), rng.uniform(-4, 4))]
    out = []
    for yaw, pitch in shots:
        cam = orbit_camera(center + rng.normal(0, 0.004, 3), yaw, pitch, DIST, FOV, SIZE, SIZE)
        img = render(template_items(tpl, truth, textures=textures), cam,
                     light_dir=(rng.uniform(-0.5, 0.5), -1.0, rng.uniform(0.2, 0.8)), ambient=0.5,
                     background=tuple(rng.uniform(0.25, 0.8, 3))).color
        obs = detect_face(img)
        if obs is None:
            return None
        out.append((img, obs))
    return out


def error_mm(points, truth, region):
    s, R, t = _similarity(points[region], truth[region], np.ones(len(region)))
    return float(np.linalg.norm(s * points[region] @ R.T + t - truth[region], axis=1).mean() * 1000)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seeds", type=int, default=6)
    ap.add_argument("--templates", nargs="+", default=["ict", "male_base"])
    args = ap.parse_args()
    for name in args.templates:
        tpl = get_template(name)
        binding = load_or_build_binding(tpl, binding_cache(name))
        skin = tpl.subset_vertices(tpl.skin)
        lm = binding.positions(tpl)[binding.valid]
        region = skin[np.linalg.norm(tpl.points[skin][:, None] - lm[None], axis=2).min(1) < 0.015]
        methods = {"free warp (RBF)": lambda v: fit(tpl, binding, v).points}
        if tpl.identity_modes is not None:
            for lam in (0.3, 1.0, 3.0, 10.0):
                methods[f"identity basis, prior {lam:g}"] = lambda v, lam=lam: fit_identity(tpl, binding, v, prior_weight=lam).points
        kinds = ["bumps"] + (["model"] if tpl.identity_modes is not None else [])
        for kind in kinds:
            base, scores = [], {m: [] for m in methods}
            for seed in range(1, args.seeds + 1):
                rng = np.random.default_rng(1000 * (kind == "model") + seed)
                if kind == "model":
                    truth = tpl.points + np.einsum("m,mnd->nd", rng.normal(0, 1, len(tpl.identity_modes)), tpl.identity_modes)
                else:
                    truth = bumps(tpl, rng)
                shots = photograph(tpl, truth, rng)
                if shots is None:
                    print(f"  {name}/{kind} seed {seed}: no face found, skipped")
                    continue
                base.append(error_mm(tpl.points, truth, region))
                for m, run in methods.items():
                    scores[m].append(error_mm(run([View(img, obs, FOV) for img, obs in shots]), truth, region))
            b = float(np.mean(base))
            print(f"\n{name} template, '{kind}' people ({len(base)}): unfitted template is {b:.2f} mm off")
            for m, vals in scores.items():
                a = float(np.mean(vals))
                print(f"  {m:28s} {a:5.2f} mm   {100 * (1 - a / b):4.0f}% recovered   (per person: {' '.join(f'{x:.1f}' for x in vals)})")


if __name__ == "__main__":
    main()
