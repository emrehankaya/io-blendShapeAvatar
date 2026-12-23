"""Draws an avatar folder written by the C++ core (core/src/avatar.cpp), on the Mac.

    render_device_avatar.py <avatar folder> [--scene ev|ofis|dis|studyo|loft|kafe|sokak|iskele|galeri|<file>.scene] [--size 640] [--out picture.png]

The folder holds what the phone writes: positions, normals, the skin texture and avatar.job.
The scene comes from assets/core/scenes/ (tools/export_core.py scenes), the same files the app
bundles, so this is the picture the phone should produce. When the folder was copied from a
phone, the paths inside avatar.job are rewritten to this Mac.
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

FRAMES = [(0.0, {}), (28.0, {"jawOpen": 0.5, "mouthSmileLeft": 0.6, "mouthSmileRight": 0.6}), (-25.0, {"eyeBlinkLeft": 1.0, "eyeBlinkRight": 1.0})]


def job_text(avatar: Path, scene: str, size: int, frames=FRAMES) -> str:
    static = ROOT / "assets" / "core" / "render_ict"
    names = (static / "blendshapes.txt").read_text().split()
    lines = []
    for line in (avatar / "avatar.job").read_text().splitlines():
        key = line.split(" ", 1)[0]
        if key == "dir":
            line = f"dir {avatar}"
        elif key == "static":
            line = f"static {static}"
        elif key == "part":                       # the texture path is the 10th field
            f = line.split()
            if f[9] != "-":
                f[9] = str(avatar / Path(f[9]).name)
            line = " ".join(f)
        lines.append(line)
    # A scene by name, or a scene file of its own (the Mac app's lighting panel writes one with the light set by hand).
    # The places (tools/make_places.py) have a folder of their own.
    scenes, places = ROOT / "assets" / "core" / "scenes", ROOT / "assets" / "core" / "places"
    scene_file = Path(scene) if scene.endswith(".scene") else next((d / f"{scene}.scene" for d in (scenes, places) if (d / f"{scene}.scene").exists()), scenes / f"{scene}.scene")
    scene_text = scene_file.read_text()
    if "place {res}" in scene_text and not any(line.startswith("body ") for line in lines):
        lines += [f"body {ROOT / 'assets/core/body'}", "shot half 1"]        # a head alone would hang in the room; a caller's own lines come after these
    scene_text = scene_text.replace("{res}", str(places if "place {res}" in scene_text else scenes))
    head = [f"materials {ROOT / 'filament_renderer' / 'materials'}", f"size {size} {size}", "msaa 4"]
    # A frame is (camera yaw, weights) or (camera yaw, weights, (head yaw, pitch, roll)): the head turned on the neck.
    tail = []
    for frame in frames:
        yaw, w = frame[0], frame[1]
        pose = frame[2] if len(frame) > 2 else (0.0, 0.0, 0.0)
        tail += ["turn {:.3f} {:.3f} {:.3f}".format(*pose), "frame {} {}".format(yaw, " ".join(f"{w.get(n, 0.0):.5f}" for n in names))]
    return "\n".join(head + scene_text.splitlines() + lines + tail) + "\n"


def render(avatar: Path, scene: str = "ev", size: int = 640, frames=FRAMES) -> np.ndarray:
    from avatarproto import filament_scene as fs
    fs.build()
    job, out = avatar / "_device.job", avatar / "_device.rgba"
    job.write_text(job_text(avatar, scene, size, frames))
    done = subprocess.run([str(fs.BINARY), str(job), str(out)], capture_output=True, text=True)
    if done.returncode != 0:
        raise RuntimeError("render failed: " + (done.stdout + done.stderr)[-600:])
    pixels = np.fromfile(out, dtype=np.uint8).reshape(len(frames), size, size, 4)[..., :3].copy()
    out.unlink()
    return pixels


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("avatar")
    ap.add_argument("--scene", default="ev")
    ap.add_argument("--size", type=int, default=640)
    ap.add_argument("--out")
    args = ap.parse_args()
    avatar = Path(args.avatar).resolve()
    frames = render(avatar, args.scene, args.size)
    out = Path(args.out) if args.out else avatar / f"render_{args.scene}.png"
    Image.fromarray(np.concatenate(list(frames), axis=1)).save(out)
    print("wrote", out)


if __name__ == "__main__":
    main()
