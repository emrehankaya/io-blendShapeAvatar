"""MediaPipe wrappers: 478 face landmarks and a skin mask per image."""
from __future__ import annotations

import threading
from dataclasses import dataclass
from pathlib import Path

import mediapipe as mp
import numpy as np
from mediapipe.tasks.python import BaseOptions, vision

MODELS = Path(__file__).resolve().parent.parent / "assets" / "models"

# Landmarks that do not sit on a fixed point of the skin surface.
IRIS = np.arange(468, 478)


@dataclass
class FaceObservation:
    points: np.ndarray               # (478,2) pixel coordinates, u right / v down
    depth: np.ndarray                # (478,) MediaPipe's relative z, in pixels of image width
    blendshapes: dict[str, float]    # MediaPipe expression scores (to check for a neutral face)
    width: int
    height: int


_models = threading.local()          # one of each model per thread: they take one picture at a time


def detect_face(image: np.ndarray) -> FaceObservation | None:
    """image: (H,W,3) uint8 RGB. Returns None when no face is found."""
    if getattr(_models, "landmarker", None) is None:
        _models.landmarker = vision.FaceLandmarker.create_from_options(vision.FaceLandmarkerOptions(
            base_options=BaseOptions(model_asset_path=str(MODELS / "face_landmarker.task")),
            num_faces=1, output_face_blendshapes=True,
            min_face_detection_confidence=0.3, min_face_presence_confidence=0.3,
        ))
    h, w = image.shape[:2]
    res = _models.landmarker.detect(mp.Image(image_format=mp.ImageFormat.SRGB, data=np.ascontiguousarray(image)))
    if not res.face_landmarks:
        return None
    lm = res.face_landmarks[0]
    pts = np.array([[p.x * w, p.y * h] for p in lm])
    depth = np.array([p.z * w for p in lm])
    scores = {c.category_name: c.score for c in res.face_blendshapes[0]} if res.face_blendshapes else {}
    return FaceObservation(pts, depth, scores, w, h)


def skin_mask(image: np.ndarray) -> np.ndarray:
    """(H,W) float32 in [0,1]: probability that a pixel is facial skin (not hair, clothes, background)."""
    return face_masks(image)[0]


def face_masks(image: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Two (H,W) float32 maps in [0,1]: the probability that a pixel is facial skin, and that it is hair of the
    head (the model's hair class does not mark a beard or the brows)."""
    skin, hair = class_masks(image, (3, 1))
    return skin, hair


def class_masks(image: np.ndarray, kinds: tuple[int, ...]) -> list[np.ndarray]:
    """(H,W) float32 maps in [0,1], one per class asked for: 0 background, 1 hair, 2 body skin (the neck, among
    others), 3 face skin, 4 clothes, 5 others."""
    if getattr(_models, "segmenter", None) is None:
        _models.segmenter = vision.ImageSegmenter.create_from_options(vision.ImageSegmenterOptions(
            base_options=BaseOptions(model_asset_path=str(MODELS / "selfie_multiclass.tflite")),
            output_confidence_masks=True, output_category_mask=False,
        ))
    res = _models.segmenter.segment(mp.Image(image_format=mp.ImageFormat.SRGB, data=np.ascontiguousarray(image)))
    import cv2
    maps = []
    for kind in kinds:
        m = np.squeeze(np.asarray(res.confidence_masks[kind].numpy_view(), dtype=np.float32)).copy()
        if m.shape != image.shape[:2]:
            m = cv2.resize(m, (image.shape[1], image.shape[0]), interpolation=cv2.INTER_LINEAR)
        maps.append(m)
    return maps
