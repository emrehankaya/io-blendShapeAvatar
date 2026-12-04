"""Makes a generated avatar speak a WAV file and writes a review video with sound.

    python speak.py out/kisi1 clip.wav [more.wav ...]
    python speak.py out/kisi1 clip.wav --clamp --smooth-ms 36 --closures out/closures --compare-to no-closures

The jawOpen multiplier is worked out per avatar from rig_settings.json (written
when the avatar is made): --jaw-opening-mm says how many millimetres the lips
should open for a model output of 0.1. --jaw-gain forces a fixed multiplier.

Audio -> blendshapes uses the iOS app's own mel code and Core ML model
(tools/wav2blend). By default the video shows the reference rig and the avatar
side by side, driven by the same values, next to the live values and the
waveform. --compare-to changes the left picture to the same avatar driven the
way the app drives it today ("app": jawOpen x10, no limit, no smoothing) or
with the chosen settings but without the M/B/P closure layer ("no-closures").

--closures points at the folder written by tools/align_bilabials.py: one
<clip>.closures.json per clip with the intervals in which the lips must be shut.
Output: <avatar_dir>/<out-name>/<clip>.mp4 (+ .json with the values, .sync.json).
"""
from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
from pathlib import Path

import numpy as np

from avatarproto.lips import apply_closures, closure_envelope, jaw_gain, rig_settings
from avatarproto.export_scn import export_scn
from avatarproto.templates import get_template

ROOT = Path(__file__).resolve().parent
APP = Path.home() / "Desktop/BlendShapeAvatarVideo/BlendShapeAvatarVideo"
WAV2BLEND = ROOT / "tools/wav2blend/.build/release/wav2blend"
REFERENCES = {"male_base": ROOT / "out/template_ref/avatar.scn", "ict": ROOT / "out/template_ref_ict/avatar.scn"}
APP_JAW_GAIN = 10.0


def run(cmd, **kw):
    done = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, **kw)
    if done.returncode != 0:
        sys.exit(f"FAILED: {' '.join(str(c) for c in cmd)}\n{done.stdout[-600:]}\n{done.stderr[-600:]}")
    return done.stdout.strip()


def shape_take(path: Path, clamp: bool, smooth_ms: float, closures: list[dict] | None = None,
               seal_ratio: float = 1.0) -> None:
    """Applies the playback-side shaping to a take's blendshape_scores, in place.

    Smoothing is a one-pole low-pass with time constant `smooth_ms`, so it behaves
    the same at any frame rate. It is causal (usable live) and therefore delays
    the motion by roughly its time constant.
    """
    data = json.loads(path.read_text())
    scores = np.array(data["blendshape_scores"], dtype=np.float64)
    if clamp:
        scores = np.clip(scores, 0.0, 1.0)
    if smooth_ms > 0:
        keep = float(np.exp(-(1000.0 / float(data.get("fps", 30))) / smooth_ms))
        for i in range(1, len(scores)):
            scores[i] = keep * scores[i - 1] + (1 - keep) * scores[i]
    if closures:      # last, so smoothing cannot blur a closure that lasts only a frame or two
        env = closure_envelope(len(scores), float(data.get("fps", 30)), closures)
        scores = apply_closures(data["blendshape_names"], scores, env, seal_ratio)
    data.update({"blendshape_scores": scores.tolist(), "clamp": clamp, "smooth_ms": smooth_ms,
                 "closures_applied": len(closures or [])})
    path.write_text(json.dumps(data))


