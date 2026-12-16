"""The person's hair alone, as a 3D file to turn round and look at: export_hair.py <avatar folder's parent> <capture folder> [--out <folder>]

The capture folder is the Object Capture folder tools/hair_from_capture.py laid on this avatar (its lay.json names the
hair). Written into --out (the avatar folder's parent when left out): hair.glb and hair.usdz (Quick Look on a Mac or an
iPhone opens the .usdz; the .glb opens in Blender, in a browser viewer, and most 3D tools). Metres, Y up, the face
looking down +Z.

Two pieces, as the avatar is drawn:
- the hair's own mesh (the hair that stands off the head), with its texture; its alpha is the hair's cut;
- the short hair, which tools/hair_from_capture.py paints onto the head's skin: the skin's triangles under hair, with
  the painted picture and as alpha how much of each texel is hair (<part>_scalp_hair.u8), so that no skin comes with it.
The hair's texture holds the light it was filmed in: the materials are unlit where the format allows (glTF), and
matte otherwise.

Pictures of people stay under out/ (not in the repository).
"""
from __future__ import annotations

import argparse
import json
import shutil
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
STATIC = ROOT / "assets" / "core" / "render_ict"


def pieces(avatar: Path, capture: Path) -> list[dict]:
    """Each piece: name, positions (n, 3), uvs (n, 2, v up), triangles (m, 3), RGBA picture (top row first)."""
    out = []
    # One line, or two when the hair was joined from two models (tools/join_hair.py).
    for k, whole in enumerate(json.loads((capture / "lay.json").read_text())["hair_line"].splitlines()):
        line = whole.split()
        n, m, side = int(line[2]), int(line[3]), int(line[5])
        data = (avatar / line[1]).read_bytes()
        pos = np.frombuffer(data, "<f4", n * 3, 0).reshape(n, 3)
        uv = np.frombuffer(data, "<f4", n * 2, n * 24).reshape(n, 2)      # stored counting down the picture
        tri = np.frombuffer(data, "<u4", m, n * 36).reshape(-1, 3)
        rgba = np.frombuffer((avatar / line[4]).read_bytes(), np.uint8).reshape(side, side, 4)
        out.append(dict(name="hair" if k == 0 else f"hair_{k + 1}", positions=pos.copy(), uvs=np.stack([uv[:, 0], 1 - uv[:, 1]], 1), tris=tri.copy(), rgba=rgba.copy()))

    positions = np.fromfile(avatar / "positions.f32", "<f4").reshape(-1, 3)
    uvs = np.fromfile(STATIC / "uvs.f32", "<f4").reshape(-1, 2)              # v up, as glTF's flipped below
    index = np.fromfile(STATIC / "indices.u32", "<u4").reshape(-1)
    parts = {f[1]: f for f in (l.split() for l in (avatar / "avatar.job").read_text().splitlines()) if f[:1] == ["part"]}
    for name in ("M_Face", "M_BackHead"):
        hair_file = avatar / f"{name}_scalp_hair.u8"
        if not hair_file.exists():
            continue
        f = parts[name]
        size = int(round((hair_file.stat().st_size) ** 0.5))
        amount = np.fromfile(hair_file, np.uint8).reshape(size, size)
        colour = np.fromfile(avatar / f"{name}_scalp.rgba", np.uint8).reshape(size, size, 4)[..., :3]
        t = index[int(f[3]):int(f[3]) + int(f[4])].reshape(-1, 3)
        at = uvs[t]                                                           # (m, 3, 2), v counting down the picture
        px = np.clip((at * (size - 1)).round().astype(int), 0, size - 1)
        hair_at_corners = amount[px[..., 1], px[..., 0]]
        mid = np.clip((at.mean(1) * (size - 1)).round().astype(int), 0, size - 1)
        keep = (hair_at_corners.max(1) > 12) | (amount[mid[:, 1], mid[:, 0]] > 12)
        t = t[keep]
        used, local = np.unique(t, return_inverse=True)
        # A little off the skin's own place, outward, so that the cap and the mesh do not fight where they meet.
        normals = np.zeros_like(positions)
        fn = np.cross(positions[t[:, 1]] - positions[t[:, 0]], positions[t[:, 2]] - positions[t[:, 0]])
        for k in range(3):
            np.add.at(normals, t[:, k], fn)
        normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-12)
        out.append(dict(name=f"short_hair_{name}", positions=(positions[used] + 0.0003 * normals[used]).astype(np.float32),
                        uvs=np.stack([uvs[used, 0], 1 - uvs[used, 1]], 1), tris=local.reshape(-1, 3).astype(np.uint32),
                        rgba=np.dstack([colour, amount])))
    return out


