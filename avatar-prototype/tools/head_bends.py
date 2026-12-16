"""Where in a video the person bends the head down to show its top (for tools/mac_make_avatar.py; README, "Saç: iki modelden").

    head_bends.py <video> [--save bends.json]

Short hair that stands up falls forwards while the head is bent, so those seconds must not go into the model the front hair
is taken from. The phones' face landmarks are looked for ten times a second. Bent is a face that looks down by more than 18
degrees, and every stretch without a face that such a face, or one not turned far to the side, borders on: in a full
profile the face is lost as well, but there the faces before and after it are turned by 50 degrees and more.

Prints and saves: bent, the stretches in seconds (half a second added at either side); seconds, the video's length; yaw, how
far to either side the head turns outside them; split, whether two models are worth making: at least 3 seconds bent, and 12
seconds upright in which the head is seen from 35 degrees and more on both sides.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import cv2
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
MODEL = ROOT / "ios-capture/Resources/face_landmarker.task"
DOWN, ASIDE, PAD = 18.0, 50.0, 0.5


def angles(video: Path) -> tuple[list, float]:
    """[(second, yaw, pitch) or (second, None, None)], the video's length."""
    import mediapipe as mp
    from mediapipe.tasks import python as tasks
    from mediapipe.tasks.python import vision
    find = vision.FaceLandmarker.create_from_options(vision.FaceLandmarkerOptions(
        base_options=tasks.BaseOptions(model_asset_path=str(MODEL)), output_facial_transformation_matrixes=True))
    film = cv2.VideoCapture(str(video))
    rate = film.get(cv2.CAP_PROP_FPS) or 30.0
    every = max(1, int(round(rate / 10)))
    out, k = [], 0
    while film.grab():
        k += 1
        if k % every:
            continue
        ok, frame = film.retrieve()
        if not ok:
            break
        small = cv2.resize(frame, None, fx=0.5, fy=0.5, interpolation=cv2.INTER_AREA)
        seen = find.detect(mp.Image(image_format=mp.ImageFormat.SRGB, data=cv2.cvtColor(small, cv2.COLOR_BGR2RGB)))
        if not seen.face_landmarks:
            out.append((k / rate, None, None))
            continue
        m = np.array(seen.facial_transformation_matrixes[0])[:3, :3]
        out.append((k / rate, float(np.degrees(np.arctan2(m[0, 2], m[2, 2]))), float(np.degrees(-np.arcsin(np.clip(m[1, 2], -1, 1))))))
    return out, k / rate


def bends(seen: list, length: float) -> dict:
    n = len(seen)
    state = ["none" if y is None else "bent" if p > DOWN else "up" for _, y, p in seen]
    k = 0
    while k < n:
        if state[k] != "none":
            k += 1
            continue
        end = k
        while end < n and state[end] == "none":
            end += 1
        sides = [seen[i] for i in (k - 1, end) if 0 <= i < n]
        bent = any(p > DOWN or abs(y) < ASIDE for _, y, p in sides) and (end - k) >= 5     # (a few lost frames are only that)
        state[k:end] = ["bent" if bent else "up"] * (end - k)
        k = end
    runs = []
    for (t, _, _), s in zip(seen, state):
        if s != "bent":
            continue
        a, b = max(0.0, t - PAD), min(length, t + PAD)
        if runs and a <= runs[-1][1] + 1.0:
            runs[-1][1] = b
        else:
            runs.append([a, b])
    runs = [r for r in runs if r[1] - r[0] >= 2.0]                          # a nod is no bend
    yaws = [y for t, y, _ in seen if y is not None and not any(a <= t <= b for a, b in runs)]
    down = sum(b - a for a, b in runs)
    yaw = [min(yaws), max(yaws)] if yaws else [0.0, 0.0]
    return {"seconds": length, "bent": [[round(a, 2), round(b, 2)] for a, b in runs], "yaw": [round(v, 1) for v in yaw],
            "split": bool(down >= 3.0 and length - down >= 12.0 and yaw[0] < -35 and yaw[1] > 35)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("video", type=Path)
    ap.add_argument("--save", type=Path)
    args = ap.parse_args()
    found = bends(*angles(args.video))
    print(json.dumps(found))
    if args.save:
        args.save.write_text(json.dumps(found, indent=1))


if __name__ == "__main__":
    main()
