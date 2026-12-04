"""The templates the prototype knows about, by name."""
from __future__ import annotations

from functools import lru_cache
from pathlib import Path

from .template import Template, load_ict_template, load_template

ASSETS = Path(__file__).resolve().parent.parent / "assets"
DEFAULT = "ict"


@lru_cache(maxsize=None)
def get_template(name: str = DEFAULT) -> Template:
    if name == "ict":
        return load_ict_template(ASSETS / "template_ict" / "template.npz")
    if name == "male_base":
        return load_template(ASSETS / "template" / "Male_Base.usdc")
    raise ValueError(f"unknown template {name!r}")


def binding_cache(name: str) -> Path:
    return ASSETS / ("template_ict" if name == "ict" else "template") / "binding.npz"


def openness_cache(name: str) -> Path:
    return ASSETS / ("template_ict" if name == "ict" else "template") / "openness.npy"


OPEN_ENOUGH = 0.5     # seen from at least half of the viewing directions: a camera or depth sensor can measure it


@lru_cache(maxsize=None)
def measurable(name: str):
    """(N,) bool: template vertices a camera can actually measure (not inside nostrils, behind lips, ...)."""
    from .visibility import load_or_build_openness
    return load_or_build_openness(get_template(name), openness_cache(name)) >= OPEN_ENOUGH


@lru_cache(maxsize=None)
def depth_trust(name: str):
    """(N,) 0..1: how much measured depth may move each vertex in the free surface step.

    Skin on the rim of a nostril or along the lip line is seen from some directions only and at
    a glancing angle; a depth sensor returns holes and mixed pixels there. Full trust needs the
    vertex to be visible from most directions."""
    import numpy as np
    from .visibility import load_or_build_openness
    o = load_or_build_openness(get_template(name), openness_cache(name))
    return np.clip((o - OPEN_ENOUGH) / 0.35, 0.0, 1.0)
