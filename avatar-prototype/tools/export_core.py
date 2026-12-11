"""Writes what the C++ fitting core (core/) needs, and reference results to test it against.

    export_core.py template                 -> assets/core/template_ict.pack and assets/core/render_ict/
                                               (once per template; also the lashes and the lids' shadow,
                                               tools/export_lashes.py)
    export_core.py scenes                   -> assets/core/scenes/ (lighting presets for the phone)
    export_core.py thickness                -> assets/core/render_ict/thickness.u8 alone (part of `template`)
    export_core.py fixture <capture> <out>  -> <out>/input.pack + <out>/expected.pack
    export_core.py texture <capture> <out> [reach mm [mm under the jaw line [detail sigma]]]  -> <out>/texture_input.pack + texture_expected.pack
                                            (with a reach beyond 24 mm the neck's skin counts as skin too, as in the app;
                                            the second number ends the region that far under the jaw line)
    export_core.py texture-expected <out>   -> <out>/texture_expected.pack baked anew from <out>/texture_input.pack
                                               (after the baking itself has changed; the capture is not needed)
    export_core.py compact <capture> <file> -> one small input pack (normal maps cropped to the
                                               face at 384 px, as the phone will produce them)

The template pack holds the mesh, the identity basis, where the MediaPipe landmarks sit on
it and which skin a camera can measure. A fixture holds one capture exactly as the phone
would hand it to the core (landmarks, intrinsics, normal maps, depth maps) and what the
Python reference makes of it.
"""
from __future__ import annotations

import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.pack import read_pack, write_pack  # noqa: E402
from avatarproto.templates import binding_cache, depth_trust, get_template, measurable  # noqa: E402


def export_template(name: str = "ict") -> Path:
    tpl = get_template(name)
    binding = load_or_build_binding(tpl, binding_cache(name))
    out = ROOT / "assets" / "core" / f"template_{name}.pack"
    out.parent.mkdir(parents=True, exist_ok=True)
    write_pack(out, {
        "points": tpl.points, "tris": tpl.tris, "basis": tpl.identity_modes,
        "skin": tpl.subset_vertices(tpl.skin),
        "binding_tri": binding.tri, "binding_bary": binding.bary, "binding_valid": binding.valid,
        "measurable": measurable(name), "depth_trust": depth_trust(name),
        # For texture baking: the UV layout, which triangles are skin, and which are drawn at all
        # (the latter decide what hides what when a photo is projected onto the head).
        "uv": tpl.uv, "tri_corners": tpl.tri_corners,
        "skin_tris": np.nonzero(tpl.tri_subset == tpl.subset_id(tpl.skin))[0],
        # The rest of the head's skin (the back of the head): with skin_tris, the surface hair grows on (core/src/hair.cpp).
        "skin_extra_tris": np.nonzero(np.isin(tpl.tri_subset, [tpl.subset_id(n) for n in tpl.skin_extra]))[0],
        "draw_tris": np.nonzero(~np.isin(tpl.tri_subset, [tpl.subset_id(h) for h in tpl.hidden]))[0],
        "skin_tone": np.array(tpl.flat_colors.get(tpl.skin, (0.8, 0.62, 0.52)), dtype=np.float32) * 255.0,
        # For writing a drawable avatar: the template vertex of every drawn vertex, and the
        # eyeball vertices the camera's look-at point is derived from.
        "render_src_v": export_render(name),
        "eye_vertices_0": tpl.subset_vertices(tpl.eyes[0][0]), "eye_vertices_1": tpl.subset_vertices(tpl.eyes[1][0]),
    })
    return out


