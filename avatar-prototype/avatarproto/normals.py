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


def normals_from_depth(depth: np.ndarray, depth_K: np.ndarray, image_shape: tuple[int, int], K: np.ndarray,
                       smooth_mm: float = 2.5, max_slant_deg: float = 75.0):
    """Surface normals worked out from a measured depth map instead of predicted from the photo.

    depth: (Hd,Wd) metres along the optical axis, NaN where nothing was measured, with intrinsics
    depth_K. Returns what estimate_normals returns, on the photo's own grid (image_shape = (H,W),
    intrinsics K): normals (H,W,3) in the camera's axes (x right, y down, z away from the camera)
    and a mask (H,W) that is 1 where a normal could be worked out.

    A depth sensor's noise (about a millimetre) is as large as the spacing of its pixels on a face,
    so the slope between neighbouring pixels says nothing. The depth is first averaged over
    `smooth_mm` millimetres on the face (only over pixels that were measured), then the surface's
    two tangents are taken from neighbouring points and crossed. Normals at depth edges and on
    surfaces seen at more than `max_slant_deg` from the front are left out.
    """
    valid = np.isfinite(depth) & (depth > 0)
    if valid.sum() < 100:
        h, w = image_shape
        return np.zeros((h, w, 3), np.float32), np.zeros((h, w), np.float32)
    z = np.where(valid, depth, 0.0).astype(np.float64)
    weight = valid.astype(np.float64)
    pixel_mm = float(np.median(depth[valid])) / float(depth_K[0, 0]) * 1000.0        # size of a depth pixel on the face
    sigma = max(smooth_mm / pixel_mm, 0.8)
    blurred_weight = cv2.GaussianBlur(weight, (0, 0), sigma)
    z = cv2.GaussianBlur(z, (0, 0), sigma) / np.maximum(blurred_weight, 1e-6)
    measured = valid & (blurred_weight > 0.9)                 # away from holes and from the outline of the head
    hd, wd = depth.shape
    u, v = np.meshgrid(np.arange(wd, dtype=np.float64), np.arange(hd, dtype=np.float64))
    points = np.stack([(u - depth_K[0, 2]) / depth_K[0, 0] * z, (v - depth_K[1, 2]) / depth_K[1, 1] * z, z], axis=2)
    along_v, along_u = np.gradient(points, axis=(0, 1))
    normal = -np.cross(along_u, along_v)                      # towards the camera: z negative
    length = np.linalg.norm(normal, axis=2)
    normal /= np.maximum(length, 1e-12)[..., None]
    ok = measured & (length > 0) & (-normal[..., 2] > np.cos(np.radians(max_slant_deg)))
    ok &= cv2.erode(measured.astype(np.uint8), np.ones((3, 3), np.uint8)).astype(bool)

    # Onto the photo's grid: a photo pixel looks along the same ray as the depth pixel found with both intrinsics.
    h, w = image_shape
    px, py = np.meshgrid(np.arange(w, dtype=np.float32), np.arange(h, dtype=np.float32))
    map_x = ((px - K[0, 2]) / K[0, 0] * depth_K[0, 0] + depth_K[0, 2]).astype(np.float32)
    map_y = ((py - K[1, 2]) / K[1, 1] * depth_K[1, 1] + depth_K[1, 2]).astype(np.float32)
    out = cv2.remap(np.where(ok[..., None], normal, 0.0).astype(np.float32), map_x, map_y, cv2.INTER_LINEAR, borderValue=0)
    mask = cv2.remap(ok.astype(np.float32), map_x, map_y, cv2.INTER_LINEAR, borderValue=0)
    mask = (mask > 0.999).astype(np.float32)
    out /= np.maximum(np.linalg.norm(out, axis=2), 1e-8)[..., None]
    return out * mask[..., None], mask
