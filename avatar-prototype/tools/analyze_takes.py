"""Numbers for judging the audio -> blendshape output across several clips.

    analyze_takes.py <folder with take .json files> <folder with the .wav files>

For every channel: its average while the audio is silent and while there is
speech, its range, and how it follows loudness. A channel that is driven by
speech should differ clearly between silence and speech; one that sits at a
constant value regardless of the audio is a bias, not animation.
"""
import json
import sys
import wave
from pathlib import Path

import numpy as np

take_dir, wav_dir = Path(sys.argv[1]), Path(sys.argv[2])
SILENCE_RMS = 0.02

scores, loud, per_clip = [], [], []
names = None
for path in sorted(take_dir.glob("*.json")):
    if path.name.endswith(".sync.json"):
        continue
    take = json.loads(path.read_text())
    names = take["blendshape_names"]
    raw = np.array(take["model_scores"])
    with wave.open(str(wav_dir / take["wav"])) as w:
        audio = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(np.float32) / 32768.0
        spf = w.getframerate() / float(take.get("fps", 30))
    rms = np.array([np.sqrt(np.mean(audio[int(i * spf):int((i + 1) * spf)] ** 2) + 1e-12) for i in range(len(raw))])
    scores.append(raw)
    loud.append(rms)
    jaw = raw[:, names.index("jawOpen")]
    lags = {}
    for lag in range(-8, 9):
        a, b = (jaw[:len(jaw) - lag], rms[lag:]) if lag >= 0 else (jaw[-lag:], rms[:len(rms) + lag])
        lags[lag] = float(np.corrcoef(a, b)[0, 1])
    best = max(lags, key=lags.get)
    per_clip.append((take["wav"], lags[0], best, lags[best], float(jaw.max())))

R, S = np.concatenate(scores), np.concatenate(loud)
speech = S > SILENCE_RMS
print(f"{len(per_clip)} clips, {len(S)} frames, {speech.mean():.0%} of them speech\n")
print(f"{'clip':28s} {'jaw~loudness r':>14s} {'best lag':>9s} {'r there':>8s} {'jawOpen max':>12s}")
for wav, r0, lag, rb, mx in per_clip:
    print(f"{wav:28s} {r0:14.2f} {lag:+9d} {rb:8.2f} {mx:12.3f}")
print(f"\n{'channel':20s} {'silent':>7s} {'speech':>7s} {'max':>6s} {'std':>6s} {'r(loudness)':>12s}")
for i in np.argsort(-R.std(0)):
    if names[i] == "_neutral":
        continue
    print(f"{names[i]:20s} {R[~speech, i].mean():7.3f} {R[speech, i].mean():7.3f} {R[:, i].max():6.2f} "
          f"{R[:, i].std():6.3f} {np.corrcoef(R[:, i], S)[0, 1]:12.2f}")
quiet = [names[i] for i in range(len(names)) if R[:, i].max() < 0.02 and names[i] != "_neutral"]
print(f"\nnever above 0.02 ({len(quiet)}): {', '.join(quiet)}")
missing = [n for n in ("tongueOut",) if n not in names]
print(f"not produced by the model at all: {', '.join(missing) or '-'}")
