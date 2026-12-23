"""The template head's vertices as the avatars' files hold them (metres, y up, looking along z), for tools/body/,
which runs inside Blender and cannot read the template itself. Writes out/body_template.npy.

    .venv/bin/python tools/body_template.py
"""
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

from avatarproto.pack import read_pack  # noqa: E402
from avatarproto.templates import get_template  # noqa: E402

points = get_template("ict").points[read_pack(ROOT / "assets/core/template_ict.pack")["render_src_v"]]
np.save(ROOT / "out/body_template.npy", np.stack([points[:, 0], points[:, 2], -points[:, 1]], 1).astype(np.float64))
print("wrote out/body_template.npy:", len(points), "vertices")
