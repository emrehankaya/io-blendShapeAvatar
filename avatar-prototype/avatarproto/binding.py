"""One-time step: find where each MediaPipe landmark sits on the template surface.

The template is rendered from several known cameras and MediaPipe is run on
every render. Each landmark is triangulated from those detections and attached
to the closest point of the skin (triangle + barycentric weights). Landmarks
MediaPipe does not place consistently across views are dropped. The result is
cached; it only changes when the template changes.
"""
from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path

import numpy as np

from .landmarks import IRIS, detect_face
from .render import orbit_camera, render
from .scene import head_center, template_items
from .template import Template

# Known cameras the template is photographed from: (yaw, pitch) in degrees.
VIEWS = [(0, 0), (0, 12), (0, -12), (18, 0), (-18, 0), (36, 4), (-36, 4), (36, -8), (-36, -8)]


@dataclass
class Binding:
    tri: np.ndarray      # (478,) triangle index into Template.tris
    bary: np.ndarray     # (478,3) barycentric weights
    valid: np.ndarray    # (478,) bool: landmark lies on the skin and can drive the fit

    def positions(self, tpl: Template, points: np.ndarray | None = None) -> np.ndarray:
        p = tpl.points if points is None else points
        return np.einsum("lk,lkd->ld", self.bary, p[tpl.tris[self.tri]])

    def normals(self, tpl: Template, points: np.ndarray | None = None) -> np.ndarray:
        n = tpl.vertex_normals(points)
        v = np.einsum("lk,lkd->ld", self.bary, n[tpl.tris[self.tri]])
        return v / np.maximum(np.linalg.norm(v, axis=1, keepdims=True), 1e-12)


def _closest_on_triangles(p: np.ndarray, tri: np.ndarray):
    """For each point, the nearest of the given triangles (T,3,3): index, barycentric weights, distance."""
    a, b, c = tri[:, 0], tri[:, 1], tri[:, 2]
    v0, v1 = b - a, c - a
    d00, d01, d11 = (v0 * v0).sum(1), (v0 * v1).sum(1), (v1 * v1).sum(1)
    den = np.maximum(d00 * d11 - d01 * d01, 1e-20)
    idx = np.zeros(len(p), dtype=np.int64)
    bary = np.zeros((len(p), 3))
    dist = np.zeros(len(p))
    for i, q in enumerate(p):
        v2 = q - a
        d20, d21 = (v2 * v0).sum(1), (v2 * v1).sum(1)
        v = (d11 * d20 - d01 * d21) / den
        w = (d00 * d21 - d01 * d20) / den
        bc = np.clip(np.stack([1 - v - w, v, w], axis=1), 0.0, None)
        bc /= bc.sum(1, keepdims=True)
        d = np.linalg.norm(np.einsum("tk,tkd->td", bc, tri) - q, axis=1)
        j = int(np.argmin(d))
        idx[i], bary[i], dist[i] = j, bc[j], d[j]
    return idx, bary, dist


def build_binding(tpl: Template, size: int = 1280, max_px: float = 12.0, max_gap: float = 0.004) -> Binding:
    """Triangulate every landmark from several renders with known cameras, then
    attach it to the closest point of the skin surface."""
    center = head_center(tpl)
    cams, obs = [], []
    for yaw, pitch in VIEWS:
        cam = orbit_camera(center, yaw, pitch, distance=0.7, fov_y_deg=22, width=size, height=size)
        o = detect_face(render(template_items(tpl), cam).color)
        if o is None:
            raise RuntimeError(f"MediaPipe found no face in the template render (yaw {yaw}, pitch {pitch})")
        cams.append(cam)
        obs.append(o.points)
    obs = np.stack(obs)                                       # (V,478,2)
    n_lm = obs.shape[1]

    skin_tris = np.nonzero(tpl.tri_subset == tpl.subset_id(tpl.skin))[0]
    tri_pts = tpl.points[tpl.tris[skin_tris]]
    normals = tpl.vertex_normals()

    def rows(cam, uv):
        """Two linear equations per landmark: a . [X, 1] = 0 (in pixels at unit depth)."""
        M = cam.proj @ cam.view
        nx = uv[:, 0] / cam.width * 2 - 1
        ny = 1 - uv[:, 1] / cam.height * 2
        return np.stack([nx[:, None] * M[3] - M[0], ny[:, None] * M[3] - M[1]], axis=1)   # (L,2,4)

    A = np.stack([rows(c, o) for c, o in zip(cams, obs)])     # (V,L,2,4)
    w = np.ones((len(cams), n_lm))
    X = np.zeros((n_lm, 3))
    for _ in range(4):
        lhs = np.einsum("vl,vlra,vlrb->lab", w, A[..., :3], A[..., :3])
        rhs = -np.einsum("vl,vlra,vlr->la", w, A[..., :3], A[..., 3])
        X = np.linalg.solve(lhs + 1e-12 * np.eye(3), rhs[..., None])[..., 0]
        idx, bary, gap = _closest_on_triangles(X, tri_pts)
        n = np.einsum("lk,lkd->ld", bary, normals[tpl.tris[skin_tris[idx]]])
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
        err = np.zeros_like(w)
        for v, cam in enumerate(cams):
            uv, _ = cam.project(X)
            err[v] = np.linalg.norm(uv - obs[v], axis=1)
            facing = np.clip((n * cam.view_dirs(X)).sum(1), 0.0, 1.0)
            w[v] = facing ** 2 / (1.0 + (err[v] / 6.0) ** 2)   # facing views count, outliers do not
    seen = w > 0.3
    rms = np.sqrt((np.where(seen, err, 0.0) ** 2).sum(0) / np.maximum(seen.sum(0), 1))
    valid = (seen.sum(0) >= 2) & (rms < max_px) & (gap < max_gap)
    valid[IRIS] = False
    return Binding(skin_tris[idx], bary, valid)


def load_or_build_binding(tpl: Template, cache: str | Path) -> Binding:
    cache = Path(cache)
    if cache.exists():
        d = np.load(cache)
        return Binding(d["tri"], d["bary"], d["valid"])
    b = build_binding(tpl)
    cache.parent.mkdir(parents=True, exist_ok=True)
    np.savez(cache, tri=b.tri, bary=b.bary, valid=b.valid)
    return b
