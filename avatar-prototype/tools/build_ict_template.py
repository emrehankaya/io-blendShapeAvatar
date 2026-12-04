"""One-time conversion of ICT-FaceKit Light (MIT) into the prototype's template cache.

    python tools/build_ict_template.py [path to ICT-FaceKit] [output folder]

Reads the neutral mesh, the 53 expression shapes and the 100 identity shapes
(text OBJ files, about 400 MB) and writes one compact template.npz:

- coordinates converted from ICT's (centimetres, Y up, facing +Z) to the
  prototype's (metres, Z up, facing -Y);
- expression shapes stored as deltas and renamed to ARKit's names (the two
  shapes ICT splits into left/right, browInnerUp and cheekPuff, are also
  provided combined, as ARKit has them);
- identity shapes stored as deltas.
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
src = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "assets/ICT-FaceKit"
out = Path(sys.argv[2]) if len(sys.argv) > 2 else ROOT / "assets/template_ict"
model = src / "FaceXModel"

# ICT (x, y, z) in cm -> prototype (x, -z, y) in m: a rotation, so left stays left.
TO_PROTO = np.array([[1.0, 0.0, 0.0], [0.0, 0.0, -1.0], [0.0, 1.0, 0.0]]) * 0.01


def read_vertices(path: Path) -> np.ndarray:
    rows = [line[2:] for line in open(path) if line.startswith("v ")]
    return np.array([r.split()[:3] for r in rows], dtype=np.float64)


def read_topology(path: Path):
    uv, polys, poly_uv, poly_mat, mats = [], [], [], [], []
    current = -1
    for line in open(path):
        if line.startswith("vt "):
            uv.append(line.split()[1:3])
        elif line.startswith("usemtl "):
            name = line.split()[1]
            if name not in mats:
                mats.append(name)
            current = mats.index(name)
        elif line.startswith("f "):
            corners = [c.split("/") for c in line.split()[1:]]
            polys.append([int(c[0]) - 1 for c in corners])
            poly_uv.append([int(c[1]) - 1 for c in corners])
            poly_mat.append(current)
    return np.array(uv, dtype=np.float64), polys, poly_uv, np.array(poly_mat), mats


def arkit_name(ict: str) -> str:
    if ict.endswith("_L"):
        return ict[:-2] + "Left"
    if ict.endswith("_R"):
        return ict[:-2] + "Right"
    return ict


def main():
    out.mkdir(parents=True, exist_ok=True)
    config = json.loads((model / "vertex_indices.json").read_text())
    neutral_ict = read_vertices(model / "generic_neutral_mesh.obj")
    uv, polys, poly_uv, poly_mat, mats = read_topology(model / "generic_neutral_mesh.obj")
    neutral = neutral_ict @ TO_PROTO.T

    # Fan-triangulate, keeping per-corner UVs (face-varying, like the USD template).
    tris, tri_uv, tri_mat = [], [], []
    for p, t, m in zip(polys, poly_uv, poly_mat):
        for k in range(1, len(p) - 1):
            tris.append([p[0], p[k], p[k + 1]])
            tri_uv.append([t[0], t[k], t[k + 1]])
            tri_mat.append(m)
    tris, tri_uv, tri_mat = np.array(tris), np.array(tri_uv), np.array(tri_mat)

    def delta(name: str) -> np.ndarray:
        return ((read_vertices(model / f"{name}.obj") - neutral_ict) @ TO_PROTO.T).astype(np.float32)

    names, deltas = [], []
    for ict in config["expressions"]:
        names.append(arkit_name(ict))
        deltas.append(delta(ict))
    for combined in ("browInnerUp", "cheekPuff"):          # ARKit has these as single shapes
        left, right = names.index(combined + "Left"), names.index(combined + "Right")
        names.append(combined)
        deltas.append(deltas[left] + deltas[right])
    identity = np.stack([delta(f"identity{k:03d}") for k in range(100)])

    np.savez_compressed(
        out / "template.npz", points=neutral, tris=tris, tri_uv=tri_uv, tri_mat=tri_mat, uv=uv,
        materials=np.array(mats), blend_names=np.array(names), blend_offsets=np.stack(deltas),
        identity_modes=identity, landmarks68=np.array(config["idx_to_landmark_verts"]),
    )
    print(f"vertices {len(neutral)}  triangles {len(tris)}  uv {len(uv)}  materials {mats}")
    print(f"blendshapes {len(names)}  identity modes {len(identity)}")
    print("bbox (m):", neutral.min(0).round(3), neutral.max(0).round(3))
    for m, name in enumerate(mats):
        sel = tri_uv[tri_mat == m]
        u = uv[np.unique(sel)]
        print(f"  {name:18s} tris {int((tri_mat == m).sum()):6d}  verts {len(np.unique(tris[tri_mat == m])):6d}  "
              f"uv u[{u[:, 0].min():.2f},{u[:, 0].max():.2f}] v[{u[:, 1].min():.2f},{u[:, 1].max():.2f}]")
    amp = np.linalg.norm(identity, axis=2)
    print("identity mode mean vertex shift (mm), first 8:", (amp.mean(1)[:8] * 1000).round(2), "last:", round(float(amp.mean(1)[-1] * 1000), 3))
    arkit = json.loads((ROOT / "assets/arkit52.json").read_text()) if (ROOT / "assets/arkit52.json").exists() else None
    print("names:", names)


if __name__ == "__main__":
    main()
