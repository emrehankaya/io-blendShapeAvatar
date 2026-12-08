"""Checks the C++ fitting core (core/) against the Python reference on a fixture.

    compare_core.py <fixture folder>         (made by: export_core.py fixture <capture> <folder>)

Runs core/build/fit_cli for the photo-only and the depth path and reports how far its
coefficients, camera poses and vertices are from what avatarproto/fit.py produced.
"""
from __future__ import annotations

import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
# AVC_CLI_DIR: a folder holding fit_cli, texture_cli, avatar_cli, capture_cli and speech_cli of another writing of the
# shared code (the Swift or the Kotlin one), to hold it to the same checks. The C++ programs in core/build otherwise.
CLI_DIR = Path(__import__("os").environ.get("AVC_CLI_DIR") or ROOT / "core/build").resolve()
OTHER = bool(__import__("os").environ.get("AVC_CLI_DIR"))      # another writing is under test: keep its files apart
TAG = CLI_DIR.name if OTHER else "core"
sys.path.insert(0, str(ROOT))
from avatarproto.pack import read_pack  # noqa: E402


def angle(A, B):
    return float(np.degrees(np.arccos(np.clip((np.trace(A.T @ B) - 1) / 2, -1, 1))))


def compare(fixture: Path) -> float:
    """Largest distance, in mm, between a vertex from the C++ core and the same vertex from Python."""
    fixture = fixture if fixture.is_absolute() else ROOT / fixture
    cli, tpl = CLI_DIR / "fit_cli", ROOT / "assets/core/template_ict.pack"
    exp = read_pack(fixture / "expected.pack")
    worst = 0.0
    for mode in ("photo", "depth"):
        out = fixture / f"{TAG}_{mode}.pack"
        run = subprocess.run([str(cli), str(tpl), str(fixture / "input.pack"), str(out), mode, "3"], capture_output=True, text=True)
        if run.returncode != 0:
            raise RuntimeError(f"fit_cli failed: {run.stderr}")
        got = read_pack(out)
        d = np.linalg.norm(got["points_basis"] - exp[f"{mode}_points"], axis=1) * 1000
        dc = np.abs(got["coefficients"] - exp[f"{mode}_coefficients"])
        pose = "refined" if mode == "depth" else mode          # fit_cli reports the cameras after its last step
        rot = [angle(a, b) for a, b in zip(got["R"], exp[f"{pose}_R"])]
        tr = np.linalg.norm(got["t"] - exp[f"{pose}_t"], axis=1) * 1000
        print(f"{mode}: {run.stdout.strip()}")
        print(f"  identity fit   vertices differ by mean {d.mean():.4f} mm, max {d.max():.4f} mm; coefficients by max {dc.max():.4f} "
              f"(reference rms {np.sqrt((exp[f'{mode}_coefficients'] ** 2).mean()):.2f})")
        print(f"  camera poses   rotation differs by max {max(rot):.4f} deg, position by max {tr.max():.4f} mm")
        worst = max(worst, d.max())
        if mode == "depth":
            d = np.linalg.norm(got["points"] - exp["refined_points"], axis=1) * 1000
            moved = np.linalg.norm(exp["refined_points"] - exp["depth_points"], axis=1) * 1000
            print(f"  free surface   vertices differ by mean {d.mean():.4f} mm, max {d.max():.4f} mm "
                  f"(the step itself moves them by up to {moved.max():.2f} mm)")
            worst = max(worst, d.max())
    return float(worst)


def main():
    try:
        worst = compare(Path(sys.argv[1]))
    except RuntimeError as problem:
        sys.exit(str(problem))
    print("OK: within 0.1 mm of the reference" if worst < 0.1 else f"DIFFERS: up to {worst:.3f} mm from the reference")
    sys.exit(0 if worst < 0.1 else 1)


if __name__ == "__main__":
    main()
