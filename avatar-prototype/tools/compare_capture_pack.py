"""Checks an avatar made ON AN ANDROID PHONE from a capture against the Mac's handling of the same files.

    compare_capture_pack.py <capture folder on the Mac> <folder copied from the phone> [--nodepth]

The phone folder holds capture_input.pack (what the app prepared: upright photos, landmarks,
skin masks) and avatar_phone/ (what the shared C++ code wrote there). Here the Mac prepares
the same capture its own way (avatarproto/capture.py, landmarks.py), runs the same C++ code
(core/build/capture_cli) and reports how far the two ends are apart: photos, skin masks,
head shape and texture. The differences come from the two sides' JPEG decoders, image
shrinking and MediaPipe builds, not from the shared code (compare_device.py checks that).
"""
from __future__ import annotations

import subprocess
import sys
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
# AVC_CLI_DIR: a folder holding fit_cli, texture_cli, avatar_cli, capture_cli and speech_cli of another writing of the
# shared code (the Swift or the Kotlin one), to hold it to the same checks. The C++ programs in core/build otherwise.
CLI_DIR = Path(__import__("os").environ.get("AVC_CLI_DIR") or ROOT / "core/build").resolve()
sys.path.insert(0, str(ROOT))
from avatarproto.capture import load_capture  # noqa: E402
from avatarproto.landmarks import skin_mask  # noqa: E402
from avatarproto.normals import estimate_normals  # noqa: E402
from avatarproto.pack import read_pack, write_pack  # noqa: E402


def main():
    capture, phone = Path(sys.argv[1]), Path(sys.argv[2])
    use_depth = "--nodepth" not in sys.argv
    dev = read_pack(phone / "capture_input.pack")
    shots = load_capture(capture)
    pack = {"view_count": np.array([len(shots)], np.int32)}
    for i, s in enumerate(shots):
        p = f"v{i}_"
        h, w = s.image.shape[:2]
        mask = skin_mask(s.image)
        pack[p + "size"] = np.array([w, h], np.int32)
        pack[p + "K"] = np.array([s.K[0, 0], s.K[1, 1], s.K[0, 2], s.K[1, 2]], np.float32)
        pack[p + "landmarks"] = s.obs.points.astype(np.float32)
        pack[p + "image"] = np.ascontiguousarray(s.image)
        pack[p + "skin_mask"] = mask.astype(np.float32)
        if p + "normals" in dev:            # the phone used surface normals, so the Mac does too (here for the whole photo)
            normals, valid = estimate_normals(s.image, s.obs)
            pack[p + "normals"] = normals.astype(np.float32)
            pack[p + "normal_mask"] = (valid * mask).astype(np.float32)
            pack[p + "normal_rect"] = np.array([0, 0, 1], np.float32)
        if use_depth and s.depth is not None:
            pack[p + "depth"] = np.nan_to_num(s.depth, nan=0.0).astype(np.float32)
            pack[p + "depth_K"] = np.array([s.depth_K[0, 0], s.depth_K[1, 1], s.depth_K[0, 2], s.depth_K[1, 2]], np.float32)
        d = np.abs(dev[p + "image"][..., :3].astype(np.float32) - s.image.astype(np.float32)).max(2)
        m_dev = dev[p + "skin_mask"]
        if m_dev.shape != mask.shape:
            m_dev = cv2.resize(m_dev, (w, h), interpolation=cv2.INTER_LINEAR)
        md = np.abs(m_dev - mask)
        print(f"   {s.name}: photo pixels differ by mean {d.mean():.2f} / 99% {np.percentile(d, 99):.0f} of 255; "
              f"skin mask by mean {md.mean():.4f}, {100 * ((m_dev > 0.5) != (mask > 0.5)).mean():.2f}% of pixels on the other side of 0.5")
    out = phone / "avatar_mac_own"
    out.mkdir(exist_ok=True)
    write_pack(phone / "mac_capture_input.pack", pack)
    run = subprocess.run([str(CLI_DIR / "capture_cli"), str(ROOT / "assets/core/template_ict.pack"), str(phone / "mac_capture_input.pack"),
                          str(ROOT / "assets/core/render_ict"), str(out)], capture_output=True, text=True)
    if run.returncode != 0:
        sys.exit(f"capture_cli failed: {run.stderr}")
    print("   Mac:", run.stdout.strip())
    a = np.fromfile(phone / "avatar_phone/positions.f32", "<f4").reshape(-1, 3)
    b = np.fromfile(out / "positions.f32", "<f4").reshape(-1, 3)
    gap = np.linalg.norm(a - b, axis=1)
    print(f"   head shape: vertices differ by mean {gap.mean() / np.ptp(b[:, 1]) * 100:.3f}% / max {gap.max() / np.ptp(b[:, 1]) * 100:.3f}% of the head's height")
    ta = np.fromfile(phone / "avatar_phone/texture.rgb", np.uint8)
    side = int(round((ta.size / 3) ** 0.5))
    ta = ta.reshape(side, side, 3)
    tb = np.fromfile(out / "texture.rgb", np.uint8).reshape(side, side, 3)
    d = np.abs(ta.astype(np.float32) - tb.astype(np.float32)).max(2)
    print(f"   texture: texels differ by mean {d.mean():.2f} / 99% {np.percentile(d, 99):.0f} / max {d.max():.0f} of 255; {100 * (d > 8).mean():.2f}% differ by more than 8")
    Image.fromarray(np.concatenate([tb, ta], axis=1)).resize((2048, 1024)).save(phone / "texture_phone_vs_mac.jpg", quality=90)
    print(f"   saved {phone / 'texture_phone_vs_mac.jpg'} (left Mac, right phone)")


if __name__ == "__main__":
    main()
