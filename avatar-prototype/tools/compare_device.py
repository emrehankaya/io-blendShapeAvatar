"""Checks a fit made ON THE PHONE against the Mac reference for the same capture.

    compare_device.py <capture folder on the Mac> <device_fit.pack copied from the phone>

The phone writes device_fit.pack next to the capture (what went into its fit and what came
out). Three things are compared:
  1. the phone's inputs with what the Mac pipeline derives from the same files
     (image size, intrinsics, landmarks, depth map);
  2. the phone's result with the C++ core run on the Mac on the phone's own inputs
     (should be identical: same code, same numbers);
  3. the phone's result with the Python reference run from the raw files.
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
sys.path.insert(0, str(ROOT))
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.capture import load_capture  # noqa: E402
from avatarproto.fit import View, fit_identity, refine_surface_with_depth  # noqa: E402
from avatarproto.landmarks import skin_mask  # noqa: E402
from avatarproto.normals import estimate_normals  # noqa: E402
from avatarproto.pack import read_pack  # noqa: E402
from avatarproto.templates import binding_cache, get_template  # noqa: E402


def main():
    capture, pack_path = Path(sys.argv[1]), Path(sys.argv[2])
    dev = read_pack(pack_path)
    shots = load_capture(capture)
    n = int(dev["view_count"][0])
    print(f"1. inputs ({n} shots on the phone, {len(shots)} on the Mac)")
    has_normals = "v0_normals" in dev
    reference = {}
    for i, s in enumerate(shots[:n]):
        p = f"v{i}_"
        size = tuple(int(x) for x in dev[p + "size"])
        K = np.array([s.K[0, 0], s.K[1, 1], s.K[0, 2], s.K[1, 2]])
        lm = np.linalg.norm(dev[p + "landmarks"] - s.obs.points, axis=1)
        face = float(np.ptp(s.obs.points[:, 1]))
        line = (f"   {s.name}: size {size} vs {(s.image.shape[1], s.image.shape[0])}, intrinsics differ by {np.abs(dev[p + 'K'] - K).max():.2f} px, "
                f"landmarks by mean {lm.mean():.2f} px / max {lm.max():.2f} px (face is {face:.0f} px tall)")
        if p + "depth" in dev and s.depth is not None:
            d_dev, d_mac = dev[p + "depth"], np.nan_to_num(s.depth, nan=0.0)
            same_shape = d_dev.shape == d_mac.shape
            diff = float(np.abs(d_dev - d_mac).max() * 1000) if same_shape else float("nan")
            line += f", depth {'identical' if same_shape and diff == 0 else f'differs by up to {diff:.3f} mm' if same_shape else 'has another shape'}"
        print(line)
        if has_normals:
            # The phone's normals cover a square around the face; look the Mac's up at the same photo pixels.
            n_dev, m_dev = dev[p + "normals"], dev[p + "normal_mask"]
            ox, oy, sc = dev[p + "normal_rect"]
            n_mac, valid = estimate_normals(s.image, s.obs)
            m_mac = valid * skin_mask(s.image)
            reference[i] = (n_mac, m_mac)
            side = n_dev.shape[0]
            u = np.clip(((np.arange(side) + 0.5) / sc + ox).astype(int), 0, s.image.shape[1] - 1)
            v = np.clip(((np.arange(side) + 0.5) / sc + oy).astype(int), 0, s.image.shape[0] - 1)
            both = (m_dev > 0.5) & (m_mac[v][:, u] > 0.5)
            cos = (n_dev * n_mac[v][:, u]).sum(2)[both]
            ang = np.degrees(np.arccos(np.clip(cos, -1, 1)))
            print(f"      normals on facial skin ({int(both.sum())} px): differ by mean {ang.mean():.2f} deg, 95% {np.percentile(ang, 95):.2f} deg; "
                  f"skin mask covers {100 * (m_dev > 0.5).mean():.0f}% of the square on the phone, {100 * (m_mac[v][:, u] > 0.5).mean():.0f}% on the Mac")

    tpl = get_template("ict")
    replay = pack_path.with_name("replay_on_mac.pack")
    run = subprocess.run([str(CLI_DIR / "fit_cli"), str(ROOT / "assets/core/template_ict.pack"), str(pack_path), str(replay), "depth"],
                         capture_output=True, text=True)
    if run.returncode != 0:
        sys.exit(f"fit_cli failed: {run.stderr}")
    mac = read_pack(replay)
    d = np.linalg.norm(mac["points"] - dev["points"], axis=1) * 1000
    print(f"2. same C++ core on the Mac, fed the phone's inputs: vertices differ by mean {d.mean():.5f} mm, max {d.max():.5f} mm")

    binding = load_or_build_binding(tpl, binding_cache("ict"))
    views = []
    for i, s in enumerate(shots[:n]):
        nm = reference.get(i, (None, None))
        views.append(View(s.image, s.obs, s.fov_y_deg, intr=s.K, depth=s.depth, depth_K=s.depth_K, normals=nm[0], normal_mask=nm[1]))
    has_depth = "v0_depth" in dev                      # absent when the phone ran its photo-only path
    if not has_depth:
        for v in views:
            v.depth = v.depth_K = None
    fit = fit_identity(tpl, binding, views, normal_weight=2.0 if has_normals else 0.0, depth_weight=1.0 if has_depth else 0.0)
    ref = refine_surface_with_depth(tpl, binding, fit) if has_depth else fit
    skin = tpl.subset_vertices(tpl.skin)
    lm = binding.positions(tpl)[binding.valid]
    face = skin[np.linalg.norm(tpl.points[skin][:, None] - lm[None], axis=2).min(1) < 0.03]
    for label, a, b in (("identity fit", dev["points_basis"], fit.points), ("with free surface", dev["points"], ref.points)):
        d = np.linalg.norm(a - b, axis=1) * 1000
        print(f"3. phone vs Python reference from the raw files, {label}: face vertices differ by mean {d[face].mean():.3f} mm, "
              f"max {d[face].max():.3f} mm (whole head mean {d.mean():.3f} mm)")


if __name__ == "__main__":
    main()
