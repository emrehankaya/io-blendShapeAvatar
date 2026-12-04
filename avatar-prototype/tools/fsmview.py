"""Reads FaceScape's multi-view photographs and picks the three that match a phone capture.

    fsmview.py <fsmview_trainset folder> [--subjects 1 2] [--sheet]

Each person/expression folder holds about 55 calibrated studio photographs
(N.jpg) and params.json with every camera's K, Rt (OpenCV, world -> camera),
lens distortion and a "valid" flag. The world frame is the rig's own, in
arbitrary units, so which camera is "in front" is not written anywhere: it is
worked out here from the face itself. MediaPipe landmarks give the head's
orientation in each photo, the calibration turns those into one head
orientation in the rig, and every camera's yaw and pitch around the head
follows from its calibrated position.

The choice is cached in out/fsmview/views.json.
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
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.fit import _solve_pose  # noqa: E402
from avatarproto.landmarks import detect_face  # noqa: E402
from avatarproto.templates import binding_cache, get_template  # noqa: E402

EXPRESSION = "1_neutral"
SIDE_YAW = 35.0


def read_params(folder: Path) -> dict[int, dict]:
    raw = json.loads((folder / "params.json").read_text())
    out = {}
    for v in sorted({int(k.split("_")[0]) for k in raw}):
        if not (folder / f"{v}.jpg").exists():
            continue
        Rt = np.array(raw[f"{v}_Rt"], dtype=np.float64)
        out[v] = dict(K=np.array(raw[f"{v}_K"], dtype=np.float64)[:3, :3], R=Rt[:, :3], t=Rt[:, 3],
                      dist=np.array(raw[f"{v}_distortion"], dtype=np.float64),
                      # The few machine-vision cameras ("fc2_save...") are left out: their files can show
                      # another person and their calibration does not match the picture.
                      valid=bool(raw[f"{v}_valid"]) and str(raw.get(f"{v}_ori", "")).startswith("SSP"),
                      width=int(raw[f"{v}_width"]), height=int(raw[f"{v}_height"]))
    return out


QUARTER = np.array([[0.0, 1.0, 0.0], [-1.0, 0.0, 0.0], [0.0, 0.0, 1.0]])   # camera axes after one np.rot90 of the image


def turned(K: np.ndarray, R: np.ndarray, t: np.ndarray, width: int):
    """Calibration of the same photograph after one np.rot90 of the image (a quarter turn counter-clockwise)."""
    K = np.array([[K[1, 1], 0, K[1, 2]], [0, K[0, 0], width - K[0, 2]], [0, 0, 1.0]])
    return K, QUARTER @ R, QUARTER @ t


def load_view(folder: Path, view: int, cam: dict, max_side: int = 1600, undistort: bool = True):
    """The photograph without lens distortion, scaled down and turned upright (cam["turns"]).

    Returns the image, its intrinsics and the camera's world -> camera rotation and translation.
    """
    img = Image.open(folder / f"{view}.jpg")
    if not undistort:                                   # quick look: let the JPEG decoder shrink it
        img.draft("RGB", (max_side, max_side))
        arr = np.asarray(img.convert("RGB"))
    else:
        arr = cv2.undistort(np.asarray(img.convert("RGB")), cam["K"], cam["dist"])
    s = max_side / max(arr.shape[:2])
    full_w = cam["width"]
    if s < 1:
        arr = cv2.resize(arr, (round(arr.shape[1] * s), round(arr.shape[0] * s)), interpolation=cv2.INTER_AREA)
    K = cam["K"].copy()
    K[:2] *= arr.shape[1] / full_w
    R, t = cam["R"], cam["t"]
    for _ in range(cam.get("turns", 0) % 4):
        K, R, t = turned(K, R, t, arr.shape[1])
        arr = np.rot90(arr)
    return np.ascontiguousarray(arr), K, R, t


def head_in_rig(cams: dict[int, dict]) -> np.ndarray:
    """The point all cameras look at."""
    A, b = np.zeros((3, 3)), np.zeros(3)
    for c in cams.values():
        z = c["R"][2]
        P = np.eye(3) - np.outer(z, z)
        A += P
        b += P @ (-c["R"].T @ c["t"])
    return np.linalg.solve(A, b)


def _mean_rotation(rots: list[np.ndarray]) -> np.ndarray:
    U, _, Vt = np.linalg.svd(sum(rots))
    return U @ np.diag([1, 1, np.linalg.det(U @ Vt)]) @ Vt


def _angle(A: np.ndarray, B: np.ndarray) -> float:
    return float(np.degrees(np.arccos(np.clip((np.trace(A.T @ B) - 1) / 2, -1, 1))))


def choose_views(folder: Path, tpl, binding, side_yaw: float = SIDE_YAW) -> dict:
    cams = read_params(folder)
    X = binding.positions(tpl)[binding.valid]
    guesses = {}
    for v, cam in cams.items():
        if not cam["valid"]:
            continue
        img, K, R_cam, _ = load_view(folder, v, cam, max_side=1100, undistort=False)
        obs = detect_face(img)
        if obs is None:
            continue
        R, _ = _solve_pose(X, obs.points[binding.valid], K)
        guesses[v] = R_cam.T @ R                          # head -> rig rotation according to this photo
    if len(guesses) < 3:
        return {}
    # Some cameras are mounted sideways or upside down and give nonsense there, so take the
    # estimate most of the others agree with, and average the ones close to it.
    keys = list(guesses)
    medoid = min(keys, key=lambda a: np.median([_angle(guesses[a], guesses[b]) for b in keys]))
    close = [v for v in keys if _angle(guesses[medoid], guesses[v]) < 10.0]
    head_R = _mean_rotation([guesses[v] for v in close])
    disagreement = float(np.mean([_angle(head_R, guesses[v]) for v in close]))
    centre = head_in_rig(cams)
    angles, turns = {}, {}
    for v, cam in cams.items():
        d = head_R.T @ (-cam["R"].T @ cam["t"] - centre)
        dist = float(np.linalg.norm(d))
        d /= dist
        angles[v] = (float(np.degrees(np.arctan2(d[0], -d[1]))), float(np.degrees(np.arcsin(d[2]))), dist)
        up = cam["R"] @ head_R[:, 2]                      # the head's up direction in this photo
        turns[v] = int(round(np.degrees(np.arctan2(up[0], -up[1])) / 90.0)) % 4

    def best(target):
        order = sorted((v for v in cams if cams[v]["valid"]), key=lambda v: (angles[v][0] - target) ** 2 + angles[v][1] ** 2)
        for v in order[:6]:                               # the closest camera in which the face is actually found
            img, _, _, _ = load_view(folder, v, dict(cams[v], turns=turns[v]), max_side=1100, undistort=False)
            if detect_face(img) is not None:
                return v
        return None

    picks = {"front": best(0.0), "left": best(side_yaw), "right": best(-side_yaw)}
    if None in picks.values():
        return {}
    return {"views": picks, "turns": {k: turns[v] for k, v in picks.items()},
            "angles": {k: [round(a, 1) for a in angles[v]] for k, v in picks.items()},
            "agreeing_photos": len(close), "faces_found": len(guesses), "cameras": len(cams),
            "pose_disagreement_deg": round(disagreement, 2)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder")
    ap.add_argument("--subjects", nargs="*")
    ap.add_argument("--sheet", action="store_true", help="save the three chosen photographs of every person")
    ap.add_argument("--out", default="out/fsmview")
    args = ap.parse_args()
    src = Path(args.folder)
    out = ROOT / args.out
    out.mkdir(parents=True, exist_ok=True)
    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    subjects = args.subjects or sorted((p.name for p in src.iterdir() if (p / EXPRESSION / "params.json").exists()), key=int)
    cache = out / "views.json"
    chosen = json.loads(cache.read_text()) if cache.exists() else {}
    for sid in subjects:
        folder = src / sid / EXPRESSION
        res = choose_views(folder, tpl, binding)
        if not res:
            print(f"{sid}: too few faces found")
            continue
        chosen[sid] = res
        a = res["angles"]
        print(f"{sid:>3}: front {res['views']['front']:2d} (yaw {a['front'][0]:+5.1f} pitch {a['front'][1]:+5.1f})   "
              f"left {res['views']['left']:2d} (yaw {a['left'][0]:+5.1f} pitch {a['left'][1]:+5.1f})   "
              f"right {res['views']['right']:2d} (yaw {a['right'][0]:+5.1f} pitch {a['right'][1]:+5.1f})   "
              f"turned {list(res['turns'].values())}, {res['agreeing_photos']} of {res['faces_found']} photos agree on the head pose "
              f"to {res['pose_disagreement_deg']:.1f} deg", flush=True)
        cache.write_text(json.dumps(chosen, indent=1))
        if args.sheet:
            cams = read_params(folder)
            tiles = []
            for key in ("left", "front", "right"):
                img, _, _, _ = load_view(folder, res["views"][key], dict(cams[res["views"][key]], turns=res["turns"][key]), max_side=640)
                tiles.append(Image.fromarray(img))
            sheet = Image.new("RGB", (sum(t.width for t in tiles), max(t.height for t in tiles)), (20, 20, 20))
            x = 0
            for t in tiles:
                sheet.paste(t, (x, 0))
                x += t.width
            sheet.save(out / f"{sid}_views.jpg", quality=88)


if __name__ == "__main__":
    main()
