"""Loads the rigged template head (one mesh, 52 blendshapes) from USD."""
from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path

import numpy as np
from pxr import Usd, UsdGeom, UsdShade, UsdSkel


@dataclass
class Template:
    usd_path: Path
    mesh_path: str
    points: np.ndarray            # (N,3) neutral vertices, mesh-local metres, Z up
    tris: np.ndarray              # (T,3) vertex indices
    tri_corners: np.ndarray       # (T,3) indices into the face-varying arrays (uv)
    tri_subset: np.ndarray        # (T,) index into subset_names
    uv: np.ndarray                # (C,2) face-varying texture coordinates
    subset_names: list[str]
    blend_names: list[str]
    blend_offsets: np.ndarray     # (B,N,3) float32
    blend_paths: list[str]
    base_color: dict[str, Path] = field(default_factory=dict)   # subset -> texture
    # What the parts of this particular template mean. The defaults describe the
    # original hand-made template (Male_Base); load_ict_template overrides them.
    name: str = "male_base"
    skin: str = "Male_Head"                                    # subset that receives the photo texture
    skin_extra: tuple[str, ...] = ()                           # other skin subsets, tinted to match
    rigid: tuple[str, ...] = ("Eyeball_L", "Eyeball_R", "Teeth")   # must not deform when the head is warped
    hidden: tuple[str, ...] = ("Eyebrows", "Eyeshadow", "Hair_Cap", "Eyelashes", "Male_Hair")
    eyes: tuple[tuple[str, ...], ...] = (("Eyeball_L",), ("Eyeball_R",))   # subsets of each eyeball
    flat_colors: dict = field(default_factory=lambda: {"Teeth": (0.9, 0.88, 0.82)})
    identity_modes: np.ndarray | None = None                   # (K,N,3) statistical identity basis, if any
    known_missing: tuple[str, ...] = ()                        # ARKit shapes the template does not have

    def subset_id(self, name: str) -> int:
        return self.subset_names.index(name)

    def subset_vertices(self, name: str) -> np.ndarray:
        """Vertex indices used by the triangles of one material subset."""
        return np.unique(self.tris[self.tri_subset == self.subset_id(name)])

    def vertex_normals(self, points: np.ndarray | None = None) -> np.ndarray:
        p = self.points if points is None else points
        a, b, c = p[self.tris[:, 0]], p[self.tris[:, 1]], p[self.tris[:, 2]]
        fn = np.cross(b - a, c - a)
        n = np.zeros_like(p)
        for k in range(3):
            np.add.at(n, self.tris[:, k], fn)
        return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)


