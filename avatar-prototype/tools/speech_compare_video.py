"""Two speech networks side by side on the same avatar and the same sound, in one 4K picture (README, "Yeni konuşma modeli: tcb3").

    speech_compare_video.py <avatar folder's parent> <clip.wav> <out.mp4> [--scene galeri] [--height 2160] [--still 3.2 9 ...]

Left the network of 17 Dec 2026 (assets/models/speech_v2), right today's (assets/core/speech_model.pack), each as the apps play it:
with its own settings, and the clip's M/B/P timings (<clip>.closures.json) for the one whose settings use them. The head alone,
without the body, in one of the places; everything but the mouth (blinks, the head's movement, the camera's slow swing) is the
same on both sides, so that what differs is the network. --still: only these seconds, as pictures. --before <settings.txt>: today's network on both sides, left
with these settings (an earlier config/speech_model.txt), right with today's. --mouth: closer, the mouth in the middle.
Both sides cover the avatar's upper teeth as the apps do (avc_controller_set_speech_teeth); --uncovered: the left one does not.
--renderer <folder>: left as an earlier renderer draws it (its filament_render and materials/), right as today's does.
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tools"))

import render_device_avatar  # noqa: E402
from avatarproto.pack import read_pack  # noqa: E402

SIDES = [("Eski model · 17 Aralık", ROOT / "assets/models/speech_v2/speech_model_v2.pack", ROOT / "config/speech_model_v2.txt"),
         ("Yeni model · tcb3", ROOT / "assets/core/speech_model.pack", ROOT / "config/speech_model.txt")]
STATIC = ROOT / "assets/core/render_ict"
FPS = 30


def lips(avatar: Path, work: Path) -> Path:
    """What the renderer measures of this avatar's lips and teeth (`export` in its job): the doses.txt speech_cli takes."""
    work.mkdir(parents=True, exist_ok=True)
    job = work / "lips.job"
    job.write_text(render_device_avatar.job_text(avatar, "ev", 64, [(0.0, {})]) + f"export {work}\n")
    subprocess.run([str(ROOT / "filament_renderer/filament_render"), str(job), str(work / "lips.rgba")], check=True, capture_output=True)
    return work / "doses.txt"


def face(side, wav: Path, work: Path, names, doses: Path | None = None):
    """The avatar's weights and the head's pose for every picture, as the shared code gives them to the apps."""
    _, model, config = side
    closures = wav.with_suffix(".closures.json")
    held = work.with_name(work.name + ".pack")            # (one of its own for each side: they are made at the same time)
    subprocess.run([str(ROOT / "core/build/speech_cli"), str(model), str(wav), str(STATIC / "blendshapes.txt"), str(held),
                    str(closures) if closures.exists() else "-", str(STATIC / "rig.txt"), str(config), str(doses or "-")], check=True, capture_output=True)
    pack = read_pack(held)
    held.unlink()
    times, order = pack["control_clip_times"], np.argsort(pack["control_clip_times"])
    t = np.arange(int(times.max() * FPS)) / FPS
    return np.stack([np.interp(t, times[order], pack["control_weights"][order, k]) for k in range(len(names))], 1).clip(-1, 1)      # (below 0: the lip over the teeth)