def export_render(name: str = "ict") -> np.ndarray:
    """Writes assets/core/render_<name>/: everything about drawing the avatar that is the same for
    every person (texture coordinates, triangles, blendshape deltas, ambient occlusion, parts).
    Returns the template vertex of every drawn vertex."""
    import shutil
    import tempfile
    from avatarproto.export_scn import export_scn
    from avatarproto.filament_scene import _material_for
    tpl = get_template(name)
    out = ROOT / "assets" / "core" / f"render_{name}"
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        data = export_scn(tpl, tpl.points, tpl.blend_offsets, tmp, textures={tpl.skin: np.zeros((4, 4, 3), np.uint8)}, build=False)
        import json
        meta = json.loads((data / "avatar.json").read_text())
        for f in ("uvs.f32", "indices.u32", "deltas.f32", "ao.u8"):
            shutil.copy(data / f, out / f)
        src_v = np.fromfile(data / "src_v.i32", dtype="<i4")
    names = meta["blendshapes"]
    lines = []
    for part in meta["parts"]:
        # What colours the part: the baked skin texture, the person's skin tone, their eye colour, or a fixed colour.
        kind = "texture" if part["texture"] else "iris" if part["name"].endswith(":iris") else "tone" if part["name"] in tpl.skin_extra else "fixed"
        lines.append("{} {} {} {} {} {} {} {} {}".format(part["name"].replace(" ", "_"), _material_for(part["name"]), part["indexOffset"],
                                                         part["indexCount"], *part["color"], part["roughness"], kind))
    (out / "parts.txt").write_text("\n".join(lines) + "\n")
    (out / "mesh.txt").write_text(f"{meta['vertexCount']} {len(names)} {names.index('jawOpen') if 'jawOpen' in names else -1}\n")
    (out / "blendshapes.txt").write_text("\n".join(names) + "\n")
    # How far jawOpen opens the lips (mm per unit) and how much mouthClose it takes to shut them
    # again. The blendshape deltas are the template's, so these hold for every avatar made from it.
    from avatarproto.lips import rig_settings
    rig = rig_settings(tpl, tpl.points, tpl.blend_offsets)
    (out / "rig.txt").write_text(f"{rig['jaw_open_mm_per_unit']} {rig['mouth_close_seal_ratio']}\n")
    bake_thickness(tpl.points[src_v], out)
    return src_v


def _ray_hits(origins: np.ndarray, dirs: np.ndarray, P: np.ndarray, tris: np.ndarray, reach: float, step: float = 0.002) -> np.ndarray:
    """How far each ray (origins, unit dirs) goes before it meets one of the triangles `tris` of points P, within
    `reach` metres (inf where it meets none). Triangles near the ray are found by their centres every `step` along it,
    then tested exactly (Möller–Trumbore)."""
    from scipy.spatial import cKDTree
    centres = cKDTree(P[tris].mean(1))
    ray, tri = [], []
    for k in np.arange(0.0, reach + step / 2, step):
        for i, near in enumerate(centres.query_ball_point(origins + dirs * k, 3 * step)):
            ray += [i] * len(near)
            tri += near
    if not ray:
        return np.full(len(origins), np.inf)
    pairs = np.unique(np.stack([ray, tri], 1), axis=0)
    ray, tri = pairs[:, 0], pairs[:, 1]
    o, d = origins[ray], dirs[ray]
    a = P[tris[tri, 0]]
    e1, e2 = P[tris[tri, 1]] - a, P[tris[tri, 2]] - a
    h = np.cross(d, e2)
    det = (e1 * h).sum(1)
    ok = np.abs(det) > 1e-14
    inv = 1.0 / np.where(ok, det, 1.0)
    s = o - a
    u = (s * h).sum(1) * inv
    q = np.cross(s, e1)
    v = (d * q).sum(1) * inv
    t = (e2 * q).sum(1) * inv
    hit = ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 3e-4) & (t < reach)
    out = np.full(len(origins), np.inf)
    np.minimum.at(out, ray[hit], t[hit])
    return out


