"""Exports the untouched template through the same exporter as the avatars.

The result is the reference rig for side-by-side checks: same hidden card
geometry and painted eyes as a generated avatar, but the template's own shape.

    python tools/export_template.py out/template_ref
"""
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.export import export_usdz  # noqa: E402
from avatarproto.template import load_template  # noqa: E402
from avatarproto.texture import eye_texture  # noqa: E402

out = Path(sys.argv[1] if len(sys.argv) > 1 else "out/template_ref")
out = out if out.is_absolute() else ROOT / out
out.mkdir(parents=True, exist_ok=True)
tpl = load_template(ROOT / "assets/template/Male_Base.usdc")
eyes = eye_texture(tpl, tpl.points, np.array([95.0, 70.0, 50.0]))
usdz = export_usdz(tpl, tpl.points, tpl.blend_offsets, None, out,
                   hide_subsets=("Eyebrows", "Male_Hair", "Hair_Cap", "Eyeshadow"),
                   extra_textures={"T_Eye_Sclera_BaseColor.PNG.001.png": eyes})
subprocess.run(["swift", str(ROOT / "tools/usdz_to_scn.swift"), str(usdz), str(out / "avatar.scn")], check=True)
print(out / "avatar.scn")
