"""A second, independent implementation of the speech path (core/src/speech.cpp), in NumPy, and a
made-up lip-sync model and made-up clips to run both on.

The C++ code is checked against this instead of against itself: 16 kHz conversion, mel
spectrogram, the network, the mapping to the avatar's shapes, jaw gain, limit, smoothing and M/B/P
closures. Nothing here needs a file from outside the repository, so these checks run anywhere.
"""
from __future__ import annotations

import json
import struct
from pathlib import Path

import numpy as np

# The avatar of the tests: enough of the real one's shapes for every rule of the shaping to apply.
AVATAR_NAMES = [
    "browInnerUpLeft", "browInnerUpRight", "eyeBlinkLeft", "eyeBlinkRight", "jawOpen", "mouthClose", "mouthFunnel",
    "mouthLowerDownLeft", "mouthLowerDownRight", "mouthUpperUpLeft", "mouthUpperUpRight", "mouthShrugUpper",
    "mouthPressLeft", "mouthPressRight", "mouthSmileLeft", "mouthSmileRight", "cheekPuff", "noseSneerLeft",
]
# The model's outputs: one the config drops, one it splits in two, one the avatar has no shape for.
MODEL_NAMES = [
    "_neutral", "browInnerUp", "jawOpen", "mouthClose", "mouthFunnel", "mouthLowerDownLeft", "mouthUpperUpRight",
    "mouthPressLeft", "mouthSmileLeft", "mouthSmileRight", "tongueOut", "cheekPuff",
]
CONFIG = """fps 30
jaw_opening_mm 10
clamp 1
smooth_ms 36
map _neutral -
map browInnerUp browInnerUpLeft 0.5
map browInnerUp browInnerUpRight 0.5
"""
RIG = (32.758, 0.8412)      # mm the lips open per unit of jawOpen; how much mouthClose cancels one unit of it
OPENERS = ("mouthFunnel", "mouthLowerDownLeft", "mouthLowerDownRight", "mouthUpperUpLeft", "mouthUpperUpRight", "mouthShrugUpper")


# ------------------------------------------------------------------------------ made-up inputs

def make_model(seed: int = 7) -> dict:
    """A small network of the same kinds of steps as the real one, with random weights."""
    rng = np.random.default_rng(seed)
    program = ["conv 2 2 same", "scale", "shift", "relu", "conv 2 2 valid", "relu", "flatten", "linear", "sigmoid"]
    arrays = {
        "s0_w": rng.normal(0, 0.25, (4, 1, 3, 3)), "s0_b": rng.normal(0, 0.1, 4),
        "s1_w": rng.uniform(0.5, 1.5, 4), "s2_w": rng.normal(0, 0.2, 4),
        "s4_w": rng.normal(0, 0.15, (6, 4, 3, 3)), "s4_b": rng.normal(0, 0.1, 6),
        "s7_w": rng.normal(0, 0.03, (len(MODEL_NAMES), 6 * 19 * 3)), "s7_b": rng.normal(-1.0, 0.8, len(MODEL_NAMES)),
    }
    arrays = {k: v.astype(np.float32) for k, v in arrays.items()}
    return {"program": program, "arrays": arrays}


def model_pack(model: dict) -> dict:
    """The model as the arrays of a pack file (avatarproto.pack.write_pack)."""
    text = lambda lines: np.frombuffer(("\n".join(lines) + "\n").encode(), np.uint8)
    return {"names": text(MODEL_NAMES), "program": text(model["program"]), **model["arrays"]}


