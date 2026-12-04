"""Which parts of the template's skin can be seen from outside, and from how many directions.

The skin mesh continues into the nostrils, behind the lips and around the eye sockets.
A camera or depth sensor never measures those surfaces: along the same pixel ray it sees
the rim in front of them. Vertices in there must not be compared with measured depth (they
would be pulled out towards the rim and drag their neighbours along), and a scan has no
surface to score them against. This is a property of the template, computed once.
"""
from __future__ import annotations

from pathlib import Path

import numpy as np

from .render import orbit_camera, render
from .scene import head_center, template_items
from .template import Template

YAWS = (-50, -25, 0, 25, 50)
PITCHES = (-25, -10, 0, 10)       # negative = from below, so the underside of the nose counts as seen


def openness(tpl: Template, size: int = 2048) -> np.ndarray:
    """(N,) share of the viewing directions from which each vertex is visible (0 = never)."""
    count = np.zeros(len(tpl.points))
    center = head_center(tpl)
    parts = (tpl.skin, *tpl.skin_extra, *[s for group in tpl.eyes for s in group])
    for yaw in YAWS:
        for pitch in PITCHES:
            cam = orbit_camera(center, yaw, pitch, distance=0.7, fov_y_deg=22, width=size, height=size)
            ids = render(template_items(tpl, only=parts), cam).tri_id
            ids = np.unique(ids[(ids >= 0) & (ids < len(tpl.tris))])
            seen = np.zeros(len(tpl.points), dtype=bool)
            seen[np.unique(tpl.tris[ids])] = True
            count += seen
    return count / (len(YAWS) * len(PITCHES))


def load_or_build_openness(tpl: Template, cache: str | Path) -> np.ndarray:
    cache = Path(cache)
    if cache.exists():
        return np.load(cache)
    value = openness(tpl)
    cache.parent.mkdir(parents=True, exist_ok=True)
    np.save(cache, value)
    return value
