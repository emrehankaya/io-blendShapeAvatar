"""Checks the C++ texture baking (core/) against the Python reference on a fixture.

    compare_texture.py <fixture folder>     (made by: export_core.py texture <capture> <folder>)

Runs core/build/texture_cli and reports how far its texture is from avatarproto/texture.py's,
overall and on the part taken from the photos, and saves both side by side.
"""
from __future__ import annotations

import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
# AVC_CLI_DIR: a folder holding fit_cli, texture_cli, avatar_cli, capture_cli and speech_cli of another writing of the
# shared code (the Swift or the Kotlin one), to hold it to the same checks. The C++ programs in core/build otherwise.
CLI_DIR = Path(__import__("os").environ.get("AVC_CLI_DIR") or ROOT / "core/build").resolve()
OTHER = bool(__import__("os").environ.get("AVC_CLI_DIR"))      # another writing is under test: keep its files apart
TAG = CLI_DIR.name if OTHER else "core"
sys.path.insert(0, str(ROOT))
from avatarproto.pack import read_pack  # noqa: E402


def compare(got: np.ndarray, exp: dict, label: str) -> float:
    want, cover = exp["texture"].astype(np.float32), exp["cover"]
    d = np.abs(got.astype(np.float32) - want).max(2)
    face = cover > 0.5
    print(f"{label}: all texels differ by mean {d.mean():.2f} / 99% {np.percentile(d, 99):.1f} / max {d.max():.0f} of 255; "
          f"on the photo part mean {d[face].mean():.2f} / 99% {np.percentile(d[face], 99):.1f}; "
          f"{100 * (d > 8).mean():.2f}% of texels differ by more than 8")
    return float(d[face].mean())


def run(fixture: Path) -> float:
    """Mean difference (of 255) between the C++ texture and Python's, on the part taken from the photos."""
    fixture = fixture if fixture.is_absolute() else ROOT / fixture
    out = fixture / f"{TAG}_texture.pack"
    done = subprocess.run([str(CLI_DIR / "texture_cli"), str(ROOT / "assets/core/template_ict.pack"),
                          str(fixture / "texture_input.pack"), str(out)], capture_output=True, text=True)
    if done.returncode != 0:
        raise RuntimeError(f"texture_cli failed: {done.stderr}")
    print(done.stdout.strip())
    exp = read_pack(fixture / "texture_expected.pack")
    got = read_pack(out)["texture"]
    mean = compare(got, exp, "C++ vs Python")
    sheet = np.concatenate([exp["texture"], got], axis=1)
    Image.fromarray(sheet).resize((2048, 1024)).save(fixture / ("texture_compare.jpg" if not OTHER else f"texture_compare_{TAG}.jpg"), quality=90)
    print(f"saved {fixture / ('texture_compare.jpg' if not OTHER else f'texture_compare_{TAG}.jpg')} (left Python, right C++)")
    return mean


def main():
    try:
        mean = run(Path(sys.argv[1]))
    except RuntimeError as problem:
        sys.exit(str(problem))
    print("OK" if mean < 2.0 else "DIFFERS")
    sys.exit(0 if mean < 2.0 else 1)


if __name__ == "__main__":
    main()