def make_clip(rate: int, seconds: float = 3.0, seed: int = 3) -> np.ndarray:
    """Something speech-like enough to move every part of the path: gliding tones, bursts of noise, silences."""
    rng = np.random.default_rng(seed + rate)
    t = np.arange(int(seconds * rate)) / rate
    glide = np.sin(2 * np.pi * (180 * t + 220 * t ** 2)) * (0.5 + 0.5 * np.sin(2 * np.pi * 3.1 * t))
    formant = np.sin(2 * np.pi * (900 + 500 * np.sin(2 * np.pi * 1.7 * t)) * t) * 0.4
    hiss = rng.normal(0, 0.25, len(t)) * (np.sin(2 * np.pi * 2.3 * t) > 0.6)
    gate = (np.sin(2 * np.pi * 0.9 * t + 1) > -0.7).astype(np.float64)        # short silences
    return np.clip(0.45 * (glide + formant + hiss) * gate, -1, 1).astype(np.float32)


def write_wav(path: Path, samples: np.ndarray, rate: int, kind: str = "pcm16", channels: int = 1) -> np.ndarray:
    """Writes the clip; returns the samples a reader should get back (one channel, -1..1)."""
    x = np.repeat(samples[:, None], channels, axis=1).astype(np.float64)
    if channels == 2:
        x[:, 1] *= 0.5                      # the reader averages the channels
    expected = x.mean(axis=1)
    if kind == "float32":
        data, fmt, bits = x.astype("<f4").tobytes(), 3, 32
        expected = x.astype("<f4").astype(np.float64).mean(axis=1)
    elif kind == "pcm8":
        q = np.clip(np.round(x * 127 + 128), 0, 255).astype(np.uint8)
        data, fmt, bits = q.tobytes(), 1, 8
        expected = ((q.astype(np.float64) - 128) / 128).mean(axis=1)
    elif kind == "pcm24":
        q = np.clip(np.round(x * 8388607), -8388608, 8388607).astype(np.int32)
        data = b"".join(int(v).to_bytes(3, "little", signed=True) for v in q.reshape(-1))
        fmt, bits = 1, 24
        expected = (q.astype(np.float64) / 8388608).mean(axis=1)
    elif kind == "pcm32":
        q = np.clip(np.round(x * 2147483647), -2147483648, 2147483647).astype("<i4")
        data, fmt, bits = q.tobytes(), 1, 32
        expected = (q.astype(np.float64) / 2147483648).mean(axis=1)
    else:
        q = np.clip(np.round(x * 32767), -32768, 32767).astype("<i2")
        data, fmt, bits = q.tobytes(), 1, 16
        expected = (q.astype(np.float64) / 32768).mean(axis=1)
    block = channels * bits // 8
    header = struct.pack("<4sI4s4sIHHIIHH", b"RIFF", 36 + len(data), b"WAVE", b"fmt ", 16, fmt, channels, rate, rate * block, block, bits)
    # An odd-sized chunk the reader has to step over, then the sound.
    path.write_bytes(header + struct.pack("<4sI", b"LIST", 5) + b"notes\x00" + struct.pack("<4sI", b"data", len(data)) + data)
    return expected.astype(np.float32)


def write_closures(path: Path, closures: list[tuple[float, float]]) -> None:
    path.write_text(json.dumps({"closures": [{"t0": a, "t1": b, "letter": "M"} for a, b in closures]}, indent=1))


# ------------------------------------------------------------------------- the reference path

def to_16k(x: np.ndarray, rate: float) -> np.ndarray:
    """Windowed sinc, 16 zero crossings each side."""
    x = x.astype(np.float64)
    if abs(rate - 16000) < 1e-6:
        return x
    ratio = 16000 / rate
    cutoff = min(1.0, ratio)
    half = 16 / cutoff
    out = np.zeros(int(np.floor(len(x) * ratio)))
    for i in range(len(out)):
        at = i / ratio
        j = np.arange(max(0, int(np.ceil(at - half))), min(len(x) - 1, int(np.floor(at + half))) + 1)
        t = j - at
        out[i] = np.sum(x[j] * cutoff * np.sinc(cutoff * t) * (0.5 + 0.5 * np.cos(np.pi * t / half)))
    return out


