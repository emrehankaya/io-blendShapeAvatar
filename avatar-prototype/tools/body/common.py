"""Shared by the scripts of tools/body/ (they run inside Blender). Axes: Blender's, metres, x to the person's left, z up, the
person looking along -y, the middle between the eyes at 0. The avatars' files have (x, y, z) = (x, z, -y) of it."""
import json
import re
import sys
from pathlib import Path

import bpy
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
BASE = ROOT / "assets/makehuman/base"
BLEND = ROOT / "out/body_blend"
OUT = ROOT / "assets/core/body"


def to_avatar(p):
    p = np.asarray(p, float)
    return np.stack([p[..., 0], p[..., 2], -p[..., 1]], -1)


def to_blender(p):
    p = np.asarray(p, float)
    return np.stack([p[..., 0], -p[..., 2], p[..., 1]], -1)


def unit(v):
    v = np.asarray(v, float)
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


def mesh_object(name, points, faces, collection=None):
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(p) for p in points], [], [tuple(int(i) for i in f) for f in faces])
    me.update()
    ob = bpy.data.objects.new(name, me)
    (collection or bpy.context.scene.collection).objects.link(ob)
    return ob


def points_of(ob):
    a = np.empty(len(ob.data.vertices) * 3)
    ob.data.vertices.foreach_get("co", a)
    return a.reshape(-1, 3)


def arguments():
    return sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
