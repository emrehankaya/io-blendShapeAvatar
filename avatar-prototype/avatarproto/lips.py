"""Lip measurements on a rigged head, and the M/B/P closure layer.

Everything here is linear in the blendshape weights, so it is cheap enough to
run per frame on a phone and needs nothing but the rig's own deltas.
"""
from __future__ import annotations

import numpy as np

from .template import Template

# Shapes that pull the lips apart; they are faded out while the lips must be shut.
OPENERS = ("mouthFunnel", "mouthLowerDownLeft", "mouthLowerDownRight", "mouthUpperUpLeft", "mouthUpperUpRight",
           "mouthShrugUpper")


class LipGauge:
    """Vertical opening between the inner lips at the midline, in millimetres (0 = neutral)."""

    def __init__(self, tpl: Template, points: np.ndarray, offsets: np.ndarray):
        self.names = tpl.blend_names
        skin = tpl.subset_vertices(tpl.skin)
        travel = np.linalg.norm(offsets[self.names.index("jawOpen")], axis=1)
        mid = skin[np.abs(points[skin, 0]) < 0.003]
        front = mid[points[mid, 1] < np.percentile(points[skin, 1], 25)]
        lower = front[travel[front] > 0.6 * travel[front].max()]      # rides the jaw
        upper = front[travel[front] < 0.08 * travel[front].max()]     # does not
        d = np.linalg.norm(points[lower][:, None] - points[upper][None], axis=2)
        li, ui = np.unravel_index(d.argmin(), d.shape)
        # Vertical distance between the inner lips in the neutral pose, in mm.
        self.neutral_gap = float(points[upper[ui], 2] - points[lower[li], 2]) * 1000.0
        # mm of opening per unit weight of every blendshape
        self.per_shape = (offsets[:, upper[ui], 2] - offsets[:, lower[li], 2]).astype(np.float64) * 1000.0

    def opening(self, names: list[str], scores: np.ndarray) -> np.ndarray:
        cols = [self.names.index(n) if n in self.names else -1 for n in names]
        g = np.array([self.per_shape[c] if c >= 0 else 0.0 for c in cols])
        return np.asarray(scores) @ g

    def seal_ratio(self) -> float:
        """How much mouthClose cancels one unit of jawOpen on this rig."""
        return float(self.per_shape[self.names.index("jawOpen")] / -self.per_shape[self.names.index("mouthClose")])


def close_neutral_lips(tpl: Template, points: np.ndarray, offsets: np.ndarray, target_mm: float = -0.2):
    """Seals the lips of the neutral pose if the template leaves them slightly apart.

    The photos show a closed mouth, so a gap would expose the teeth through the
    baked lip texture. A small dose of the rig's own mouthClose shape is folded
    into the neutral; the blendshape deltas are unchanged. Returns (points, dose).
    """
    gauge = LipGauge(tpl, points, offsets)
    if "mouthClose" not in gauge.names or gauge.neutral_gap <= 0.1:
        return points, 0.0
    b = gauge.names.index("mouthClose")
    dose = (gauge.neutral_gap - target_mm) / -gauge.per_shape[b]
    return points + dose * offsets[b].astype(np.float64), float(dose)


def rig_settings(tpl: Template, points: np.ndarray, offsets: np.ndarray) -> dict:
    """The two numbers playback needs to know about one particular avatar.

    Measured from the avatar's own blendshapes when it is created, so nothing has
    to be tuned by hand per person: avatars differ in how far their jawOpen shape
    moves the lips, and in how much mouthClose it takes to shut them again.
    """
    gauge = LipGauge(tpl, points, offsets)
    return {"jaw_open_mm_per_unit": round(float(gauge.per_shape[gauge.names.index("jawOpen")]), 3),
            "mouth_close_seal_ratio": round(gauge.seal_ratio(), 4)}


def jaw_gain(settings: dict, opening_mm: float = 10.0) -> float:
    """Multiplier for the model's jawOpen so that an output of 0.1 opens this avatar's
    lips by `opening_mm` millimetres. The target is in millimetres, so every avatar
    opens its mouth equally wide for the same sound, whatever its rig."""
    return opening_mm / (0.1 * settings["jaw_open_mm_per_unit"])


def closure_envelope(n_frames: int, fps: float, closures: list[dict], attack: float = 0.07,
                     release: float = 0.05) -> np.ndarray:
    """Per-frame 0..1: how firmly the lips must be shut. 1 inside every closure interval,
    easing in over `attack` seconds before it and out over `release` seconds after."""
    t = (np.arange(n_frames) + 0.5) / fps
    env = np.zeros(n_frames)
    for c in closures:
        t0, t1 = c["t0"], c["t1"]
        up = np.clip((t - (t0 - attack)) / attack, 0, 1)
        down = np.clip(((t1 + release) - t) / release, 0, 1)
        e = np.minimum(up, down)
        e = e * e * (3 - 2 * e)                              # smoothstep
        mid = min(max(int((t0 + t1) / 2 * fps), 0), n_frames - 1)
        e[mid] = 1.0                                         # at least one frame fully shut
        env = np.maximum(env, e)
    return env


def apply_closures(names: list[str], scores: np.ndarray, env: np.ndarray, seal_ratio: float,
                   jaw_lift: float = 0.5) -> np.ndarray:
    """The closure layer: sits on top of the lip-sync weights and wins where env > 0."""
    out = np.array(scores, dtype=np.float64)
    idx = {n: i for i, n in enumerate(names)}
    for n in OPENERS:
        if n in idx:
            out[:, idx[n]] *= 1 - env
    jaw = out[:, idx["jawOpen"]] * (1 - jaw_lift * env)       # the jaw comes up part of the way...
    out[:, idx["jawOpen"]] = jaw
    if "mouthClose" in idx:                                   # ...and the lips cover the rest
        out[:, idx["mouthClose"]] = np.maximum(out[:, idx["mouthClose"]], env * seal_ratio * jaw)
    for n in ("mouthPressLeft", "mouthPressRight"):
        if n in idx:
            out[:, idx[n]] = np.maximum(out[:, idx[n]], 0.2 * env)
    return out
