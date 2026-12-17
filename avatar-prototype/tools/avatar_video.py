"""A video of an avatar speaking while the camera swings from side to side, for looking at a change to the avatar
in motion and from its sides (README, "Avatar: tek videodan").

    avatar_video.py <avatar folder's parent> <out.mp4> [--scan <object capture folder>] [--wavs a.wav b.wav ...]
                    [--more-expressions] [--moods <script>] [--silent] [--head-style calm|happy|excited|super] [--scene ev|<file>.scene] [--size 720] [--fps 30] [--swing 55] [--period 9] [--distance metres]

The avatar folder is one the shared code wrote (tools/hair_avatar.py, tools/avatar_from_video.py). It is drawn by the
Mac's Filament renderer, the code the phones draw with, one picture per frame of the video.

What moves the face is the app's own way from sound to blendshapes, and nothing else: core/build/speech_cli runs the
shared speech code (the network of assets/core/speech_model.pack and the controller after it) on each WAV file and
gives the weights of the avatar's shapes over time, in the avatar's own order (assets/core/render_ict/
blendshapes.txt). That is the mouth, the brows, smiles and the network's small eye movements, and the blinks the
controller adds (the eyes turn as the renderer reads their eyeLook weights). The WAV files
are played one after another; left out, they are three of the app's sample clips (ios-capture/Resources), the ones
in which the face moves most.

--more-expressions adds, on top of that, a round of expressions written here by hand (EXPRESSIONS: raised and lowered
brows, smiles with the cheeks and eyes in them, glances, a sneer, surprise), so that shapes the speech code does not
use are seen moving too. They are not the model's and not the speaker's; off unless asked for.

The camera turns about the head: --swing degrees to either side, once there and back every --period seconds. It
stands back far enough for the whole head to be in the picture at every angle, hair and all, with some of the neck
(the scenes' own camera is the phone's close view of the face, which cuts the hair off); --distance sets it by hand.

--head: the head also turns on its neck as it talks (avatar::Renderer::setHeadPose): slow, unequal waves of turning to
the sides (up to 40 degrees), nodding (up to 18) and tilting (up to 12), so that the neck is seen bending and twisting
from every side the camera goes to. Off unless asked for.

--moods: the face controller's moods (core/tools/mood_cli, avc_controller_set_mood) one after another, as the Mac app's
mood card sets them: "neutral:5,happy:5,sad@0.7:5" (name, optional @intensity, seconds). With speech they go on the
speech as in the app; with --silent there is no speech, only the moods and their idle life, for as long as the script.
The head moves as the waiting moves it in the app (avc_controller_idle_head_pose: it turns after the eyes, settles new
ways, sways and breathes; at rest while the speech plays).

--head-style calm|happy|excited|super: the head moves with the speech as the Mac app's head motion card makes it move
(the shared controller's avc_controller_head_pose, through core/tools/mood_cli): nods on the stresses, turns and tilts,
more and faster the livelier the style; still where nothing is said. In place of --head.

--scan: draw the hair that tools/hair_from_capture.py made from this model (the `scan` line in its lay.json) and not
the hair in the avatar's own job.

Videos of people stay under out/ (not in the repository).
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tools"))

import render_device_avatar  # noqa: E402
from avatarproto.pack import read_pack  # noqa: E402

# (start as a share of the video, seconds to come, to stay, to go, {shape: weight})
EXPRESSIONS = [
    (0.04, 0.35, 1.2, 0.5, {"browInnerUp": 0.7, "browOuterUpLeft": 0.6, "browOuterUpRight": 0.6}),
    (0.12, 0.4, 1.6, 0.6, {"mouthSmileLeft": 0.5, "mouthSmileRight": 0.5, "cheekSquintLeft": 0.45, "cheekSquintRight": 0.45,
                           "eyeSquintLeft": 0.3, "eyeSquintRight": 0.3}),
    (0.22, 0.25, 0.9, 0.35, {"eyeLookOutLeft": 0.6, "eyeLookInRight": 0.6}),
    (0.29, 0.3, 1.0, 0.5, {"browDownLeft": 0.7, "browDownRight": 0.7, "noseSneerLeft": 0.35, "noseSneerRight": 0.35}),
    (0.38, 0.25, 0.9, 0.35, {"eyeLookInLeft": 0.6, "eyeLookOutRight": 0.6}),
    (0.45, 0.3, 1.1, 0.6, {"eyeWideLeft": 0.7, "eyeWideRight": 0.7, "browInnerUp": 0.8, "browOuterUpLeft": 0.8, "browOuterUpRight": 0.8,
                           "jawOpen": 0.12}),
    (0.55, 0.4, 1.8, 0.7, {"mouthSmileLeft": 0.65, "mouthSmileRight": 0.65, "cheekSquintLeft": 0.6, "cheekSquintRight": 0.6,
                           "eyeSquintLeft": 0.4, "eyeSquintRight": 0.4, "mouthDimpleLeft": 0.3, "mouthDimpleRight": 0.3}),
    (0.66, 0.3, 0.8, 0.4, {"browOuterUpLeft": 0.8, "browDownRight": 0.5, "mouthLeft": 0.3}),
    (0.74, 0.25, 0.8, 0.35, {"eyeLookUpLeft": 0.5, "eyeLookUpRight": 0.5, "browInnerUp": 0.4}),
    (0.81, 0.3, 1.0, 0.5, {"mouthFrownLeft": 0.5, "mouthFrownRight": 0.5, "browInnerUp": 0.6, "mouthShrugLower": 0.4}),
    (0.90, 0.4, 1.4, 0.6, {"mouthSmileLeft": 0.5, "mouthSmileRight": 0.5, "cheekSquintLeft": 0.4, "cheekSquintRight": 0.4}),
]
CLIPS = ["03_Chirp3-HD-Sulafat", "08_Studio-O", "09_Wavenet-G"]      # of the app's ten sample clips, the three whose faces move most


def swell(t: np.ndarray, start: float, come: float, stay: float, go: float) -> np.ndarray:
    """0 before `start`, up to 1 over `come` seconds, held for `stay`, down again over `go`; smooth at both ends."""
    up = np.clip((t - start) / come, 0.0, 1.0)
    down = np.clip((start + come + stay + go - t) / go, 0.0, 1.0)
    ease = lambda x: x * x * (3 - 2 * x)
    return ease(up) * ease(down)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("avatar", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--scan", type=Path)
    ap.add_argument("--wavs", nargs="+", type=Path, default=[ROOT / "ios-capture/Resources" / f"{c}.wav" for c in CLIPS])
    ap.add_argument("--more-expressions", action="store_true")
    ap.add_argument("--scene", default="ev")
    ap.add_argument("--size", type=int, default=720)
    ap.add_argument("--fps", type=int, default=30)
    ap.add_argument("--swing", type=float, default=55.0)
    ap.add_argument("--period", type=float, default=9.0)
    ap.add_argument("--distance", type=float)
    ap.add_argument("--head", action="store_true")
    ap.add_argument("--moods")
    ap.add_argument("--silent", action="store_true", help="no speech (with --moods: the moods' idle life alone)")
    ap.add_argument("--head-style", choices=["calm", "happy", "excited", "super"])
    ap.add_argument("--mood-pace", type=float, default=1.0, help="how slowly the face changes feeling (avc_controller_set_mood_feel)")
    ap.add_argument("--mood-noise", type=float, default=1.0, help="how unevenly (0..2)")
    args = ap.parse_args()
    avatar = args.avatar / "avatar"
    names = (ROOT / "assets/core/render_ict/blendshapes.txt").read_text().split()
    column = {n: k for k, n in enumerate(names)}

    # The face, clip after clip, at the video's frame times: the shared speech code's weights for each WAV file.
    static = ROOT / "assets/core/render_ict"
    args.out.parent.mkdir(parents=True, exist_ok=True)
    tracks, sounds, length = [], [], 0.0
    for wav in ([] if args.silent else args.wavs):
        made = args.out.with_suffix(f".{wav.stem}.pack")
        run = subprocess.run([str(ROOT / "core/build/speech_cli"), str(ROOT / "assets/core/speech_model.pack"), str(wav), str(static / "blendshapes.txt"),
                              str(made), "-", str(static / "rig.txt"), str(ROOT / "config/speech_model.txt")], capture_output=True, text=True)
        if run.returncode != 0:
            raise SystemExit(f"speech_cli failed on {wav.name}: " + run.stderr.strip()[-400:])
        pack = read_pack(made)
        made.unlink()
        if pack["control_weights"].shape[1] != len(names):
            raise SystemExit("the speech code's weights are not in the avatar's shapes")
        seconds = float(subprocess.run(["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0", str(wav)],
                                       capture_output=True, text=True).stdout)
        t = np.arange(int(round((length + seconds) * args.fps)) - int(round(length * args.fps))) / args.fps
        order = np.argsort(pack["control_clip_times"])
        tracks.append(np.stack([np.interp(t, pack["control_clip_times"][order], pack["control_weights"][order, k]) for k in range(len(names))], 1))
        sounds.append(wav)
        length += seconds
    weights = np.concatenate(tracks) if tracks else np.zeros((0, len(names)), np.float32)
    if len(weights):
        moving = sorted(((float(weights[:, k].max()), n) for k, n in enumerate(names)), reverse=True)
        print("the speech code moves: " + ", ".join("%s %.2f" % (n, w) for w, n in moving if w > 0.1))
    head_track = None
    if args.moods or args.head_style:
        # The moods on the speech (its rows as the controller's speech layer), and the head as it talks, by the shared
        # controller itself.
        if args.head_style and not len(weights):
            raise SystemExit("--head-style moves the head with the speech: not with --silent")
        clip, made, head = args.out.with_suffix(".clip.f32"), args.out.with_suffix(".moods.f32"), args.out.with_suffix(".head.f32")
        weights.astype(np.float32).tofile(clip)
        run = subprocess.run([str(ROOT / "core/build/mood_cli"), str(static / "blendshapes.txt"), str(made), str(args.fps), args.moods or "off:0",
                              str(clip) if len(weights) else "-", args.head_style or "none", str(head)],
                             capture_output=True, text=True,
                             env={**os.environ, "AVC_MOOD_PACE": str(args.mood_pace), "AVC_MOOD_NOISE": str(args.mood_noise)})
        clip.unlink(missing_ok=True)
        if run.returncode != 0:
            raise SystemExit("mood_cli failed: " + run.stderr.strip()[-400:])
        weights = np.fromfile(made, np.float32).reshape(-1, len(names))
        made.unlink()
        head_track = np.fromfile(head, np.float32).reshape(-1, 3)
        head.unlink()
        length = max(length, len(weights) / args.fps)
    if not len(weights):
        raise SystemExit("nothing moves the face: --silent needs --moods")
    t = np.arange(len(weights)) / args.fps

    if args.more_expressions:
        for start, come, stay, go, shapes in EXPRESSIONS:
            amount = swell(t, start * length, come, stay, go)
            for n, w in shapes.items():
                if n in column:
                    weights[:, column[n]] += w * amount
    weights = np.clip(weights, 0.0, 1.0)
    yaw = args.swing * np.sin(2 * np.pi * t / args.period)
    pose = np.zeros((len(t), 3))
    if head_track is not None:
        pose[:len(head_track)] = head_track[:len(t)]
    elif args.head:
        # Periods that do not divide each other, so that the head never does the same twice in a row.
        pose[:, 0] = 40 * np.sin(2 * np.pi * t / 7.3 + 0.6) * (0.6 + 0.4 * np.sin(2 * np.pi * t / 17.0))
        pose[:, 1] = 18 * np.sin(2 * np.pi * t / 5.1 + 1.9)
        pose[:, 2] = 12 * np.sin(2 * np.pi * t / 6.7 + 0.3)

    job = (avatar / "avatar.job").read_text()
    drawn = job
    if args.scan:
        line = json.loads((args.scan / "lay.json").read_text())["hair_line"]
        drawn = "".join(l + "\n" for l in job.splitlines() if not l.startswith(("hair ", "scan "))) + line + "\n"

    # The camera: aimed at the middle of the head with its hair, and far enough back for all of it. (The renderer's
    # axes: x right, y up, z towards the viewer; its lens is 85 mm over a 24 mm high picture.)
    count = int(next(l for l in drawn.splitlines() if l.startswith("mesh ")).split()[1])
    head = np.fromfile(avatar / "positions.f32", "<f4").reshape(-1, 3)[:count]
    top = float(head[:, 1].max())
    for line in drawn.splitlines():
        if line.startswith(("hair ", "scan ")):
            f = line.split()
            top = max(top, float(np.frombuffer((avatar / Path(f[1]).name).read_bytes(), "<f4", int(f[2]) * 3).reshape(-1, 3)[:, 1].max()))
    foot = top - 0.33                                        # the head and some of the neck
    upper = head[head[:, 1] > foot]
    aim = (0.0, (top + foot) / 2, float(upper[:, 2].min() + upper[:, 2].max()) / 2)
    reach = max(top - foot, float(np.hypot(upper[:, 0], upper[:, 2] - aim[2]).max()) * 2) + 0.05     # as tall as it is, or as wide as it turns
    distance = args.distance or reach / (2 * 12.0 / 85.0)
    drawn += "camera 85.0 %.3f 2.0 %.4f %.4f %.4f\n" % (distance, *aim)

    sound = args.out.with_suffix(".wav")
    if sounds:
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error"] + [x for wav in sounds for x in ("-i", str(wav))] +
                       ["-filter_complex", "".join(f"[{k}:a]" for k in range(len(sounds))) + f"concat=n={len(sounds)}:v=0:a=1", "-ar", "44100", str(sound)], check=True)
    else:                                                    # silence as long as the moods
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "lavfi", "-i", "anullsrc=r=44100:cl=mono", "-t", "%.3f" % (len(weights) / args.fps),
                        str(sound)], check=True)
    video = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{args.size}x{args.size}",
                              "-r", str(args.fps), "-i", "-", "-i", str(sound), "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "18",
                              "-c:a", "aac", "-b:a", "128k", "-shortest", str(args.out)], stdin=subprocess.PIPE)
    try:
        (avatar / "avatar.job").write_text(drawn)
        batch = max(4, int(45 * (720 / args.size) ** 2))     # the renderer hands back every picture of a job at once: fewer when they are large
        for first in range(0, len(weights), batch):
            frames = [(float(yaw[k]), {n: float(weights[k, column[n]]) for n in names}, tuple(pose[k])) for k in range(first, min(first + batch, len(weights)))]
            for picture in render_device_avatar.render(avatar, args.scene, args.size, frames):
                video.stdin.write(np.ascontiguousarray(picture).tobytes())
            print("drawn %d of %d frames" % (min(first + batch, len(weights)), len(weights)), flush=True)
    finally:
        (avatar / "avatar.job").write_text(job)
        video.stdin.close()
        video.wait()
        sound.unlink(missing_ok=True)
    print("wrote %s: %.1f s, %d frames, the camera %.2f m away, %.0f degrees to either side every %.0f s" % (
        args.out, length, len(weights), distance, args.swing, args.period))


if __name__ == "__main__":
    main()
