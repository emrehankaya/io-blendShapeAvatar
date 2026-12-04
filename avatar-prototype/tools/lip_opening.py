"""Measures how far the avatar's lips actually open, per frame, for a folder of takes.

    lip_opening.py <avatar_dir> <takes subfolder> <folder with the .wav files> [closures folder]

The opening is read off the mesh (midline inner-lip vertices, in mm) with all
blendshapes applied as the take's blendshape_scores say, so it reflects what is
drawn, not just the jawOpen channel. With a closures folder it also reports,
for every M/B/P interval, whether the lips come within 1 mm of each other.
"""
import json
import sys
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.lips import LipGauge  # noqa: E402
from avatarproto.templates import get_template  # noqa: E402

avatar_dir, sub, wav_dir = Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3])
closure_dir = Path(sys.argv[4]) if len(sys.argv) > 4 else None
fit = np.load(avatar_dir / "fit.npz")
settings_file = avatar_dir / "rig_settings.json"
template = json.loads(settings_file.read_text()).get("template", "male_base") if settings_file.exists() else "male_base"
gauge = LipGauge(get_template(template), fit["points"], fit["blend_offsets"])

speech, silence, jumps, steps, sealed, events, residual = [], [], 0, 0, 0, 0, []
print(f"{'clip':28s} {'mean':>6s} {'p95':>6s} {'max':>6s} {'jumps>8mm':>10s} {'M/B/P sealed':>13s}")
for path in sorted((avatar_dir / sub).glob("*.json")):
    if path.name.endswith(".sync.json") or path.name.startswith("_"):
        continue
    take = json.loads(path.read_text())
    fps = float(take.get("fps", 30))
    gap = gauge.opening(take["blendshape_names"], np.array(take["blendshape_scores"]))
    with wave.open(str(wav_dir / take["wav"])) as f:
        audio = np.frombuffer(f.readframes(f.getnframes()), np.int16).astype(np.float32) / 32768.0
        spf = f.getframerate() / fps
    rms = np.array([np.sqrt(np.mean(audio[int(i * spf):int((i + 1) * spf)] ** 2) + 1e-12) for i in range(len(gap))])
    voiced = rms > 0.02
    far_from_speech = ~(np.convolve(voiced.astype(float), np.ones(15), mode="same") > 0)
    j = int((np.abs(np.diff(gap)) > 8).sum())
    jumps, steps = jumps + j, steps + len(gap) - 1
    speech.append(gap[voiced]), silence.append(gap[far_from_speech])
    hit = total = 0
    if closure_dir:
        for c in json.loads((closure_dir / (Path(take["wav"]).stem + ".closures.json")).read_text())["closures"]:
            a, b = int(c["t0"] * fps), min(int(c["t1"] * fps), len(gap) - 1)
            if a >= len(gap):
                continue
            m = float(gap[a:b + 1].min())
            residual.append(m)
            total += 1
            hit += m < 1.0
        sealed, events = sealed + hit, events + total
    print(f"{take['wav']:28s} {gap[voiced].mean():6.1f} {np.percentile(gap[voiced], 95):6.1f} {gap.max():6.1f} "
          f"{j / (len(gap) - 1):10.0%} " + (f"{hit:6d}/{total:<6d}" if closure_dir else ""))
sp, si = np.concatenate(speech), np.concatenate(silence)
print()
print(f"speech frames: mean {sp.mean():.1f} mm, p95 {np.percentile(sp, 95):.1f}, max {sp.max():.1f}, closed (<1 mm) {np.mean(sp < 1):.0%}")
print(f"silence away from speech: mean {si.mean():.1f} mm, open (>3 mm) {np.mean(si > 3):.0%}   jumps > 8 mm between frames: {jumps / steps:.0%}")
if closure_dir:
    r = np.array(residual)
    print(f"M/B/P closures: {sealed}/{events} sealed (< 1 mm); smallest opening during a closure: median {np.median(r):.1f} mm, worst {r.max():.1f} mm")
