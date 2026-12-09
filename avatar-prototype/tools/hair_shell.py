"""Tries the hair shell (avatarproto/hair.py) on a capture that holds the phone's own fit, and draws it for looking at.

    hair_shell.py <capture session folder> [--out out/hair/<name>] [--no-depth] [--carried]

The session has to hold device_fit.pack (the fitted head, the cameras and the depth maps the phone used) and its
photos; the skin texture is taken from its avatar folder when there is one. Written to the output folder:
sheet.jpg (each photo, the avatar as it is and the avatar with its hair from that photo's camera, then both from
angles no photo was taken from), hair_texture.png and notes.json (what was measured). --no-depth leaves the depth
sensor out, as on a phone without one: the hair's thickness then comes from its outline alone (and hair that hangs
down is carried by the neck and the shoulders, as with --carried: the curtain needs the sensor). --carried: hair that
hangs down is carried by the neck and the shoulders (the first way tried) instead of by a curtain of its own.

Pictures of people stay under out/ (not in the repository).
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from types import SimpleNamespace

import numpy as np
from PIL import Image, ImageDraw, ImageOps

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

from avatarproto import hair  # noqa: E402
from avatarproto.fit import View  # noqa: E402
from avatarproto.pack import read_pack  # noqa: E402
from avatarproto.render import orbit_camera, render  # noqa: E402
from avatarproto.scene import head_center, template_items  # noqa: E402
from avatarproto.templates import get_template  # noqa: E402


def load_views(session: Path, pack: dict) -> list[View]:
    photos = sorted(p for p in session.glob("*.jpg") if p.stem[:2].isdigit())
    views = []
    for k in range(int(pack["view_count"][0])):
        w, h = (int(x) for x in pack[f"v{k}_size"])
        image = ImageOps.exif_transpose(Image.open(photos[k])).convert("RGB")
        if image.width > image.height:
            image = image.rotate(-90, expand=True)
        fx, fy, cx, cy = (float(x) for x in pack[f"v{k}_K"])
        K = np.array([[fx, 0, cx], [0, fy, cy], [0, 0, 1]])
        depth = np.asarray(pack[f"v{k}_depth"], np.float32) if f"v{k}_depth" in pack else None
        views.append(View(image=np.asarray(image.resize((w, h))), obs=SimpleNamespace(points=np.asarray(pack[f"v{k}_landmarks"], np.float64)),
                          fov_y_deg=float(np.degrees(2 * np.arctan(h / (2 * fy)))), K=K, R=np.asarray(pack["R"][k], np.float64),
                          t=np.asarray(pack["t"][k], np.float64), depth=depth))
    return views


def segment(views: list[View]) -> list[np.ndarray]:
    import mediapipe as mp
    from mediapipe.tasks import python as mpt
    from mediapipe.tasks.python import vision
    seg = vision.ImageSegmenter.create_from_options(vision.ImageSegmenterOptions(
        base_options=mpt.BaseOptions(model_asset_path=str(ROOT / "assets/models/selfie_multiclass.tflite")), output_category_mask=True))
    return [seg.segment(mp.Image(image_format=mp.ImageFormat.SRGB, data=np.ascontiguousarray(v.image))).category_mask.numpy_view().squeeze().copy() for v in views]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("session", type=Path)
    ap.add_argument("--out", type=Path)
    ap.add_argument("--no-depth", action="store_true")
    ap.add_argument("--carried", action="store_true")
    args = ap.parse_args()
    out = args.out or ROOT / "out" / "hair" / args.session.name
    out.mkdir(parents=True, exist_ok=True)
    tpl = get_template("ict")
    pack = read_pack(args.session / "device_fit.pack")
    points = np.asarray(pack["points"], np.float64)
    views = load_views(args.session, pack)
    classes = segment(views)

    seen = hair.observe(tpl, points, views, classes, use_depth=not args.no_depth)
    shell = hair.shell(tpl, points, seen)
    curtain = None
    if shell.notes["hangs_down"] and not args.carried and not args.no_depth:
        # Hair that hangs down: a curtain of its own carries it, and the head's hair stays on the head.
        seen = hair.observe(tpl, points, views, classes, outline_above=seen["floor"] + 0.02)
        curtain = hair.curtain(tpl, points, seen)
        if curtain is not None:
            shell = hair.shell(tpl, points, seen, carry_hanging=False)
    texture, from_photos = hair.bake(tpl, points, shell, views, classes, others=[hair.curtain_item(curtain)] if curtain else None)
    Image.fromarray(texture).save(out / "hair_texture.png")
    notes = dict(shell.notes, texture_from_photos=from_photos, depth_used=not args.no_depth)
    curtain_texture = None
    if curtain is not None:
        curtain_texture, curtain_from_photos = hair.bake_curtain(tpl, points, curtain, views, classes, others=[hair.shell_item(shell)])
        Image.fromarray(curtain_texture).save(out / "curtain_texture.png")
        notes["curtain"] = dict(curtain.notes, texture_from_photos=curtain_from_photos, triangles=int(len(curtain.tris)))
        print("curtain: %d cells measured, %d with hair, from %.0f mm above the mouth down to %.0f mm below it; %.0f mm from the head's axis (middle); %.0f %% of its texture from the photos" % (
            curtain.notes["cells_measured"], curtain.notes["cells_with_hair"], (curtain.notes["top"] - seen["floor"]) * 1000,
            (seen["floor"] - curtain.notes["bottom"]) * 1000, curtain.notes["radius_mm"][1], 100 * curtain_from_photos))
    (out / "notes.json").write_text(json.dumps(notes, indent=1))
    for line in shell.notes["views"]:
        print("view", line)
    print("hair on %d of the head's %d vertices, measured on %d; typical thickness %.1f mm, most %.1f mm; %.0f %% of the hair's texture from the photos; %s" % (
        notes["hair_vertices"], notes["head_vertices"], notes["measured_vertices"], notes["typical_mm"], notes["most_mm"], 100 * from_photos,
        "hair that hangs down" if notes["hangs_down"] else "hair on the head only"))

    textures = {}
    face = args.session / "avatar" / "M_Face.rgba"
    if face.exists():
        raw = np.fromfile(face, np.uint8)
        side = int(round((len(raw) / 4) ** 0.5))
        textures[tpl.skin] = raw.reshape(side, side, 4)[..., :3].copy()
    elif (args.session / "device_texture.png").exists():
        textures[tpl.skin] = np.asarray(Image.open(args.session / "device_texture.png").convert("RGB"))
    bald = template_items(tpl, points, textures=textures)
    with_hair = bald + [hair.shell_item(shell, texture)] + ([hair.curtain_item(curtain, curtain_texture)] if curtain else [])
    centre = head_center(tpl, points)
    tile = (360, 480)
    rows = []
    for v in views:
        cam = v.camera()
        rows.append([Image.fromarray(v.image)] + [Image.fromarray(render(items, cam).color) for items in (bald, with_hair)])
    turned = [("70 derece yandan", 70, 0), ("arkadan", 180, 0), ("-70 derece yandan", -70, 0), ("yukaridan 50 derece", 0, 50), ("profil", 90, 0), ("arkadan 135", 135, 10)]
    extra = []
    for label, yaw, pitch in turned:
        cam = orbit_camera(centre, yaw_deg=yaw, pitch_deg=pitch, distance=1.0, fov_y_deg=22.0, width=tile[0] * 2, height=tile[1] * 2)
        for items in (bald, with_hair):
            picture = Image.fromarray(render(items, cam).color)
            ImageDraw.Draw(picture).text((10, 10), label, fill=(255, 255, 0))
            extra.append(picture)
    # Three rows: each photo with the avatar as it is and with its hair, from that photo's camera; beside them, the
    # two avatars from an angle no photo was taken from.
    sheet = Image.new("RGB", (tile[0] * 7, tile[1] * 3), (24, 24, 24))
    for r, row in enumerate(rows[:3]):
        for c, picture in enumerate(row):
            sheet.paste(picture.resize(tile), (c * tile[0], r * tile[1]))
    for i, picture in enumerate(extra):
        sheet.paste(picture.resize(tile), ((3 + i % 4) * tile[0], (i // 4) * tile[1]))
    sheet.save(out / "sheet.jpg", quality=90)
    print("wrote", out / "sheet.jpg")


if __name__ == "__main__":
    main()