def bake_thickness(points: np.ndarray, render: Path) -> np.ndarray:
    """Writes <render>/thickness.u8: how thick the head is behind each drawn vertex, for the light that passes through
    thin places (the ears, the nose's wings; skin.mat): 255 thick, towards 0 as thin as a few millimetres.

    From each skin vertex a ray goes into the head against its normal to where it leaves the skin again (up to 3 cm).
    A thin layer counts only with air behind it, nothing for 8 mm on along the same line: the lids lie on the eyeballs
    and the lips on the teeth, which no light comes through. Near the eyes (12 mm) all is thick, as the line from a lid
    can pass the eyeball through the socket's gap. 1 - exp(-thickness / 6 mm), smoothed twice over the neighbours.
    Same for every avatar made from the template (its shape changes the ears little)."""
    from scipy.spatial import cKDTree
    P = points.astype(np.float64)
    idx = np.fromfile(render / "indices.u32", dtype="<u4").reshape(-1, 3).astype(np.int64)
    parts = {}
    for line in (render / "parts.txt").read_text().split("\n"):
        if line.strip():
            f = line.split()
            parts[f[0]] = idx[int(f[2]) // 3:(int(f[2]) + int(f[3])) // 3]
    skin = np.concatenate([parts["M_Face"], parts["M_BackHead"]])
    face_n = np.cross(P[skin[:, 1]] - P[skin[:, 0]], P[skin[:, 2]] - P[skin[:, 0]])
    N = np.zeros_like(P)
    for c in range(3):
        np.add.at(N, skin[:, c], face_n)
    N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-12)
    used = np.unique(skin)
    reach = 0.03
    depth = _ray_hits(P[used] - N[used] * 2e-4, -N[used], P, skin, reach)
    thin = np.isfinite(depth)
    out_at = P[used[thin]] - N[used[thin]] * (2e-4 + depth[thin] + 3e-4)[:, None]
    closed = np.isfinite(_ray_hits(out_at, -N[used[thin]], P, idx, 0.008))
    depth[np.flatnonzero(thin)[closed]] = np.inf
    eyes = np.unique(np.concatenate([t.ravel() for name, t in parts.items() if name.startswith("M_Sclera")]))
    depth[cKDTree(P[eyes]).query(P[used])[0] < 0.012] = np.inf
    a = np.ones(len(P))
    a[used] = 1.0 - np.exp(-np.minimum(depth, 1.0) / 0.006)
    for _ in range(2):
        acc, cnt = a.copy(), np.ones(len(a))
        for i, j in ((0, 1), (1, 2), (2, 0)):
            np.add.at(acc, skin[:, i], a[skin[:, j]]); np.add.at(cnt, skin[:, i], 1)
            np.add.at(acc, skin[:, j], a[skin[:, i]]); np.add.at(cnt, skin[:, j], 1)
        a = acc / cnt
    thick = (np.clip(a, 0.0, 1.0) * 255).astype(np.uint8)
    thick.tofile(render / "thickness.u8")
    return thick


def export_scenes() -> None:
    """Writes assets/core/scenes/: one text file per scene preset plus its lighting and backdrop images.
    `{res}` in the text stands for wherever the app keeps these files."""
    import shutil
    import subprocess
    from avatarproto import filament_scene as fs
    out = ROOT / "assets" / "core" / "scenes"
    out.mkdir(parents=True, exist_ok=True)
    first = {}                       # a scene lit by the same HDRI as one before it uses that one's images (app size)
    for key, p in fs.PRESETS.items():
        env = (p["hdri"], p.get("rotation", 0), p.get("blur", 0.08))
        files = first.setdefault(env, key)
        lines = [f"ibl {{res}}/{files}_ibl.ktx {p['ibl']} 0", f"skybox {{res}}/{files}_sky.ktx {p['sky']}"]
        if files != key:
            write_scene(out, key, p, lines)
            continue
        ibl, _ = fs.environment(*env)
        shutil.copy(ibl, out / f"{key}_ibl.ktx")
        small = ibl.parent.parent / "backdrop512"          # a phone-sized backdrop: 6 MB instead of 25
        if not (small / "backdrop512_skybox.ktx").exists():
            done = subprocess.run([str(fs.SDK / "bin" / "cmgen"), "-q", "-x", str(small), "--format=ktx", "--size=512",
                                   f"--extract-blur={p.get('blur', 0.08)}", str(ibl.parent.parent / "env.hdr")], capture_output=True, text=True)
            if done.returncode != 0:
                raise RuntimeError("cmgen failed: " + (done.stdout + done.stderr)[-400:])
        shutil.copy(small / "backdrop512_skybox.ktx", out / f"{key}_sky.ktx")
        write_scene(out, key, p, lines)
    print("wrote", out)


