"""The frames of a video the phones make an avatar from, chosen as they choose them, for core/tools/make_cli.cpp on the Mac (README, "3B model telefonda").

    .venv/bin/python tools/film_frames.py <video> <frames.pack> [how many]

The video is looked through ten times a second at 480 pixels, core/build/film_cli chooses (avc_film_choose_round, and avc_film_choose_top
for the bent head), and those moments are read in full, the sharpest picture about each, with MediaPipe's landmarks and the
segmenter's hair, body and face; further ones from straight on (avc_film_choose_ahead), landmarks alone, and those in which the teeth are bared (avc_film_choose_teeth). usable: 0 for the frames of the bent head, which have no landmarks.
"""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import cv2
import mediapipe as mp
import numpy as np
from mediapipe.tasks.python import vision
from mediapipe.tasks.python.core.base_options import BaseOptions

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.landmarks import class_masks  # noqa: E402
from avatarproto.pack import read_pack, write_pack  # noqa: E402


def landmarker(video: bool):
    # The shapes tell where the eyes look and how far the jaw is open.
    return vision.FaceLandmarker.create_from_options(vision.FaceLandmarkerOptions(
        base_options=BaseOptions(model_asset_path=str(ROOT / "ios-capture/Resources/face_landmarker.task")), num_faces=1, output_facial_transformation_matrixes=True, output_face_blendshapes=not video,
        running_mode=vision.RunningMode.VIDEO if video else vision.RunningMode.IMAGE, min_face_detection_confidence=.3, min_face_presence_confidence=.3, min_tracking_confidence=.3))


def quality(pictures: list[np.ndarray], points: list[np.ndarray], folder: Path) -> np.ndarray:
    """sharpness, eyes_open, mouth_open and score of each, by the phones' own measure."""
    pack = {"count": np.array([len(pictures)], np.int32)}
    for i, (p, l) in enumerate(zip(pictures, points)):
        pack[f"p{i}_image"], pack[f"p{i}_landmarks"] = p, l.astype(np.float32)
    write_pack(folder / "q.pack", pack)
    subprocess.run([ROOT / "core/build/quality_cli", folder / "q.pack", folder / "q_out.pack"], check=True, capture_output=True)
    out = read_pack(folder / "q_out.pack")
    return np.column_stack([out[k] for k in ("sharpness", "eyes_open", "mouth_open", "score")])


def eyes_of(shape: dict) -> list[float]:
    return [(shape.get(n + "Left", 0) + shape.get(n + "Right", 0)) / 2 for n in ("eyeLookDown", "eyeLookUp", "eyeBlink")]


