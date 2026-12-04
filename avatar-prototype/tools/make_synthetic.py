"""Creates a synthetic test "person" with known geometry.

The template is deformed with random smooth bumps plus an anisotropic scale
(a different family of deformations than the fitter uses), given a different
skin tone and a few painted marks, and photographed from three angles. Because
the true shape is known, the fit can be scored in millimetres.

    python tools/make_synthetic.py --seed 1 --out out/synth1
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from avatarproto.render import load_image, orbit_camera, render, save_image  # noqa: E402
from avatarproto.scene import SKIN_SUBSET, head_center, template_items  # noqa: E402
from avatarproto.template import load_template  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent


def random_identity(tpl, rng, bump_mm=2.2, n_bumps=30, scale_pct=6.0):
    skin = tpl.subset_vertices(SKIN_SUBSET)
    face = skin[tpl.points[skin, 1] < np.median(tpl.points[skin, 1])]      # front half of the head
    centers = tpl.points[rng.choice(face, n_bumps, replace=False)]
    sigma = rng.uniform(0.012, 0.035, n_bumps)
    amp = rng.normal(0.0, bump_mm / 1000.0, (n_bumps, 3))
    scale = 1.0 + rng.uniform(-scale_pct, scale_pct, 3) / 100.0
    pivot = head_center(tpl)

    def deform(p):
        d2 = ((p[:, None, :] - centers[None]) ** 2).sum(-1)
        bumps = (np.exp(-d2 / (2 * sigma ** 2))[..., None] * amp[None]).sum(1)
        return pivot + (p - pivot) * scale + bumps

    return deform, {"scale": scale.round(4).tolist(), "bump_mm": bump_mm, "n_bumps": n_bumps}


def recolor(tex, rng):
    """Different skin tone plus a few dark marks, so texture transfer is visible."""
    out = tex.astype(np.float32) * rng.uniform([0.72, 0.62, 0.55], [1.0, 0.92, 0.9])
    h, w = out.shape[:2]
    yy, xx = np.mgrid[0:h, 0:w]
    for _ in range(60):
        cx, cy, r = rng.uniform(0.15, 0.85) * w, rng.uniform(0.15, 0.85) * h, rng.uniform(4, 11)
        m = np.exp(-((xx - cx) ** 2 + (yy - cy) ** 2) / (2 * r * r))[..., None]
        out = out * (1 - 0.75 * m) + np.array([70.0, 40.0, 35.0]) * 0.75 * m
    return np.clip(out, 0, 255).astype(np.uint8)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--out", default="out/synth1")
    ap.add_argument("--distance", type=float, default=0.7, help="camera distance in metres")
    ap.add_argument("--fov", type=float, default=22.0, help="vertical field of view in degrees")
    ap.add_argument("--size", type=int, default=1280)
    args = ap.parse_args()

    rng = np.random.default_rng(args.seed)
    out = ROOT / args.out
    out.mkdir(parents=True, exist_ok=True)
    tpl = load_template(ROOT / "assets/template/Male_Base.usdc")
    deform, meta = random_identity(tpl, rng)
    gt = deform(tpl.points)
    tex = recolor(load_image(tpl.base_color[SKIN_SUBSET]), rng)

    center = head_center(tpl, gt)
    shots = {"front": (rng.uniform(-5, 5), rng.uniform(-4, 4)),
             "left": (rng.uniform(28, 40), rng.uniform(-4, 4)),
             "right": (rng.uniform(-40, -28), rng.uniform(-4, 4))}
    for name, (yaw, pitch) in shots.items():
        cam = orbit_camera(center + rng.normal(0, 0.004, 3), yaw, pitch, args.distance, args.fov, args.size, args.size)
        r = render(template_items(tpl, gt, textures={SKIN_SUBSET: tex}), cam,
                   light_dir=(rng.uniform(-0.5, 0.5), -1.0, rng.uniform(0.2, 0.8)), ambient=0.5,
                   background=tuple(rng.uniform(0.25, 0.8, 3)))
        save_image(out / f"{name}.png", r.color)
    np.savez(out / "ground_truth.npz", points=gt)
    save_image(out / "ground_truth_texture.png", tex)
    meta.update({"fov_y_deg": args.fov, "distance_m": args.distance,
                 "shots": {k: [round(float(a), 1) for a in v] for k, v in shots.items()}})
    (out / "meta.json").write_text(json.dumps(meta, indent=2))
    print(f"wrote {out}  {meta}")


if __name__ == "__main__":
    main()
