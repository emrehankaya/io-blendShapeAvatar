"""Writes the fitted avatar as USDZ by editing a copy of the template stage.

The template's structure (mesh name, blendshape names, skeleton, materials)
is left untouched: only vertex positions, blendshape offsets and the skin
texture change. Anything that could play the template can play the result.
"""
from __future__ import annotations

import shutil
from pathlib import Path

import numpy as np
from PIL import Image
from pxr import Gf, Sdf, Usd, UsdGeom, UsdSkel, UsdUtils, Vt

from .template import Template


def export_usdz(tpl: Template, points: np.ndarray, blend_offsets: np.ndarray, skin_texture: np.ndarray | None,
                out_dir: str | Path, name: str = "avatar", hide_subsets: tuple[str, ...] = (),
                extra_textures: dict[str, np.ndarray] | None = None) -> Path:
    out_dir = Path(out_dir)
    work = out_dir / f"{name}_usd"
    if work.exists():
        shutil.rmtree(work)
    (work / "textures").mkdir(parents=True)

    points = points.copy()
    blend_offsets = blend_offsets.copy()
    for sub in hide_subsets:        # collapse unwanted card geometry to a point inside the head
        idx = tpl.subset_vertices(sub)
        points[idx] = points[tpl.subset_vertices(tpl.skin)].mean(0)
        blend_offsets[:, idx] = 0.0

    stage = Usd.Stage.Open(str(tpl.usd_path))
    mesh = UsdGeom.Mesh(stage.GetPrimAtPath(tpl.mesh_path))
    mesh.GetPointsAttr().Set(Vt.Vec3fArray.FromNumpy(points.astype(np.float32)))
    lo, hi = points.min(0), points.max(0)
    mesh.GetExtentAttr().Set(Vt.Vec3fArray([Gf.Vec3f(*lo.tolist()), Gf.Vec3f(*hi.tolist())]))
    # Smooth per-vertex normals: without them SceneKit shades every polygon flat.
    normals = tpl.vertex_normals(points)
    mesh.GetNormalsAttr().Set(Vt.Vec3fArray.FromNumpy(normals.astype(np.float32)))
    mesh.SetNormalsInterpolation(UsdGeom.Tokens.vertex)
    for path, off in zip(tpl.blend_paths, blend_offsets):
        shape = UsdSkel.BlendShape(stage.GetPrimAtPath(path))
        idx = shape.GetPointIndicesAttr().Get()
        data = off if idx is None else off[np.asarray(idx)]
        shape.GetOffsetsAttr().Set(Vt.Vec3fArray.FromNumpy(np.ascontiguousarray(data, dtype=np.float32)))

    # Carry the template's textures over; swap in the baked skin texture.
    for src in (tpl.usd_path.parent / "textures").glob("*"):
        shutil.copy(src, work / "textures" / src.name)
    skin_src = tpl.base_color.get(tpl.skin)
    if skin_texture is not None and skin_src is not None:
        Image.fromarray(skin_texture).save(work / "textures" / "skin_baked.png")
        (work / "textures" / skin_src.name).unlink(missing_ok=True)
        for prim in stage.Traverse():
            attr = prim.GetAttribute("inputs:file")
            if attr and attr.Get() and (tpl.usd_path.parent / attr.Get().path).resolve() == skin_src:
                attr.Set(Sdf.AssetPath("./textures/skin_baked.png"))

    for filename, image in (extra_textures or {}).items():      # e.g. a texture the template refers to but lacks
        Image.fromarray(image).save(work / "textures" / filename)

    usdc = work / f"{name}.usdc"
    stage.GetRootLayer().Export(str(usdc))
    usdz = out_dir / f"{name}.usdz"
    if usdz.exists():
        usdz.unlink()
    # Returns False when the template itself points at a texture it never shipped
    # (its eye texture); the package is still written, so check for the file instead.
    UsdUtils.CreateNewUsdzPackage(Sdf.AssetPath(str(usdc)), str(usdz))
    if not usdz.exists():
        raise RuntimeError("USDZ packaging failed")
    return usdz
