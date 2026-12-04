"""Automatic checks run on every generated avatar (a first cut of the plan's rig check).

Covers: all 52 ARKit names present, no NaN/inf, and every blendshape travelling
about as far as it does on the template. It does not yet measure contacts
(eyelids meeting, lips sealing); those are only checked by eye on the pose sheet.
"""
from __future__ import annotations

import numpy as np

from .template import Template

ARKIT_52 = [
    "eyeBlinkLeft", "eyeLookDownLeft", "eyeLookInLeft", "eyeLookOutLeft", "eyeLookUpLeft", "eyeSquintLeft",
    "eyeWideLeft", "eyeBlinkRight", "eyeLookDownRight", "eyeLookInRight", "eyeLookOutRight", "eyeLookUpRight",
    "eyeSquintRight", "eyeWideRight", "jawForward", "jawLeft", "jawRight", "jawOpen", "mouthClose", "mouthFunnel",
    "mouthPucker", "mouthLeft", "mouthRight", "mouthSmileLeft", "mouthSmileRight", "mouthFrownLeft",
    "mouthFrownRight", "mouthDimpleLeft", "mouthDimpleRight", "mouthStretchLeft", "mouthStretchRight",
    "mouthRollLower", "mouthRollUpper", "mouthShrugLower", "mouthShrugUpper", "mouthPressLeft", "mouthPressRight",
    "mouthLowerDownLeft", "mouthLowerDownRight", "mouthUpperUpLeft", "mouthUpperUpRight", "browDownLeft",
    "browDownRight", "browInnerUp", "browOuterUpLeft", "browOuterUpRight", "cheekPuff", "cheekSquintLeft",
    "cheekSquintRight", "noseSneerLeft", "noseSneerRight", "tongueOut",
]

def rig_check(tpl: Template, points: np.ndarray, offsets: np.ndarray) -> dict:
    """Returns {"passed": bool, "failures": [...], plus the measured values}."""
    failures = []
    missing = [n for n in ARKIT_52 if n not in tpl.blend_names and n not in tpl.known_missing]
    if missing:
        failures.append(f"missing blendshapes: {missing}")
    if not (np.isfinite(points).all() and np.isfinite(offsets).all()):
        failures.append("non-finite vertex data")

    # Each shape should move about as far as it does on the template.
    ref = np.linalg.norm(tpl.blend_offsets, axis=2).max(1)
    new = np.linalg.norm(offsets, axis=2).max(1)
    ratio = new / np.maximum(ref, 1e-9)
    odd = [f"{tpl.blend_names[i]} x{ratio[i]:.2f}" for i in np.nonzero((ref > 1e-6) & ((ratio < 0.6) | (ratio > 1.6)))[0]]
    if odd:
        failures.append(f"blendshape travel far from the template's: {odd}")

    report = {"blendshapes": len(tpl.blend_names), "travel_ratio_min_max": [round(float(ratio[ref > 1e-6].min()), 2),
                                                                             round(float(ratio[ref > 1e-6].max()), 2)]}
    if tpl.known_missing:       # shapes this template never had; listed, not counted as a failed avatar
        report["template_lacks"] = list(tpl.known_missing)
    report.update({"passed": not failures, "failures": failures})
    return report
