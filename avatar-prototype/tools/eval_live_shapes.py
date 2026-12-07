"""What ARKit means by a blendshape value, against what the avatar does with the same weight.

    eval_live_shapes.py <arkit_shapes folder> [<avatar folder>]

The folder comes from the iPhone app (`-arkitshapes`, no camera needed): ARKit's own face mesh at rest and
with each of its blendshapes alone at 1. The avatar's shapes are the template's (assets/core/render_ict),
on the given avatar's head or the template's own.

For each shape that both have: how far the skin moves at most (mm) in ARKit's mesh and in the avatar, and
the weight the avatar would need to move as far. For the jaw and the brows, also the numbers one sees: how
far the lips part and how far each brow rises.
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
STATIC = ROOT / "assets" / "core" / "render_ict"


def load_arkit(folder: Path):
    meta = json.loads((folder / "meta.json").read_text())
    meshes = np.fromfile(folder / "meshes.f32", dtype=np.float32).reshape(len(meta["poses"]), meta["vertices"], 3).astype(np.float64)
    return {name: meshes[i] for i, name in enumerate(meta["poses"])}


def load_avatar(avatar: Path | None):
    names = (STATIC / "blendshapes.txt").read_text().split()
    count = int((STATIC / "mesh.txt").read_text().split()[0])
    deltas = np.fromfile(STATIC / "deltas.f32", dtype=np.float32).reshape(len(names), count, 3).astype(np.float64)
    index = np.fromfile(STATIC / "indices.u32", dtype=np.uint32)
    parts = {}
    for line in (STATIC / "parts.txt").read_text().splitlines():
        f = line.split()
        if len(f) >= 4:
            parts[f[0]] = np.unique(index[int(f[2]):int(f[2]) + int(f[3])])
    rest = np.fromfile(avatar / "positions.f32", dtype=np.float32).reshape(count, 3).astype(np.float64) if avatar else None
    return names, deltas, parts, rest


def arkit_name(avatar_name: str) -> str:
    for side, short in (("Left", "_L"), ("Right", "_R")):
        if avatar_name.endswith(side) and avatar_name not in ("mouthLeft", "mouthRight", "jawLeft", "jawRight"):
            return avatar_name[:-len(side)] + short
    return avatar_name


def peak_ratios(folder: Path) -> dict:
    """Per shape that ARKit and the avatar both have (the avatar's spelling): how far ARKit's mesh moves at most for a
    value of 1, divided by how far the avatar's face skin moves at most at weight 1. The gain that makes them equal."""
    arkit = load_arkit(folder)
    names, deltas, parts, _ = load_avatar(None)
    out = {}
    for k, name in enumerate(names):
        a = arkit.get(arkit_name(name))
        if a is not None:
            out[name] = float(np.linalg.norm(a - arkit["rest"], axis=1).max() / max(np.linalg.norm(deltas[k][parts["M_Face"]], axis=1).max(), 1e-12))
    return out


def _lip_pair(points, jaw):
    """The two vertices whose vertical distance is the lips' opening at the midline (as avatarproto/lips.py LipGauge):
    points n x 3 (x left, y up, z out), jaw the jawOpen shape's offsets. Returns (upper, lower)."""
    travel = np.linalg.norm(jaw, axis=1)
    mid = np.where(np.abs(points[:, 0]) < 0.003)[0]
    front = mid[points[mid, 2] > np.percentile(points[:, 2], 75)]
    lower = front[travel[front] > 0.6 * travel[front].max()]
    upper = front[travel[front] < 0.08 * travel[front].max()]
    d = np.linalg.norm(points[lower][:, None] - points[upper][None], axis=2)
    li, ui = np.unravel_index(d.argmin(), d.shape)
    return upper[ui], lower[li]


def lip_seal(folder: Path, avatar: Path) -> dict:
    """Per shape that parts the avatar's lips at least 1 mm further per unit than the same value parts the lips of
    ARKit's own mesh (the avatar's spelling): how much mouthClose undoes the difference, per unit of the shape.
    With that much mouthClose added, the avatar's lips are as far apart as ARKit's for that value."""
    arkit = load_arkit(folder)
    names, deltas, parts, rest = load_avatar(avatar)
    face = parts["M_Face"]
    base = arkit["rest"]
    au, al = _lip_pair(base, arkit["jawOpen"] - base)
    vu, vl = _lip_pair(rest[face], deltas[names.index("jawOpen")][face])
    opens = lambda k: float(deltas[k][face][vu, 1] - deltas[k][face][vl, 1]) * 1000
    shut = -opens(names.index("mouthClose"))
    out = {}
    for k, name in enumerate(names):
        a = arkit.get(arkit_name(name))
        if a is None or name in ("mouthClose", "jawOpen"):
            continue
        extra = opens(k) - float((a - base)[au, 1] - (a - base)[al, 1]) * 1000
        if extra >= 1.0:
            out[name] = extra / shut
    return out


def main():
    arkit = load_arkit(Path(sys.argv[1]))
    names, deltas, parts, rest = load_avatar(Path(sys.argv[2]) if len(sys.argv) > 2 else None)
    face = parts["M_Face"]
    base = arkit["rest"]
    print(f"ARKit mesh: {len(base)} vertices, {1000 * np.ptp(base[:, 0]):.0f} mm wide, {1000 * np.ptp(base[:, 1]):.0f} mm tall")
    if rest is not None:
        print(f"avatar face skin: {1000 * np.ptp(rest[face, 0]):.0f} mm wide, {1000 * np.ptp(rest[face, 1]):.0f} mm tall")
    half = np.abs(arkit["jawOpen@0.5"] - base - 0.5 * (arkit["jawOpen"] - base)).max() * 1000
    print(f"ARKit is a straight line in its values: jawOpen at 0.5 is half of jawOpen at 1 to within {half:.3f} mm")
    print(f"\n{'shape':22s} {'ARKit mm':>9s} {'avatar mm':>10s} {'avatar/ARKit':>13s}   where it moves most (x, y mm from the face's middle): ARKit | avatar")
    rows = []
    for k, name in enumerate(names):
        a = arkit.get(arkit_name(name))
        if a is None:
            continue
        da = np.linalg.norm(a - base, axis=1)
        dv = np.linalg.norm(deltas[k][face], axis=1)
        ia, iv = int(da.argmax()), int(dv.argmax())
        where_a = base[ia] * 1000
        where_v = (rest if rest is not None else np.zeros_like(deltas[0]))[face][iv] * 1000
        rows.append((name, da.max() * 1000, dv.max() * 1000))
        print(f"{name:22s} {da.max() * 1000:9.1f} {dv.max() * 1000:10.1f} {dv.max() / max(da.max(), 1e-9):13.2f}   "
              f"{where_a[0]:+5.0f} {where_a[1]:+5.0f} | {where_v[0]:+5.0f} {where_v[1]:+5.0f}")
    # ---- the lips: how far they part at the midline, per unit of each shape (as avatarproto/lips.py LipGauge) ----
    def lip_gauge(points, shape):          # points: n x 3 (x left, y up, z out); shape(name) -> n x 3 offsets or None
        travel = np.linalg.norm(shape("jawOpen"), axis=1)
        mid = np.where(np.abs(points[:, 0]) < 0.003)[0]
        front = mid[points[mid, 2] > np.percentile(points[:, 2], 75)]
        lower = front[travel[front] > 0.6 * travel[front].max()]
        upper = front[travel[front] < 0.08 * travel[front].max()]
        d = np.linalg.norm(points[lower][:, None] - points[upper][None], axis=2)
        li, ui = np.unravel_index(d.argmin(), d.shape)
        neutral = (points[upper[ui], 1] - points[lower[li], 1]) * 1000
        return neutral, lambda name: None if shape(name) is None else float(shape(name)[upper[ui], 1] - shape(name)[lower[li], 1]) * 1000

    a_shape = lambda name: None if arkit_name(name) not in arkit else arkit[arkit_name(name)] - base
    v_points = rest[face] if rest is not None else None
    v_shape = lambda name: deltas[names.index(name)][face] if name in names else None
    if v_points is None:
        print("\n(no avatar folder given: the lips and brows need a head)")
        return rows
    a_gap, a_per = lip_gauge(base, a_shape)
    v_gap, v_per = lip_gauge(v_points, v_shape)
    print(f"\nlips at rest: ARKit {a_gap:.2f} mm apart, avatar {v_gap:.2f} mm")
    print(f"{'mm the lips part per unit':28s} {'ARKit':>7s} {'avatar':>7s}")
    for name in ("jawOpen", "mouthClose", "mouthLowerDownLeft", "mouthUpperUpLeft", "mouthFunnel", "mouthPucker", "mouthShrugUpper", "mouthShrugLower",
                 "mouthRollLower", "mouthRollUpper", "mouthPressLeft", "mouthSmileLeft", "mouthStretchLeft", "mouthFrownLeft"):
        print(f"{name:28s} {a_per(name):7.1f} {v_per(name):7.1f}")
    print(f"mouthClose cancels jawOpen by: ARKit {-a_per('mouthClose') / a_per('jawOpen'):.2f}, avatar {-v_per('mouthClose') / v_per('jawOpen'):.2f}")

    # ---- the brows: how far four points rise (mm, + up) per unit of each brow shape ----
    def brow_points(points, shape):
        out = {}
        for label, name, side in (("inner L", "browInnerUp", 1), ("inner R", "browInnerUp", -1), ("outer L", "browOuterUpLeft", 1), ("outer R", "browOuterUpRight", -1)):
            move = np.linalg.norm(shape(name), axis=1) * (points[:, 0] * side > 0.004)
            out[label] = int(move.argmax())
        return out
    a_brow, v_brow = brow_points(base, a_shape), brow_points(v_points, v_shape)
    print("\nbrow points, mm from the face's middle (x, y): " + "; ".join(
        f"{label} ARKit {1000 * base[a_brow[label], 0]:+.0f} {1000 * base[a_brow[label], 1]:+.0f}, avatar {1000 * v_points[v_brow[label], 0]:+.0f} {1000 * v_points[v_brow[label], 1]:+.0f}"
        for label in a_brow))
    print(f"{'mm each brow point rises per unit':34s} " + " ".join(f"{label + ' A':>10s} {label + ' av':>10s}" for label in a_brow))
    for name in ("browInnerUp", "browInnerUpLeft", "browInnerUpRight", "browOuterUpLeft", "browOuterUpRight", "browDownLeft", "browDownRight"):
        cells = []
        for label in a_brow:
            a = a_shape(name)
            cells.append(f"{'-':>10s}" if a is None else f"{1000 * a[a_brow[label], 1]:10.1f}")
            cells.append(f"{1000 * v_shape(name)[v_brow[label], 1]:10.1f}")
        print(f"{name:34s} " + " ".join(cells))
    return rows


if __name__ == "__main__":
    main()
