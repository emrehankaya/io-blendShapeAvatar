"""The light on him before and after, side by side: the same walk in the same place (README, "Mekanlar").

    light_compare_video.py <avatar folder's parent> <out.mp4> [--places loft,sokak] [--height 1080] [--shot "half 1.25"] [--stills <seconds between>] [--before <folder> | --skin]

Left as it was: everywhere the light of the place's middle (`probes 0`). Right as it is now: the light from all round and the
key light as they are where he stands (tools/bake_probes.py). --before: left the places as another folder has them (made
before with tools/make_places.py), for the surface maps; the camera swings from side to side then. --skin: his face
alone, without and with the skin's normal and roughness map (filament_renderer/skin_surface.h); --places are scenes then. The camera, the walk and the speech are the same in both.
"""
from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tools"))

import render_device_avatar  # noqa: E402
from avatarproto.pack import read_pack  # noqa: E402
from speech_compare_video import FPS, STATIC, label  # noqa: E402

SIDES = ["Önce · ışık her yerde aynı", "Sonra · ışık durduğu yerden"]
SURFACES = ["Önce · parlaklık resimde sabit", "Sonra · normal ve roughness haritası"]
SKIN = ["Önce · düz cilt", "Sonra · normal ve roughness haritası"]
NAMES = {"studyo": "Stüdyo", "ev": "Ev", "ofis": "Ofis", "dis": "Dış mekân", "loft": "Loft", "sokak": "Gece sokağı", "kafe": "Kafe", "iskele": "İskele", "galeri": "Galeri"}
# (from second, how much his hands go with the speech, led to the picture's right, into it)
WALK = [(0.0, 0.5, 0, 0), (1.5, 0, -1, 0), (3.5, 0, 0, -1), (3.8, 0.6, 0, 0), (6.6, 0, 1, 0), (10.7, 0, 0, -1), (11.0, 0.6, 0, 0),
        (13.6, 0, -0.6, 0.8), (15.0, 0, 0, -1), (15.3, 0.6, 0, 0)]
# Where things stand in his way.
WALKS = {"kafe": [(0.0, 0.5, 0, 0), (1.5, 0, -1, 0), (2.75, 0, 0, -1), (3.05, 0.6, 0, 0), (6.0, 0, 1, 0), (8.6, 0, 0, -1), (8.9, 0.6, 0, 0), (12.0, 0, 0, 1),
                  (13.6, 0, 0, -1), (14.4, 0.6, 0, 0)]}
