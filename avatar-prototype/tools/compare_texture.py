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


def main():
    fixture = Path(sys.argv[1])
    fixture = fixture if fixture.is_absolute() else ROOT / fixture
    out = fixture / "core_texture.pack"
    run = subprocess.run([str(ROOT / "core/build/texture_cli"), str(ROOT / "assets/core/template_ict.pack"),
                          str(fixture / "texture_input.pack"), str(out)], capture_output=True, text=True)
    if run.returncode != 0:
        sys.exit(f"texture_cli failed: {run.stderr}")
    print(run.stdout.strip())
    exp = read_pack(fixture / "texture_expected.pack")
    got = read_pack(out)["texture"]
    mean = compare(got, exp, "C++ vs Python")
    sheet = np.concatenate([exp["texture"], got], axis=1)
    Image.fromarray(sheet).resize((2048, 1024)).save(fixture / "texture_compare.jpg", quality=90)
    print(f"saved {fixture / 'texture_compare.jpg'} (left Python, right C++)")
    print("OK" if mean < 2.0 else "DIFFERS")


if __name__ == "__main__":
    main()
