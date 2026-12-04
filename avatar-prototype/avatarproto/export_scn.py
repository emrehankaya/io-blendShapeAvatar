"""Writes an avatar as plain arrays and has SceneKit build the scene from them.

This is the shape the phone needs: no USD and no fixed asset, just vertex
positions, normals, texture coordinates, triangle indices per material, the
blendshape deltas and a few images. tools/build_scn.swift turns the folder
into a .scn with an SCNMorpher; an app would do the same in memory.

Layout of <out_dir>/<name>_data/:
    avatar.json      parts (name, index range, texture or colour), blendshape names, camera hint
    positions.f32    vertexCount x 3   (metres, Y up, facing +Z: SceneKit's convention)
    normals.f32      vertexCount x 3   (smooth per-vertex normals)
    uvs.f32          vertexCount x 2   (origin top-left)
    indices.u32      triangles, concatenated in part order
    deltas.f32       blendshapeCount x vertexCount x 3
    ao.u8            vertexCount, baked ambient occlusion (0 = fully hidden, 255 = open)
    *.png            textures
"""
from __future__ import annotations

import json
import shutil
import subprocess
from pathlib import Path

import numpy as np
from PIL import Image

from .render import Camera, look_at, render
from .scene import PUPIL, SCLERA, eyeball_bands, head_center, template_items
from .template import Template

# Prototype axes (X right, Y back, Z up) -> SceneKit axes (X right, Y up, Z towards the viewer).
TO_SCN = np.array([[1.0, 0.0, 0.0], [0.0, 0.0, 1.0], [0.0, -1.0, 0.0]])
ROUGHNESS = {"sclera": 0.15, "iris": 0.15, "pupil": 0.15}
BUILDER = Path(__file__).resolve().parent.parent / "tools" / "build_scn.swift"


def bake_vertex_ao(tpl: Template, points: np.ndarray, directions: int = 128, size: int = 768,
                   bias: float = 0.0015) -> np.ndarray:
    """Ambient occlusion per vertex: how much of the sky above each point the head itself blocks.

    The head is drawn from many directions; a vertex counts as lit from a direction when
    nothing lies in front of it. Baked once per avatar, so shading in creases (eye sockets,
    nostrils, under the lips, inside the mouth) costs nothing at run time.
    """
    items = template_items(tpl, points)
    normals = tpl.vertex_normals(points)
    lo, hi = points.min(0), points.max(0)
    centre, radius = (lo + hi) / 2, float(np.linalg.norm(hi - lo)) / 2 * 1.05
    k = np.arange(directions) + 0.5
    phi, z = np.pi * (1 + 5 ** 0.5) * k, 1 - 2 * k / directions            # evenly spread directions
    dirs = np.stack([np.cos(phi) * np.sqrt(1 - z * z), np.sin(phi) * np.sqrt(1 - z * z), z], axis=1)
    proj = np.eye(4)
    proj[0, 0] = proj[1, 1] = 1 / radius
    proj[2, 2], proj[2, 3] = -1 / radius, -2.0                              # depth range: radius .. 3 radius
    lit, weight = np.zeros(len(points)), np.zeros(len(points))
    for d in dirs:
        up = (0.0, 0.0, 1.0) if abs(d[2]) < 0.9 else (0.0, 1.0, 0.0)
        cam = Camera(look_at(centre + d * radius * 2, centre, up), proj, size, size)
        depth = render(items, cam).depth
        uv, ndc_z = cam.project(points)
        px = np.clip(uv.astype(int), 0, size - 1)
        visible = ndc_z <= depth[px[:, 1], px[:, 0]] + bias / radius
        cos = np.clip(normals @ d, 0.0, 1.0)
        lit += visible * cos
        weight += cos
    ao = lit / np.maximum(weight, 1e-6)
    for _ in range(2):                       # soften per-vertex noise along the mesh
        acc, cnt = ao.copy(), np.ones(len(ao))
        for a, b in ((0, 1), (1, 2), (2, 0)):
            np.add.at(acc, tpl.tris[:, a], ao[tpl.tris[:, b]])
            np.add.at(cnt, tpl.tris[:, a], 1)
            np.add.at(acc, tpl.tris[:, b], ao[tpl.tris[:, a]])
            np.add.at(cnt, tpl.tris[:, b], 1)
        ao = acc / cnt
    return np.clip(ao, 0.0, 1.0)