def main(video: str, out: str, most: int = 48) -> None:
    folder = Path(tempfile.mkdtemp())
    film = cv2.VideoCapture(video)
    rate, k = film.get(cv2.CAP_PROP_FPS), 0
    every, follow = max(1, round(rate / 10)), landmarker(True)
    seconds, found, points, poses, rows, small, held = [], [], [], [], [], [], []
    while film.grab():
        if k % every == 0:
            picture = film.retrieve()[1][..., ::-1]
            h, w = picture.shape[:2]
            shown = np.ascontiguousarray(cv2.resize(picture, (480, round(480 * h / w / 2) * 2), interpolation=cv2.INTER_AREA))
            seen = follow.detect_for_video(mp.Image(image_format=mp.ImageFormat.SRGB, data=shown), int(1000 * k / rate) + 1)
            seconds.append(k / rate)
            found.append(bool(seen.face_landmarks))
            p = np.array([[q.x, q.y, q.z] for q in seen.face_landmarks[0]], np.float32) if found[-1] else np.zeros((478, 3), np.float32)
            points.append(p)
            poses.append(np.array(seen.facial_transformation_matrixes[0], np.float32).T.ravel() if found[-1] else np.zeros(16, np.float32))
            rows.append(np.zeros(4))
            if found[-1]:
                small.append(shown); held.append(len(rows) - 1)
            if len(small) == 100:
                for i, q in zip(held, quality(small, [points[i][:, :2] * (480, shown.shape[0]) for i in held], folder)): rows[i] = q
                small, held = [], []
        k += 1
    if small:
        for i, q in zip(held, quality(small, [points[i][:, :2] * (480, small[0].shape[0]) for i in held], folder)): rows[i] = q
    write_pack(folder / "film.pack", {"seconds": np.array(seconds, np.float32), "found": np.array(found, np.int32), "points": np.stack(points), "pose": np.stack(poses),
                                      "size": np.array([480, shown.shape[0]], np.int32), "quality": np.stack(rows)[:, :3].astype(np.float32)})
    said = subprocess.run([ROOT / "core/build/film_cli", folder / "film.pack", str(most)], check=True, capture_output=True, text=True).stdout
    chosen = [(float(x), False) for x in re.search(r"^round \d+:(.*)$", said, re.M)[1].split()[::2]] + [(float(x), True) for x in re.search(r"^top \d+:(.*)$", said, re.M)[1].split()]
    ahead, bare = ([float(x) for x in re.search(rf"^{n} \d+:(.*)$", said, re.M)[1].split()] for n in ("ahead", "teeth"))
    print(re.search(r"^links.*$", said, re.M)[0], re.search(r"^round.*$", said, re.M)[0], re.search(r"^ahead.*$", said, re.M)[0], re.search(r"^teeth.*$", said, re.M)[0], re.search(r"^top.*$", said, re.M)[0], sep="\n", flush=True)

    full, got = landmarker(False), {n: [] for n in ("rgb", "landmarks", "hair", "body", "face", "worn", "sharpness", "seconds", "usable", "eyes")}
    for at, top in sorted(chosen):
        film.set(cv2.CAP_PROP_POS_FRAMES, max(0, round((at - 0.05) * rate)))
        pictures, marks, shapes = [], [], []
        for j in range(int(0.1 * rate) + 1):
            ok, picture = film.read()
            if not ok: break
            if rate > 45 and j % 2: continue
            picture = picture[..., ::-1]
            scale = min(1, 1080 / min(picture.shape[:2]))
            picture = np.ascontiguousarray(cv2.resize(picture, None, fx=scale, fy=scale, interpolation=cv2.INTER_AREA) if scale < 1 else picture)
            if top:
                pictures.append(picture)
                marks.append(np.zeros((478, 2), np.float32)); shapes.append({})
                continue
            seen = full.detect(mp.Image(image_format=mp.ImageFormat.SRGB, data=picture))
            if seen.face_landmarks:
                pictures.append(picture)
                marks.append(np.array([[q.x * picture.shape[1], q.y * picture.shape[0]] for q in seen.face_landmarks[0]], np.float32))
                shapes.append({c.category_name: c.score for c in seen.face_blendshapes[0]})
        if not pictures: continue
        score = np.array([cv2.Laplacian(p[::2, ::2, 1], cv2.CV_64F).std() for p in pictures]) if top else quality(pictures, marks, folder)[:, 3]
        best = int(score.argmax())
        h, w = pictures[best].shape[:2]
        got["rgb"].append(pictures[best]); got["landmarks"].append(marks[best]); got["sharpness"].append(score[best])
        got["seconds"].append(at); got["usable"].append(not top)
        got["eyes"].append(eyes_of(shapes[best]))
        hair_, body_, face_, clothes_, others_ = class_masks(pictures[best], (1, 2, 3, 4, 5))
        for name, mask in zip(("hair", "body", "face", "worn"), (hair_, body_, face_, np.minimum(clothes_ + others_, 1))):
            got[name].append((cv2.resize(mask.astype(np.float32), (w // 2, h // 2), interpolation=cv2.INTER_AREA) * 255).round().astype(np.uint8))
    # One picture of each: from straight on for the lids, and those that may show the teeth.
    more = {n: [] for n in ("look_landmarks", "look_eyes", "teeth_rgb", "teeth_landmarks", "teeth_jaw")}
    for at, shows in [(t, "look") for t in ahead] + [(t, "teeth") for t in bare]:
        film.set(cv2.CAP_PROP_POS_FRAMES, round(at * rate))
        ok, picture = film.read()
        if not ok: continue
        picture = picture[..., ::-1]
        scale = min(1, 1080 / min(picture.shape[:2]))
        picture = np.ascontiguousarray(cv2.resize(picture, None, fx=scale, fy=scale, interpolation=cv2.INTER_AREA) if scale < 1 else picture)
        seen = full.detect(mp.Image(image_format=mp.ImageFormat.SRGB, data=picture))
        if not seen.face_landmarks: continue
        shape = {c.category_name: c.score for c in seen.face_blendshapes[0]}
        more[shows + "_landmarks"].append(np.array([[q.x * picture.shape[1], q.y * picture.shape[0]] for q in seen.face_landmarks[0]], np.float32))
        if shows == "look": more["look_eyes"].append(eyes_of(shape))
        else: more["teeth_rgb"].append(picture); more["teeth_jaw"].append(shape["jawOpen"])
    got.update({k: v for k, v in more.items() if v})
    # Those between the frames of the head turned away, by which the camera is followed (avc_film_choose_links).
    link = {n: [] for n in ("link_rgb", "link_hair", "link_body", "link_face", "link_worn", "link_seconds")}
    for at in [float(x) for x in re.search(r"^links \d+:(.*)$", said, re.M)[1].split()]:
        film.set(cv2.CAP_PROP_POS_FRAMES, max(0, round((at - 0.03) * rate)))
        pictures = [film.read() for _ in range(max(1, int(0.06 * rate)))]
        pictures = [p[1] for p in pictures if p[0]]
        if not pictures: continue
        picture = max(pictures, key=lambda p: cv2.Laplacian(p[::2, ::2, 1], cv2.CV_64F).std())[..., ::-1]
        scale = min(1, 1080 / min(picture.shape[:2]))
        picture = np.ascontiguousarray(cv2.resize(picture, None, fx=scale, fy=scale, interpolation=cv2.INTER_AREA) if scale < 1 else picture)
        h, w = picture.shape[:2]
        link["link_rgb"].append(picture); link["link_seconds"].append(at)
        hair_, body_, face_, clothes_, others_ = class_masks(picture, (1, 2, 3, 4, 5))
        for name, mask in zip(("link_hair", "link_body", "link_face", "link_worn"), (hair_, body_, face_, np.minimum(clothes_ + others_, 1))):
            link[name].append((cv2.resize(mask.astype(np.float32), (w // 2, h // 2), interpolation=cv2.INTER_AREA) * 255).round().astype(np.uint8))
    got.update({k: v for k, v in link.items() if v})
    write_pack(out, {k: np.array(v, np.float32) if k in ("sharpness", "seconds", "eyes", "look_eyes", "teeth_jaw", "link_seconds") else np.array(v, np.uint8) if k == "usable" else np.stack(v) for k, v in got.items()})
    for f in folder.iterdir(): f.unlink()
    folder.rmdir()


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], *(int(a) for a in sys.argv[3:4]))
