"""A capture session to an avatar with the person's hair by the phone's own path, on the Mac, and a sheet to look at.

    hair_avatar.py <capture session folder> [--out out/hair_phone/<name>] [--scene ev|ofis|dis] [--size 640]
                   [--reach mm] [--redraw] [--job "msaa 1" ...]

The session's photos, landmarks, masks and depth maps go into one pack file, as a phone hands them over
(tools/eval_people.py, capture_pack); core/build/capture_cli makes the avatar from it with the shared C++ code (fit,
skin texture, eyes, hair); the Mac's Filament renderer, the same code the phones draw with, draws it. The sheet
(sheet.jpg) has the avatar without its hair in the upper row and with it in the lower: from the front, from 35 degrees
to either side, in profile, from behind, and with the brows raised and the mouth open.

--reach: how far from a face landmark the skin texture is taken from the photos, in millimetres (the apps' 65 when
left out; 24 is the face itself).
--redraw draws the avatar the output folder already holds; --job adds lines to the job, for trying the renderer's
settings.

Pictures of people stay under out/ (not in the repository).
"""
from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tools"))

import render_device_avatar  # noqa: E402
from avatarproto.capture import load_capture  # noqa: E402
from avatarproto.pack import write_pack  # noqa: E402
from eval_people import capture_pack  # noqa: E402

FRAMES = [(0.0, {}), (35.0, {}), (-35.0, {}), (90.0, {}), (180.0, {}),
          (20.0, {"jawOpen": 0.5, "browInnerUp": 1.0, "browOuterUpLeft": 1.0, "browOuterUpRight": 1.0})]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("session", type=Path)
    ap.add_argument("--out", type=Path)
    ap.add_argument("--scene", default="ev")
    ap.add_argument("--size", type=int, default=640)
    ap.add_argument("--reach", type=float)
    ap.add_argument("--redraw", action="store_true")
    ap.add_argument("--job", action="append", default=[])
    args = ap.parse_args()
    out = args.out or ROOT / "out" / "hair_phone" / args.session.name
    avatar = out / "avatar"
    avatar.mkdir(parents=True, exist_ok=True)
    if not args.redraw:
        shots = load_capture(args.session)[:3]
        write_pack(out / "capture_input.pack", capture_pack(shots, args.reach) if args.reach else capture_pack(shots))
        run = subprocess.run([str(ROOT / "core/build/capture_cli"), str(ROOT / "assets/core/template_ict.pack"), str(out / "capture_input.pack"),
                              str(ROOT / "assets/core/render_ict"), str(avatar), str(out / "result.pack")], capture_output=True, text=True)
        (out / "capture_input.pack").unlink()          # the photos: not kept twice
        if run.returncode != 0:
            raise SystemExit("capture_cli failed: " + run.stderr.strip())
        print(run.stdout.strip())
    job = (avatar / "avatar.job").read_text()
    try:
        (avatar / "avatar.job").write_text(job + "".join(line + "\n" for line in args.job))
        with_hair = render_device_avatar.render(avatar, args.scene, args.size, FRAMES)
        (avatar / "avatar.job").write_text(job + "showhair 0\n")
        bald = render_device_avatar.render(avatar, args.scene, args.size, FRAMES)
    finally:
        (avatar / "avatar.job").write_text(job)
    Image.fromarray(np.concatenate([np.concatenate(list(bald), axis=1), np.concatenate(list(with_hair), axis=1)])).save(out / "sheet.jpg", quality=90)
    print("wrote", out / "sheet.jpg")


if __name__ == "__main__":
    main()
