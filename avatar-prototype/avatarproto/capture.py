"""Reads a capture session written by the iPhone app (ios-capture/): photos with TrueDepth depth maps.

Each shot is three files: NN_label.jpg, NN_label.depth (raw Float32 metres) and
NN_label.json (sizes and camera intrinsics). Photo and depth are stored in the
sensor's own orientation, so the first job here is to turn both upright, by the
same quarter turns, and to turn the intrinsics with them.
"""
from __future__ import annotations

import json
from dataclasses import dataclass
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

from .landmarks import FaceObservation, detect_face


MAX_DEPTH_M = 5.0
# EXIF orientation -> quarter turns counter-clockwise (np.rot90) that make the image upright.
EXIF_TURNS = {1: 0, 3: 2, 6: 3, 8: 1}


@dataclass
class Shot:
    name: str
    label: str
    image: np.ndarray            # (H,W,3) uint8, upright
    K: np.ndarray                # (3,3) intrinsics of `image`
    depth: np.ndarray | None     # (Hd,Wd) float32 metres, NaN where not measured, upright
    depth_K: np.ndarray | None   # (3,3) intrinsics of `depth`
    obs: FaceObservation
    info: dict

    @property
    def fov_y_deg(self) -> float:
        return float(np.degrees(2 * np.arctan(self.image.shape[0] / 2 / self.K[1, 1])))


def _rot90_K(K: np.ndarray, w: int, h: int) -> tuple[np.ndarray, int, int]:
    """Intrinsics after np.rot90 (one quarter turn counter-clockwise) of a w x h image."""
    out = np.array([[K[1, 1], 0.0, K[1, 2]], [0.0, K[0, 0], w - K[0, 2]], [0.0, 0.0, 1.0]])
    return out, h, w


def _upright_turns(image: np.ndarray) -> tuple[int, FaceObservation] | None:
    """How many quarter turns make the face upright (eyes level, above the mouth)."""
    best = None
    for k in range(4):
        rotated = np.ascontiguousarray(np.rot90(image, k))
        obs = detect_face(rotated)
        if obs is None:
            continue
        p = obs.points
        eye_l, eye_r, mouth = p[[33, 133]].mean(0), p[[362, 263]].mean(0), p[[13, 14]].mean(0)
        eyes = eye_r - eye_l
        upright = mouth[1] - (eye_l[1] + eye_r[1]) / 2          # > 0 when the mouth is below the eyes
        score = upright / (np.linalg.norm(eyes) + 1e-6) - abs(eyes[1]) / (abs(eyes[0]) + 1e-6)
        if eyes[0] > 0 and upright > 0 and (best is None or score > best[0]):
            best = (score, k, obs)
    return None if best is None else (best[1], best[2])


def load_capture(folder: str | Path, max_side: int = 1600) -> list[Shot]:
    folder = Path(folder)
    shots = []
    for meta in sorted(folder.glob("*.json")):
        info = json.loads(meta.read_text())
        if "image" not in info or "intrinsics" not in info:
            continue
        raw = np.asarray(Image.open(folder / info["image"]).convert("RGB"))     # pixel data as stored, no EXIF turn
        h, w = raw.shape[:2]
        fx, fy, cx, cy = info["intrinsics"]
        ref_w = info["referenceWidth"] or w
        K = np.array([[fx, 0, cx], [0, fy, cy], [0, 0, 1.0]])
        K[:2] *= w / ref_w
        depth, depth_K, dw, dh = None, None, info.get("depthWidth", 0), info.get("depthHeight", 0)
        if info.get("depth") and dw and dh:
            depth = np.fromfile(folder / info["depth"], dtype="<f4").reshape(dh, dw).astype(np.float32)
            # Unmeasured pixels come as NaN, zero or a huge sentinel value (about 10 km).
            depth[~np.isfinite(depth) | (depth <= 0) | (depth > MAX_DEPTH_M)] = np.nan
            depth_K = np.array([[fx, 0, cx], [0, fy, cy], [0, 0, 1.0]])
            depth_K[:2] *= dw / ref_w

        # The camera tags how the stored pixels must be turned to stand upright; trust that.
        # Only untagged files fall back to trying all four orientations with the face detector,
        # which is less reliable: it sometimes "finds" a face in an upside-down picture.
        turns = EXIF_TURNS.get(int(info.get("exifOrientation", 1)))
        if turns is None or int(info.get("exifOrientation", 1)) == 1:
            small = cv2.resize(raw, (w * 800 // max(w, h), h * 800 // max(w, h)), interpolation=cv2.INTER_AREA)
            found = _upright_turns(small)
            if found is None:
                raise ValueError(f"{info['image']}: no upright face found in any orientation")
            turns = found[0]
        for _ in range(turns):
            raw = np.rot90(raw)
            K, w, h = _rot90_K(K, w, h)
            if depth is not None:
                depth = np.rot90(depth)
                depth_K, dw, dh = _rot90_K(depth_K, dw, dh)
        image = np.ascontiguousarray(raw)
        if max(image.shape[:2]) > max_side:
            scale = max_side / max(image.shape[:2])
            image = cv2.resize(image, (round(w * scale), round(h * scale)), interpolation=cv2.INTER_AREA)
            K = K.copy()
            K[:2] *= scale
        obs = detect_face(image)
        if obs is None:
            raise ValueError(f"{info['image']}: no face found")
        info["quarter_turns_applied"] = turns
        shots.append(Shot(meta.stem, info.get("label", ""), image, K,
                          None if depth is None else np.ascontiguousarray(depth), depth_K, obs, info))
    if not shots:
        raise ValueError(f"no shots found in {folder}")
    return shots


def depth_overlay(shot: Shot) -> np.ndarray:
    """The photo with its depth map drawn over it in colour: a check that the two line up."""
    img = shot.image.astype(np.float32)
    if shot.depth is None:
        return shot.image
    h, w = img.shape[:2]
    # Where each photo pixel falls in the depth map, through the two sets of intrinsics.
    u = (np.arange(w) + 0.5 - shot.K[0, 2]) / shot.K[0, 0] * shot.depth_K[0, 0] + shot.depth_K[0, 2] - 0.5
    v = (np.arange(h) + 0.5 - shot.K[1, 2]) / shot.K[1, 1] * shot.depth_K[1, 1] + shot.depth_K[1, 2] - 0.5
    d = cv2.remap(shot.depth, np.tile(u.astype(np.float32), (h, 1)), np.tile(v.astype(np.float32)[:, None], (1, w)),
                  cv2.INTER_NEAREST, borderValue=float("nan"))
    ok = np.isfinite(d)
    if not ok.any():
        return shot.image
    near = np.nanpercentile(d, 2)
    t = np.clip((d - near) / 0.15, 0, 1)                    # the nearest 15 cm: the face
    color = cv2.applyColorMap((255 * (1 - np.nan_to_num(t, nan=1.0))).astype(np.uint8), cv2.COLORMAP_TURBO)[..., ::-1]
    face = ok & (d < near + 0.15)
    out = img.copy()
    out[face] = 0.5 * img[face] + 0.5 * color[face]
    return out.astype(np.uint8)