def write_glb(items: list[dict], path: Path) -> None:
    import pygltflib as g
    import io
    blob = bytearray()
    views, accessors, images, textures, materials, meshes, nodes = [], [], [], [], [], [], []

    def add(array: np.ndarray, target: int | None, kind: str, ctype: int, with_bounds: bool = False) -> int:
        while len(blob) % 4:
            blob.append(0)
        raw = np.ascontiguousarray(array).tobytes()
        views.append(g.BufferView(buffer=0, byteOffset=len(blob), byteLength=len(raw), target=target))
        blob.extend(raw)
        acc = g.Accessor(bufferView=len(views) - 1, componentType=ctype, count=len(array), type=kind)
        if with_bounds:
            acc.min, acc.max = array.min(0).tolist(), array.max(0).tolist()
        accessors.append(acc)
        return len(accessors) - 1

    for it in items:
        png = io.BytesIO()
        Image.fromarray(it["rgba"], "RGBA").save(png, "PNG")
        while len(blob) % 4:
            blob.append(0)
        views.append(g.BufferView(buffer=0, byteOffset=len(blob), byteLength=len(png.getvalue())))
        blob.extend(png.getvalue())
        images.append(g.Image(bufferView=len(views) - 1, mimeType="image/png"))
        textures.append(g.Texture(source=len(images) - 1, sampler=0))
        materials.append(g.Material(name=it["name"], doubleSided=True, alphaMode="MASK", alphaCutoff=0.35,
                                    pbrMetallicRoughness=g.PbrMetallicRoughness(baseColorTexture=g.TextureInfo(index=len(textures) - 1),
                                                                                metallicFactor=0.0, roughnessFactor=1.0),
                                    extensions={"KHR_materials_unlit": {}}))
        p = add(it["positions"].astype(np.float32), g.ARRAY_BUFFER, "VEC3", g.FLOAT, True)
        u = add(np.stack([it["uvs"][:, 0], 1 - it["uvs"][:, 1]], 1).astype(np.float32), g.ARRAY_BUFFER, "VEC2", g.FLOAT)   # glTF: v down
        i = add(it["tris"].astype(np.uint32).reshape(-1), g.ELEMENT_ARRAY_BUFFER, "SCALAR", g.UNSIGNED_INT)
        meshes.append(g.Mesh(name=it["name"], primitives=[g.Primitive(attributes=g.Attributes(POSITION=p, TEXCOORD_0=u), indices=i,
                                                                       material=len(materials) - 1)]))
        nodes.append(g.Node(name=it["name"], mesh=len(meshes) - 1))
    gltf = g.GLTF2(asset=g.Asset(generator="avatar-prototype export_hair.py"), scene=0, scenes=[g.Scene(nodes=list(range(len(nodes))))],
                   nodes=nodes, meshes=meshes, materials=materials, textures=textures, images=images,
                   samplers=[g.Sampler(magFilter=g.LINEAR, minFilter=g.LINEAR_MIPMAP_LINEAR)],
                   bufferViews=views, accessors=accessors, buffers=[g.Buffer(byteLength=len(blob))],
                   extensionsUsed=["KHR_materials_unlit"])
    gltf.set_binary_blob(bytes(blob))
    gltf.save_binary(str(path))


