"""Checks the C++ reading of a person's eyes (core/src/avatar.cpp avc_add_eyes) against the Python reference.

    compare_eyes.py <fixture folder>     (one with texture_input.pack; made by: export_core.py texture <capture> <folder>)

Runs core/build/avatar_cli on the fixture and compares the iris picture, the colour of the white of the
eye and the iris' size it wrote with what avatarproto/texture.py eye_picture reads from the same photos.
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
# AVC_CLI_DIR: a folder holding fit_cli, texture_cli, avatar_cli, capture_cli and speech_cli of another writing of the
# shared code (the Swift or the Kotlin one), to hold it to the same checks. The C++ programs in core/build otherwise.
CLI_DIR = Path(__import__("os").environ.get("AVC_CLI_DIR") or ROOT / "core/build").resolve()
sys.path.insert(0, str(ROOT))
from avatarproto.pack import read_pack  # noqa: E402


def run(fixture: Path) -> dict:
    """{"picture": largest difference of 255 (None when neither side made one), "sclera": largest difference of 255,
    "radius": relative difference of the iris radius, "made": (C++ made a picture, Python made one),
    "got": the C++ picture (side x side x 4) or None, "radius_mm": the iris radius, "white": the white's colour 0..255}"""
    from avatarproto.fit import View
    from avatarproto.landmarks import FaceObservation
    from avatarproto.templates import get_template
    from avatarproto.texture import eye_picture
    fixture = fixture if fixture.is_absolute() else ROOT / fixture
    pack = read_pack(fixture / "texture_input.pack")
    views = []
    for i in range(int(pack["view_count"][0])):
        image = pack[f"v{i}_image"]
        h, w = image.shape[:2]
        fx, fy, cx, cy = (float(x) for x in pack[f"v{i}_K"])
        obs = FaceObservation(pack[f"v{i}_landmarks"].astype(np.float64), np.zeros(478), {}, w, h)
        views.append(View(image, obs, float(np.degrees(2 * np.arctan(h / 2 / fy))), K=np.array([[fx, 0, cx], [0, fy, cy], [0, 0, 1.0]]),
                          R=pack[f"v{i}_R"].astype(np.float64), t=pack[f"v{i}_t"].astype(np.float64)))
    want = eye_picture(views)
    tpl = get_template("ict")
    points = pack["points"].astype(np.float64)
    centres = [points[tpl.subset_vertices(tpl.eyes[e][0])].mean(0) for e in range(2)]
    apart = float(np.linalg.norm(centres[0] - centres[1]))

    with tempfile.TemporaryDirectory() as folder:
        done = subprocess.run([str(CLI_DIR / "avatar_cli"), str(ROOT / "assets/core/template_ict.pack"), str(fixture / "texture_input.pack"),
                               str(ROOT / "assets/core/render_ict"), folder], capture_output=True, text=True)
        if done.returncode != 0:
            raise RuntimeError(f"avatar_cli failed: {done.stderr}")
        lines = {line.split()[0]: line.split()[1:] for line in (Path(folder) / "avatar.job").read_text().splitlines() if line.split()[0] in ("iris", "sclera")}
        got = None
        if "iris" in lines:
            side = int(lines["iris"][1])
            got = np.fromfile(Path(folder) / lines["iris"][0], dtype=np.uint8).reshape(side, side, 4)
    result = {"made": (got is not None, want["picture"] is not None), "picture": None, "radius": None, "got": got,
              "radius_mm": 1000 * want["radius"] * apart, "white": want["sclera"],
              "sclera": float(np.abs(np.array([float(x) for x in lines["sclera"]]) * 255.0 - want["sclera"]).max())}
    if got is not None and want["picture"] is not None:
        result["picture"] = float(np.abs(got[..., :3].astype(np.float64) - want["picture"]).max()) if got.shape[:2] == want["picture"].shape[:2] else 255.0
        result["radius"] = abs(float(lines["iris"][2]) / (want["radius"] * apart) - 1.0)
        result["opaque"] = bool((got[..., 3] == 255).all())
    print(f"{fixture.name}: picture made (C++, Python) {result['made']}; picture differs by at most {result['picture']} of 255, "
          f"the white by {result['sclera']:.4f} of 255, the iris radius by a share of {result['radius']}; "
          f"iris {1000 * want['radius'] * apart:.2f} mm, white {np.round(want['sclera'], 1).tolist()}, read from {want['samples']} pixels")
    return result


if __name__ == "__main__":
    r = run(Path(sys.argv[1]))
    ok = r["made"][0] == r["made"][1] and r["sclera"] < 0.01 and (r["picture"] is None or (r["picture"] <= 1 and r["radius"] < 1e-4))
    print("OK" if ok else "DIFFERS")
    sys.exit(0 if ok else 1)