def write_scene(out: Path, key: str, p: dict, lines: list[str]) -> None:
    """<out>/<key>.scene: the light images' lines, then the preset's exposure, look, skin, lens and lights."""
    from avatarproto import filament_scene as fs
    lines = lines + ["exposure {} {} {}".format(*p["exposure"]),
                     f"look {p['tone']} {p.get('contrast', 1.0)} {p.get('saturation', 1.0)} {p.get('bloom', 0.0)} {p.get('vignette', 0.0)} {p.get('shadow_softness', 1.5)}",
                     "skin {} {} {} {} {} {} {}".format(fs.SKIN["roughness"], fs.SKIN["thickness"], *fs.SKIN["subsurface_color"],
                                                         fs.SKIN["subsurface_power"], fs.SKIN["ao"]),
                     f"lens {fs.CAMERA['focal_mm']} {fs.CAMERA['distance']} {fs.CAMERA['pitch_deg']}"]
    for light in p["lights"]:
        lines.append("light {} {} {} {} {} {} {} {}".format(*light["dir"], *light["color"], light["lux"], int(light["shadows"])))
    (out / f"{key}.scene").write_text("\n".join(lines) + "\n")


def export_compact(capture: Path, out: Path, side: int = 384) -> None:
    """The same capture as the phone hands it over: normals only for a square around the face."""
    import cv2
    from avatarproto.capture import load_capture
    from avatarproto.landmarks import skin_mask
    from avatarproto.normals import estimate_normals
    shots = load_capture(capture)
    arrays = {"view_count": np.array([len(shots)])}
    for i, s in enumerate(shots):
        n, valid = estimate_normals(s.image, s.obs)
        mask = (valid * skin_mask(s.image)).astype(np.float32)
        lo, hi = s.obs.points.min(0), s.obs.points.max(0)
        half = 0.6 * float((hi - lo).max())
        cx, cy = (lo + hi) / 2
        x0, y0 = int(max(cx - half, 0)), int(max(cy - half, 0))
        x1, y1 = int(min(cx + half, s.image.shape[1])), int(min(cy + half, s.image.shape[0]))
        scale = side / max(x1 - x0, y1 - y0)
        size = (round((x1 - x0) * scale), round((y1 - y0) * scale))
        arrays[f"v{i}_size"] = np.array([s.image.shape[1], s.image.shape[0]])
        arrays[f"v{i}_K"] = np.array([s.K[0, 0], s.K[1, 1], s.K[0, 2], s.K[1, 2]])
        arrays[f"v{i}_landmarks"] = s.obs.points
        arrays[f"v{i}_normals"] = cv2.resize(n[y0:y1, x0:x1].astype(np.float32), size, interpolation=cv2.INTER_AREA)
        arrays[f"v{i}_normal_mask"] = cv2.resize(mask[y0:y1, x0:x1], size, interpolation=cv2.INTER_AREA)
        arrays[f"v{i}_normal_rect"] = np.array([x0, y0, size[0] / (x1 - x0)], dtype=np.float32)
        arrays[f"v{i}_depth"] = np.nan_to_num(s.depth, nan=0.0)
        arrays[f"v{i}_depth_K"] = np.array([s.depth_K[0, 0], s.depth_K[1, 1], s.depth_K[0, 2], s.depth_K[1, 2]])
    out.parent.mkdir(parents=True, exist_ok=True)
    write_pack(out, arrays)
    print(f"wrote {out} ({out.stat().st_size / 1e6:.1f} MB, {len(shots)} views)")


