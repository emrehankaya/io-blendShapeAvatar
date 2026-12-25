"""A video of an avatar with the default body: it speaks (the app's own way from sound to blendshapes, as in
tools/avatar_video.py), its head moves with the speech, and its joints are moved by their weights over time (README, "Beden").

    .venv/bin/python tools/body_video.py <avatar folder's parent> <out.mp4> [--scene ofis] [--size 720] [--swing 35]

    .venv/bin/python tools/body_video.py <avatar folder's parent> <out.mp4> --walk

    .venv/bin/python tools/body_video.py <avatar folder's parent> <out.mp4> --talk supertonic_M1_30sn --scene galeri

    .venv/bin/python tools/body_video.py <avatar folder's parent> <out.mp4> --tour loft,kafe,sokak,iskele,galeri

With --tour he is in one place after another (tools/make_places.py), a clip in each, in a wide picture: he walks, stops, makes a
gesture, jumps and talks with his hands while the camera moves to one side and the other (TOUR). With --walk he does all of it in
one place (WALK); with --talk he stands and talks for the length of that sound, and falls silent before its end, while the camera
goes to one side and the other. The movements are the renderer's own (filament_renderer/body_motion.h): recorded ones
(tools/body/recorded.py, talking.py) and gestures keyed by hand in Blender (tools/body/moves.py). Without any of them, single joints are moved by weights written here (GESTURES), the first clip seen down to
the hips, the second from head to foot. Videos of people stay under out/.
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT), str(ROOT / "tools")]

import render_device_avatar  # noqa: E402
from avatarproto.pack import read_pack  # noqa: E402


def both(**weights):
    return {name + side: w for name, w in weights.items() for side in ("Left", "Right")}


OPEN = both(elbowBend=0.5, forearmTurn=0.8, armOut=0.10, armForward=0.06)
WAVE = {"armOutRight": 0.60, "elbowBendRight": 0.66, "armTurnRight": 1.0}
POINT = {"armForwardLeft": 0.42, "elbowBendLeft": 0.08, "indexBendLeft": -0.3, "indexCurlLeft": -1,
         "middleCloseLeft": 1, "ringCloseLeft": 1, "littleCloseLeft": 1, "thumbCloseLeft": 1}
CROUCH = {**both(legForward=0.6, kneeBend=0.72, footUp=0.64, armForward=0.45), "backBend": 0.25}
# (share of the clip, weights): from one to the next smoothly; what a line leaves out is at rest.
GESTURES = [
    ("half", "08_Studio-O", [
        (0.00, {}), (0.06, WAVE), (0.09, {**WAVE, "armTurnRight": 0.7}), (0.12, WAVE), (0.15, {**WAVE, "armTurnRight": 0.7}), (0.18, WAVE),
        (0.26, {}), (0.34, OPEN), (0.44, {**OPEN, "backTurn": 0.25}), (0.52, {**OPEN, "backTurn": -0.25}), (0.60, {}),
        (0.68, POINT), (0.76, POINT), (0.83, both(shoulderUp=0.9, elbowBend=0.6, forearmTurn=1, armOut=0.08)),
        (0.88, both(shoulderUp=0.9, elbowBend=0.6, forearmTurn=1, armOut=0.08)), (0.96, {}), (1.0, {})]),
    ("whole 1.12", "09_Wavenet-G", [
        (0.00, {}), (0.10, both(armOut=0.6)), (0.18, both(armOut=0.95)), (0.27, {}), (0.36, CROUCH), (0.42, CROUCH), (0.50, {}),
        (0.58, {"legForwardLeft": 0.65, "kneeBendLeft": 0.62, "armForwardRight": 0.3, "elbowBendRight": 0.5}), (0.66, {}),
        (0.74, {"legForwardRight": 0.65, "kneeBendRight": 0.62, "armForwardLeft": 0.3, "elbowBendLeft": 0.5}), (0.82, {}),
        (0.90, {"backLean": 0.7, "armOutRight": 0.5}), (1.0, {})]),
]
# What he does by himself: from second, walks, speed, jumps so far, jump height, the gesture made then ("-": none), how much
# his hands go with the speech; and, led about as with the keys, the way: to the picture's right, into it.
WALK_CLIP = "11_af_heart_3"
WALK = [(0, 0, 1.1, 0, 0.25, "salla", 0), (3.6, 1, 1.1, 0, 0.25, "-", 0), (12.5, 0, 1.1, 0, 0.25, "-", 0.8), (18.6, 0, 1.1, 1, 0.25, "-", 0.4),
        (21.4, 0, 1.1, 2, 0.42, "-", 0), (24.4, 1, 1.4, 2, 0.42, "-", 0)]

# --tour: (clip, seconds, shot, what he does) of one place after another, over again if there are more places.
TOUR = [
    ("08_Studio-O", 11, "whole 1.12", [(0, 0, 1.15, 0, 0.25, "-", 0, -1, 0), (1.7, 0, 1.15, 0, 0.25, "-", 0, 1, 0), (5.4, 0, 1.15, 0, 0.25, "-", 0, 0, 1),
                                       (7.0, 0, 1.15, 0, 0.25, "-", 0, 0, -1), (9.4, 0, 1.15, 0, 0.25, "-", 0)]),
    ("09_Wavenet-G", 9, "half", [(0, 0, 1.1, 0, 0.25, "-", 0.9)]),
    ("11_af_heart_3", 10, "whole 1.12", [(0, 0, 1.15, 0, 0.25, "-", 0, -1, 0), (1.6, 0, 1.75, 0, 0.25, "-", 0, 1, 0), (2.7, 0, 1.75, 1, 0.25, "-", 0, 1, 0),
                                        (5.0, 0, 1.75, 1, 0.25, "-", 0, -0.7, -0.7), (6.3, 0, 1.75, 2, 0.3, "-", 0, -1, 0), (8.6, 0, 1.15, 2, 0.3, "-", 0)]),
    ("08_Studio-O", 8, "whole 1.12", [(0, 0, 1.1, 0, 0.25, "-", 0.6), (1.2, 0, 1.1, 1, 0.25, "-", 0.6), (4.0, 0, 1.1, 2, 0.42, "-", 0.6)]),
    ("09_Wavenet-G", 11, "half", [(0, 0, 1.1, 0, 0.25, "-", 0), (0.4, 0, 1.1, 0, 0.25, "say", 0), (6.0, 0, 1.1, 0, 0.25, "parmaklar", 0)]),
]


def body_at(keys, u):
    """The weights at the share `u` of the clip."""
    k = max(i for i, (at, _) in enumerate(keys) if at <= u)
    if k == len(keys) - 1:
        return keys[-1][1]
    (a, was), (b, then) = keys[k], keys[k + 1]
    x = (u - a) / (b - a)
    x = x * x * (3 - 2 * x)
    return {n: was.get(n, 0) * (1 - x) + then.get(n, 0) * x for n in {*was, *then}}


def keys_over(picture, walk, now):
    """The keys he is led with in the picture's corner, lit while they are held."""
    import cv2
    done = [m for m in walk if m[0] <= now]
    right, ahead = done[-1][7:] or (0, 0)
    leaps = next((m[0] for i, m in enumerate(walk) if m[0] <= now < m[0] + 0.35 and i and m[3] > walk[i - 1][3]), None) is not None
    u = picture.shape[0] / 720
    size, gap = 40 * u, 6 * u
    x0, y0 = 28 * u, picture.shape[0] - 28 * u - 3 * size - 2 * gap
    caps = [("W", 1, 0, 1, ahead > 0), ("A", 0, 1, 1, right < 0), ("S", 1, 1, 1, ahead < 0), ("D", 2, 1, 1, right > 0), ("SPACE", 0, 2, 3, leaps)]
    for text, column, row, wide, lit in caps:
        a = (round(x0 + column * (size + gap)), round(y0 + row * (size + gap)))
        b = (round(a[0] + wide * size + (wide - 1) * gap), round(a[1] + size))
        part = picture[a[1]:b[1], a[0]:b[0]]
        part[:] = (part * 0.25 + np.array([40, 120, 255] if lit else [20, 20, 24]) * 0.75).astype(np.uint8)
        cv2.rectangle(picture, a, b, (235, 235, 240), max(1, round(u)), cv2.LINE_AA)
        scale = 0.62 * u
        (w, h), _ = cv2.getTextSize(text, cv2.FONT_HERSHEY_SIMPLEX, scale, max(1, round(1.6 * u)))
        cv2.putText(picture, text, ((a[0] + b[0] - w) // 2, (a[1] + b[1] + h) // 2), cv2.FONT_HERSHEY_SIMPLEX, scale, (255, 255, 255), max(1, round(1.6 * u)), cv2.LINE_AA)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("avatar", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--scene", default="ofis")
    ap.add_argument("--size", type=int, default=720)
    ap.add_argument("--fps", type=int, default=30)
    ap.add_argument("--swing", type=float, default=35.0)
    ap.add_argument("--period", type=float, default=9.0)
    ap.add_argument("--walk", action="store_true")
    ap.add_argument("--talk")
    ap.add_argument("--tour")
    args = ap.parse_args()
    places = args.tour.split(",") if args.tour else []
    moves = args.walk or bool(args.talk) or bool(places)
    out = args.out.resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    static = ROOT / "assets/core/render_ict"
    names = (static / "blendshapes.txt").read_text().split()
    width, height = (args.size * 16 // 9 // 2 * 2, args.size) if places else (args.size, args.size)

    def base(scene):
        text = render_device_avatar.job_text((args.avatar / "avatar").resolve(), scene, args.size, [])
        return text.replace(f"size {args.size} {args.size}\n", f"size {width} {height}\n")

    def part(number):
        scene, walk = places[number] if places else args.scene, WALK
        if places:
            clip, longest, shot, walk = TOUR[number % len(TOUR)]
        elif args.walk:
            shot, clip, longest = "whole 1.12", WALK_CLIP, 1e9
        elif args.talk:
            shot, clip, longest = "whole 1", args.talk, 1e9
        else:
            (shot, clip, keys), longest = GESTURES[number], 1e9
        wav = ROOT / f"ios-capture/Resources/{clip}.wav"
        at = lambda what: out.with_suffix(f".{number}.{what}")
        subprocess.run([str(ROOT / "core/build/speech_cli"), str(ROOT / "assets/core/speech_model.pack"), str(wav), str(static / "blendshapes.txt"),
                        str(at("pack")), "-", str(static / "rig.txt"), str(ROOT / "config/speech_model.txt")], check=True, capture_output=True)
        pack = read_pack(at("pack"))
        times, order = pack["control_clip_times"], np.argsort(pack["control_clip_times"])
        t = np.arange(int(min(times.max(), longest) * args.fps)) / args.fps
        weights = np.stack([np.interp(t, times[order], pack["control_weights"][order, k]) for k in range(len(names))], 1)
        if args.talk:
            walk = [(0, 0, 1.1, 0, 0.25, "-", 0.9), (t[-1] - 2, 0, 1.1, 0, 0.25, "-", 0)]
        weights.astype(np.float32).tofile(at("clip"))
        subprocess.run([str(ROOT / "core/build/mood_cli"), str(static / "blendshapes.txt"), str(at("moods")), str(args.fps), "off:0", str(at("clip")),
                        "happy", str(at("head"))], check=True, capture_output=True)
        weights = np.fromfile(at("moods"), np.float32).reshape(-1, len(names))[:len(t)].clip(0, 1)
        head = np.fromfile(at("head"), np.float32).reshape(-1, 3)
        video = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{width}x{height}", "-r", str(args.fps),
                                  "-i", "-", "-i", str(wav), "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "18", "-c:a", "aac", "-ar", "44100", "-ac", "1",
                                  "-shortest", str(at("mp4"))], stdin=subprocess.PIPE)
        if moves:                        # one drawing from beginning to end: where he is depends on where he was
            lines = [f"body {ROOT / 'assets/core/body'}", f"shot {shot}"]
            for k in range(len(weights)):
                done = [m for m in walk if m[0] <= t[k]]
                _, walks, speed, jumps, high, _, talk = done[-1][:7]
                right, ahead = done[-1][7:] or (0, 0)
                made = [m[5] for m in done if m[5] != "-"]
                lines += ["turn %.3f %.3f %.3f" % tuple(head[k]),
                          f"move {walks} {speed} 1 {jumps} {high} 0 {1 / args.fps:.6f} 1 {talk} {made[-1] if made else '-'} {len(made)} {right} {ahead}",
                          "frame %.3f " % (16 * np.sin(2 * np.pi * t[k] / 9) if places else args.swing * np.sin(2 * np.pi * t[k] / args.period) if args.talk else 0) + " ".join("%.4f" % w for w in weights[k])]
            at("job").write_text(base(scene) + "\n".join(lines) + "\n")
            os.mkfifo(at("rgba"))        # (the pictures of half a minute would be a file of 1.8 GB)
            drawing = subprocess.Popen([str(ROOT / "filament_renderer/filament_render"), str(at("job")), str(at("rgba"))], stdout=subprocess.DEVNULL)
            with open(at("rgba"), "rb") as pictures:
                k = 0
                while picture := pictures.read(width * height * 4):
                    seen = np.frombuffer(picture, np.uint8).reshape(height, width, 4)[..., :3].copy()
                    if any(len(m) > 7 for m in walk):
                        keys_over(seen, walk, t[k])
                    video.stdin.write(seen.tobytes())
                    k += 1
            if drawing.wait():
                raise SystemExit("filament_render failed")
        for first in range(0, 0 if moves else len(weights), 60):
            lines = [f"body {ROOT / 'assets/core/body'}", f"shot {shot}"]
            for k in range(first, min(first + 60, len(weights))):
                pose = body_at(keys, k / len(weights))
                lines += ["turn %.3f %.3f %.3f" % tuple(head[k]), "pose " + " ".join("%s %.4f" % p for p in pose.items()),
                          "frame %.3f " % (args.swing * np.sin(2 * np.pi * t[k] / args.period)) + " ".join("%.4f" % w for w in weights[k])]
            at("job").write_text(base(scene) + "\n".join(lines) + "\n")
            subprocess.run([str(ROOT / "filament_renderer/filament_render"), str(at("job")), str(at("rgba"))], check=True, capture_output=True)
            video.stdin.write(np.fromfile(at("rgba"), np.uint8).reshape(-1, 4)[:, :3].tobytes())
        video.stdin.close()
        if video.wait():
            raise SystemExit("ffmpeg failed")
        for what in ("pack", "clip", "moods", "head", "job", "rgba"):
            at(what).unlink(missing_ok=True)
        return at("mp4")

    with ThreadPoolExecutor(2) as pool:
        parts = list(pool.map(part, range(len(places) or (1 if args.walk or args.talk else len(GESTURES)))))
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error"] + [x for p in parts for x in ("-i", str(p))] +
                   ["-filter_complex", "".join(f"[{k}:v][{k}:a]" for k in range(len(parts))) + f"concat=n={len(parts)}:v=1:a=1", "-crf", "18", "-pix_fmt", "yuv420p", str(out)], check=True)
    for p in parts:
        p.unlink()
    print("wrote", out)


if __name__ == "__main__":
    main()
