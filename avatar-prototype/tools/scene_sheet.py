"""Renders an avatar in every Filament scene preset: scene_sheet.py <avatar_dir> [size]

Writes <avatar_dir>/scenes.png: one row per preset (front, three-quarter, speaking).
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.filament_scene import PRESETS, render  # noqa: E402

avatar = Path(sys.argv[1])
size = int(sys.argv[2]) if len(sys.argv) > 2 else 640
poses = [{"yaw": 0}, {"yaw": 30}, {"yaw": -12, "weights": {"jawOpen": 0.4, "mouthSmileLeft": 0.35, "mouthSmileRight": 0.35}}]
font = ImageFont.truetype("/System/Library/Fonts/Supplemental/Arial.ttf", 22)
rows = []
for name, preset in PRESETS.items():
    row = Image.fromarray(np.concatenate(list(render(avatar / "avatar_data", name, poses, size=(size, size))), axis=1))
    ImageDraw.Draw(row).text((12, 10), f"{preset['label']}  ({preset['hdri']})", font=font, fill=(255, 255, 255))
    rows.append(np.asarray(row))
Image.fromarray(np.concatenate(rows, axis=0)).save(avatar / "scenes.png")
print(avatar / "scenes.png")