def render(scene: Path, take: Path, folder: Path, renderer: str = "scenekit", preset: str = "ev") -> Path:
    """Draws every frame of a take into `folder` as PNGs, with SceneKit or with Filament."""
    shutil.rmtree(folder, ignore_errors=True)
    if renderer == "filament":
        from PIL import Image

        from avatarproto.filament_scene import render as filament_render
        data = json.loads(Path(take).read_text())
        frames = [{"yaw": 0.0, "weights": dict(zip(data["blendshape_names"], row))} for row in data["blendshape_scores"]]
        pixels = filament_render(Path(scene).parent / "avatar_data", preset, frames, size=(640, 640))
        folder.mkdir(parents=True)
        for i, img in enumerate(pixels):
            Image.fromarray(img).save(folder / f"f{i:04d}.png")
        return folder
    run(["swift", ROOT / "tools/scenekit_play.swift", scene, take, folder])
    return folder


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("avatar_dir", type=Path, help="folder written by run.py (contains avatar.scn)")
    ap.add_argument("wavs", nargs="+", type=Path)
    ap.add_argument("--model", type=Path, default=APP / "mel2blendshape.mlpackage")
    ap.add_argument("--names", type=Path, default=APP / "blendshape_names.json")
    ap.add_argument("--jaw-opening-mm", type=float, default=10.0,
                    help="lip opening, in mm, that a model jawOpen of 0.1 should give; the jawOpen "
                         "multiplier is worked out from this for the avatar at hand")
    ap.add_argument("--jaw-gain", type=float, help="fixed jawOpen multiplier instead (the app uses 10)")
    ap.add_argument("--clamp", action="store_true", help="limit every weight to 0..1 (the app does not)")
    ap.add_argument("--smooth-ms", type=float, default=0.0, help="low-pass time constant in ms (0 = off, as in the app)")
    ap.add_argument("--closures", type=Path, help="folder with <clip>.closures.json (M/B/P intervals)")
    ap.add_argument("--compare-to", choices=("reference", "app", "no-closures", "scenekit"), default="reference",
                    help="what the left picture shows (scenekit: the same take drawn by SceneKit, for --renderer filament)")
    ap.add_argument("--renderer", choices=("scenekit", "filament"), default=None,
                    help="default: filament when the avatar has an avatar_data folder, else scenekit")
    ap.add_argument("--scene", choices=("ev", "ofis", "dis"), default="ev", help="Filament scene preset")
    ap.add_argument("--out-name", default="audio", help="subfolder of the avatar folder to write into")
    args = ap.parse_args()
    avatar_dir = args.avatar_dir if args.avatar_dir.is_absolute() else ROOT / args.avatar_dir
    scn = avatar_dir / "avatar.scn"
    if not scn.exists():
        sys.exit(f"{scn} not found; run run.py first")

    if not WAV2BLEND.exists():
        run(["swift", "build", "-c", "release"], cwd=ROOT / "tools/wav2blend")

    out = avatar_dir / args.out_name
    out.mkdir(exist_ok=True)
    settings_file = avatar_dir / "rig_settings.json"
    if settings_file.exists():
        settings = json.loads(settings_file.read_text())
    else:                                   # avatar made before run.py wrote this file
        fit = np.load(avatar_dir / "fit.npz")
        settings = {"template": "male_base", **rig_settings(get_template("male_base"), fit["points"], fit["blend_offsets"])}
        settings_file.write_text(json.dumps(settings, indent=2))
    template = settings.get("template", "male_base")
    renderer = args.renderer or ("filament" if (avatar_dir / "avatar_data").exists() else "scenekit")
    if renderer == "filament" and not (avatar_dir / "avatar_data").exists():
        sys.exit("the Filament renderer needs an avatar made with the ict template (avatar_data folder)")
    draw = {"renderer": renderer, "preset": args.scene}
    reference = REFERENCES[template]
    if args.compare_to == "reference" and not reference.exists():      # the untouched template, same export path
        if template == "ict":
            tpl = get_template("ict")
            export_scn(tpl, tpl.points, tpl.blend_offsets, reference.parent)
        else:
            run([sys.executable, ROOT / "tools/export_template.py", reference.parent])
    seal_ratio = settings["mouth_close_seal_ratio"]
    if args.jaw_gain is not None:
        gain, setting = args.jaw_gain, f"×{args.jaw_gain:g}"
    else:
        gain = jaw_gain(settings, args.jaw_opening_mm)
        setting = f"otomatik ×{gain:.2f}"
    print(f"avatar: jawOpen=1 opens the lips {settings['jaw_open_mm_per_unit']:.1f} mm, seal ratio {seal_ratio:.2f} -> jawOpen gain {gain:.2f}")
    setting += (", sınırlı" if args.clamp else "") + (f", yumuşatma {args.smooth_ms:g} ms" if args.smooth_ms else "")
    for wav in args.wavs:
        take = out / f"{wav.stem}.json"
        print(wav.name, "|", run([WAV2BLEND, args.model, args.names, wav, take, 30, gain]))
        closures, closure_file = None, None
        if args.closures:
            closure_file = args.closures / f"{wav.stem}.closures.json"
            if not closure_file.exists():
                sys.exit(f"{closure_file} not found; run tools/align_bilabials.py first")
            closures = json.loads(closure_file.read_text())["closures"]
        plain = out / f"_{wav.stem}_plain.json"
        shutil.copy(take, plain)
        shape_take(plain, args.clamp, args.smooth_ms)                       # chosen settings, no closure layer
        shape_take(take, args.clamp, args.smooth_ms, closures, seal_ratio)
        right = render(scn, take, out / f"_{wav.stem}_right", **draw)
        mbp = " + M/B/P" if closures else ""
        if args.compare_to == "app":
            app_take = out / f"_{wav.stem}_app.json"
            run([WAV2BLEND, args.model, args.names, wav, app_take, 30, APP_JAW_GAIN])
            left = render(scn, app_take, out / f"_{wav.stem}_left", **draw)
            app_take.unlink()
            labels = [f"Uygulama ayarı (×{APP_JAW_GAIN:g})", f"Yeni ayar ({setting}){mbp}"]
        elif args.compare_to == "no-closures":
            left = render(scn, plain, out / f"_{wav.stem}_left", **draw)
            labels = [f"Kapanma yok ({setting})", f"M/B/P kapanmalı ({setting})"]
        elif args.compare_to == "scenekit":
            left = render(scn, take, out / f"_{wav.stem}_left")
            labels = ["SceneKit, varsayılan ışık", f"Filament, sahne: {args.scene}"]
        else:
            left = render(reference, take, out / f"_{wav.stem}_left", **draw)
            labels = ["Şablon (referans rig)", f"Üretilen avatar ({setting}){mbp}"]
        plain.unlink()
        video = out / f"{wav.stem}.mp4"
        print("  ", run([sys.executable, ROOT / "tools/make_tracking_video.py", take, wav, left, right, video, *labels,
                         *([closure_file] if closure_file else [])]))
        shutil.rmtree(left, ignore_errors=True)
        shutil.rmtree(right, ignore_errors=True)
        print("  ->", video)


if __name__ == "__main__":
    main()