def write_usdz(items: list[dict], path: Path) -> None:
    from pxr import Gf, Sdf, Usd, UsdGeom, UsdShade, UsdUtils, Vt
    work = path.with_suffix(".usd_work")
    if work.exists():
        shutil.rmtree(work)
    work.mkdir()
    stage = Usd.Stage.CreateNew(str(work / "hair.usdc"))
    UsdGeom.SetStageUpAxis(stage, UsdGeom.Tokens.y)
    UsdGeom.SetStageMetersPerUnit(stage, 1.0)
    root = UsdGeom.Xform.Define(stage, "/Hair")
    stage.SetDefaultPrim(root.GetPrim())
    for it in items:
        Image.fromarray(it["rgba"], "RGBA").save(work / f"{it['name']}.png")
        mesh = UsdGeom.Mesh.Define(stage, f"/Hair/{it['name']}")
        mesh.CreatePointsAttr(Vt.Vec3fArray.FromNumpy(it["positions"].astype(np.float32)))
        mesh.CreateFaceVertexCountsAttr(Vt.IntArray([3] * len(it["tris"])))
        mesh.CreateFaceVertexIndicesAttr(Vt.IntArray.FromNumpy(it["tris"].astype(np.int32).reshape(-1)))
        mesh.CreateDoubleSidedAttr(True)
        mesh.CreateSubdivisionSchemeAttr(UsdGeom.Tokens.none)
        st = UsdGeom.PrimvarsAPI(mesh).CreatePrimvar("st", Sdf.ValueTypeNames.TexCoord2fArray, UsdGeom.Tokens.vertex)
        st.Set(Vt.Vec2fArray.FromNumpy(it["uvs"].astype(np.float32)))
        material = UsdShade.Material.Define(stage, f"/Hair/{it['name']}_material")
        surface = UsdShade.Shader.Define(stage, f"/Hair/{it['name']}_material/surface")
        surface.CreateIdAttr("UsdPreviewSurface")
        reader = UsdShade.Shader.Define(stage, f"/Hair/{it['name']}_material/st")
        reader.CreateIdAttr("UsdPrimvarReader_float2")
        reader.CreateInput("varname", Sdf.ValueTypeNames.Token).Set("st")
        picture = UsdShade.Shader.Define(stage, f"/Hair/{it['name']}_material/picture")
        picture.CreateIdAttr("UsdUVTexture")
        picture.CreateInput("file", Sdf.ValueTypeNames.Asset).Set(f"{it['name']}.png")
        picture.CreateInput("st", Sdf.ValueTypeNames.Float2).ConnectToSource(reader.ConnectableAPI(), "result")
        picture.CreateInput("sourceColorSpace", Sdf.ValueTypeNames.Token).Set("sRGB")
        picture.CreateOutput("rgb", Sdf.ValueTypeNames.Float3)
        picture.CreateOutput("a", Sdf.ValueTypeNames.Float)
        surface.CreateInput("diffuseColor", Sdf.ValueTypeNames.Color3f).ConnectToSource(picture.ConnectableAPI(), "rgb")
        surface.CreateInput("emissiveColor", Sdf.ValueTypeNames.Color3f).ConnectToSource(picture.ConnectableAPI(), "rgb")   # the light is in the texture
        surface.CreateInput("opacity", Sdf.ValueTypeNames.Float).ConnectToSource(picture.ConnectableAPI(), "a")
        surface.CreateInput("opacityThreshold", Sdf.ValueTypeNames.Float).Set(0.35)
        surface.CreateInput("roughness", Sdf.ValueTypeNames.Float).Set(1.0)
        surface.CreateInput("metallic", Sdf.ValueTypeNames.Float).Set(0.0)
        material.CreateSurfaceOutput().ConnectToSource(surface.ConnectableAPI(), "surface")
        UsdShade.MaterialBindingAPI.Apply(mesh.GetPrim()).Bind(material)
    stage.GetRootLayer().Save()
    if path.exists():
        path.unlink()
    if not UsdUtils.CreateNewARKitUsdzPackage(Sdf.AssetPath(str(work / "hair.usdc")), str(path)):
        raise SystemExit("could not write " + str(path))
    shutil.rmtree(work)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("avatar", type=Path)
    ap.add_argument("capture", type=Path)
    ap.add_argument("--out", type=Path)
    args = ap.parse_args()
    out = args.out or args.avatar
    items = pieces(args.avatar / "avatar", args.capture)
    write_glb(items, out / "hair.glb")
    write_usdz(items, out / "hair.usdz")
    for it in items:
        print("%s: %d vertices, %d triangles, picture %dx%d" % (it["name"], len(it["positions"]), len(it["tris"]), it["rgba"].shape[1], it["rgba"].shape[0]))
    print("wrote", out / "hair.glb", "and", out / "hair.usdz")


if __name__ == "__main__":
    main()
