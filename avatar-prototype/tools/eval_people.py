"""Makes the avatar of every person in a folder of iPhone captures, as the phone does, and checks each one.

    eval_people.py <folder with one capture session per person> [--out out/people] [--size 448]

The work plan asks that eight people in ten get a usable avatar without anything being corrected by hand.
There is no scan of these people, so this tool gathers what can be said without one, per person:

* THE AVATAR ITSELF, made here with the shared C++ code from the capture's photos, face points and depth
  maps (core/build/capture_cli, what both phone apps run; no predicted normals, as on the iPhone since
  4 Dec 2026), then drawn in six poses next to the person's own front photo: one sheet per person and one
  for all of them, for looking at.
* RIG CHECKS, measured on the fitted head with the rig's own shapes (millimetres):
    - how far apart the lids are at rest and with eyeBlink at 1, per eye: does a blink shut the eye, and by how
      much does the upper lid run past the lower one (negative numbers; the template's own lids end 0.1-0.3 mm apart);
    - how far apart the inner lips are at rest, and the mouthClose the renderer adds to shut them;
    - how far jawOpen at 1 opens the mouth.
* THE FIT: how far the person is from the average face (rms of the identity coefficients), how much of the
  skin texture came from the photographs, and, where the session holds the phone's own result
  (device_fit.pack), how far the phone's head is from the one made here, over the face.
* THE LIGHT IN THE ROOM, as far as it ends up in the skin: how much yellower one cheek is than the other
  (CIELAB b*, the blue-yellow axis; a difference of 2 can just be seen side by side), in the front photo and
  in the baked texture. The texture keeps the light the photos were taken in: a room lit warm from one side
  gives a face that is warm on one side under any light the avatar is later drawn in.

How close the fitted face is to the depth sensor's measurement is a separate, slower measurement:
tools/eval_no_david.py on the same folder (each shot scored against a depth map the fit did not see).

Pictures of people stay under out/ (not in the repository). Sessions are named by their folder.
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

import cv2
import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
# AVC_CLI_DIR: a folder holding fit_cli, texture_cli, avatar_cli, capture_cli and speech_cli of another writing of the
# shared code (the Swift or the Kotlin one), to hold it to the same checks. The C++ programs in core/build otherwise.
CLI_DIR = Path(__import__("os").environ.get("AVC_CLI_DIR") or ROOT / "core/build").resolve()
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tools"))
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.capture import load_capture  # noqa: E402
from avatarproto.fit import _LocalNormals  # noqa: E402
from avatarproto.landmarks import class_masks  # noqa: E402
from avatarproto.lips import LipGauge  # noqa: E402
from avatarproto.pack import read_pack, write_pack  # noqa: E402
from avatarproto.templates import binding_cache, get_template, measurable  # noqa: E402
from eval_no_david import laid_on  # noqa: E402
from render_device_avatar import render  # noqa: E402

LIDS = {"left": "eyeBlinkLeft", "right": "eyeBlinkRight"}
POSES = [("dinlenen", 0.0, {}), ("soldan", -32.0, {}), ("sağdan", 32.0, {}),
         ("göz kapalı", 0.0, {"eyeBlinkLeft": 1.0, "eyeBlinkRight": 1.0}),
         ("gülümseme", 14.0, {"mouthSmileLeft": 0.8, "mouthSmileRight": 0.8, "cheekSquintLeft": 0.4, "cheekSquintRight": 0.4}),
         ("konuşma", -14.0, {"jawOpen": 0.45, "mouthFunnel": 0.3, "browInnerUp": 0.3})]


def capture_pack(shots, reach_mm: float = 65.0) -> dict:
    """What the iPhone hands to the shared code: upright photos, face points, skin and hair masks, depth maps.
    reach_mm: how far from a face landmark the skin texture is taken from the photos (the apps' 65 mm for three
    photos; beyond the face itself, 24, the neck's skin counts as skin and nothing is taken from lower than 5 mm under
    the jaw line, as in the apps)."""
    pack = {"view_count": np.array([len(shots)], np.int32), "texture_reach": np.array([reach_mm / 1000], np.float32)}
    far = reach_mm > 24.5
    if far:
        pack["texture_below_chin"] = np.array([0.005], np.float32)
    for i, s in enumerate(shots):
        p = f"v{i}_"
        h, w = s.image.shape[:2]
        pack[p + "size"] = np.array([w, h], np.int32)
        pack[p + "K"] = np.array([s.K[0, 0], s.K[1, 1], s.K[0, 2], s.K[1, 2]], np.float32)
        pack[p + "landmarks"] = s.obs.points.astype(np.float32)
        pack[p + "image"] = np.ascontiguousarray(s.image)
        skin, hair, body = class_masks(s.image, (3, 1, 2))
        pack[p + "skin_mask"] = (np.minimum(skin + body, 1) if far else skin).astype(np.float32)
        pack[p + "hair_mask"] = hair.astype(np.float32)
        pack[p + "body_mask"] = body.astype(np.float32)        # for the hair (core/src/hair.cpp)
        if far:
            pack[p + "face_mask"] = skin.astype(np.float32)    # the facial skin alone, for the hair
        if s.depth is not None:
            pack[p + "depth"] = np.nan_to_num(s.depth, nan=0.0).astype(np.float32)
            pack[p + "depth_K"] = np.array([s.depth_K[0, 0], s.depth_K[1, 1], s.depth_K[0, 2], s.depth_K[1, 2]], np.float32)
    return pack


def lid_gap(tpl, points: np.ndarray, offsets: np.ndarray, shape: str, visible: np.ndarray) -> tuple[float, float]:
    """Vertical distance in mm between the upper and the lower lid's edge in the middle of the eye that `shape`
    shuts: at rest, and with the shape at 1 (negative: the upper lid has passed the lower one)."""
    move = offsets[tpl.blend_names.index(shape)]
    travel = np.linalg.norm(move, axis=1)
    skin = tpl.subset_vertices(tpl.skin)
    top = skin[travel[skin].argmax()]                         # the middle of the upper lid's edge: what the shape moves most
    column = skin[np.abs(points[skin, 0] - points[top, 0]) < 0.0025]
    upper = column[travel[column] > 0.6 * travel[top]]
    below = (points[column, 2] < points[top, 2] - 0.002) & (points[column, 2] > points[top, 2] - 0.02)
    lower = column[below & (travel[column] < 0.5 * travel[top]) & visible[column]]
    shut = points + move
    return (float((points[upper, 2].min() - points[lower, 2].max()) * 1000), float((shut[upper, 2].min() - shut[lower, 2].max()) * 1000))


CHEEKS = (50, 280)                                   # MediaPipe's points in the middle of the two cheeks
CHEEK_BOXES = ((0.293, 0.391), (0.609, 0.707), (0.371, 0.488))   # the same two patches in the ICT texture: x of one, x of the other, y; fractions of its side


def cheek_colours(shot, texture: np.ndarray) -> dict:
    """b* of one cheek minus the other's, in the front photo and in the baked texture (see the top of the file)."""
    def b_star(rgb):
        return float(cv2.cvtColor(np.ascontiguousarray(rgb[..., :3]), cv2.COLOR_RGB2LAB)[..., 2].astype(np.float32).mean())
    pts = shot.obs.points
    r = max(int(0.04 * np.ptp(pts[:, 1])), 4)
    photo = [b_star(shot.image[max(int(pts[i, 1]) - r, 0):int(pts[i, 1]) + r, max(int(pts[i, 0]) - r, 0):int(pts[i, 0]) + r]) for i in CHEEKS]
    side = texture.shape[0]
    (a0, a1), (b0, b1), (y0, y1) = [(int(lo * side), int(hi * side)) for lo, hi in CHEEK_BOXES]
    baked = [b_star(texture[y0:y1, a0:a1]), b_star(texture[y0:y1, b0:b1])]
    return {"photo_b_difference": abs(photo[0] - photo[1]), "texture_b_difference": abs(baked[0] - baked[1])}


