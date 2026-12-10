"""Checks the C++ core's hair (core/src/hair.cpp) against the Python reference (avatarproto/hair.py) on one capture.

    compare_hair.py <capture session folder> [--out out/hair_compare/<name>] [--no-depth] [--carried] [--keep]

The session has to hold device_fit.pack (the fitted head, the cameras and the depth maps) and its photos, as for
tools/hair_shell.py. Both sides get the same photos, cameras, depth maps and the segmenter's confidences: the core
through a pack file (hair_input.pack, what core/tools/hair_cli reads), the reference directly. Compared: which
vertices of the head carry hair and how far the shell stands off the scalp on each, the curtain's shape where the
hair hangs down, and the two textures (where there is hair in them, and its colour).

The two are not the same to the last bit, and are not meant to be: the reference draws the head with the graphics
chip and the core with its own loops (a pixel on a triangle's very edge can fall either way), the reference solves
the smooth carrying-over exactly and the core by iteration, and the wide blurs that colour what no photo saw are
true Gaussians in the reference and three box means in the core. The limits below are what was measured on the
captures at hand with room to spare (README, "Saç telefonlarda").
"""
from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tools"))

from avatarproto import hair  # noqa: E402
from avatarproto.pack import read_pack, write_pack  # noqa: E402
from avatarproto.templates import get_template  # noqa: E402
from hair_shell import load_views, segment  # noqa: E402

CLI = ROOT / "core" / "build" / "hair_cli"
TEMPLATE = ROOT / "assets" / "core" / "template_ict.pack"


def input_pack(points: np.ndarray, views, masks, pack: dict) -> dict:
    out = {"view_count": np.array([len(views)], np.int32), "points": points.astype(np.float32)}
    for k, (v, (hair_mask, body_mask, face_mask)) in enumerate(zip(views, masks)):
        p = f"v{k}_"
        h, w = v.image.shape[:2]
        out[p + "size"] = np.array([w, h], np.int32)
        out[p + "K"] = np.array([v.K[0, 0], v.K[1, 1], v.K[0, 2], v.K[1, 2]], np.float32)
        out[p + "R"] = v.R.astype(np.float32)
        out[p + "t"] = v.t.astype(np.float32)
        out[p + "landmarks"] = np.asarray(pack[f"v{k}_landmarks"], np.float32)
        out[p + "image"] = np.ascontiguousarray(v.image)
        out[p + "hair_mask"], out[p + "body_mask"], out[p + "face_mask"] = hair_mask, body_mask, face_mask
        if v.depth is not None:
            out[p + "depth"] = np.nan_to_num(v.depth, nan=0.0).astype(np.float32)
    return out


def read_mesh(folder: Path, line: list[str]):
    """One "hair" line of avatar.job: positions and normals back in the template's axes, texture coordinates,
    anchors, triangles and the texture."""
    n, m, w, h = int(line[2]), int(line[3]), int(line[5]), int(line[6])
    raw = (folder / line[1]).read_bytes()
    assert len(raw) == n * 36 + m * 4, "the mesh file's size does not match its line"
    f = np.frombuffer(raw, "<f4", n * 8)
    back = lambda a: np.stack([a[:, 0], -a[:, 2], a[:, 1]], 1).astype(np.float64)      # renderer axes -> template axes
    positions, normals = back(f[:n * 3].reshape(n, 3)), back(f[n * 3:n * 6].reshape(n, 3))
    uv = f[n * 6:].reshape(n, 2)
    anchors = np.frombuffer(raw, "<i4", n, n * 32)
    tris = np.frombuffer(raw, "<u4", m, n * 36).reshape(-1, 3)
    texture = np.frombuffer((folder / line[4]).read_bytes(), np.uint8).reshape(h, w, 4)
    return positions, normals, uv, anchors, tris, texture


def texture_difference(mine: np.ndarray, theirs: np.ndarray) -> dict:
    a, b = mine[..., 3] > 127, theirs[..., 3] > 127
    both = a & b
    colour = np.abs(mine[..., :3].astype(float) - theirs[..., :3].astype(float))[both]
    return {"hair_texels": int(b.sum()), "alpha_disagrees": float((a != b).sum() / max(b.sum(), 1)),
            "colour_mean": float(colour.mean()) if both.any() else 0.0,
            "colour_median": float(np.median(colour)) if both.any() else 0.0}