def mel_basis(rate=16000.0, n_fft=800, mels=80, f_min=55.0, f_max=7600.0) -> np.ndarray:
    """Slaney-style filter bank, [mels][n_fft / 2 + 1], in single precision like the app's code."""
    f32 = np.float32
    f_sp, min_log_hz = f32(200.0) / f32(3.0), f32(1000.0)
    min_log_mel, log_step = min_log_hz / f_sp, f32(np.log(6.4)) / f32(27.0)

    def hz_to_mel(f):
        f = f32(f)
        return min_log_mel + np.log(f / min_log_hz) / log_step if f >= min_log_hz else f / f_sp

    def mel_to_hz(m):
        return min_log_hz * np.exp(log_step * (m - min_log_mel)) if m >= min_log_mel else f_sp * m

    lo, hi = f32(hz_to_mel(f_min)), f32(hz_to_mel(f_max))
    edge = np.array([mel_to_hz(lo + f32(i) * (hi - lo) / f32(mels + 1)) for i in range(mels + 2)], f32)
    freq = np.arange(n_fft // 2 + 1, dtype=f32) * f32(rate) / f32(n_fft)
    basis = np.zeros((mels, len(freq)), f32)
    for i in range(mels):
        rise = (freq - edge[i]) / (edge[i + 1] - edge[i])
        fall = (edge[i + 2] - freq) / (edge[i + 2] - edge[i + 1])
        basis[i] = np.maximum(f32(0), np.minimum(rise, fall)) * (f32(2.0) / (edge[i + 2] - edge[i]))
    return basis.astype(np.float64)


def mel_spectrogram(audio: np.ndarray) -> np.ndarray:
    """[80][frames], values in -7.5..7.5: pre-emphasis, Hann window of 800, hop 200, mel, decibels."""
    n, hop = 800, 200
    frames = 1 + len(audio) // hop
    emphasised = audio.astype(np.float64).copy()
    emphasised[1:] -= 0.97 * audio[:-1]
    padded = np.concatenate([np.zeros(n // 2), emphasised, np.zeros(n // 2)])
    window = (np.float32(0.5) * (np.float32(1) - np.cos((2 * np.pi * np.arange(n) / n).astype(np.float32)))).astype(np.float64)
    pieces = padded[np.arange(frames)[:, None] * hop + np.arange(n)[None]] * window
    mel = np.abs(np.fft.rfft(pieces, axis=1)) @ mel_basis().T
    db = 20 * np.log10(np.maximum(1e-5, mel)) - 20
    return np.clip((db + 100) / 100 * 15 - 7.5, -7.5, 7.5).T


def run_network(model: dict, window: np.ndarray) -> np.ndarray:
    """One 80 x 16 window -> the model's outputs."""
    a = window.astype(np.float32)[None]            # [channel][height][width]
    for i, line in enumerate(model["program"]):
        kind, *rest = line.split()
        w, b = model["arrays"].get(f"s{i}_w"), model["arrays"].get(f"s{i}_b")
        if kind == "conv":
            sh, sw, padding = int(rest[0]), int(rest[1]), rest[2]
            _, h, wd = a.shape
            kh, kw = w.shape[2:]
            if padding == "same":
                oh, ow = -(-h // sh), -(-wd // sw)
                top, left = max((oh - 1) * sh + kh - h, 0) // 2, max((ow - 1) * sw + kw - wd, 0) // 2
            else:
                oh, ow, top, left = (h - kh) // sh + 1, (wd - kw) // sw + 1, 0, 0
            padded = np.zeros((a.shape[0], top + h + kh, left + wd + kw), np.float32)
            padded[:, top:top + h, left:left + wd] = a
            out = np.zeros((w.shape[0], oh, ow), np.float32)
            for y in range(oh):
                for x in range(ow):
                    out[:, y, x] = np.tensordot(w, padded[:, y * sh:y * sh + kh, x * sw:x * sw + kw], axes=3) + b
            a = out
        elif kind == "relu":
            a = np.maximum(a, 0)
        elif kind == "sigmoid":
            a = 1 / (1 + np.exp(-a))
        elif kind == "flatten":
            a = a.reshape(-1, 1, 1)
        elif kind == "scale":
            a = a * w.reshape(-1, 1, 1)
        elif kind == "shift":
            a = a + w.reshape(-1, 1, 1)
        elif kind == "linear":
            a = (w @ a.reshape(-1) + b).reshape(-1, 1, 1)
        else:
            raise ValueError(f"unknown step {kind}")
    return a.reshape(-1)


def read_config(text: str) -> tuple[dict, dict]:
    settings = {"fps": 30.0, "jaw_opening_mm": 10.0, "clamp": 1.0, "smooth_ms": 36.0}
    maps: dict[str, list[tuple[str, float]]] = {}
    for line in text.splitlines():
        fields = line.split("#")[0].split()
        if not fields:
            continue
        if fields[0] == "map":
            maps.setdefault(fields[1], []).append((fields[2], float(fields[3]) if len(fields) > 3 else 1.0))
        else:
            settings[fields[0]] = float(fields[1])
    return settings, maps


def speech(model: dict, samples: np.ndarray, rate: float, config: str = CONFIG, closures: list[tuple[float, float]] = (),
           avatar_names: list[str] = AVATAR_NAMES, rig: tuple[float, float] = RIG) -> dict:
    """The whole path. Returns mel [80][mel frames], model_scores [frames][outputs], avatar_frames [frames][shapes]."""
    settings, maps = read_config(config)
    fps = settings["fps"]
    mel = mel_spectrogram(to_16k(samples, rate))
    mel_frames = mel.shape[1]
    starts = []
    i = 0
    while True:                                     # a window of 16 mel frames per video frame; the last one ends with the clip
        start = int(i * (80.0 / fps))
        if start + 16 > mel_frames:
            starts.append(max(0, mel_frames - 16))
            break
        starts.append(start)
        i += 1
    scores = np.stack([run_network(model, mel[:, s:s + 16]) for s in starts]).astype(np.float64)

    column = {name: k for k, name in enumerate(avatar_names)}
    frames = np.zeros((len(starts), len(avatar_names)))
    for c, name in enumerate(MODEL_NAMES):
        for target, weight in maps.get(name, [(name, 1.0)]):
            if target != "-" and target in column:
                frames[:, column[target]] += weight * scores[:, c]
    jaw = column["jawOpen"]
    frames[:, jaw] *= settings["jaw_opening_mm"] / (0.1 * rig[0])
    if settings["clamp"]:
        frames = np.clip(frames, 0, 1)
    if settings["smooth_ms"] > 0:
        keep = np.exp(-(1000.0 / fps) / settings["smooth_ms"])
        for f in range(1, len(frames)):
            frames[f] = keep * frames[f - 1] + (1 - keep) * frames[f]
    if closures:
        shut = np.zeros(len(frames))
        t = (np.arange(len(frames)) + 0.5) / fps
        for t0, t1 in closures:
            e = np.minimum(np.clip((t - (t0 - 0.07)) / 0.07, 0, 1), np.clip((t1 + 0.05 - t) / 0.05, 0, 1))
            shut = np.maximum(shut, e * e * (3 - 2 * e))
            shut[min(max(int((t0 + t1) / 2 * fps), 0), len(frames) - 1)] = 1          # at least one frame fully shut
        for name in OPENERS:
            frames[:, column[name]] *= 1 - shut
        lifted = frames[:, jaw] * (1 - 0.5 * shut)
        frames[:, jaw] = lifted
        close = column["mouthClose"]
        frames[:, close] = np.where(shut > 0, np.maximum(frames[:, close], shut * rig[1] * lifted), frames[:, close])
        for name in ("mouthPressLeft", "mouthPressRight"):
            frames[:, column[name]] = np.where(shut > 0, np.maximum(frames[:, column[name]], 0.2 * shut), frames[:, column[name]])
    return {"mel": mel, "model_scores": scores, "avatar_frames": frames}