def face_crop(shot, side: int) -> np.ndarray:
    """The person's front photo, cut square around the face points."""
    pts = shot.obs.points
    cx, cy = pts[:, 0].mean(), pts[:, 1].mean()
    half = 0.95 * max(np.ptp(pts[:, 0]), np.ptp(pts[:, 1]))
    h, w = shot.image.shape[:2]
    box = [int(round(v)) for v in (cx - half, cy - half * 1.05, cx + half, cy + half * 0.95)]
    canvas = Image.new("RGB", (box[2] - box[0], box[3] - box[1]), (40, 40, 40))
    canvas.paste(Image.fromarray(shot.image[max(box[1], 0):min(box[3], h), max(box[0], 0):min(box[2], w), :3]), (max(-box[0], 0), max(-box[1], 0)))
    return np.asarray(canvas.resize((side, side), Image.LANCZOS))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder")
    ap.add_argument("--out", default="out/people")
    ap.add_argument("--size", type=int, default=448, help="side of every picture on the sheets, pixels")
    ap.add_argument("--scene", default="ev")
    args = ap.parse_args()
    src = Path(args.folder)
    sessions = sorted((p for p in src.iterdir() if (p / "01_on.jpg").exists()), key=lambda p: (len(p.name), p.name))
    out = ROOT / args.out
    out.mkdir(parents=True, exist_ok=True)
    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    names = tpl.blend_names
    offsets = tpl.blend_offsets
    skin = tpl.subset_vertices(tpl.skin)
    lm = binding.positions(tpl)[binding.valid]
    visible = measurable(tpl.name)
    face = skin[(np.linalg.norm(tpl.points[skin][:, None] - lm[None], axis=2).min(1) < 0.02) & visible[skin]]

    results, rows = {}, []
    for folder in sessions:
        shots = load_capture(folder)[:3]
        work = out / folder.name
        (work / "avatar").mkdir(parents=True, exist_ok=True)
        write_pack(work / "capture_input.pack", capture_pack(shots))
        run = subprocess.run([str(CLI_DIR / "capture_cli"), str(ROOT / "assets/core/template_ict.pack"), str(work / "capture_input.pack"),
                              str(ROOT / "assets/core/render_ict"), str(work / "avatar"), str(work / "result.pack")], capture_output=True, text=True)
        (work / "capture_input.pack").unlink()          # three photos and depth maps: not kept twice
        if run.returncode != 0:
            print(f"{folder.name}: no avatar ({run.stderr.strip()})", flush=True)
            results[folder.name] = {"error": run.stderr.strip()}
            continue
        report = run.stdout.strip()
        fit = read_pack(work / "result.pack")
        points = fit["points"].astype(np.float64)
        row = {"report": report, "shots": len(shots), "with_depth": all(s.depth is not None for s in shots),
               "coefficient_rms": float(np.sqrt((fit["coefficients"] ** 2).mean())),
               "texture_coverage": float(report.rsplit("coverage ", 1)[1]) if "coverage " in report else None}

        for eye, shape in LIDS.items():
            row[f"lid_gap_rest_{eye}_mm"], row[f"lid_gap_blink_{eye}_mm"] = lid_gap(tpl, points, offsets, shape, visible)
        gauge = LipGauge(tpl, points, offsets)
        close = names.index("mouthClose")
        row["lip_gap_rest_mm"] = gauge.neutral_gap
        row["mouth_close_added"] = float(max(gauge.neutral_gap + 0.2, 0.0) / -gauge.per_shape[close]) if gauge.neutral_gap > 0.1 else 0.0
        row["jaw_open_mm_per_unit"] = float(gauge.per_shape[names.index("jawOpen")])

        # The phone's own head for this session, where it was kept, against the one made here.
        phone = folder / "device_fit.pack"
        if phone.exists():
            theirs = read_pack(phone)
            if theirs["points"].shape == points.shape:
                local = _LocalNormals(tpl.tris, face, len(points))
                on = laid_on(theirs["points"][face].astype(np.float64), points[face])
                apart = np.abs(((on - points[face]) * local(points)).sum(1)) * 1000
                row["phone_head_mm"] = {"mean": float(apart.mean()), "p95": float(np.percentile(apart, 95)), "max": float(apart.max()),
                                        "phone_used_normals": "v0_normals" in theirs}

        baked = np.fromfile(work / "avatar" / "texture.rgb", np.uint8)
        side = int(round((baked.size // 3) ** 0.5))
        row["cheeks"] = cheek_colours(shots[0], baked.reshape(side, side, 3))

        frames = render(work / "avatar", args.scene, args.size, [(yaw, weights) for _, yaw, weights in POSES])
        strip = np.concatenate([face_crop(shots[0], args.size)] + list(frames), axis=1)
        Image.fromarray(strip).save(work / "sheet.jpg", quality=90)
        rows.append((folder.name, strip))
        results[folder.name] = row
        (out / "results.json").write_text(json.dumps(results, indent=1))
        lids = " / ".join(f"{row[f'lid_gap_rest_{e}_mm']:.1f} -> {row[f'lid_gap_blink_{e}_mm']:+.1f}" for e in LIDS)
        print(f"{folder.name}: {report}\n    lids at rest -> blinking, mm (left / right): {lids}; lips at rest {row['lip_gap_rest_mm']:+.2f} mm apart, "
              f"mouthClose added {row['mouth_close_added']:.3f}; jawOpen opens {row['jaw_open_mm_per_unit']:.1f} mm; one cheek yellower than the other by "
              f"{row['cheeks']['photo_b_difference']:.0f} b* in the front photo, {row['cheeks']['texture_b_difference']:.0f} in the texture"
              + (f"; the phone's head differs by mean {row['phone_head_mm']['mean']:.2f} mm (95% {row['phone_head_mm']['p95']:.2f})"
                 f"{' [the phone used predicted normals]' if row['phone_head_mm']['phone_used_normals'] else ''}" if "phone_head_mm" in row else ""), flush=True)

    if rows:
        label = 96
        sheet = Image.new("RGB", (label + rows[0][1].shape[1], args.size * len(rows) + 28), (20, 20, 20))
        draw = ImageDraw.Draw(sheet)
        for k, title in enumerate(["fotoğraf"] + [p[0] for p in POSES]):
            draw.text((label + k * args.size + 8, 8), title, fill=(230, 230, 230))
        for r, (name, strip) in enumerate(rows):
            sheet.paste(Image.fromarray(strip), (label, 28 + r * args.size))
            draw.text((10, 28 + r * args.size + args.size // 2), name, fill=(255, 255, 255))
        sheet.save(out / "people.jpg", quality=88)
        print(f"\n{len(rows)} avatars; sheet: {out / 'people.jpg'}; numbers: {out / 'results.json'}")


if __name__ == "__main__":
    main()