def export_texture(capture: Path, out: Path, reach_mm: float = 24.0, chin_mm: float | None = None, detail_sigma: float = 0.0) -> None:
    """What texture baking gets (fitted head, photos, cameras, skin masks) and what Python bakes from it."""
    from avatarproto.capture import load_capture
    from avatarproto.fit import View, fit_identity, refine_surface_with_depth
    from avatarproto.landmarks import class_masks
    from avatarproto.normals import estimate_normals
    from avatarproto.texture import bake_texture, jaw_floor, without_eyeballs
    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    out.mkdir(parents=True, exist_ok=True)
    shots = load_capture(capture)
    views, masks, hair = [], [], []
    for s in shots:
        n, valid = estimate_normals(s.image, s.obs)
        m, body, on_hair = class_masks(s.image, (3, 2, 1))
        if reach_mm > 24:
            m = np.clip(m + body, 0, 1)
        masks.append(m)
        hair.append(on_hair)
        views.append(View(s.image, s.obs, s.fov_y_deg, intr=s.K, normals=n, normal_mask=valid * m, depth=s.depth, depth_K=s.depth_K))
    res = refine_surface_with_depth(tpl, binding, fit_identity(tpl, binding, views, normal_weight=2.0, depth_weight=1.0))
    arrays = {"view_count": np.array([len(views)]), "points": res.points}
    for i, (v, m, on_hair) in enumerate(zip(views, masks, hair)):
        arrays[f"v{i}_image"] = v.image
        arrays[f"v{i}_K"] = np.array([v.K[0, 0], v.K[1, 1], v.K[0, 2], v.K[1, 2]])
        arrays[f"v{i}_R"] = v.R
        arrays[f"v{i}_t"] = v.t
        arrays[f"v{i}_landmarks"] = v.obs.points
        arrays[f"v{i}_skin_mask"] = m
        arrays[f"v{i}_hair_mask"] = on_hair
    if reach_mm != 24:
        arrays["texture_reach"] = np.array([reach_mm / 1000], dtype=np.float32)
    if chin_mm is not None:
        arrays["texture_below_chin"] = np.array([chin_mm / 1000], dtype=np.float32)
    if detail_sigma > 0:
        arrays["texture_detail_sigma"] = np.array([detail_sigma], dtype=np.float32)
    write_pack(out / "texture_input.pack", arrays)
    texture, cover, coverage = bake_texture(tpl, res.points, [without_eyeballs(v) for v in views], skin_masks=masks, hair_masks=hair,
                                            face_points=binding.positions(tpl, res.points)[binding.valid], face_radius=reach_mm / 1000,
                                            face_floor=None if chin_mm is None else jaw_floor(binding.positions(tpl, res.points), chin_mm / 1000),
                                            detail_sigma=detail_sigma)
    write_pack(out / "texture_expected.pack", {"texture": texture, "cover": cover, "coverage": np.array([coverage], dtype=np.float32)})
    print(f"wrote {out}/texture_input.pack and texture_expected.pack (coverage {coverage:.3f})")


def rebake_expected(out: Path) -> None:
    """Bakes texture_expected.pack again from the fixture's own texture_input.pack, with the Python code as it is now."""
    from avatarproto.fit import View
    from avatarproto.landmarks import FaceObservation
    from avatarproto.texture import bake_texture, jaw_floor, without_eyeballs
    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    pack = read_pack(out / "texture_input.pack")
    views, masks, hair = [], [], []
    for i in range(int(pack["view_count"][0])):
        image = pack[f"v{i}_image"]
        h, w = image.shape[:2]
        fx, fy, cx, cy = (float(x) for x in pack[f"v{i}_K"])
        K = np.array([[fx, 0, cx], [0, fy, cy], [0, 0, 1.0]])
        obs = FaceObservation(pack[f"v{i}_landmarks"].astype(np.float64), np.zeros(478), {}, w, h)
        views.append(View(image, obs, float(np.degrees(2 * np.arctan(h / 2 / fy))), K=K,
                          R=pack[f"v{i}_R"].astype(np.float64), t=pack[f"v{i}_t"].astype(np.float64)))
        masks.append(pack[f"v{i}_skin_mask"])
        if f"v{i}_hair_mask" in pack:
            hair.append(pack[f"v{i}_hair_mask"])
    points = pack["points"].astype(np.float64)
    texture, cover, coverage = bake_texture(tpl, points, [without_eyeballs(v) for v in views], skin_masks=masks,
                                            hair_masks=hair if len(hair) == len(masks) else None,
                                            face_points=binding.positions(tpl, points)[binding.valid],
                                            face_radius=float(pack["texture_reach"][0]) if "texture_reach" in pack else 0.024,
                                            face_floor=jaw_floor(binding.positions(tpl, points), float(pack["texture_below_chin"][0]))
                                            if "texture_below_chin" in pack else None,
                                            detail_sigma=float(pack["texture_detail_sigma"][0]) if "texture_detail_sigma" in pack else 0.0,
                                            detail_power=float(pack["texture_detail_power"][0]) if "texture_detail_power" in pack else 8.0)
    write_pack(out / "texture_expected.pack", {"texture": texture, "cover": cover, "coverage": np.array([coverage], dtype=np.float32)})
    print(f"wrote {out}/texture_expected.pack (coverage {coverage:.3f})")


