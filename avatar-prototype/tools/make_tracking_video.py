"""Builds the lip-sync review video: reference rig | generated avatar | live blendshape values,
with the audio waveform, a playhead and the sound itself.

    make_tracking_video.py <take.json> <in.wav> <left_frames> <right_frames> <out.mp4> [left label] [right label] [closures.json]

The value bars and the jawOpen curve come from <take.json>, i.e. they describe the right-hand picture.
"""
import json
import subprocess
import sys
import wave
from pathlib import Path

import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageFont

take_path, wav_path, ref_dir, av_dir, out_path = (Path(a) for a in sys.argv[1:6])
left_label = sys.argv[6] if len(sys.argv) > 6 else "Şablon (referans rig)"
right_label = sys.argv[7] if len(sys.argv) > 7 else "Üretilen avatar"
closures = json.loads(Path(sys.argv[8]).read_text())["closures"] if len(sys.argv) > 8 else []
take = json.loads(take_path.read_text())
names, fps = take["blendshape_names"], float(take.get("fps", 30))
applied = np.array(take["blendshape_scores"])
raw = np.array(take.get("model_scores", take["blendshape_scores"]))

with wave.open(str(wav_path)) as w:
    rate = w.getframerate()
    audio = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(np.float32) / 32768.0
    if w.getnchannels() > 1:
        audio = audio.reshape(-1, w.getnchannels()).mean(1)
duration = len(audio) / rate
n_video = int(np.ceil(duration * fps))
spf = rate / fps
rms = np.array([np.sqrt(np.mean(audio[int(i * spf):int((i + 1) * spf)] ** 2) + 1e-12) for i in range(n_video)])

# Does the jaw follow the sound? Correlate loudness with jawOpen at a few frame offsets.
jaw = raw[:, names.index("jawOpen")]
n = min(len(jaw), len(rms))
lags = {}
for lag in range(-8, 9):
    a, b = (jaw[:n - lag], rms[lag:n]) if lag >= 0 else (jaw[-lag:n], rms[:n + lag])
    lags[lag] = float(np.corrcoef(a, b)[0, 1])
best = max(lags, key=lags.get)
sync = {"wav": wav_path.name, "frames": int(len(raw)), "audio_seconds": round(duration, 3),
        "jaw_vs_loudness_r_at_0": round(lags[0], 3), "best_lag_frames": int(best), "r_at_best_lag": round(lags[best], 3),
        "note": "lag > 0: the jaw moves that many frames before the sound it belongs to"}

font_path = "/System/Library/Fonts/Supplemental/Arial.ttf"
font = ImageFont.truetype(font_path, 15)
small = ImageFont.truetype(font_path, 12)
big = ImageFont.truetype(font_path, 18)

T, PANEL, WAVE = 480, 440, 130
W, H = 2 * T + PANEL, T + WAVE
show = [i for i in np.argsort(-applied.max(0)) if names[i] != "_neutral"][:16]
show.sort(key=lambda i: names[i])

# Waveform strip, drawn once.
strip = Image.new("RGB", (W, WAVE), (24, 24, 28))
d = ImageDraw.Draw(strip)
env = np.abs(audio)
cols = np.array([env[int(x * len(audio) / W):int((x + 1) * len(audio) / W) + 1].max() for x in range(W)])
cols = cols / max(cols.max(), 1e-6)
mid = 52
for x in range(W):
    d.line([(x, mid - cols[x] * 44), (x, mid + cols[x] * 44)], fill=(90, 150, 230))
jx = [(i + 0.5) / fps / duration * W for i in range(len(jaw))]
jy = [WAVE - 8 - (v / max(jaw.max(), 1e-6)) * 26 for v in jaw]
d.line(list(zip(jx, jy)), fill=(255, 170, 60), width=2)
for c in closures:                       # where the lips must be shut
    x0, x1 = c["t0"] / duration * W, c["t1"] / duration * W
    d.rectangle([x0 - 1, 6, x1 + 1, 98], outline=(240, 90, 150), width=1)
    d.text(((x0 + x1) / 2 - 4, 98), c["letter"], font=small, fill=(250, 130, 180))
d.text((8, 4), "ses dalga biçimi" + ("   (pembe: M/B/P kapanması)" if closures else ""), font=small, fill=(150, 190, 240))
d.text((8, WAVE - 44), "jawOpen (model çıktısı)", font=small, fill=(255, 190, 110))

def load(folder, i):
    files = sorted(folder.glob("*.png"))
    return Image.open(files[min(i, len(files) - 1)]).convert("RGB").resize((T, T))

tmp = out_path.with_suffix(".silent.mp4")
writer = cv2.VideoWriter(str(tmp), cv2.VideoWriter_fourcc(*"mp4v"), fps, (W, H))
for i in range(n_video):
    k = min(i, len(applied) - 1)
    frame = Image.new("RGB", (W, H), (30, 30, 34))
    frame.paste(load(ref_dir, k), (0, 0))
    frame.paste(load(av_dir, k), (T, 0))
    g = ImageDraw.Draw(frame)
    for x, label in ((10, left_label), (T + 10, right_label)):      # shrink long labels to their picture's width
        f = next((c for c in (big, font, small) if g.textlength(label, font=c) <= T - 20), small)
        g.text((x, 8), label, font=f, fill=(255, 255, 255))
    x0 = 2 * T + 14
    g.text((x0, 8), f"{wav_path.name}", font=font, fill=(230, 230, 230))
    g.text((x0, 28), f"kare {k + 1}/{len(applied)}   t = {i / fps:5.2f} s", font=font, fill=(200, 200, 200))
    for row, ch in enumerate(show):
        y = 58 + row * 24
        v = float(applied[k, ch])
        g.text((x0, y), names[ch], font=small, fill=(215, 215, 215))
        bx, bw = x0 + 150, 210
        g.rectangle([bx, y + 2, bx + bw, y + 13], fill=(55, 55, 62))
        over = v > 1.0
        g.rectangle([bx, y + 2, bx + bw * min(max(v, 0.0), 1.0), y + 13], fill=(235, 90, 70) if over else (90, 200, 130))
        g.text((bx + bw + 6, y), f"{v:4.2f}", font=small, fill=(255, 140, 120) if over else (215, 215, 215))
    g.text((x0, T - 34), f"ses–çene r = {sync['jaw_vs_loudness_r_at_0']:.2f}   (en iyi kayma {best:+d} kare: {sync['r_at_best_lag']:.2f})",
           font=small, fill=(200, 200, 200))
    g.text((x0, T - 18), "kırmızı çubuk: ağırlık 1'in üstünde", font=small, fill=(255, 140, 120))
    frame.paste(strip, (0, T))
    px = int(i / fps / duration * W)
    g.line([(px, T), (px, H)], fill=(255, 255, 255), width=2)
    writer.write(cv2.cvtColor(np.asarray(frame), cv2.COLOR_RGB2BGR))
writer.release()

subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", str(tmp), "-i", str(wav_path), "-c:v", "libx264",
                "-pix_fmt", "yuv420p", "-crf", "20", "-c:a", "aac", "-b:a", "128k", "-shortest", str(out_path)], check=True)
tmp.unlink()
out_path.with_suffix(".sync.json").write_text(json.dumps(sync, indent=2))
print(json.dumps(sync))
