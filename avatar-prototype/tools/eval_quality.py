"""How well the photo-quality score (core/src/quality.cpp) tells a good photo from a spoiled one, on real captures.

    .venv/bin/python tools/eval_quality.py [folder with capture sessions, default out/captures_iphone]

Each photo of each session is measured as it is and spoiled in known ways: out of focus (a Gaussian blur),
moved during the exposure (a streak sideways or downwards), and saved again as a poorer JPEG; the pixels
named are those of the stored photo. For every
kind it prints how much of the sharpness is left and in how many photos the unspoiled one would have been
kept. It also prints how the measures of resting faces spread. Numbers only; no picture is written.
The photos are measured at the size the pipelines work on (at most 1600 on the long side), as the phones
measure them at capture; `--full` measures them as stored.
The measuring is the NumPy twin (tests/reference.py), which the checks hold the C++ to.
"""
from __future__ import annotations

import io
import sys
from pathlib import Path

import cv2
import numpy as np
from PIL import Image, ImageOps
from scipy import ndimage

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tests"))

import reference  # noqa: E402
from avatarproto.landmarks import detect_face  # noqa: E402


MAX_SIDE = 1600


def working(image: np.ndarray, full: bool) -> np.ndarray:
    """The photo at the size it is measured at: shrunk as avatarproto/capture.py shrinks a shot, unless `full`."""
    if full or max(image.shape[:2]) <= MAX_SIDE:
        return image
    scale = MAX_SIDE / max(image.shape[:2])
    return cv2.resize(image, (round(image.shape[1] * scale), round(image.shape[0] * scale)), interpolation=cv2.INTER_AREA)


def upright(path: Path, full: bool):
    """The stored photo upright and its landmarks at the size it is measured at, or None when no upright face is found."""
    rgb = np.asarray(ImageOps.exif_transpose(Image.open(path)).convert("RGB"))
    for turns in range(4):
        turned = np.ascontiguousarray(np.rot90(rgb, turns))
        seen = detect_face(working(turned, full))
        if seen is not None and seen.points[152, 1] - seen.points[10, 1] > abs(seen.points[152, 0] - seen.points[10, 0]):
            return turned, seen.points
    return None


def streak(image: np.ndarray, length: int, axis: int) -> np.ndarray:
    return np.clip(np.round(ndimage.uniform_filter1d(image.astype(np.float64), length, axis=axis)), 0, 255).astype(np.uint8)


def saved_again(image: np.ndarray, quality: int) -> np.ndarray:
    data = io.BytesIO()
    Image.fromarray(image).save(data, "JPEG", quality=quality)
    return np.asarray(Image.open(io.BytesIO(data.getvalue())).convert("RGB"))


SPOILED = [
    ("out of focus, 1 px", lambda im: np.clip(np.round(ndimage.gaussian_filter(im.astype(np.float64), (1, 1, 0))), 0, 255).astype(np.uint8)),
    ("out of focus, 2 px", lambda im: np.clip(np.round(ndimage.gaussian_filter(im.astype(np.float64), (2, 2, 0))), 0, 255).astype(np.uint8)),
    ("out of focus, 4 px", lambda im: np.clip(np.round(ndimage.gaussian_filter(im.astype(np.float64), (4, 4, 0))), 0, 255).astype(np.uint8)),
    ("moved sideways, 4 px", lambda im: streak(im, 4, 1)),
    ("moved sideways, 8 px", lambda im: streak(im, 8, 1)),
    ("moved sideways, 16 px", lambda im: streak(im, 16, 1)),
    ("moved downwards, 8 px", lambda im: streak(im, 8, 0)),
    ("saved again, JPEG 85", lambda im: saved_again(im, 85)),
    ("saved again, JPEG 50", lambda im: saved_again(im, 50)),
]


def main():
    arguments = [a for a in sys.argv[1:] if a != "--full"]
    full = "--full" in sys.argv[1:]
    root = Path(arguments[0]) if arguments else ROOT / "out/captures_iphone"
    photos = sorted(root.rglob("*.jpg"))
    plain, left = [], {name: [] for name, _ in SPOILED}
    for path in photos:
        found = upright(path, full)
        if found is None:
            continue
        image, points = found
        q = reference.photo_quality(working(image, full), points)
        plain.append(q)
        for name, spoil in SPOILED:       # spoiled as stored, as a capture would be, then brought to the measuring size
            left[name].append(reference.photo_quality(working(spoil(image), full), points)["sharpness"] / q["sharpness"])
    if not plain:
        sys.exit(f"no photo with a face under {root}")
    column = lambda key: np.array([q[key] for q in plain])  # noqa: E731
    print(f"{len(plain)} photos of {len({p.parent for p in photos})} sessions under {root.relative_to(ROOT) if root.is_relative_to(ROOT) else root}, "
          + ("as stored" if full else f"at most {MAX_SIDE} px on the long side"))
    for key in ("face_width", "sharpness", "eyes_open", "mouth_open", "score"):
        v = column(key)
        print(f"  {key:11s} least {v.min():.3f}, median {np.median(v):.3f}, most {v.max():.3f}")
    print("spoiled in a known way: the sharpness that is left (least, median, most) and how often the unspoiled photo scores higher")
    for name, _ in SPOILED:
        v = np.array(left[name])
        print(f"  {name:22s} {v.min():.2f}  {np.median(v):.2f}  {v.max():.2f}   {int((v < 1).sum())} of {len(v)}")


if __name__ == "__main__":
    main()
