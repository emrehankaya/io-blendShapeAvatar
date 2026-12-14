"""How much of a person's teeth shows, from a video in which they bare them, for the avatar's gums (README, "Dişler").

    teeth_from_video.py <video> [<avatar folder> ...] [--crop x0 y0 x1 y1] [--every 2] [--dry-run] [--save m.json]
    teeth_from_video.py --load m.json <avatar folder> [...]

The template's gums cover far more of the teeth than a person's do (5.8 mm of the upper incisors bare, 4.4 mm of the
lower ones), and how far a person's leave them bare differs from one to another. The renderer pulls the gums back to
the avatar job's `teeth <upper> <lower>` line (filament_renderer/avatar_renderer.h, Job::teethMM: mm from the biting
edge to the gum line at the midline). This tool measures it on the person.

The frames it uses: the face towards the camera, the jaw nearly shut (MediaPipe's jawOpen under 0.3) and the lips well
apart (their inner edges more than 0.15 of the distance between the pupils), that is, teeth together and bared, as in
a broad grin. In each, down a narrow band at the middle of the mouth (the central incisors), it finds the upper lip's
inner edge and the lower one's (MediaPipe's points 13 and 14), the dark line where the upper and lower teeth meet,
and the lower lip's shadow under the lower teeth. Upper teeth: from the upper lip to that line; lower: from it to the
shadow. Pixels become mm by the distance between the pupils, in the picture (MediaPipe's iris centres, 468 and 473)
and on the avatar (its eyeballs' centres). The 80th percentile over the frames is taken (the lips bared furthest
without the odd frame), and 0.5 mm is added for the gum under the lip's edge.

On the user's screen recording of 14 Dec 2026 (33 frames, the camera picture 50 px across the mouth): upper 8.5 mm,
lower 8.5 mm, where the template's gums leave 5.8 and 4.4. With fewer than five such frames nothing is written: the
renderer's typical values stay (9.0 and 7.5).

--crop: the part of each frame the face is in, as fractions of its width and height (a screen recording with the
camera's picture in a corner). --every: use every n-th frame. --dry-run: measure, write nothing. --save: write what
was measured (and the seconds of the video the teeth were bared in) to a file; --load: write an earlier measurement
into avatars without reading the video again (tools/mac_make_avatar.py measures first, to keep those seconds out of
the 3D model, and writes the gums once the avatar exists).
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import cv2
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
MODEL = ROOT / "ios-capture" / "Resources" / "face_landmarker.task"
STATIC = ROOT / "assets" / "core" / "render_ict"


def avatar_pupils_mm(avatar: Path) -> float:
    """The distance between the avatar's eyeballs' centres, mm."""
    count = int((STATIC / "mesh.txt").read_text().split()[0])
    pos = np.fromfile(avatar / "positions.f32", dtype=np.float32).reshape(count, 3)
    index = np.fromfile(STATIC / "indices.u32", dtype=np.uint32)
    centres = []
    for line in (STATIC / "parts.txt").read_text().splitlines():
        f = line.split()
        if len(f) > 4 and f[0].endswith(":sclera"):
            centres.append(pos[np.unique(index[int(f[2]):int(f[2]) + int(f[3])])].mean(0))
    if len(centres) != 2:
        raise SystemExit(f"{avatar}: the eyes were not found")
    return float(np.linalg.norm(centres[0] - centres[1]) * 1000)


def measure(video: Path, crop, every: int):
    """Per usable frame: (upper, lower) bare teeth in pupil distances."""
    import mediapipe as mp
    from mediapipe.tasks import python as mpp
    from mediapipe.tasks.python import vision
    landmarker = vision.FaceLandmarker.create_from_options(vision.FaceLandmarkerOptions(
        base_options=mpp.BaseOptions(model_asset_path=str(MODEL)), running_mode=vision.RunningMode.VIDEO,
        output_face_blendshapes=True, num_faces=1))
    cap = cv2.VideoCapture(str(video))
    fps = cap.get(cv2.CAP_PROP_FPS) or 30
    found, i = [], -1
    while True:
        ok, frame = cap.read()
        if not ok:
            break
        i += 1
        if i % every:
            continue
        rgb = cv2.cvtColor(frame, cv2.COLOR_BGR2RGB)
        if crop:
            h, w = rgb.shape[:2]
            rgb = rgb[int(crop[1] * h):int(crop[3] * h), int(crop[0] * w):int(crop[2] * w)]
        # The mouth should be at least ~150 px across for the line between the teeth to show.
        scale = max(1.0, 600.0 / max(rgb.shape[:2]))
        if scale > 1:
            rgb = cv2.resize(rgb, None, fx=scale, fy=scale, interpolation=cv2.INTER_CUBIC)
        res = landmarker.detect_for_video(mp.Image(image_format=mp.ImageFormat.SRGB, data=np.ascontiguousarray(rgb)), int(i * 1000 / fps))
        if not res.face_landmarks:
            continue
        shapes = {c.category_name: c.score for c in res.face_blendshapes[0]}
        lm = res.face_landmarks[0]
        H, W = rgb.shape[:2]
        P = lambda k: np.array([lm[k].x * W, lm[k].y * H])
        pupils = float(np.linalg.norm(P(468) - P(473)))
        if pupils < 10:
            continue
        # Towards the camera: the nose tip about as far from either outer eye corner.
        a, b = np.linalg.norm(P(1) - P(33)), np.linalg.norm(P(1) - P(263))
        if abs(a - b) / (a + b) > 0.08 or shapes["jawOpen"] > 0.3:
            continue
        top, bottom = P(13), P(14)
        if (bottom[1] - top[1]) / pupils < 0.15:
            continue
        cx, half = int((top[0] + bottom[0]) / 2), max(1, int(0.05 * pupils))
        y0, y1 = int(top[1]), int(bottom[1]) + 2
        band = rgb[y0:y1, cx - half:cx + half].astype(float).mean(axis=(1, 2))
        if len(band) < 10:
            continue
        n = len(band)
        meet = int(0.25 * n) + int(np.argmin(band[int(0.25 * n):int(0.65 * n)]))         # where the teeth meet
        low = int(0.8 * n) + int(np.argmin(band[int(0.8 * n):]))                          # the lower lip's shadow
        found.append((meet / pupils, (low - meet) / pupils, i / fps))
    return found, (i + 1) / fps


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("video", type=Path, nargs="?")
    ap.add_argument("avatars", type=Path, nargs="*")
    ap.add_argument("--save", type=Path)
    ap.add_argument("--load", type=Path)
    ap.add_argument("--crop", type=float, nargs=4)
    ap.add_argument("--every", type=int, default=1)
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()
    if args.load:
        if args.video:                       # with --load every path is an avatar
            args.avatars.insert(0, args.video)
        m = json.loads(args.load.read_text())
        if m.get("upper") is None:
            print("teeth: the video had too few frames with the teeth bared; the avatars keep the renderer's typical gums")
            return
        upper, lower, video, frames = m["upper"], m["lower"], m["video"], m["frames"]
    else:
        found, seconds = measure(args.video, args.crop, args.every)
        print(f"teeth: {len(found)} frames with the teeth bared towards the camera")
        enough = len(found) >= 5
        upper, lower = ((float(np.percentile([f[k] for f in found], 80)) for k in (0, 1)) if enough else (None, None))
        video, frames = str(args.video), len(found)
        if args.save:
            args.save.write_text(json.dumps(dict(video=video, frames=frames, upper=upper, lower=lower, video_seconds=round(seconds, 2),
                                                 seconds=[round(f[2], 2) for f in found]), indent=1))
        if not enough:
            print("teeth: too few; the avatars keep the renderer's typical gums")
            return
    for avatar in args.avatars:
        pupils = avatar_pupils_mm(avatar)
        up_mm, low_mm = upper * pupils + 0.5, lower * pupils + 0.5
        print(f"teeth: {avatar}: pupils {pupils:.1f} mm apart; bare upper {up_mm:.1f} mm, lower {low_mm:.1f} mm")
        if args.dry_run:
            continue
        job = [l for l in (avatar / "avatar.job").read_text().splitlines() if not l.startswith("teeth ")]
        (avatar / "avatar.job").write_text("\n".join(job + [f"teeth {up_mm:.2f} {low_mm:.2f}"]) + "\n")
        (avatar / "teeth.json").write_text(json.dumps(dict(video=video, frames=frames, upper_mm=up_mm, lower_mm=low_mm,
                                                           pupils_mm=pupils), indent=1))


if __name__ == "__main__":
    sys.exit(main())
