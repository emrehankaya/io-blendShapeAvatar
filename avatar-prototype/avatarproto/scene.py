"""Turns a Template (plus a set of vertex positions) into renderable items."""
from __future__ import annotations

import numpy as np

from .render import DrawItem, load_image
from .template import Template

# Kept for the tools written against the first template.
SKIN_SUBSET = "Male_Head"
SCLERA = (0.93, 0.93, 0.93)
IRIS = (0.30, 0.22, 0.15)
PUPIL = (0.03, 0.03, 0.03)


def template_items(tpl: Template, points: np.ndarray | None = None,
                   textures: dict[str, np.ndarray] | None = None,
                   skip: tuple[str, ...] | None = None,
                   only: tuple[str, ...] | None = None,
                   iris: tuple[float, float, float] = IRIS) -> list[DrawItem]:
    """skip defaults to the template's hidden parts (alpha cards and helper shells)."""
    points = tpl.points if points is None else points
    skip = tpl.hidden if skip is None else skip
    normals = tpl.vertex_normals(points)
    textures = dict(textures or {})
    items = []
    painted = set()
    for group in tpl.eyes:       # eyeballs without a texture are painted by gaze angle
        wanted = [s for s in group if s not in skip and (only is None or s in only)]
        has_tex = any(s in textures or (s in tpl.base_color and tpl.base_color[s].exists()) for s in group)
        if wanted and not has_tex:
            items += _eyeball_items(points, normals, tpl, group, iris)
            painted |= set(group)
    for sid, name in enumerate(tpl.subset_names):
        if name in skip or name in painted or (only is not None and name not in only):
            continue
        sel = np.nonzero(tpl.tri_subset == sid)[0]
        tex = textures.get(name)
        if tex is None and name in tpl.base_color and tpl.base_color[name].exists():
            tex = load_image(tpl.base_color[name])
        items.append(DrawItem(
            positions=points[tpl.tris[sel]], normals=normals[tpl.tris[sel]],
            uvs=tpl.uv[tpl.tri_corners[sel]], tri_ids=sel.astype(np.float32),
            texture=tex, color=tpl.flat_colors.get(name, (0.7, 0.7, 0.7)),
        ))
    return items


def eyeball_bands(tpl: Template, points: np.ndarray, group: tuple[str, ...]):
    """Splits an eyeball's triangles into pupil, iris and sclera by the angle each makes
    with the gaze direction (the head faces -Y). Returns [(triangle indices, part name)]."""
    sel = np.concatenate([np.nonzero(tpl.tri_subset == tpl.subset_id(s))[0] for s in group])
    verts = points[np.unique(tpl.tris[sel])]
    centre = (verts.min(0) + verts.max(0)) / 2                      # the eyeball is a sphere
    cent = points[tpl.tris[sel]].mean(1) - centre
    ang = np.degrees(np.arccos(np.clip(-(cent / np.linalg.norm(cent, axis=1, keepdims=True))[:, 1], -1, 1)))
    # A 11.7 mm iris on a 12 mm eyeball spans about 28 degrees from the gaze axis.
    return [(sel[ang < 10], "pupil"), (sel[(ang >= 10) & (ang < 28)], "iris"), (sel[ang >= 28], "sclera")]


def _eyeball_items(points, normals, tpl: Template, group: tuple[str, ...],
                   iris=IRIS) -> list[DrawItem]:
    colors = {"pupil": PUPIL, "iris": iris, "sclera": SCLERA}
    return [DrawItem(points[tpl.tris[s]], normals[tpl.tris[s]], tpl.uv[tpl.tri_corners[s]],
                     s.astype(np.float32), color=colors[part])
            for s, part in eyeball_bands(tpl, points, group) if len(s)]


def head_center(tpl: Template, points: np.ndarray | None = None) -> np.ndarray:
    """A stable look-at point in the middle of the face."""
    pts = tpl.points if points is None else points
    p = pts[tpl.subset_vertices(tpl.skin)]
    lo, hi = p.min(0), p.max(0)
    c = (lo + hi) / 2
    if tpl.name == "male_base":
        c[2] = lo[2] + 0.62 * (hi[2] - lo[2])
    else:                       # between the eyes, a little below them
        eyes = np.mean([pts[tpl.subset_vertices(g[0])].mean(0) for g in tpl.eyes], axis=0)
        c = np.array([eyes[0], c[1], eyes[2] - 0.03])
    return c
