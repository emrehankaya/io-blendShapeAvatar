"""What the texture gains on our own captures when it may be taken from the photographs further from the face.

    eval_reach.py <folder of capture sessions> [--out out/people8/reach] [--people K1 K2]

The bake takes a texel from the photographs only within 24 mm of a face landmark; the rest of the face texture
(the outside of the jaw, under the chin, the neck, the back of the cheeks: half of its texels) is the person's
median skin tone. Here the same three photographs of each person are baked with that limit at 24 mm (as it is),
50 mm, 70 mm and without it. Beyond 24 mm the mask is the segmentation model's face skin and body skin together
(the neck is body skin); the hair of the head is kept out as before.

Per person a sheet is saved: one row per limit, the avatar from the front, from 40 and 80 degrees to the side and
from below. And the share of each zone's texels the photographs give (the zones of tools/eval_views.py).

The pictures show the people's faces: they stay under out/ (not in the repository).
"""
from __future__ import annotations

import argparse
import json
import sys
import time
from pathlib import Path

import cv2
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.capture import load_capture  # noqa: E402
from avatarproto.fit import View, fit_identity, refine_surface_with_depth  # noqa: E402
from avatarproto.landmarks import class_masks  # noqa: E402
from avatarproto.render import orbit_camera, render  # noqa: E402
from avatarproto.scene import head_center, template_items  # noqa: E402
from avatarproto.templates import binding_cache, get_template  # noqa: E402
from avatarproto.texture import bake_texture, jaw_floor, without_eyeballs  # noqa: E402
from tools.eval_views import REACH, ZONES, zones  # noqa: E402

POSES = (("front", 0.0, 0.0), ("40", 40.0, 0.0), ("80", 80.0, -5.0), ("below", 25.0, -35.0))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder")
    ap.add_argument("--people", nargs="*")
    ap.add_argument("--reach", nargs="*", default=list(REACH))
    ap.add_argument("--out", default="out/people8/reach")
    ap.add_argument("--size", type=int, default=2048)
    ap.add_argument("--chin-drop", type=float, help="with a limit beyond 24 mm, take nothing lower than this many mm under the jaw line")
    args = ap.parse_args()
    out = ROOT / args.out
    out.mkdir(parents=True, exist_ok=True)
    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    texel_zone, _ = zones(tpl, binding, args.size)
    results = {}
    for session in sorted(Path(args.folder).iterdir(), key=lambda p: p.name):
        if not session.is_dir() or (args.people and session.name not in args.people):
            continue
        began = time.time()
        shots = load_capture(session)
        masks = [class_masks(s.image, (3, 2, 1)) for s in shots]
        views = [View(s.image, s.obs, s.fov_y_deg, intr=s.K, depth=s.depth, depth_K=s.depth_K) for s in shots]
        fit = refine_surface_with_depth(tpl, binding, fit_identity(tpl, binding, views, depth_weight=1.0))
        clean = [without_eyeballs(v) for v in views]
        lm = binding.positions(tpl, fit.points)[binding.valid]
        centre = head_center(tpl, fit.points)
        rows, row = [], {"turn_deg": [round(v.yaw_deg(), 1) for v in views]}
        for reach in args.reach:
            wide = reach != "24"
            t0 = time.time()
            texture, cover, coverage = bake_texture(
                tpl, fit.points, clean, size=args.size,
                skin_masks=[np.clip(face + body, 0, 1) if wide else face for face, body, _ in masks],
                hair_masks=[hair for _, _, hair in masks],
                face_points=None if REACH[reach] is None else lm, face_radius=REACH[reach] or 0.024,
                face_floor=jaw_floor(binding.positions(tpl, fit.points), args.chin_drop / 1000) if wide and args.chin_drop is not None else None)
            row[reach] = {"coverage": coverage, "bake_seconds": time.time() - t0,
                          "zone_cover": {z: float((cover[texel_zone == k] > 0.5).mean()) for k, z in enumerate(ZONES)}}
            tone = np.median(texture[cover > 0.8], axis=0) if (cover > 0.8).sum() > 1000 else np.array([200.0, 160, 135])
            back = np.broadcast_to(tone.astype(np.uint8), (4, 4, 3)).copy()
            tiles = []
            for label, yaw, pitch in POSES:
                cam = orbit_camera(centre, yaw, pitch, distance=0.62, fov_y_deg=20.0, width=560, height=640)
                tile = render(template_items(tpl, fit.points, textures={tpl.skin: texture, "M_BackHead": back}), cam,
                              ambient=0.8, background=(0.16, 0.16, 0.17)).color.copy()
                cv2.putText(tile, f"{reach} mm" if reach != "all" else "no limit", (10, 28), cv2.FONT_HERSHEY_SIMPLEX, 0.8, (255, 255, 255), 2)
                tiles.append(tile)
            rows.append(np.concatenate(tiles, axis=1))
            cv2.imwrite(str(out / f"{session.name}_texture_{reach}.jpg"), cv2.resize(texture, (1024, 1024))[:, :, ::-1])
        cv2.imwrite(str(out / f"{session.name}.jpg"), np.concatenate(rows, axis=0)[:, :, ::-1], [cv2.IMWRITE_JPEG_QUALITY, 90])
        results[session.name] = row
        (out / "results.json").write_text(json.dumps(results, indent=1))
        print(f"{session.name}: turned {row['turn_deg']}  " + "   ".join(f"{r}: {row[r]['coverage']:.2f} (lower {row[r]['zone_cover']['lower']:.2f}, side {row[r]['zone_cover']['side']:.2f}, far {row[r]['zone_cover']['far']:.2f})"
                                                for r in args.reach) + f"   ({time.time() - began:.0f} s)", flush=True)
    if results:
        print("\nshare of the texture's texels the photographs give, mean over the people")
        for z in ("whole",) + ZONES:
            print(f"  {z:6s} " + "   ".join(
                f"{r}: {np.mean([p[r]['coverage'] if z == 'whole' else p[r]['zone_cover'][z] for p in results.values()]):.2f}" for r in args.reach))
        turns = np.array([t for p in results.values() for t in sorted(np.abs(p["turn_deg"]))[1:]])    # all but the front one
        print(f"  the side photographs are turned {turns.min():.0f} to {turns.max():.0f} degrees (mean {turns.mean():.0f})")


if __name__ == "__main__":
    main()
