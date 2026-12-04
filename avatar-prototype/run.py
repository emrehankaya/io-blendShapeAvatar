"""Photos of a face -> rigged avatar (USDZ with the template's 52 blendshapes).

    python run.py front.jpg left.jpg right.jpg --out out/me

Give one roughly frontal photo and at least one turned 25-45 degrees to each
side, neutral expression, even light. The field of view is read from EXIF when
present; otherwise pass --fov (vertical, degrees) or --focal35 (35 mm
equivalent focal length).
"""
from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
import time
from pathlib import Path

import numpy as np
from PIL import ExifTags, Image, ImageOps

from avatarproto.binding import load_or_build_binding
from avatarproto.capture import depth_overlay, load_capture
from avatarproto.checks import rig_check
from avatarproto.export import export_usdz
from avatarproto.export_scn import export_scn
from avatarproto.fit import View, fit, fit_identity, refine_surface_with_depth
from avatarproto.landmarks import detect_face, skin_mask
from avatarproto.lips import close_neutral_lips, rig_settings
from avatarproto.normals import MODEL as NORMAL_MODEL, estimate_normals
from avatarproto.render import render, save_image
from avatarproto.scene import template_items
from avatarproto.templates import binding_cache, get_template
from avatarproto.texture import bake_texture, eye_texture, iris_color, without_eyeballs

ROOT = Path(__file__).resolve().parent
MAX_SIDE = 1600
EYE_TEXTURE_NAME = "T_Eye_Sclera_BaseColor.PNG.001.png"     # referenced by the template but not shipped with it


class BadInput(Exception):
    """A capture problem the user can fix by retaking a photo."""


def load_photo(path: Path, fov: float | None, focal35: float | None):
    img = Image.open(path)
    exif_focal = None
    try:
        exif = img.getexif().get_ifd(ExifTags.IFD.Exif)
        exif_focal = exif.get(ExifTags.Base.FocalLengthIn35mmFilm)
    except Exception:
        pass
    img = ImageOps.exif_transpose(img).convert("RGB")
    if max(img.size) > MAX_SIDE:
        img.thumbnail((MAX_SIDE, MAX_SIDE), Image.LANCZOS)
    arr = np.asarray(img)
    h, w = arr.shape[:2]
    source = "--fov"
    if fov is None:
        f35 = focal35 or (float(exif_focal) if exif_focal else None)
        source = "--focal35" if focal35 else "EXIF"
        if f35 is None:
            f35, source = 26.0, "assumed 26 mm (no EXIF)"
        f_px = f35 * float(np.hypot(w, h)) / 43.27
        fov = float(np.degrees(2 * np.arctan(h / 2 / f_px)))
    return arr, fov, source


def check_views(views: list[View], names: list[str]) -> list[str]:
    """Raises BadInput for unusable captures; returns softer warnings."""
    warnings = []
    for v, n in zip(views, names):
        face_h = float(np.ptp(v.obs.points[:, 1]))
        if face_h < 0.2 * v.image.shape[0]:
            warnings.append(f"{n}: the face is small in the frame ({face_h:.0f} px); move closer")
        s = v.obs.blendshapes
        if s.get("jawOpen", 0) > 0.35:
            warnings.append(f"{n}: the mouth looks open (jawOpen {s['jawOpen']:.2f}); use a neutral face")
        if max(s.get("mouthSmileLeft", 0), s.get("mouthSmileRight", 0)) > 0.5:
            warnings.append(f"{n}: looks like a smile; use a neutral face")
    return warnings


