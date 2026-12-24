"""How well a model of Object Capture shows the face the video shows (for tools/mac_make_avatar.py; README, "Saç: iki modelden").

    model_likeness.py <object capture folder> --frames <frames folder> [--save likeness.json]

Object Capture now and then lays the face's pictures wrongly over each other: one half of the face lies lower than the other, or the nose is there
twice. Nothing in its report tells of it. Here the model is drawn from where the frames were taken that show the face about from the front, and held
against those frames: in small windows over the face the likeness of the two pictures' detail (normalised correlation, 1: the same), after the
drawn face has been brought onto the frame's by their landmarks, so that a camera placed a little off is not counted.

Prints and saves: likeness, the middle over the frames of the windows' lowest quarter (a wrong nose is a small part of a face), and frames, how many.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tools"))

from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.landmarks import IRIS, detect_face  # noqa: E402
from avatarproto.render import render  # noqa: E402
from avatarproto.templates import binding_cache, get_template  # noqa: E402
from hair_from_capture import faces_in, item_of, lay_by_landmarks, normals_of, pose_camera, read_model, turned  # noqa: E402

SIZE, MOST = 512, 12         # the face's side in pixels; frames looked at


def likeness(capture: Path, frames: Path) -> dict:
    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    mine, usable = binding.positions(tpl, tpl.points.astype(np.float64)), binding.valid.copy()
    usable[IRIS] = False
    v, vt, tris, tri_uv, texture = read_model(capture / "model")
    small, n = np.asarray(Image.fromarray(texture).resize((4096, 4096), Image.LANCZOS)), normals_of(v, tris)
    poses = {p["file"]: np.array(p["matrix"]) for p in json.loads((capture / "poses.json").read_text())["poses"]}
    faces = faces_in(frames, sorted(poses))
    frontal = [k for k in sorted(faces, key=lambda k: turned(faces[k]))][:3 * MOST]
    if len(frontal) < 4:
        return {"likeness": 0.0, "frames": 0}
    width, height = faces[frontal[0]].width, faces[frontal[0]].height
    debug = capture / "debug"
    debug.mkdir(exist_ok=True)
    lay, flipped = lay_by_landmarks((v, tris, vt, tri_uv, n, small), poses, frontal, (width, height), mine, usable, debug)
    # The lens, as tools/hair_from_capture.py finds it.
    world, a, b, uv = lay.back(mine), [], [], []
    for name in frontal[:20]:
        view = np.linalg.inv(poses[name])
        if flipped:
            view = np.diag([1.0, -1.0, -1.0, 1.0]) @ view
        c = world @ view[:3, :3].T + view[:3, 3]
        a.append((c[:, 0] / -c[:, 2])[usable]); b.append((c[:, 1] / c[:, 2])[usable]); uv.append(faces[name].points[usable])
    a, b, uv = np.concatenate(a), np.concatenate(b), np.concatenate(uv)
    A = np.zeros((2 * len(a), 3))
    A[:len(a), 0], A[:len(a), 1], A[len(a):, 0], A[len(a):, 2] = a, 1, b, 1
    f, cx, cy = np.linalg.lstsq(A, np.concatenate([uv[:, 0], uv[:, 1]]), rcond=None)[0]
    span = float(np.linalg.norm(v.max(0) - v.min(0)))
    lows, pictures = [], []
    for name in frontal[::3]:
        frame = np.asarray(Image.open(frames / name).convert("RGB"))
        drawn = render([item_of(v, tris, vt, tri_uv, n, small)], pose_camera(poses[name], f, cx, cy, width, height, 0.02 * span, 20 * span, flipped),
                       ambient=1.0, light_dir=(0, 0, 1)).color
        there = detect_face(drawn)
        if there is None:
            lows.append(0.0)
            continue
        p, q = faces[name].points[usable].astype(np.float32), there.points[usable].astype(np.float32)
        lo, hi = p.min(0), p.max(0)
        k = SIZE / float((hi - lo).max())
        onto = np.array([[k, 0, -k * lo[0]], [0, k, -k * lo[1]]], np.float32)
        turn, _ = cv2.estimateAffinePartial2D(q, (p - lo) * k, method=cv2.LMEDS)
        x = cv2.warpAffine(frame, onto, (SIZE, SIZE), flags=cv2.INTER_AREA)
        y = cv2.warpAffine(drawn, turn, (SIZE, SIZE), flags=cv2.INTER_AREA)
        hull = np.zeros((SIZE, SIZE), np.uint8)
        cv2.fillConvexPoly(hull, cv2.convexHull(np.round((p - lo) * k).astype(np.int32)), 1)
        hull = cv2.erode(hull, np.ones((31, 31), np.uint8)) > 0
        X, Y = (cv2.GaussianBlur(cv2.cvtColor(c, cv2.COLOR_RGB2GRAY).astype(np.float32), (0, 0), 3.0) for c in (x, y))
        mean = lambda i: cv2.GaussianBlur(i, (0, 0), 20.0)
        mx, my = mean(X), mean(Y)
        # (+ 4: where neither shows anything the two are not unlike)
        ncc = (mean(X * Y) - mx * my + 4) / np.sqrt((mean(X * X) - mx * mx + 4) * (mean(Y * Y) - my * my + 4))
        # Not the eyes and the mouth: they move.
        for points in (faces[name].points[[33, 133, 159, 145]], faces[name].points[[263, 362, 386, 374]], faces[name].points[[61, 291, 0, 17]]):
            c0 = (points - lo) * k
            cv2.ellipse(m := hull.astype(np.uint8), (tuple(float(c) for c in c0.mean(0)), tuple(float(s) for s in np.ptp(c0, axis=0) * 1.3 + 12), 0.0), 0, -1)
            hull = m > 0
        lows.append(float(np.percentile(ncc[hull], 25)))
        pictures.append(np.concatenate([x, y, np.repeat((np.clip(ncc, 0, 1) * hull * 255).astype(np.uint8)[..., None], 3, axis=2)], axis=1))
    if pictures:
        Image.fromarray(np.concatenate(pictures[:4])).save(debug / "likeness.jpg", quality=85)
    return {"likeness": round(float(np.median(lows)), 4), "frames": len(lows)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("capture", type=Path)
    ap.add_argument("--frames", type=Path, required=True)
    ap.add_argument("--save", type=Path)
    args = ap.parse_args()
    found = likeness(args.capture, args.frames)
    print(json.dumps(found))
    if args.save:
        args.save.write_text(json.dumps(found))


if __name__ == "__main__":
    main()
