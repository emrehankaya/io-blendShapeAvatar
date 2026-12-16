"""An avatar's scanned hair with fewer triangles (its `scan` lines, tools/hair_from_capture.py and tools/join_hair.py).

    thin_hair.py <avatar folder> [--front 9000] [--crown 7000]

Two things go. First the triangles no part of which is seen: the hair's edge is cut by its texture's alpha, and a good part
of the mesh lies beyond the cut. Then triangles where the surface is nearly flat (tools/thin_mesh.cpp), down to --front for
the first piece and --crown for the second. Vertices are only left out, none is moved: the texture, the normals and what
ties each vertex to the head stay right for those that remain. The pictures are not touched. The hair as it was is kept
beside (hair_*.u8.full), and the tool always starts from that, so it can be run again with other numbers.
"""
from __future__ import annotations

import argparse
import shutil
import subprocess
import tempfile
from pathlib import Path

import cv2
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
TOOL = ROOT / "out/bin/thin_mesh"
SEEN = 8                            # alpha (of 255) from which hair is drawn at all (hairscan.mat: 0.03)


def build() -> None:
    source = ROOT / "tools/thin_mesh.cpp"
    if TOOL.exists() and TOOL.stat().st_mtime > source.stat().st_mtime:
        return
    TOOL.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(["clang++", "-std=c++17", "-O2", source, "-o", TOOL, f"-L{ROOT}/assets/filament/filament/lib/arm64", "-lmeshoptimizer"], check=True)


def seen_triangles(uv: np.ndarray, tris: np.ndarray, alpha: np.ndarray) -> np.ndarray:
    """Which triangles have a texel of hair in them (or within two texels of them: the texture is blended)."""
    side = alpha.shape[0]
    near = cv2.dilate((alpha >= SEEN).astype(np.uint8), np.ones((5, 5), np.uint8))
    steps = 8
    w = np.array([[i, j, steps - i - j] for i in range(steps + 1) for j in range(steps + 1 - i)], float) / steps
    at = np.clip((np.einsum("wk,tkd->twd", w, uv[tris]) * side).astype(int), 0, side - 1)
    return near[at[..., 1], at[..., 0]].any(1)


def thin(folder: Path, line: str, wanted: int) -> tuple[str, dict]:
    f = line.split()
    n, m, side = int(f[2]), int(f[3]), int(f[5])
    file, full = folder / f[1], folder / (f[1] + ".full")
    if full.exists():
        n, m = np.frombuffer(full.read_bytes()[:8], "<i4")
    else:
        full.write_bytes(np.array([n, m], "<i4").tobytes() + file.read_bytes())
    data = full.read_bytes()[8:]
    n, m = int(n), int(m)
    place = np.frombuffer(data, "<f4", n * 3).reshape(n, 3)
    normal = np.frombuffer(data, "<f4", n * 3, n * 12).reshape(n, 3)
    uv = np.frombuffer(data, "<f4", n * 2, n * 24).reshape(n, 2)
    tied = np.frombuffer(data, "<i4", n, n * 32)
    tris = np.frombuffer(data, "<u4", m, n * 36).reshape(-1, 3)
    alpha = np.fromfile(folder / f[4], np.uint8).reshape(side, side, 4)[..., 3]
    keep = tris[seen_triangles(uv, tris, alpha)]
    with tempfile.TemporaryDirectory() as tmp:
        a, b = Path(tmp) / "in", Path(tmp) / "out"
        a.write_bytes(np.array([n, keep.size], "<i4").tobytes() + place.tobytes() + keep.astype("<u4").tobytes())
        said = subprocess.run([str(TOOL), str(a), str(b), str(wanted), "0.05"], capture_output=True, text=True, check=True).stdout.split()
        out = np.fromfile(b, "<u4").reshape(-1, 3)
    used, index = np.unique(out, return_inverse=True)
    file.write_bytes(place[used].tobytes() + normal[used].tobytes() + uv[used].tobytes() + tied[used].tobytes() + index.astype("<u4").tobytes())
    f[2], f[3] = str(len(used)), str(out.size)
    size = float((place.max(0) - place.min(0)).max()) * 1000
    return " ".join(f), dict(name=f[1], before=(n, len(tris)), seen=len(keep), after=(len(used), len(out)), off=float(said[1]) * size)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("avatar", type=Path)
    ap.add_argument("--front", type=int, default=9000)
    ap.add_argument("--crown", type=int, default=7000)
    args = ap.parse_args()
    folder = args.avatar if (args.avatar / "avatar.job").exists() else args.avatar / "avatar"
    build()
    lines, k = (folder / "avatar.job").read_text().splitlines(), 0
    for i, line in enumerate(lines):
        if not line.startswith("scan "):
            continue
        lines[i], said = thin(folder, line, (args.front, args.crown)[min(k, 1)])
        k += 1
        print("%s: %d vertices, %d triangles -> %d seen -> %d vertices, %d triangles; off by %.2f mm at most" % (
            said["name"], *said["before"], said["seen"], *said["after"], said["off"]))
    if not k:
        raise SystemExit("no scanned hair in this avatar")
    (folder / "avatar.job").write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