def label(text: str, width: int, height: int):
    """The side's name as a strip to lay over the picture: (where, colour, how much)."""
    u = height / 2160
    font = ImageFont.truetype("/System/Library/Fonts/Helvetica.ttc", round(58 * u))
    left, top, right, bottom = font.getbbox(text)
    w, h = round(right - left + 72 * u), round(118 * u)
    strip = Image.new("L", (w, h), 0)
    ImageDraw.Draw(strip).rounded_rectangle((0, 0, w - 1, h - 1), round(30 * u), fill=150)
    words = Image.new("L", (w, h), 0)
    ImageDraw.Draw(words).text((w / 2, h / 2), text, font=font, fill=255, anchor="mm")
    x = y = round(70 * u)
    back, fore = np.asarray(strip, np.float32)[..., None] / 255, np.asarray(words, np.float32)[..., None] / 255
    return (slice(y, y + h), slice(x, x + w)), back, fore


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("avatar", type=Path)
    ap.add_argument("wav", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--scene", default="galeri")
    ap.add_argument("--height", type=int, default=2160)
    ap.add_argument("--swing", type=float, default=22.0)
    ap.add_argument("--period", type=float, default=10.0)
    ap.add_argument("--still", type=float, nargs="*")
    ap.add_argument("--before", type=Path)
    ap.add_argument("--mouth", action="store_true")
    ap.add_argument("--renderer", type=Path)
    ap.add_argument("--uncovered", action="store_true")
    args = ap.parse_args()
    if args.before:
        SIDES[:] = [("Önce", SIDES[1][1], args.before.resolve()), ("Sonra", *SIDES[1][1:])]
    if args.uncovered:
        SIDES[:] = [("Önce", *SIDES[1][1:]), ("Sonra", *SIDES[1][1:])]
    if args.renderer:
        SIDES[:] = [("Önce", *SIDES[0 if args.before else 1][1:]), ("Sonra", *SIDES[1][1:])]
    drawers = [args.renderer.resolve() if args.renderer else ROOT / "filament_renderer", ROOT / "filament_renderer"]
    out = args.out.resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    names = (STATIC / "blendshapes.txt").read_text().split()
    width, height = args.height * 8 // 9 // 2 * 2, args.height
    avatar = (args.avatar / "avatar").resolve()

    with tempfile.TemporaryDirectory() as folder, ThreadPoolExecutor(2) as pool:
        doses = lips(avatar, Path(folder))
        weights = list(pool.map(lambda k: face(SIDES[k], args.wav, out.with_suffix(f".{k}"), names, None if args.uncovered and k == 0 else doses), range(2)))
    count = min(map(len, weights))
    t = np.arange(count) / FPS
    # The head as the app moves it while he talks, worked out once and given to both.
    clip, moods, head = (out.with_suffix(s) for s in (".clip.f32", ".moods.f32", ".head.f32"))
    weights[1][:count].astype(np.float32).tofile(clip)
    subprocess.run([str(ROOT / "core/build/mood_cli"), str(STATIC / "blendshapes.txt"), str(moods), str(FPS), "off:0", str(clip), "calm", str(head)],
                   check=True, capture_output=True)
    pose = np.fromfile(head, np.float32).reshape(-1, 3)[:count]
    for p in (clip, moods, head):
        p.unlink()
    shown = [int(s * FPS) for s in args.still] if args.still else range(count)

    # The camera: the head with its hair and some of the neck, the neck's end below the picture.
    head_y = np.fromfile(avatar / "positions.f32", "<f4").reshape(-1, 3)
    top = float(head_y[:, 1].max()) + 0.03
    upper = head_y[head_y[:, 1] > top - 0.33]
    aim = (0.0, top - 0.144, float(upper[:, 2].min() + upper[:, 2].max()) / 2)
    camera = "camera 85.0 %.3f 2.0 %.4f %.4f %.4f\n" % (0.288 / (24 / 85), *aim)
    if args.mouth:
        camera = "camera 135.0 0.95 2.0 0.0 -0.025 0.05\n"

    def job(k):
        text = render_device_avatar.job_text(avatar, args.scene, args.height, []).replace(f"size {height} {height}\n", f"size {width} {height}\n")
        text = "".join(line + "\n" for line in text.splitlines() if not line.startswith(("body ", "shot ")))
        lines = []
        for i in shown:
            lines += ["turn %.3f %.3f %.3f" % tuple(pose[i]), "frame %.3f " % (args.swing * np.sin(2 * np.pi * t[i] / args.period)) + " ".join("%.5f" % w for w in weights[k][i])]
        path = out.with_suffix(f".{k}.job")
        text = "".join((f"materials {drawers[k] / 'materials'}" if line.startswith("materials ") else line) + "\n" for line in text.splitlines())
        path.write_text(text + "shot face\n" + camera + "\n".join(lines) + "\n")
        pipe = out.with_suffix(f".{k}.rgba")
        os.mkfifo(pipe)
        return path, pipe, subprocess.Popen([str(drawers[k] / "filament_render"), str(path), str(pipe)], stdout=subprocess.DEVNULL)

    jobs = [job(k) for k in range(2)]
    labels = [label(SIDES[k][0], width, height) for k in range(2)]
    video = None
    if not args.still:
        video = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{2 * width}x{height}", "-r", str(FPS), "-i", "-",
                                  "-i", str(args.wav), "-c:v", "libx264", "-preset", "fast", "-pix_fmt", "yuv420p", "-crf", "19", "-movflags", "+faststart",
                                  "-c:a", "aac", "-b:a", "160k", "-ar", "44100", "-shortest", str(out)], stdin=subprocess.PIPE)
    try:
        pipes = [open(pipe, "rb") for _, pipe, _ in jobs]

        def read(k):
            raw = pipes[k].read(width * height * 4)
            if len(raw) < width * height * 4:
                raise SystemExit("filament_render stopped early")
            seen = np.frombuffer(raw, np.uint8).reshape(height, width, 4)[..., :3].copy()
            where, back, fore = labels[k]
            seen[where] = (seen[where] * (1 - back) + 18 * back) * (1 - fore) + 245 * fore
            return seen

        with ThreadPoolExecutor(2) as pool:
            for n, i in enumerate(shown):
                both = np.concatenate(list(pool.map(read, range(2))), 1)
                both[:, width - 2:width + 2] = 235
                if video:
                    video.stdin.write(both.tobytes())
                else:
                    cv2.imwrite(str(out.with_suffix(f".{args.still[n]:g}.jpg")), cv2.cvtColor(both, cv2.COLOR_RGB2BGR), [cv2.IMWRITE_JPEG_QUALITY, 92])
                if n % 150 == 0:
                    print(f"drawn {n + 1} of {len(shown)}", flush=True)
    finally:
        if video:
            video.stdin.close()
            video.wait()
        for path, pipe, drawing in jobs:
            drawing.terminate()
            path.unlink()
            pipe.unlink()
    print("wrote", out)


if __name__ == "__main__":
    main()
