"""Where in a video the person bends the head down to show its top (for tools/mac_make_avatar.py; README, "Saç: iki modelden").

    head_bends.py <video> [--save bends.json]

Short hair that stands up falls forwards while the head is bent, so those seconds must not go into the model the front hair
is taken from. The phones' face landmarks are looked for ten times a second. Bent is a face that looks down by 10 degrees more
than that person's does at the video's start, looking ahead (and by at least 18): people hold the head differently, and the
phone is held higher or lower. With 18 for everyone, one who looks ahead at 15 lost the whole turn to one side, and the
model without it had its face shifted along the middle. A stretch without a face is bent when the face beside it looks down,
or looks ahead without the chin raised; where it was turned aside it is a profile or the back of the head, which belong to
the upright part.

Prints and saves: rest, how far down the face looks when it looks ahead; raised, the stretches in
which the chin is raised with the face ahead; bent, the stretches bent down, in seconds (half a second added at either side); seconds, the video's length; yaw, how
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
DOWN, MORE, AHEAD, PAD = 18.0, 10.0, 30.0, 0.5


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


def resting(seen: list) -> float:
    """How far down the face looks when the person looks ahead: the middle of the first three seconds that show it so."""
    ahead = [p for _, y, p in seen if y is not None and abs(y) < 12][:30]
    return float(np.median(ahead)) if len(ahead) >= 5 else DOWN - MORE


def bends(seen: list, length: float) -> dict:
    n = len(seen)
    rest = resting(seen)
    down_from = float(np.clip(rest + MORE, DOWN, DOWN + 12))
    state = ["none" if y is None else "bent" if p > down_from else "up" for _, y, p in seen]

    def leads_down(side: list) -> bool:
        """side: the faces of the second and a half beside a stretch without one, the nearest first."""
        if not side:
            return False
        _, yaw, pitch = side[0]
        return max(p for _, _, p in side) > down_from and abs(yaw) < 50 or abs(yaw) < AHEAD and pitch > rest - 8

    k = 0
    while k < n:
        if state[k] != "none":
            k += 1
            continue
        end = k
        while end < n and state[end] == "none":
            end += 1
        before = [s for s in reversed(seen[max(0, k - 15):k]) if s[1] is not None]
        after = [s for s in seen[end:end + 15] if s[1] is not None]
        bent = (leads_down(before) or leads_down(after)) and (end - k) >= 5     # (a few lost frames are only that)
        state[k:end] = ["bent" if bent else "up"] * (end - k)
        k = end
    runs = []
    for (t, _, _), s in zip(seen, state):
        if s != "bent":
            continue
        a, b = max(0.0, t - PAD), min(length, t + PAD)
        if runs and a <= runs[-1][1] + 5.0:      # (one who turns the head between two bends has not lifted it: its hair has not gone back)
            runs[-1][1] = b
        else:
            runs.append([a, b])
    runs = [r for r in runs if r[1] - r[0] >= 2.0]                          # a nod is no bend
    yaws = [y for t, y, _ in seen if y is not None and not any(a <= t <= b for a, b in runs)]
    down = sum(b - a for a, b in runs)
    yaw = [min(yaws), max(yaws)] if yaws else [0.0, 0.0]
    # The chin raised towards the camera, the face about ahead.
    raised = []
    for t, y, p in seen:
        if y is None or p > rest - 20 or abs(y) > 25:
            continue
        a, b = max(0.0, t - 0.3), min(length, t + 0.3)
        if raised and a <= raised[-1][1] + 1.0:
            raised[-1][1] = b
        else:
            raised.append([a, b])
    raised = [[round(a, 2), round(b, 2)] for a, b in raised if b - a >= 1.0]
    return {"seconds": length, "rest": round(rest, 1), "raised": raised, "bent": [[round(a, 2), round(b, 2)] for a, b in runs], "yaw": [round(v, 1) for v in yaw],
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
