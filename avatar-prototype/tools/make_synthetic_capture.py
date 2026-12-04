"""Writes a capture session in the iPhone app's file format, from a synthetic person.

    make_synthetic_capture.py [--seed 1] [--out out/capture_synth1] [--kind model|bumps]

Used to test the Mac side before any real capture exists: the files are stored
turned a quarter, like the sensor delivers them, the depth map has a third of
the photo's resolution with noise, and the true shape is saved next to them.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.fit import intrinsics  # noqa: E402
from avatarproto.render import orbit_camera, render  # noqa: E402
from avatarproto.scene import head_center, template_items  # noqa: E402
from avatarproto.templates import get_template  # noqa: E402
from tools.eval_templates import bumps  # noqa: E402

W, H, FOV, DIST, FACTOR = 1080, 1440, 52.0, 0.36, 3      # portrait photo, selfie distance


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--out", default="out/capture_synth1")
    ap.add_argument("--kind", choices=("model", "bumps"), default="model")
    ap.add_argument("--noise-mm", type=float, default=0.7)
    args = ap.parse_args()
    out = ROOT / args.out
    out.mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(args.seed)
    tpl = get_template("ict")
    truth = (tpl.points + np.einsum("m,mnd->nd", rng.normal(0, 1, 100), tpl.identity_modes)) if args.kind == "model" else bumps(tpl, rng)
    tone = (np.array([205, 160, 135]) * rng.uniform([0.6, 0.6, 0.6], [1.1, 1.05, 1.05])).clip(0, 255).astype(np.uint8)
    flat = np.broadcast_to(tone, (4, 4, 3)).copy()
    center = head_center(tpl, truth)
    K = intrinsics(W, H, FOV)
    for i, (label, yaw) in enumerate((("on", rng.uniform(-5, 5)), ("sol", rng.uniform(28, 38)), ("sag", rng.uniform(-38, -28))), 1):
        cam = orbit_camera(center + rng.normal(0, 0.003, 3), yaw, rng.uniform(-4, 4), DIST, FOV, W, H)
        r = render(template_items(tpl, truth, textures={s: flat for s in (tpl.skin, *tpl.skin_extra)}), cam,
                   light_dir=(rng.uniform(-0.5, 0.5), -1.0, rng.uniform(0.2, 0.8)), ambient=0.5,
                   background=tuple(rng.uniform(0.25, 0.8, 3)))
        pos = r.position.reshape(-1, 3).astype(np.float64)
        z = -(pos @ cam.view[:3, :3].T + cam.view[:3, 3])[:, 2].reshape(H, W)
        z[~r.mask] = np.nan
        depth = z.reshape(H // FACTOR, FACTOR, W // FACTOR, FACTOR).mean(axis=(1, 3))
        depth = (depth + rng.normal(0, args.noise_mm / 1000.0, depth.shape)).astype(np.float32)
        # Store as the sensor would: a quarter turn clockwise, i.e. landscape pixel data.
        stored, stored_depth = np.rot90(r.color, -1), np.rot90(depth, -1)
        # Intrinsics of the stored (landscape) image: undo one counter-clockwise turn of K.
        fx, fy, cx, cy = K[1, 1], K[0, 0], H - K[1, 2], K[0, 2]
        base = f"{i:02d}_{label}"
        Image.fromarray(np.ascontiguousarray(stored)).save(out / f"{base}.jpg", quality=95)
        np.ascontiguousarray(stored_depth).astype("<f4").tofile(out / f"{base}.depth")
        (out / f"{base}.json").write_text(json.dumps({
            "label": label, "image": f"{base}.jpg", "depth": f"{base}.depth",
            "depthWidth": stored_depth.shape[1], "depthHeight": stored_depth.shape[0],
            "intrinsics": [float(fx), float(fy), float(cx), float(cy)], "referenceWidth": float(H), "referenceHeight": float(W),
            "photoWidth": H, "photoHeight": W, "depthAccuracy": "absolute", "depthFiltered": False, "exifOrientation": 1,
            "device": "synthetic", "timestamp": "",
        }, indent=2))
    np.savez(out / "ground_truth.npz", points=truth)
    print(f"wrote {out}")


if __name__ == "__main__":
    main()