def export_fixture(capture: Path, out: Path) -> None:
    from avatarproto.capture import load_capture
    from avatarproto.fit import View, fit_identity, refine_surface_with_depth
    from avatarproto.landmarks import skin_mask
    from avatarproto.normals import estimate_normals
    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    out.mkdir(parents=True, exist_ok=True)
    shots = load_capture(capture)
    arrays, views = {"view_count": np.array([len(shots)])}, []
    for i, s in enumerate(shots):
        n, valid = estimate_normals(s.image, s.obs)
        mask = valid * skin_mask(s.image)
        views.append(View(s.image, s.obs, s.fov_y_deg, intr=s.K, normals=n, normal_mask=mask, depth=s.depth, depth_K=s.depth_K))
        arrays[f"v{i}_size"] = np.array([s.image.shape[1], s.image.shape[0]])
        arrays[f"v{i}_K"] = np.array([s.K[0, 0], s.K[1, 1], s.K[0, 2], s.K[1, 2]])
        arrays[f"v{i}_landmarks"] = s.obs.points
        arrays[f"v{i}_normals"] = n
        arrays[f"v{i}_normal_mask"] = mask
        arrays[f"v{i}_depth"] = np.nan_to_num(s.depth, nan=0.0)       # 0 = not measured
        arrays[f"v{i}_depth_K"] = np.array([s.depth_K[0, 0], s.depth_K[1, 1], s.depth_K[0, 2], s.depth_K[1, 2]])
    write_pack(out / "input.pack", arrays)

    expected = {}
    for tag, kw in (("photo", dict(normal_weight=2.0)), ("depth", dict(normal_weight=2.0, depth_weight=1.0))):
        vs = [View(v.image, v.obs, v.fov_y_deg, intr=v.intr, normals=v.normals, normal_mask=v.normal_mask,
                   depth=v.depth if tag == "depth" else None, depth_K=v.depth_K if tag == "depth" else None) for v in views]
        fit = fit_identity(tpl, binding, vs, **kw)
        expected[f"{tag}_coefficients"] = fit.identity
        expected[f"{tag}_points"] = fit.points
        expected[f"{tag}_R"] = np.stack([v.R for v in vs])
        expected[f"{tag}_t"] = np.stack([v.t for v in vs])
        if tag == "depth":
            ref = refine_surface_with_depth(tpl, binding, fit)
            expected["refined_points"] = ref.points
            expected["refined_R"] = np.stack([v.R for v in vs])       # the surface step also adjusts the cameras
            expected["refined_t"] = np.stack([v.t for v in vs])
    write_pack(out / "expected.pack", expected)
    print(f"wrote {out}/input.pack and expected.pack ({len(shots)} views)")


if __name__ == "__main__":
    if len(sys.argv) >= 2 and sys.argv[1] == "template":
        print("wrote", export_template())
        import export_lashes                    # needs the pack just written (which vertices are drawn)
        export_lashes.main()
    elif len(sys.argv) == 4 and sys.argv[1] == "fixture":
        export_fixture(Path(sys.argv[2]), Path(sys.argv[3]) if Path(sys.argv[3]).is_absolute() else ROOT / sys.argv[3])
    elif len(sys.argv) >= 2 and sys.argv[1] == "scenes":
        export_scenes()
    elif len(sys.argv) == 2 and sys.argv[1] == "thickness":
        bake_thickness(get_template("ict").points[read_pack(ROOT / "assets" / "core" / "template_ict.pack")["render_src_v"]],
                       ROOT / "assets" / "core" / "render_ict")
    elif len(sys.argv) == 3 and sys.argv[1] == "texture-expected":
        rebake_expected(Path(sys.argv[2]) if Path(sys.argv[2]).is_absolute() else ROOT / sys.argv[2])
    elif len(sys.argv) in (4, 5, 6, 7) and sys.argv[1] == "texture":
        export_texture(Path(sys.argv[2]), Path(sys.argv[3]) if Path(sys.argv[3]).is_absolute() else ROOT / sys.argv[3],
                       float(sys.argv[4]) if len(sys.argv) >= 5 else 24.0, float(sys.argv[5]) if len(sys.argv) >= 6 else None,
                       float(sys.argv[6]) if len(sys.argv) == 7 else 0.0)
    elif len(sys.argv) == 4 and sys.argv[1] == "compact":
        export_compact(Path(sys.argv[2]), Path(sys.argv[3]) if Path(sys.argv[3]).is_absolute() else ROOT / sys.argv[3])
    else:
        print(__doc__)
