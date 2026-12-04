"""Scores the fit against synthetic people whose true shape is known.

    python tools/eval_synthetic.py out/synth1 out/synth2 ...
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.fit import View, _similarity, fit  # noqa: E402
from avatarproto.landmarks import detect_face  # noqa: E402
from avatarproto.render import load_image  # noqa: E402
from avatarproto.scene import SKIN_SUBSET  # noqa: E402
from avatarproto.template import load_template  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent


def face_region(tpl, binding, radius=0.015):
    """Skin vertices within `radius` of a landmark: the part of the head the photos constrain."""
    skin = tpl.subset_vertices(SKIN_SUBSET)
    lm = binding.positions(tpl)[binding.valid]
    d = np.linalg.norm(tpl.points[skin][:, None] - lm[None], axis=2).min(1)
    return skin[d < radius]


def shape_error_mm(points, truth, region):
    """Per-vertex distance after removing scale, rotation and translation."""
    s, R, t = _similarity(points[region], truth[region], np.ones(len(region)))
    return np.linalg.norm(s * points[region] @ R.T + t - truth[region], axis=1) * 1000


def load_views(folder: Path, fov: float):
    views = []
    for name in ("front", "left", "right"):
        img = load_image(folder / f"{name}.png")
        obs = detect_face(img)
        if obs is None:
            raise RuntimeError(f"no face found in {folder / name}.png")
        views.append(View(img, obs, fov))
    return views


def evaluate(folder: Path, tpl, binding, **fit_args):
    meta = json.loads((folder / "meta.json").read_text())
    truth = np.load(folder / "ground_truth.npz")["points"]
    res = fit(tpl, binding, load_views(folder, meta["fov_y_deg"]), **fit_args)
    region = face_region(tpl, binding)
    before, after = shape_error_mm(tpl.points, truth, region), shape_error_mm(res.points, truth, region)
    return {"before_mean": before.mean(), "after_mean": after.mean(), "before_p95": np.percentile(before, 95),
            "after_p95": np.percentile(after, 95), "after_max": after.max(),
            "rms_px": [v["rms_px"] for v in res.log["views"]]}, res


def main():
    tpl = load_template(ROOT / "assets/template/Male_Base.usdc")
    binding = load_or_build_binding(tpl, ROOT / "assets/template/binding.npz")
    rows = []
    for arg in sys.argv[1:]:
        m, _ = evaluate(ROOT / arg, tpl, binding)
        rows.append(m)
        print(f"{arg}: face shape error  template {m['before_mean']:.2f} mm (p95 {m['before_p95']:.2f})"
              f"  ->  fitted {m['after_mean']:.2f} mm (p95 {m['after_p95']:.2f}, max {m['after_max']:.1f})"
              f"   reprojection rms px {m['rms_px']}")
    if len(rows) > 1:
        b, a = np.mean([r["before_mean"] for r in rows]), np.mean([r["after_mean"] for r in rows])
        print(f"average: {b:.2f} mm -> {a:.2f} mm  ({100 * (1 - a / b):.0f}% of the shape difference recovered)")


if __name__ == "__main__":
    main()
