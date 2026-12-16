"""Pick the sharpest frames of a video taken round a person's head.

A video gives many more frames than a 3D reconstruction needs, and most of them are smeared by the
hand's motion. The video is cut into equal stretches and the sharpest frame of each stretch is kept
(sharpness: the variance of the Laplacian of the grey picture).

    .venv/bin/python tools/video_frames.py <video> <out folder> [--count 120] [--start seconds] [--masks person|head]

--start leaves out the beginning of the video: a 3D reconstruction needs the head to hold still, and people
often still move in the first seconds. --end leaves out everything from that second on: the seconds at the end in
which the person bares the teeth towards the camera for tools/teeth_from_video.py must not go into the model.
--skip leaves out stretches between (seconds, "36-47 60-62.5"): the head bent down (tools/head_bends.py).

--sparse names stretches too ("27.1-29.1 32.8-54.1"): outside of them only every second of the chosen frames is kept. The
second model of tools/mac_make_avatar.py gives only the hair of the crown, which the bent seconds show; the rest of the video
has to hold it together, not to be seen in detail.

--masks writes, in <out folder>/masks, a grey picture per frame that is white where the person is (person) or
where the head is: hair, face and neck (head). The phones' segmenter marks them. Object Capture takes them as
what to model (tools/object_capture.swift, --masks). The edge is drawn in a little, so that the thin strands
round the hair, with the background showing between them, stay out.
"""

import argparse
import json
import pathlib
import sys
from concurrent.futures import ThreadPoolExecutor

import cv2
import numpy as np


def sharpness(frame):
    grey = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
    small = cv2.resize(grey, None, fx=0.5, fy=0.5, interpolation=cv2.INTER_AREA)
    return float(cv2.Laplacian(small, cv2.CV_64F).var())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("video")
    ap.add_argument("out")
    ap.add_argument("--count", type=int, default=120, help="frames to keep")
    ap.add_argument("--quality", type=int, default=96)
    ap.add_argument("--start", type=float, default=0.0, help="leave out the video's first seconds")
    ap.add_argument("--end", type=float, default=0.0, help="leave out the video from this second on (0: keep to the end)")
    ap.add_argument("--skip", default="", help="stretches to leave out, in seconds: \"36-47 60-62.5\"")
    ap.add_argument("--sparse", default="", help="stretches outside of which half the frames are enough, in seconds")
    ap.add_argument("--masks", choices=["person", "head"])
    ap.add_argument("--inset", type=int, default=4, help="pixels the mask's edge is drawn in")
    a = ap.parse_args()

    out = pathlib.Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    for old in out.glob("f_*.jpg"):
        old.unlink()

    video = cv2.VideoCapture(a.video)
    total = int(video.get(cv2.CAP_PROP_FRAME_COUNT))
    rate = video.get(cv2.CAP_PROP_FPS)
    first = int(round(a.start * rate))
    if a.end > a.start:
        total = min(total, int(round(a.end * rate)))
    skip = [tuple(int(round(float(x) * rate)) for x in part.split("-")) for part in a.skip.split()]
    out_of = lambda k: any(s < k <= e for s, e in skip)
    stretch = max(1, -(-(total - first - sum(out_of(k) for k in range(first + 1, total + 1))) // a.count))
    taken = 0

    sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent))
    from avatarproto import spread

    index = 0

    def frames():
        nonlocal index
        while True:
            ok, frame = video.read()
            if not ok:
                return
            index += 1
            if index > total:
                return
            if index <= first or out_of(index):
                continue
            yield index, frame

    if a.masks:
        from avatarproto.landmarks import class_masks
        (out / "masks").mkdir(exist_ok=True)
        for old in (out / "masks").glob("f_*.png"):
            old.unlink()
    shape = []

    def write(n: int, score: float, at: int, frame: np.ndarray) -> dict:
        name = f"f_{n:03d}.jpg"
        cv2.imwrite(str(out / name), frame, [cv2.IMWRITE_JPEG_QUALITY, a.quality])
        if a.masks:
            rgb = np.ascontiguousarray(frame[..., ::-1])
            if a.masks == "person":
                inside = class_masks(rgb, (0,))[0] < 0.5
            else:
                inside = np.sum(class_masks(rgb, (1, 2, 3)), axis=0) > 0.5
            inside = inside.astype(np.uint8)
            if a.inset > 0:
                inside = cv2.erode(inside, np.ones((2 * a.inset + 1, 2 * a.inset + 1), np.uint8))
            cv2.imwrite(str(out / "masks" / f"f_{n:03d}.png"), inside * 255)
        return {"file": name, "frame": at, "seconds": at / rate, "sharpness": score}

    # Each stretch's frame is written (and marked) beside the reading, as soon as it is chosen.
    dense = [tuple(float(x) for x in part.split("-")) for part in a.sparse.split()]
    best, others = None, 0
    with ThreadPoolExecutor(6) as pool:
        writing = []

        def keep() -> None:
            nonlocal others
            if dense and not any(s <= best[1] / rate <= e for s, e in dense):
                others += 1
                if others % 2 == 0:
                    return
            shape[:] = best[2].shape[:2]
            writing.append(pool.submit(write, len(writing), *best))

        for (at, frame), score in spread.stream(frames(), lambda x: sharpness(x[1])):
            taken += 1
            if best is None or score > best[0]:
                best = (score, at - 1, frame)
            if taken % stretch == 0:
                keep()
                best = None
        if best is not None:
            keep()
        listing = [w.result() for w in writing]
    height, width = shape
    (out / "frames.json").write_text(json.dumps(
        {"video_frames": index, "rate": rate, "width": width,
         "height": height, "frames": listing}, indent=1))

    scores = np.array([l["sharpness"] for l in listing])
    print(f"{index} frames at {rate:.0f}/s, {width}x{height}; kept {len(listing)}"
          f" (one of every {stretch}); sharpness {scores.min():.0f}..{scores.max():.0f},"
          f" median {np.median(scores):.0f}")


if __name__ == "__main__":
    main()
