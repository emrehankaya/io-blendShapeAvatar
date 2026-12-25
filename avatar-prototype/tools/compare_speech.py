"""Compares the shared C++ speech code's output with the iPhone's or the Mac Swift tool's for the same clip.

    .venv/bin/python tools/compare_speech.py out/speech/01_cpp.pack out/device/speech_01.json [more.json ...]

The pack comes from core/build/speech_cli (or from the Android app: speech_take.pack). The JSON
files are what the iPhone app writes with -speech (model_scores, shaped_scores, avatar_frames) or
what tools/wav2blend writes on the Mac (model_scores only). The reference code drops the clip's
last incomplete block of 4096 samples before making the mel spectrogram, so its last frames differ
from the C++ code's, which keeps the whole clip; they are reported separately.
"""
import json
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from avatarproto.pack import read_pack  # noqa: E402


def report(label, mine, ref, tail):
    """Prints how far two tables of frames are apart; returns (mean, max) over all but the last `tail` frames."""
    n = min(len(mine), len(ref))
    body = n - tail
    d = np.abs(mine[:n] - ref[:n])
    print(f"  {label:14s} frames {len(mine)} vs {len(ref)}; first {body}: mean {d[:body].mean():.5f}, max {d[:body].max():.4f}"
          f"; last {tail}: mean {d[body:].mean():.5f}, max {d[body:].max():.4f}")
    return float(d[:body].mean()), float(d[:body].max())


def avatar_names():
    return [n for n in (Path(__file__).resolve().parents[1] / "ios-capture/Resources/blendshapes.txt").read_text().split("\n") if n]


def check_controller(pack, names=None, fps=30):
    """The layered controller's output against the same thing worked out here: the take between its
    two frames around the clip time (nothing while the clip is not playing), with blinks on top.
    Returns the largest difference from the expected weights (None when the pack has no controller run)."""
    if "control_weights" not in pack:
        return None
    names = names or avatar_names()
    frames, got = pack["avatar_frames"], pack["control_weights"]
    now, heard = pack["control_times"].astype(np.float64), pack["control_clip_times"].astype(np.float64)
    want = np.zeros_like(got)
    playing = heard >= 0
    at = np.minimum(heard[playing] * fps, len(frames) - 1)
    first = np.floor(at).astype(int)
    then = np.minimum(first + 1, len(frames) - 1)
    on = (at - first)[:, None].astype(np.float32)
    want[playing] = frames[first] + on * (frames[then] - frames[first])
    phase = np.mod(now, 3.2)
    blink = np.where(phase < 0.16, np.sin(phase / 0.16 * np.pi), 0).astype(np.float32)
    for name in ("eyeBlinkLeft", "eyeBlinkRight"):
        i = names.index(name)
        want[:, i] = np.maximum(want[:, i], blink)
    d = np.abs(got - want)
    print(f"controller: {len(got)} moments ({int(playing.sum())} while the clip plays, {int((blink > 0).sum())} within a blink); "
          f"largest difference from the expected weights {d.max():.2e}")
    return float(d.max())


def check_live(pack, names=None):
    """The live layer with speech_cli's scripted tracker: before it starts the face rests with timed
    blinks, while it is fed the face follows it (mirrored), afterwards the face rests again.
    Returns the numbers it prints, by name (None when the pack has no live run)."""
    if "live_weights" not in pack:
        return None
    names = names or avatar_names()
    t, w, activity = pack["live_times"].astype(np.float64), pack["live_weights"], pack["live_activity"]
    col = {n: w[:, names.index(n)] for n in ("jawOpen", "eyeBlinkLeft", "eyeBlinkRight", "mouthSmileLeft", "mouthSmileRight")}
    before, during, after = t < 0.95, (t > 1.5) & (t < 2.9), t > 3.9
    jaw_fed = 0.5 + 0.5 * np.sin(t * 6)
    lag = np.abs(col["jawOpen"][during] - jaw_fed[during]).max()
    others = np.delete(w, [names.index(n) for n in ("jawOpen", "eyeBlinkLeft", "eyeBlinkRight", "mouthSmileLeft", "mouthSmileRight")], axis=1)
    print(f"live layer: activity {activity[before].max():.2f} before, {activity[during].min():.2f} while fed, {activity[after].max():.2f} after; "
          f"jaw follows within {lag:.2f}; the person's left wink shows on the avatar's right eye {col['eyeBlinkRight'][during].min():.2f} "
          f"(left eye {col['eyeBlinkLeft'][during].max():.2f}); right smile on the left {col['mouthSmileLeft'][during].min():.2f}; "
          f"largest weight on any other shape {others.max():.2e}; timed blinks before {col['eyeBlinkLeft'][before].max():.2f}, after {col['eyeBlinkLeft'][after].max():.2f}")
    return {
        "activity_before": float(activity[before].max()), "activity_while_fed": float(activity[during].min()),
        "activity_after": float(activity[after].max()), "jaw_lag": float(lag),
        "wink_on_right_eye": float(col["eyeBlinkRight"][during].min()), "wink_on_left_eye": float(col["eyeBlinkLeft"][during].max()),
        "smile_on_left": float(col["mouthSmileLeft"][during].min()), "smile_on_right": float(col["mouthSmileRight"][during].max()),
        "other_shapes": float(others.max()),
        "blinks_before": float(col["eyeBlinkLeft"][before].max()), "blinks_after": float(col["eyeBlinkLeft"][after].max()),
    }


def main():
    pack = read_pack(sys.argv[1])
    tail = 8
    check_controller(pack)
    check_live(pack)
    for path in sys.argv[2:]:
        ref = json.loads(Path(path).read_text())
        print(path)
        report("model_scores", pack["model_scores"], np.array(ref["model_scores"], np.float32), tail)
        if "avatar_frames" in ref:
            report("avatar_frames", pack["avatar_frames"], np.array(ref["avatar_frames"], np.float32), tail)


if __name__ == "__main__":
    main()