def run(session: Path, out: Path, use_depth: bool = True, carried: bool = False, keep: bool = False) -> dict:
    """Runs both on the session; returns the differences (see the top of the file)."""
    tpl = get_template("ict")
    pack = read_pack(session / "device_fit.pack")
    points = np.asarray(pack["points"], np.float64)
    views = load_views(session, pack)
    classes, masks = segment(views, confidences=True)
    out.mkdir(parents=True, exist_ok=True)
    for old in out.glob("hair_*"):
        old.unlink()
    (out / "avatar.job").write_text("")
    write_pack(out / "hair_input.pack", input_pack(points, views, masks, pack))
    done = subprocess.run([str(CLI), str(TEMPLATE), str(out / "hair_input.pack"), str(out)] + ([] if use_depth else ["no-depth"]) + (["carried"] if carried else []),
                          capture_output=True, text=True)
    if not keep:
        (out / "hair_input.pack").unlink()          # the photos: not kept twice
    if done.returncode != 0:
        raise RuntimeError("hair_cli failed: " + (done.stdout + done.stderr)[-400:])
    result = {"core": done.stdout.strip()}
    reference = hair.make(tpl, points, views, classes, use_depth=use_depth, carried=carried)
    lines = [line.split() for line in (out / "avatar.job").read_text().splitlines() if line.startswith("hair ")]
    result["made"] = bool(lines)
    if not lines:
        result["reference_hair_vertices"] = int(reference.shell.notes["hair_vertices"])
        return result

    # The shell: which of the head's vertices it stands on, and how far off each.
    source = read_pack(TEMPLATE)["render_src_v"]
    positions, normals, uv, anchors, tris, texture = read_mesh(out, lines[0])
    vertex = source[anchors]
    mine = {}
    for v, p in zip(vertex, positions):
        mine[int(v)] = np.linalg.norm(p - points[v])
    theirs = dict(zip((int(v) for v in reference.shell.vertices), np.linalg.norm(reference.shell.positions - points[reference.shell.vertices], axis=1)))
    common = sorted(set(mine) & set(theirs))
    apart = np.array([abs(mine[v] - theirs[v]) for v in common]) * 1000
    result["shell"] = {"vertices_core": len(mine), "vertices_reference": len(theirs), "vertices_only_one_has": len(set(mine) ^ set(theirs)),
                       "thickness_apart_mm_median": float(np.median(apart)), "thickness_apart_mm_p95": float(np.percentile(apart, 95)),
                       "thickness_apart_mm_most": float(apart.max()), "reference_most_mm": float(max(theirs.values()) * 1000),
                       "triangles_core": int(len(tris)), "triangles_reference": int(len(reference.shell.tris)),
                       "normals_unit": bool(np.allclose(np.linalg.norm(normals, axis=1), 1, atol=1e-3)),
                       "uv_inside": bool(uv.min() >= 0 and uv.max() <= 1)}
    result["shell_texture"] = texture_difference(texture, reference.texture)

    result["curtain_core"], result["curtain_reference"] = len(lines) > 1, reference.curtain is not None
    if len(lines) > 1 and reference.curtain is not None:
        positions, normals, uv, anchors, tris, texture = read_mesh(out, lines[1])
        c = reference.curtain
        same = len(positions) == len(c.positions)
        used = np.unique(c.tris)
        apart = np.linalg.norm(positions[used] - c.positions[used], axis=1) * 1000 if same else np.array([np.inf])
        result["curtain"] = {"same_cells": bool(same), "apart_mm_median": float(np.median(apart)), "apart_mm_p95": float(np.percentile(apart, 95)),
                             "apart_mm_most": float(apart.max()), "triangles_core": int(len(tris)), "triangles_reference": int(len(c.tris)),
                             "not_tied": bool((anchors < 0).all())}
        result["curtain_texture"] = texture_difference(texture, reference.curtain_texture)
    if not keep:
        shutil.rmtree(out)
    return result


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("session", type=Path)
    ap.add_argument("--out", type=Path)
    ap.add_argument("--no-depth", action="store_true")
    ap.add_argument("--carried", action="store_true")
    ap.add_argument("--keep", action="store_true", help="keep what the core wrote (and its input pack) in the output folder")
    args = ap.parse_args()
    out = args.out or ROOT / "out" / "hair_compare" / args.session.name
    result = run(args.session, out, use_depth=not args.no_depth, carried=args.carried, keep=args.keep)
    for key, value in result.items():
        print(key, value)


if __name__ == "__main__":
    main()