def comparison_sheet(tpl, points, textures, views, iris) -> np.ndarray:
    """Photos on top, the avatar rendered from the same estimated cameras below."""
    rows = []
    height = 512
    for v in views:
        r = render(template_items(tpl, points, textures=textures, iris=iris), v.camera(), ambient=0.95,
                   background=(0.5, 0.5, 0.5))
        pair = np.concatenate([v.image, r.color], axis=0)
        scale = (2 * height) / pair.shape[0]
        rows.append(np.asarray(Image.fromarray(pair).resize((int(pair.shape[1] * scale), 2 * height))))
    return np.concatenate(rows, axis=1)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("photos", nargs="*", type=Path)
    ap.add_argument("--capture", type=Path,
                    help="a session folder from the iPhone capture app (photos + TrueDepth depth maps + intrinsics), "
                         "instead of loose photos")
    ap.add_argument("--depth-weight", type=float, default=1.0,
                    help="strength of the measured-depth term when the capture has depth maps (0 = ignore them)")
    ap.add_argument("--depth-refine", action="store_true",
                    help="after the fit, also move the skin freely towards the measured depth (can express shapes "
                         "outside the identity basis, at the cost of vertices sliding along the surface)")
    ap.add_argument("--out", type=Path, default=Path("out/avatar"))
    ap.add_argument("--fov", type=float, help="vertical field of view of the photos, degrees")
    ap.add_argument("--focal35", type=float, help="35 mm equivalent focal length of the photos")
    ap.add_argument("--template", choices=("ict", "male_base"), default="ict",
                    help="head template: ict = ICT-FaceKit Light (identity basis, all parts); male_base = the first, hand-made one")
    ap.add_argument("--normal-weight", type=float, default=2.0,
                    help="strength of the surface-normal term (0 = landmarks only); needs the DAViD normal model "
                         "in assets/models and a template with an identity basis")
    ap.add_argument("--keep-photo-lighting", action="store_true",
                    help="do not remove the photos' smooth lighting from the skin texture")
    ap.add_argument("--no-skin-mask", action="store_true", help="bake every visible pixel, not only facial skin")
    ap.add_argument("--keep-cards", action="store_true",
                    help="keep the template's hair and eyebrow card geometry (hidden by default: the photo's "
                         "brows are baked into the skin, and SceneKit draws the hair cards as opaque blocks)")
    ap.add_argument("--no-scn", action="store_true", help="skip the .scn conversion (needs the Swift toolchain)")
    args = ap.parse_args()
    out = args.out if args.out.is_absolute() else ROOT / args.out
    out.mkdir(parents=True, exist_ok=True)
    timing, t0 = {}, time.time()

    tpl = get_template(args.template)
    binding = load_or_build_binding(tpl, binding_cache(args.template))
    timing["load"] = time.time() - t0

    t = time.time()
    views, names, sources = [], [], []
    try:
        shots = []
        if args.capture:
            try:
                shots = load_capture(args.capture)
            except ValueError as e:
                raise BadInput(str(e))
            for shot in shots:
                views.append(View(shot.image, shot.obs, shot.fov_y_deg, intr=shot.K, depth=shot.depth, depth_K=shot.depth_K))
                names.append(shot.name)
                sources.append(f"{shot.fov_y_deg:.1f} deg (capture intrinsics)")
        for path in args.photos:
            img, fov, source = load_photo(path, args.fov, args.focal35)
            obs = detect_face(img)
            if obs is None:
                raise BadInput(f"{path.name}: no face found")
            views.append(View(img, obs, fov))
            names.append(path.name)
            sources.append(f"{fov:.1f} deg ({source})")
        if len(views) < 2:
            raise BadInput("at least two photos from different angles are needed")
        warnings = check_views(views, names)
        timing["landmarks"] = time.time() - t

        t = time.time()
        skin = [skin_mask(v.image) for v in views]
        use_normals = args.normal_weight > 0 and tpl.identity_modes is not None and NORMAL_MODEL.exists()
        if use_normals:       # how the surface slopes in each photo: the depth cue landmarks lack
            tn = time.time()
            for v, m in zip(views, skin):
                v.normals, valid = estimate_normals(v.image, v.obs)
                v.normal_mask = valid * m              # facial skin only: no hair, glasses or clothing
            timing["normals"] = time.time() - tn
        elif args.normal_weight > 0 and tpl.identity_modes is not None:
            warnings.append("surface-normal model not found; fitted from landmarks only")
        has_depth = any(v.depth is not None for v in views)
        if has_depth and tpl.identity_modes is None:
            warnings.append("this template cannot use depth maps; they were ignored")
        if tpl.identity_modes is not None:
            res = fit_identity(tpl, binding, views, normal_weight=args.normal_weight if use_normals else 0.0,
                               depth_weight=args.depth_weight if has_depth else 0.0)
            if has_depth and args.depth_weight > 0 and args.depth_refine:
                res = refine_surface_with_depth(tpl, binding, res)
        else:
            res = fit(tpl, binding, views)
        res.points, lip_dose = close_neutral_lips(tpl, res.points, res.blend_offsets)
        res.log["neutral_lip_closing"] = round(lip_dose, 4)
        timing["fit_and_blendshapes"] = time.time() - t
        yaws = [v.yaw_deg() for v in views]
        if max(yaws) - min(yaws) < 20:
            raise BadInput(f"the photos are all from nearly the same angle (yaw {min(yaws):.0f}..{max(yaws):.0f} deg); "
                           "turn the head about 30 deg to each side")
        for v, n in zip(views, names):
            if v.rms_px > 0.03 * float(np.ptp(v.obs.points[:, 1])):
                warnings.append(f"{n}: landmarks fit poorly ({v.rms_px:.1f} px); the photo may be blurred or occluded")
    except BadInput as e:
        (out / "report.json").write_text(json.dumps({"ok": False, "reason": str(e)}, indent=2))
        print(f"REJECTED: {e}")
        sys.exit(2)

    t = time.time()
    masks = None if args.no_skin_mask else skin
    texture, cover, coverage = bake_texture(tpl, res.points, [without_eyeballs(v) for v in views], skin_masks=masks,
                                            face_points=binding.positions(tpl, res.points)[binding.valid],
                                            delight=not args.keep_photo_lighting)
    timing["texture"] = time.time() - t

    t = time.time()
    iris = iris_color(views)
    usdz = scn = None
    if tpl.name == "male_base":           # the first template goes through USD, as before
        hide = () if args.keep_cards else ("Eyebrows", "Male_Hair", "Hair_Cap", "Eyeshadow")
        eyes = eye_texture(tpl, res.points, iris)
        usdz = export_usdz(tpl, res.points, res.blend_offsets, texture, out, hide_subsets=hide,
                           extra_textures={EYE_TEXTURE_NAME: eyes})
        timing["export"] = time.time() - t
        if not args.no_scn and shutil.which("swift"):
            # SceneKit does not draw this USDZ directly; the app bundles the re-saved .scn form.
            t = time.time()
            scn = out / "avatar.scn"
            done = subprocess.run(["swift", str(ROOT / "tools/usdz_to_scn.swift"), str(usdz), str(scn)],
                                  capture_output=True, text=True)
            if done.returncode != 0 or not scn.exists():
                warnings.append("could not convert to .scn: " + done.stdout.strip()[-200:])
                scn = None
            timing["scn_conversion"] = time.time() - t
        preview = {tpl.skin: texture, "Eyeball_L": eyes, "Eyeball_R": eyes}
    else:                                 # arrays -> SceneKit scene, the way a phone would load it
        good = cover > 0.8
        tone = np.median(texture[good], axis=0) if good.sum() > 1000 else np.array(tpl.flat_colors[tpl.skin]) * 255
        flat = np.broadcast_to(tone.astype(np.uint8), (8, 8, 3)).copy()
        scn = export_scn(tpl, res.points, res.blend_offsets, out, textures={tpl.skin: texture},
                         colors={s: tuple(tone / 255) for s in tpl.skin_extra}, iris_rgb=tuple(iris / 255),
                         build=not args.no_scn and shutil.which("swift") is not None)
        timing["export"] = time.time() - t
        preview = {tpl.skin: texture, **{s: flat for s in tpl.skin_extra}}

    if shots and any(s.depth is not None for s in shots):      # does each depth map sit on its photo?
        save_image(out / "capture_check.png", np.concatenate([depth_overlay(s) for s in shots], axis=1))
    save_image(out / "skin_texture.png", texture)
    save_image(out / "comparison.png", comparison_sheet(tpl, res.points, preview, views, tuple(iris / 255)))
    np.savez(out / "fit.npz", points=res.points, blend_offsets=res.blend_offsets)
    settings = {"template": tpl.name, **rig_settings(tpl, res.points, res.blend_offsets)}     # read by playback (speak.py)
    (out / "rig_settings.json").write_text(json.dumps(settings, indent=2))
    timing["total"] = time.time() - t0
    report = {"ok": True, "template": tpl.name, "avatar_usdz": str(usdz) if usdz else None,
              "avatar_scn": str(scn) if scn else None, "photos": names, "field_of_view": sources, "warnings": warnings,
              "skin_texture_from_photos_pct": round(100 * float(coverage), 1),
              "rig_check": rig_check(tpl, res.points, res.blend_offsets), "rig_settings": settings,
              "fit": res.log, "seconds": {k: round(v, 2) for k, v in timing.items()}}
    (out / "report.json").write_text(json.dumps(report, indent=2))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