SECONDS, CLIP = 17.5, "11_af_heart_3"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("avatar", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--places", default="loft,sokak")
    ap.add_argument("--height", type=int, default=1080)
    ap.add_argument("--shot", default="half 1.25")
    ap.add_argument("--stills", type=float)
    ap.add_argument("--before", type=Path)
    ap.add_argument("--skin", action="store_true")
    ap.add_argument("--swing", type=float, help="degrees the camera goes to each side: 22 with --before, 45 with --skin")
    args = ap.parse_args()
    swings = args.swing if args.swing is not None else 45 if args.skin else 22 if args.before else 0
    sides = SKIN if args.skin else SURFACES if args.before else SIDES
    out = args.out.resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    names = (STATIC / "blendshapes.txt").read_text().split()
    width, height = args.height * 8 // 9 // 2 * 2, args.height
    wav, at = ROOT / f"ios-capture/Resources/{CLIP}.wav", lambda what: out.with_suffix("." + what)
    subprocess.run([str(ROOT / "core/build/speech_cli"), str(ROOT / "assets/core/speech_model.pack"), str(wav), str(STATIC / "blendshapes.txt"),
                    str(at("pack")), "-", str(STATIC / "rig.txt"), str(ROOT / "config/speech_model.txt")], check=True, capture_output=True)
    pack = read_pack(at("pack"))
    at("pack").unlink()
    times, order = pack["control_clip_times"], np.argsort(pack["control_clip_times"])
    t = np.arange(int(min(SECONDS, times.max()) * FPS)) / FPS
    weights = np.stack([np.interp(t, times[order], pack["control_weights"][order, k]) for k in range(len(names))], 1).clip(0, 1)
    parts = []
    for place in args.places.split(","):
        lines = ["shot face"] if args.skin else [f"body {ROOT / 'assets/core/body'}", f"shot {args.shot}"]
        for k in range(len(t)):
            _, talk, right, ahead = [m for m in WALKS.get(place, WALK) if m[0] <= t[k]][-1]
            swing = swings * np.sin(2 * np.pi * t[k] / 9)
            lines += ["turn 0 0 0"] + ([] if args.skin else [f"move 0 1.15 1 0 0.25 0 {1 / FPS:.6f} 1 {talk} - 0 {right} {ahead}"])
            lines += [f"frame {swing:.3f} " + " ".join("%.4f" % w for w in weights[k])]
        text = render_device_avatar.job_text((args.avatar / "avatar").resolve(), place, height, []).replace(f"size {height} {height}\n", f"size {width} {height}\n")
        if args.skin:                    # nearer than the app's portrait: what changes is a millimetre large
            x, y, z = re.search(r"^target (\S+) (\S+) (\S+)", text, re.M).groups()
            lines.insert(0, f"camera 150 1.05 0 {x} {float(y) + 0.015:g} {z}")
        jobs = []
        for side in range(2):
            job, pipe = at(f"{place}.{side}.job"), at(f"{place}.{side}.rgba")
            its = text.replace(str(ROOT / "assets/core/places"), str(args.before.resolve())) if args.before and not side else text
            job.write_text(its + (f"relief {side}\n" if args.skin else f"probes {1 if args.before else side}\n") + "\n".join(lines) + "\n")
            os.mkfifo(pipe)
            jobs.append((job, pipe, subprocess.Popen([str(ROOT / "filament_renderer/filament_render"), str(job), str(pipe)], stdout=subprocess.DEVNULL)))
        labels = [label(f"{NAMES[place]} · {sides[side]}", width, height) for side in range(2)]
        part, video = at(f"{place}.mp4"), None
        if not args.stills:
            video = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{2 * width}x{height}", "-r", str(FPS), "-i", "-",
                                      "-i", str(wav), "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "19", "-c:a", "aac", "-ar", "44100", "-ac", "1", "-shortest", str(part)],
                                     stdin=subprocess.PIPE)
        pipes, kept = [open(pipe, "rb") for _, pipe, _ in jobs], []

        def read(side):
            raw = pipes[side].read(width * height * 4)
            if len(raw) < width * height * 4:
                raise SystemExit("filament_render stopped early")
            seen = np.frombuffer(raw, np.uint8).reshape(height, width, 4)[..., :3].copy()
            where, back, fore = labels[side]
            seen[where] = (seen[where] * (1 - back) + 18 * back) * (1 - fore) + 245 * fore
            return seen

        with ThreadPoolExecutor(2) as pool:
            for k in range(len(t)):
                both = np.concatenate(list(pool.map(read, range(2))), 1)
                both[:, width - 1:width + 1] = 235
                if video:
                    video.stdin.write(both.tobytes())
                elif k % round(args.stills * FPS) == 0:
                    kept.append(both)
        if video:
            video.stdin.close()
            video.wait()
            parts.append(part)
        else:
            from PIL import Image
            kept = kept[:len(kept) // 2 * 2]
            Image.fromarray(np.concatenate([np.concatenate(kept[i:i + 2], 1) for i in range(0, len(kept), 2)])).save(at(f"{place}.jpg"), quality=90)
            print("wrote", at(f"{place}.jpg"))
        for job, pipe, drawing in jobs:
            drawing.wait()
            job.unlink()
            pipe.unlink()
    if parts:
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error"] + [x for p in parts for x in ("-i", str(p))] +
                       ["-filter_complex", "".join(f"[{k}:v][{k}:a]" for k in range(len(parts))) + f"concat=n={len(parts)}:v=1:a=1", "-crf", "20", "-pix_fmt", "yuv420p",
                        "-movflags", "+faststart", str(out)], check=True)
        for p in parts:
            p.unlink()
        print("wrote", out)


if __name__ == "__main__":
    main()
