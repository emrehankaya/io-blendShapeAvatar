"""Per-pixel surface normals of a face photo, from Microsoft's DAViD model (MIT).

The network is human-centric and works on a 512 x 512 crop, so the photo is
cropped around the face first. Output normals are returned in the photo
camera's axes: x right, y down, z away from the camera (a surface facing the
camera has negative z).
"""
from __future__ import annotations

from pathlib import Path

import cv2
import numpy as np

from .landmarks import FaceObservation, detect_face

MODEL = Path(__file__).resolve().parent.parent / "assets" / "models" / "david_normal_vitb16_384.onnx"
SIZE = 512
# The model's own axes relative to ours; found by scoring against renders with known normals
# (tools/eval_normals.py --source david prints the angular error).
MODEL_TO_CAMERA = np.diag([1.0, -1.0, -1.0])

_session = None


def _run(crop_rgb: np.ndarray) -> np.ndarray:
    global _session
    if _session is None:
        import onnxruntime as ort
        _session = ort.InferenceSession(str(MODEL), providers=["CPUExecutionProvider"])
    x = cv2.resize(crop_rgb, (SIZE, SIZE), interpolation=cv2.INTER_LINEAR)[..., ::-1].astype(np.float32) / 255.0   # BGR, 0..1
    out = _session.run(None, {_session.get_inputs()[0].name: np.transpose(x, (2, 0, 1))[None]})[0][0]
    return np.transpose(out, (1, 2, 0))


def estimate_normals(image: np.ndarray, obs: FaceObservation | None = None, margin: float = 2.2,
                     raw: bool = False):
    """image: (H,W,3) uint8 RGB. Returns (normals (H,W,3) float64, mask (H,W) float32).

    The mask is 1 where the crop covered the image and the network gave a usable vector.
    With raw=True the model's own axes are kept (used once, to calibrate MODEL_TO_CAMERA).
    """
    if obs is None:
        obs = detect_face(image)
        if obs is None:
            raise ValueError("no face found")
    h, w = image.shape[:2]
    lo, hi = obs.points.min(0), obs.points.max(0)
    centre, side = (lo + hi) / 2, margin * float((hi - lo).max())
    x0, y0 = int(round(centre[0] - side / 2)), int(round(centre[1] - side / 2))
    side = int(round(side))
    pad = max(0, -x0, -y0, x0 + side - w, y0 + side - h)
    padded = cv2.copyMakeBorder(image, pad, pad, pad, pad, cv2.BORDER_REPLICATE) if pad else image
    crop = padded[y0 + pad:y0 + pad + side, x0 + pad:x0 + pad + side]
    pred = cv2.resize(_run(crop), (side, side), interpolation=cv2.INTER_CUBIC).astype(np.float64)

    normals = np.zeros((h, w, 3))
    mask = np.zeros((h, w), np.float32)
    ys, ye, xs, xe = max(y0, 0), min(y0 + side, h), max(x0, 0), min(x0 + side, w)
    normals[ys:ye, xs:xe] = pred[ys - y0:ye - y0, xs - x0:xe - x0]
    length = np.linalg.norm(normals, axis=2)
    mask[ys:ye, xs:xe] = 1.0
    mask *= (length > 0.5).astype(np.float32)
    normals /= np.maximum(length, 1e-8)[..., None]
    if not raw:
        normals = normals @ MODEL_TO_CAMERA.T
    return normals, mask