def export_scn(tpl: Template, points: np.ndarray, blend_offsets: np.ndarray, out_dir: str | Path,
               textures: dict[str, np.ndarray] | None = None,
               colors: dict[str, tuple[float, float, float]] | None = None,
               iris_rgb: tuple[float, float, float] = (0.30, 0.22, 0.15), name: str = "avatar",
               build: bool = True) -> Path:
    """Returns the path of the .scn (or of the data folder when build is False)."""
    out_dir = Path(out_dir)
    data = out_dir / f"{name}_data"
    if data.exists():
        shutil.rmtree(data)
    data.mkdir(parents=True)
    textures, colors = dict(textures or {}), dict(colors or {})

    # 1. Which triangles are drawn, and with what material.
    groups = []       # (part name, triangle indices, texture file or None, colour)
    eye_subsets = {s for g in tpl.eyes for s in g}
    for group in tpl.eyes:
        if any(s in tpl.hidden for s in group) or any(s in textures for s in group):
            continue
        tint = {"pupil": PUPIL, "iris": tuple(iris_rgb), "sclera": SCLERA}
        for tri_ids, part in eyeball_bands(tpl, points, group):
            if len(tri_ids):
                groups.append((f"{group[0]}:{part}", tri_ids, None, tint[part], ROUGHNESS[part]))
    for sid, subset in enumerate(tpl.subset_names):
        if subset in tpl.hidden or (subset in eye_subsets and subset not in textures):
            continue
        tri_ids = np.nonzero(tpl.tri_subset == sid)[0]
        tex_file = None
        if subset in textures:
            tex_file = f"{subset}.png"
            Image.fromarray(textures[subset]).save(data / tex_file)
        color = colors.get(subset, tpl.flat_colors.get(subset, (0.7, 0.7, 0.7)))
        rough = 0.3 if "Teeth" in subset else (0.4 if "Gums" in subset or "Tongue" in subset else 0.55)
        groups.append((subset, tri_ids, tex_file, color, rough))

    # 2. One vertex per (position, texture coordinate) pair that is actually used.
    drawn = np.concatenate([g[1] for g in groups])
    v_idx, c_idx = tpl.tris[drawn].reshape(-1), tpl.tri_corners[drawn].reshape(-1)
    keys, first, inverse = np.unique(v_idx.astype(np.int64) * (len(tpl.uv) + 1) + c_idx,
                                     return_index=True, return_inverse=True)
    src_v, src_c = v_idx[first], c_idx[first]
    uv = tpl.uv[src_c].copy()
    indices = inverse.reshape(-1, 3).astype(np.uint32)

    parts, offset = [], 0
    for part_name, tri_ids, tex_file, color, rough in groups:
        n = len(tri_ids)
        used = np.unique(indices[offset:offset + n])
        uv[used, 0] -= np.floor(uv[used, 0].min() + 1e-4)          # UDIM tile -> 0..1
        parts.append({"name": part_name, "indexOffset": int(offset * 3), "indexCount": int(n * 3),
                      "texture": tex_file, "color": [float(c) for c in color], "roughness": rough})
        offset += n
    uv[:, 1] = 1.0 - uv[:, 1]

    normals = tpl.vertex_normals(points)
    (points[src_v] @ TO_SCN.T).astype("<f4").tofile(data / "positions.f32")
    (normals[src_v] @ TO_SCN.T).astype("<f4").tofile(data / "normals.f32")
    uv.astype("<f4").tofile(data / "uvs.f32")
    src_v.astype("<i4").tofile(data / "src_v.i32")           # template vertex of every drawn vertex
    indices.astype("<u4").tofile(data / "indices.u32")
    (blend_offsets[:, src_v].astype(np.float64) @ TO_SCN.T).astype("<f4").tofile(data / "deltas.f32")
    (bake_vertex_ao(tpl, points)[src_v] * 255).astype(np.uint8).tofile(data / "ao.u8")

    meta = {"vertexCount": int(len(src_v)), "parts": parts, "blendshapes": list(tpl.blend_names),
            "faceCenter": [float(x) for x in head_center(tpl, points) @ TO_SCN.T], "cameraDistance": 0.75,
            "template": tpl.name}
    (data / "avatar.json").write_text(json.dumps(meta, indent=1))
    if not build:
        return data
    scn = out_dir / f"{name}.scn"
    done = subprocess.run(["swift", str(BUILDER), str(data), str(scn)], capture_output=True, text=True)
    if done.returncode != 0 or not scn.exists():
        raise RuntimeError("SceneKit build failed: " + (done.stdout + done.stderr)[-600:])
    return scn
