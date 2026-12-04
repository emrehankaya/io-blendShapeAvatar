"""Finds when the lips must be closed (M, B, P) in pre-generated speech.

    /opt/anaconda3/bin/python tools/align_bilabials.py <out_dir> clip.wav [more.wav ...]

This runs where the TTS audio is produced, not on the phone: it writes a small
<clip>.closures.json per clip that ships next to the audio. Playback only reads
the list of time intervals.

How: a speech recogniser (wav2vec2, CTC) gives every letter a time. Letters
M/B/P that are actually pronounced (checked against a pronouncing dictionary:
no "ph", no silent b/p) become events, and each event is snapped to the nearby
dip in high-frequency energy, which is where the mouth is physically shut.

Needs torch + transformers (not part of the prototype's own environment).
"""
from __future__ import annotations

import json
import sys
import wave
from pathlib import Path

import numpy as np
import torch
from transformers import Wav2Vec2ForCTC, Wav2Vec2Processor

MODEL = "facebook/wav2vec2-base-960h"
BILABIAL_PHONES = {"P", "B", "M"}


def read_wav(path: Path) -> np.ndarray:
    with wave.open(str(path)) as w:
        if w.getframerate() != 16000 or w.getnchannels() != 1:
            raise SystemExit(f"{path.name}: expected 16 kHz mono")
        return np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(np.float32) / 32768.0


def letter_times(audio: np.ndarray, processor, model):
    """[(letter, t_start, t_end)] with '|' between words, from the recogniser's best path."""
    with torch.no_grad():
        logits = model(processor(audio, sampling_rate=16000, return_tensors="pt").input_values).logits[0]
    ids = logits.argmax(-1).tolist()
    step = len(audio) / 16000 / len(ids)
    vocab = processor.tokenizer.convert_ids_to_tokens(list(range(logits.shape[-1])))
    blank = processor.tokenizer.pad_token_id
    out, prev = [], blank
    for f, i in enumerate(ids):
        if i != blank and i != prev:
            out.append([vocab[i], f * step, (f + 1) * step])
        elif i != blank and out:
            out[-1][2] = (f + 1) * step
        prev = i
    return out


def pronounced_bilabials(word: str, pron: dict) -> list[int]:
    """Indices of the letters in `word` that are spoken as P, B or M."""
    w = word.lower()
    cand = []
    for i, c in enumerate(w):
        if c not in "mbp":
            continue
        if i > 0 and w[i - 1] == c:                       # doubled letter: one sound
            continue
        if c == "p" and i + 1 < len(w) and w[i + 1] == "h":   # "ph" = f
            continue
        cand.append(i)
    entry = pron.get(w)
    if not entry:
        return cand
    spoken = sum(1 for p in entry[0] if p.rstrip("012") in BILABIAL_PHONES)
    if spoken >= len(cand):
        return cand
    # Fewer sounds than letters: drop the usual silent ones first.
    def silent(i):
        return (w[i] == "b" and ((i > 0 and w[i - 1] == "m" and i == len(w) - 1) or (i + 1 < len(w) and w[i + 1] == "t"))) \
            or (w[i] == "p" and i == 0 and len(w) > 1 and w[1] in "snt")
    kept = [i for i in cand if not silent(i)]
    return kept[:spoken] if len(kept) > spoken else kept


def high_band_db(audio: np.ndarray, hop: float = 0.005, win: float = 0.025) -> np.ndarray:
    """Energy between 1 and 7 kHz every `hop` seconds: drops when the lips shut."""
    n, h = int(win * 16000), int(hop * 16000)
    frames = np.lib.stride_tricks.sliding_window_view(np.pad(audio, n // 2), n)[::h]
    spec = np.abs(np.fft.rfft(frames * np.hanning(n), axis=1)) ** 2
    freqs = np.fft.rfftfreq(n, 1 / 16000)
    e = 10 * np.log10(spec[:, (freqs >= 1000) & (freqs <= 7000)].sum(1) + 1e-10)
    return np.convolve(e, np.ones(3) / 3, mode="same")


def snap(t: float, energy: np.ndarray, hop: float = 0.005):
    """Closure interval near time t: the energy dip, 40-140 ms long."""
    lo, hi = max(int((t - 0.09) / hop), 0), min(int((t + 0.05) / hop), len(energy) - 1)
    if hi <= lo:
        return t - 0.03, t + 0.03
    c = lo + int(np.argmin(energy[lo:hi + 1]))
    limit = energy[c] + 8.0
    a = b = c
    while a > lo and energy[a - 1] < limit:
        a -= 1
    while b < hi and energy[b + 1] < limit:
        b += 1
    t0, t1 = a * hop, (b + 1) * hop
    mid = c * hop
    if t1 - t0 < 0.04:
        t0, t1 = mid - 0.02, mid + 0.02
    if t1 - t0 > 0.14:
        t0, t1 = max(t0, mid - 0.07), min(t1, mid + 0.07)
    return t0, t1


def main():
    out_dir = Path(sys.argv[1])
    out_dir.mkdir(parents=True, exist_ok=True)
    processor = Wav2Vec2Processor.from_pretrained(MODEL)
    model = Wav2Vec2ForCTC.from_pretrained(MODEL).eval()
    try:
        from nltk.corpus import cmudict
        pron = cmudict.dict()
    except Exception:
        pron = {}
        print("pronouncing dictionary not available: silent letters will not be filtered")

    for arg in sys.argv[2:]:
        path = Path(arg)
        audio = read_wav(path)
        letters = letter_times(audio, processor, model)
        energy = high_band_db(audio)
        words, cur = [], []
        for ch, t0, t1 in letters + [["|", 0, 0]]:
            if ch == "|":
                if cur:
                    words.append(cur)
                cur = []
            else:
                cur.append((ch, t0, t1))
        closures = []
        for w in words:
            text = "".join(c for c, _, _ in w)
            for i in pronounced_bilabials(text, pron):
                t = (w[i][1] + w[i][2]) / 2
                c0, c1 = snap(t, energy)
                closures.append({"t0": round(c0, 3), "t1": round(c1, 3), "letter": w[i][0], "word": text,
                                 "recognised_at": round(t, 3)})
        closures.sort(key=lambda c: c["t0"])
        doc = {"wav": path.name, "text": " ".join("".join(c for c, _, _ in w) for w in words),
               "source": f"{MODEL} + energy dip", "closures": closures}
        (out_dir / f"{path.stem}.closures.json").write_text(json.dumps(doc, indent=1))
        print(f"{path.name}: {len(closures)} closures | {doc['text']}")
        print("    " + "  ".join(f"{c['letter']}@{c['t0']:.2f}-{c['t1']:.2f}({c['word']})" for c in closures))


if __name__ == "__main__":
    main()