def load_template(usd_path: str | Path) -> Template:
    usd_path = Path(usd_path)
    stage = Usd.Stage.Open(str(usd_path))
    mesh_prim = next(p for p in stage.Traverse() if p.GetTypeName() == "Mesh")
    mesh = UsdGeom.Mesh(mesh_prim)

    points = np.asarray(mesh.GetPointsAttr().Get(), dtype=np.float64)
    counts = np.asarray(mesh.GetFaceVertexCountsAttr().Get())
    indices = np.asarray(mesh.GetFaceVertexIndicesAttr().Get())
    uv = np.asarray(UsdGeom.PrimvarsAPI(mesh_prim).GetPrimvar("st").Get(), dtype=np.float64)

    subset_names: list[str] = []
    face_subset = np.full(len(counts), -1, dtype=np.int32)
    base_color: dict[str, Path] = {}
    for sub in UsdGeom.Subset.GetAllGeomSubsets(mesh):
        name = sub.GetPrim().GetName()
        face_subset[np.asarray(sub.GetIndicesAttr().Get())] = len(subset_names)
        subset_names.append(name)
        mat_path = UsdShade.MaterialBindingAPI(sub.GetPrim()).GetDirectBinding().GetMaterialPath()
        for prim in Usd.PrimRange(stage.GetPrimAtPath(mat_path)):
            attr = prim.GetAttribute("inputs:file")
            if attr and attr.Get() and "BaseColor" in attr.Get().path:
                base_color[name] = (usd_path.parent / attr.Get().path).resolve()

    # Fan-triangulate the polygons, remembering which face-varying corner each
    # triangle corner came from.
    starts = np.concatenate([[0], np.cumsum(counts)[:-1]])
    tris, corners, tri_subset = [], [], []
    for n in np.unique(counts):
        f = np.nonzero(counts == n)[0]
        s = starts[f]
        for k in range(1, n - 1):
            c = np.stack([s, s + k, s + k + 1], axis=1)
            corners.append(c)
            tris.append(indices[c])
            tri_subset.append(face_subset[f])
    tris = np.concatenate(tris)
    corners = np.concatenate(corners)
    tri_subset = np.concatenate(tri_subset)

    binding = UsdSkel.BindingAPI(mesh_prim)
    blend_names = [str(n) for n in binding.GetBlendShapesAttr().Get()]
    blend_paths = [str(p) for p in binding.GetBlendShapeTargetsRel().GetTargets()]
    offsets = np.zeros((len(blend_names), len(points), 3), dtype=np.float32)
    for b, path in enumerate(blend_paths):
        shape = UsdSkel.BlendShape(stage.GetPrimAtPath(path))
        off = np.asarray(shape.GetOffsetsAttr().Get(), dtype=np.float32)
        idx = shape.GetPointIndicesAttr().Get()
        if idx is None:
            offsets[b] = off
        else:
            offsets[b, np.asarray(idx)] = off

    return Template(
        usd_path=usd_path, mesh_path=str(mesh_prim.GetPath()), points=points,
        tris=tris, tri_corners=corners, tri_subset=tri_subset, uv=uv,
        subset_names=subset_names, blend_names=blend_names,
        blend_offsets=offsets, blend_paths=blend_paths, base_color=base_color,
    )


def load_ict_template(npz_path: str | Path) -> Template:
    """ICT-FaceKit Light (MIT), as converted by tools/build_ict_template.py."""
    npz_path = Path(npz_path)
    d = np.load(npz_path)
    skin_tone = (0.80, 0.62, 0.52)
    return Template(
        usd_path=npz_path, mesh_path="", points=d["points"].astype(np.float64), tris=d["tris"],
        tri_corners=d["tri_uv"], tri_subset=d["tri_mat"], uv=d["uv"],
        subset_names=[str(m) for m in d["materials"]], blend_names=[str(n) for n in d["blend_names"]],
        blend_offsets=d["blend_offsets"], blend_paths=[], name="ict", skin="M_Face",
        skin_extra=("M_BackHead",), rigid=(),
        # Each eye is two nested spheres: an outer shell (sclera + cornea) and an inner one that
        # carries the iris for refraction-style shaders. We draw only the shell and paint the
        # iris onto it, so the inner spheres are hidden along with the transparent helper shells.
        hidden=("M_IrisLeft", "M_IrisRight", "M_LacrimalFluid", "M_EyeBlend", "M_EyeOcclusion", "M_EyeLashes"),
        eyes=(("M_ScleraLeft",), ("M_ScleraRight",)),
        # Teeth: a natural ivory between the dental shades VITA B1 and A1 (sRGB 242 232 212 and 240 226 200), 14 Dec 2026.
        # (0.84, 0.80, 0.72) was a cool near-white the user found far too white. A dimmer colour with red and green alike
        # (tried down to 0.52 0.43 0.28) drew olive-grey teeth under the scenes' cooler light; teeth keep red above
        # green by about a seventh.
        flat_colors={"M_Face": skin_tone, "M_BackHead": skin_tone, "M_Teeth": (0.88, 0.78, 0.61),
                     "M_GumsTongue": (0.72, 0.36, 0.36)},
        identity_modes=d["identity_modes"], known_missing=("tongueOut",),
    )
