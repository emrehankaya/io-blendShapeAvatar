"""The shared code's skin grain (core/src/skin_grain.cpp, what the phones lay) against tools/skin_detail.py's, statistically.

    compare_skin_grain.py <plain avatar> <C++ avatar> <Python avatar> [--json out.json] [--sheet out.jpg]

The three are one avatar: without grain (core/build/avatar_cli ... <dir>, which also writes M_Face_reached.u8), with the
C++ grain (avatar_cli ... <dir> 1.5) and with the Python's (skin_detail.py run on a copy of the first). The two cannot
match texel for texel (their random numbers differ); what must match is what the grain is: on the skin no photo reached
(the neck, the shoulders), the log colour each laid over the tone, by
- strength: its standard deviation, fine (finer than 3 mm) and coarse (the blotches, 3 to 14 mm);
- size: its spectrum, as the mean power by distance from the centre, in windows of the neck and shoulders;
- shape: its distribution (percentiles in standard deviations: pores darken more than anything brightens);
- colour: each channel's share of the brightness;
- mean: it must leave the tone's colour as it was.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import cv2
import numpy as np

W = np.array([0.2126, 0.7152, 0.0722], np.float32)
WINDOW = 128


def face(folder: Path, name: str) -> np.ndarray:
    data = np.fromfile(folder / name, np.uint8)
    side = int(round((len(data) / 4) ** 0.5))
    return data.reshape(side, side, 4)[..., :3].astype(np.float32)


def laid(plain: np.ndarray, grained: np.ndarray) -> np.ndarray:
    return np.log(grained + 8.0) - np.log(plain + 8.0)


def spectrum(lum: np.ndarray, windows: list[tuple[int, int]], side: int = 128) -> np.ndarray:
    """Mean power by ring (24 rings out to 0.5 cycles a texel), over the windows."""
    win = np.outer(np.hanning(side), np.hanning(side))
    fy, fx = np.meshgrid(np.fft.fftfreq(side), np.fft.fftfreq(side), indexing="ij")
    ring = np.minimum((np.hypot(fy, fx) / 0.5 * 24).astype(int), 24)
    total = np.zeros(25)
    for y, x in windows:
        tile = lum[y:y + side, x:x + side]
        power = np.abs(np.fft.fft2((tile - tile.mean()) * win)) ** 2
        total += np.bincount(ring.ravel(), power.ravel(), minlength=25)[:25]
    counts = np.bincount(ring.ravel(), minlength=25)[:25]
    return (total / np.maximum(counts, 1) / max(len(windows), 1))[1:24]


def measure(d: np.ndarray, region: np.ndarray, windows) -> dict:
    lum = d @ W
    fine = lum - cv2.GaussianBlur(lum, (0, 0), 8.0)
    coarse = cv2.GaussianBlur(lum, (0, 0), 8.0)
    v = lum[region]
    s = float(v.std())
    share = (d[region] - d[region].mean(0)).T @ (v - v.mean()) / max(float(((v - v.mean()) ** 2).sum()), 1e-12)
    return {"mean": [float(x) for x in d[region].mean(0)], "std": s, "fine_std": float(fine[region].std()),
            "coarse_std": float(coarse[region].std()),
            "percentiles": [float(x) for x in np.percentile((v - v.mean()) / max(s, 1e-12), [1, 5, 25, 50, 75, 95, 99])],
            "colour_share": [float(x) for x in share], "spectrum": spectrum(lum, windows).tolist()}


def compare(plain_dir: Path, cpp_dir: Path, py_dir: Path) -> dict:
    plain = face(plain_dir, "M_Face.rgba")
    cpp = face(cpp_dir, "M_Face.rgba")
    py_name = "M_Face_skin.rgba" if (py_dir / "M_Face_skin.rgba").exists() else "M_Face.rgba"
    py = face(py_dir, py_name)
    side = plain.shape[0]
    reached = np.fromfile(plain_dir / "M_Face_reached.u8", np.uint8).reshape(side, side)
    d_cpp, d_py = laid(plain, cpp), laid(plain, py)
    # Skin no photo reached, well inside: where both laid their grain in full. The picture's own edges and seams and
    # the tone's flat fill outside the part are left out: there neither changed anything (a texel the grain moved by less
    # than a step of 255 is unchanged too, so it is asked of the texels around).
    away = cv2.erode((reached <= 12).astype(np.uint8), np.ones((21, 21), np.uint8)).astype(bool)
    moved = cv2.blur(((np.abs(d_cpp).max(2) > 0) | (np.abs(d_py).max(2) > 0)).astype(np.float32), (15, 15)) > 0.7
    region = away & moved
    # Windows of WINDOW texels that lie wholly in that skin.
    table = cv2.integral(region.astype(np.uint8))
    n = WINDOW
    windows = [(y, x) for y in range(0, side - n, n // 2) for x in range(0, side - n, n // 2)
               if table[y + n, x + n] - table[y, x + n] - table[y + n, x] + table[y, x] == n * n]
    a, b = measure(d_cpp, region, windows), measure(d_py, region, windows)
    sa, sb = np.log(np.array(a["spectrum"])), np.log(np.array(b["spectrum"]))
    return {"texels": int(region.sum()), "windows": len(windows), "cpp": a, "python": b,
            "std_ratio": a["std"] / max(b["std"], 1e-12), "fine_ratio": a["fine_std"] / max(b["fine_std"], 1e-12),
            "coarse_ratio": a["coarse_std"] / max(b["coarse_std"], 1e-12),
            "spectrum_correlation": float(np.corrcoef(sa, sb)[0, 1]),
            "spectrum_log_difference": float(np.abs((sa - sa.mean()) - (sb - sb.mean())).max()),
            "percentile_difference": float(np.abs(np.array(a["percentiles"]) - np.array(b["percentiles"])).max()),
            "colour_share_difference": float(np.abs(np.array(a["colour_share"]) - np.array(b["colour_share"])).max()),
            "mean_shift": float(max(np.abs(a["mean"]).max(), np.abs(b["mean"]).max())),
            "unreached_changed": int((reached == 255)[..., None].repeat(3, 2)[np.abs(cpp - plain) > 0].sum())}


def sheet(plain_dir: Path, cpp_dir: Path, py_dir: Path, out: Path) -> None:
    """The same neck window three times: without grain, the C++'s, the Python's, each stretched alike."""
    plain = face(plain_dir, "M_Face.rgba")
    cpp = face(cpp_dir, "M_Face.rgba")
    py = face(py_dir, "M_Face_skin.rgba" if (py_dir / "M_Face_skin.rgba").exists() else "M_Face.rgba")
    side = plain.shape[0]
    reached = np.fromfile(plain_dir / "M_Face_reached.u8", np.uint8).reshape(side, side)
    rows, cols = np.nonzero(cv2.erode((reached == 0).astype(np.uint8), np.ones((301, 301), np.uint8)))
    y, x = (int(np.median(rows)) - 150, int(np.median(cols)) - 300) if len(rows) else (side // 2, side // 2)
    y, x = min(max(y, 0), side - 300), min(max(x, 0), side - 600)
    crops = [im[y:y + 300, x:x + 600] for im in (plain, cpp, py)]
    m = crops[0].mean((0, 1))
    shown = [np.clip((c - m) * 4 + 128, 0, 255).astype(np.uint8) for c in crops]
    labels = ["onceki (duz ton)", "C++ (telefonlar)", "Python (Mac)"]
    for s, t in zip(shown, labels):
        cv2.putText(s, t, (8, 24), cv2.FONT_HERSHEY_SIMPLEX, 0.7, (255, 255, 255), 2)
    cv2.imwrite(str(out), cv2.cvtColor(np.concatenate(shown, 0), cv2.COLOR_RGB2BGR), [cv2.IMWRITE_JPEG_QUALITY, 90])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("plain", type=Path)
    ap.add_argument("cpp", type=Path)
    ap.add_argument("python", type=Path)
    ap.add_argument("--json", type=Path)
    ap.add_argument("--sheet", type=Path)
    args = ap.parse_args()
    r = compare(args.plain, args.cpp, args.python)
    for k in ("texels", "windows", "std_ratio", "fine_ratio", "coarse_ratio", "spectrum_correlation", "spectrum_log_difference",
              "percentile_difference", "colour_share_difference", "mean_shift", "unreached_changed"):
        print(f"{k}: {r[k]:.4g}" if isinstance(r[k], float) else f"{k}: {r[k]}")
    for who in ("cpp", "python"):
        print(who, "std %.4f fine %.4f coarse %.4f" % (r[who]["std"], r[who]["fine_std"], r[who]["coarse_std"]),
              "percentiles", np.round(r[who]["percentiles"], 2), "colour", np.round(r[who]["colour_share"], 3))
    if args.json:
        args.json.write_text(json.dumps(r, indent=1))
    if args.sheet:
        sheet(args.plain, args.cpp, args.python, args.sheet)


if __name__ == "__main__":
    sys.exit(main())
