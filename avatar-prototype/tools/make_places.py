#!/usr/bin/env python3
"""The five places the avatar can stand in (README, "Mekanlar"), from Blender to the files the renderer reads.

    make_places.py [place ...] [--probes] [--from <folder>] [--quality 1] [--keep <folder>]

Runs tools/places.py in Blender for each place (a few minutes each; --from: takes what it wrote there before instead) and
writes assets/core/places/:

    <place>.scene           the light on the avatar, as in assets/core/scenes, and a `place` line
    <place>.place           what the place is made of: `range`, `room` (where the camera may stand), `mesh` and `piece` lines
    <place>_mesh.bin        its triangles: position, texture coordinates, normal frame
    <place>_props.ktx2, <place>_floor.ktx2, <place>_dome.ktx2    how bright each point is; alpha: the key light's share of it
    <place>_props_surface.ktx2, <place>_floor_surface.ktx2    which way each point faces (two numbers), how rough it is, how much of the
                            key light it has (half); ..._cover.ktx2: how open it is, how much of its shine is to be worked out
    <place>_shine.ktx       what shows in shining things: the room all round, from its middle
    <place>_ibl.ktx         the light from all round, for the avatar, as it is in the middle
    <place>_probes.bin      the same for wherever he stands, and where the key light reaches (tools/bake_probes.py; `--probes`)
    <scene>_thumb.jpg       a small picture for the app's list, of the photograph scenes too
"""
from __future__ import annotations

import argparse
import concurrent.futures
import json
import subprocess
import sys
import tempfile
from pathlib import Path

import cv2
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
BIN = ROOT / "assets/filament/filament/bin"
OUT = ROOT / "assets/core/places"
BLENDER = "/Applications/Blender.app/Contents/MacOS/Blender"
RANGE = 3.0                         # the brightest a picture holds; the tone curve shows more as white anyway
BODY_LENS = 35                      # mm, for the views of the body: from inside a room

# gain: the key light on him beside the one in the picture. white: how far its colour is taken to white on him, calm: how far
# the room's colour is taken out of the light on him (skin under a strongly coloured lamp looks painted).
# lift: the shade outside the windows made lighter (a power of its brightness): in a photographed street it is nearly black
# beside a sunlit room.
# soft: the edge of the shadows on himself; size: the key light's radius over its distance, for the edge of the one he throws. room: x from, x to, z from, z to, y to: where the camera may stand (metres, the avatar's axes).
PLACES = {
    # box: the walls, floor and ceiling the reflections are of (x from, y from, z from, x to, y to, z to); none by the sea
    "loft": dict(box=(-4.2, 0, -5, 4.6, 5, 6), gain=.72, white=.6, calm=.5, soft=1.2, size=.012, lift=.7, room=(-3.9, 4.3, -4.7, 5.7, 4.5)),
    "kafe": dict(box=(-4, 0, -4.8, 4.4, 3.5, 6), gain=.72, white=.55, calm=.6, soft=3, size=.075, room=(-3.7, 4.1, -2.6, 5.7, 3.2)),
    "sokak": dict(box=(-16, 0, -6.4, 16, 9, 12), gain=.7, white=.45, calm=.35, soft=2.5, size=.05, room=(-14, 14, -2.8, 11, 8)),
    "iskele": dict(gain=1, white=.3, calm=.3, soft=1.2, size=.018, room=(-12, 12, -20, 20, 12)),
    "galeri": dict(box=(-5, 0, -5, 5, 4.6, 7), gain=1, white=0, calm=0, soft=3, size=.13, room=(-4.7, 4.7, -4.7, 6.7, 4.2)),
}


def filled(a: np.ndarray) -> np.ndarray:
    """The empty parts of a picture given the colour of what is nearest, so that its smaller copies do not darken at the edges."""
    known = (a[..., :3].max(2) > 0).astype(np.float32)
    levels = [(a * known[..., None], known)]
    while min(levels[-1][0].shape[:2]) > 1:
        c, k = levels[-1]
        c2 = cv2.resize(c, None, fx=.5, fy=.5, interpolation=cv2.INTER_AREA)
        k2 = cv2.resize(k, None, fx=.5, fy=.5, interpolation=cv2.INTER_AREA)
        scale = np.where(k2 > 0, 1 / np.maximum(k2, 1e-6), 0)
        levels.append((c2 * scale[..., None] * (k2 > 0)[..., None], (k2 > 0).astype(np.float32)))
    below = levels[-1][0]
    for c, k in reversed(levels[:-1]):
        up = cv2.resize(below, (c.shape[1], c.shape[0]), interpolation=cv2.INTER_LINEAR)
        below = np.where(k[..., None] > 0, c, up)
    return below


def encoded(a: np.ndarray) -> np.ndarray:
    # A lamp brighter than the pictures hold goes white by as much as the tone curve (Khronos PBR Neutral) would have
    # made it at its real brightness; cut at the top, a red neon tube turned pink instead.
    def paled(p):
        return 1 / (.15 * (p - (1 - .24 ** 2 / (p + .24 - .76))) + 1)
    c, peak = a[..., :3], a[..., :3].max(2, keepdims=True)
    over = peak > RANGE
    keep = paled(np.maximum(peak, RANGE)) / paled(RANGE)
    c = np.where(over, (c / np.maximum(peak, 1e-6) * keep + (1 - keep)) * RANGE, c)
    c = np.clip(c / RANGE, 0, 1)
    c = np.where(c <= .0031308, c * 12.92, 1.055 * np.power(np.maximum(c, 1e-9), 1 / 2.4) - .055)
    out = np.dstack([c, a[..., 3:4]]) * 255
    out += np.random.default_rng(1).uniform(-.5, .5, out.shape[:2])[..., None] * (out > 1) * [1, 1, 1, 0]      # no steps in the dark walls
    return np.clip(out + .5, 0, 255).astype(np.uint8)


def ktx2(a: np.ndarray, to: Path, work: Path, linear: bool = False) -> None:
    png = work / (to.stem + ".png")
    rgba = np.clip(a * 255 + .5, 0, 255).astype(np.uint8) if linear else encoded(a)
    cv2.imwrite(str(png), cv2.cvtColor(rgba, cv2.COLOR_RGBA2BGRA))
    subprocess.run([str(BIN / "mipgen"), "-q", "--format=ktx2", "--compression=uastc", "--kernel=box"] + ["--linear"] * linear + [str(png), str(to)], check=True)


def surface(a: np.ndarray, place: str, name: str, work: Path) -> None:
    """The maps the shine is worked out from. A direction as two numbers: the ball laid out on a square, up in its middle."""
    n = a[..., :3].astype(np.float32)
    n /= np.maximum(np.abs(n).sum(2, keepdims=True), 1e-6)
    x, y, z = n[..., 0], n[..., 1], n[..., 2]
    sx, sz = np.where(x < 0, -1, 1), np.where(z < 0, -1, 1)
    flat = np.dstack([np.where(y < 0, (1 - np.abs(z)) * sx, x), np.where(y < 0, (1 - np.abs(x)) * sz, z)])
    ktx2(np.dstack([flat * .5 + .5, a[..., 3].astype(np.float32), a[..., 4].astype(np.float32) / 2]), OUT / f"{place}_{name}_surface.ktx2", work, True)
    cover = cv2.resize(a[..., 5:7].astype(np.float32), None, fx=.5, fy=.5, interpolation=cv2.INTER_AREA)
    ktx2(np.dstack([cover, np.zeros(cover.shape[:2]), np.ones(cover.shape[:2])]), OUT / f"{place}_{name}_cover.ktx2", work, True)


def frames(v: np.ndarray, i: np.ndarray) -> np.ndarray:
    """A normal for each vertex as the turn that takes z to it (Filament's TANGENTS), 16 bits a number."""
    p, t = v[:, :3], i.reshape(-1, 3)
    # Vertices parted by the texture's seams share their place: add up by place, so that rounded things stay round.
    _, place = np.unique(np.round(p, 5), axis=0, return_inverse=True)
    place = place.reshape(-1)
    n = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    total = np.zeros((place.max() + 1, 3))
    for k in range(3):
        np.add.at(total, place[t[:, k]], n)
    n = total[place]
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
    q = np.column_stack([-n[:, 1], n[:, 0], np.zeros(len(n)), 1 + n[:, 2]])
    q[q[:, 3] < 1e-4] = [1, 0, 0, 1e-3]
    q /= np.linalg.norm(q, axis=1, keepdims=True)
    return np.round(q * 32767).astype(np.int16)


def dome(sea: float | None) -> tuple[np.ndarray, np.ndarray]:
    """A sphere round the place, seen from inside, with the panorama's coordinates; below the horizon it lies on the sea."""
    w, h, eye = 128, 96, np.array([0, 1.35, 3.4])
    u, t = np.meshgrid(np.linspace(0, 1, w + 1), np.linspace(0, 1, h + 1))
    a, e = (u - .5) * 2 * np.pi, (.5 - t) * np.pi            # the middle of the panorama looks away from the camera (-z)
    d = np.dstack([np.sin(a) * np.cos(e), np.sin(e), -np.cos(a) * np.cos(e)]).reshape(-1, 3)
    r = np.full(len(d), 60.0)
    if sea is not None:
        down = d[:, 1] < -1e-3
        r[down] = np.minimum(r[down], (sea - eye[1]) / d[down, 1])
    v = np.column_stack([eye + d * r[:, None], u.ravel(), t.ravel()]).astype(np.float32)
    k = (np.arange(h)[:, None] * (w + 1) + np.arange(w)).ravel()
    return v, np.column_stack([k, k + 1, k + w + 1, k + 1, k + w + 2, k + w + 1]).ravel().astype(np.uint32)


def thumb(picture: np.ndarray, scene: str) -> None:
    h, w = picture.shape[:2]
    cv2.imwrite(str(OUT / f"{scene}_thumb.jpg"), cv2.resize(picture, (480, 480 * h // w), interpolation=cv2.INTER_AREA), [cv2.IMWRITE_JPEG_QUALITY, 88])


def photograph_thumbs() -> None:
    """The backdrops of the scenes made by tools/export_core.py scenes, as seen past the avatar."""
    sys.path.insert(0, str(ROOT))
    from avatarproto import filament_scene as fs
    for key, about in fs.PRESETS.items():
        found = sorted((ROOT / "assets").rglob(f"{about['hdri']}*.hdr"))
        if not found:
            print("no panorama for", key)
            continue
        sky = cv2.imread(str(found[0]), -1)
        h, w = sky.shape[:2]
        y, x = np.mgrid[0:270, 0:480]
        x, y = (x - 240) / 240, (y - 135) / 240                     # 90 degrees wide, looking along -z as the camera does
        a, e = np.arctan2(x, 1), np.arctan2(-y, np.hypot(x, 1))
        view = cv2.remap(sky, (((a / (2 * np.pi) + .5) % 1) * w).astype(np.float32), ((.5 - e / np.pi) * h).astype(np.float32), cv2.INTER_LINEAR)
        view = view * about["sky"] / 39322
        thumb((np.clip(view / (1 + .3 * view), 0, 1) ** (1 / 2.2) * 255).astype(np.uint8), key)


def probes(place: str, source: Path) -> None:
    """The light on him wherever he stands: `<place>_probes.bin` and its lines in the .place file.

    probes <n> <heights> <reach> <from> <to>    n x n points, `reach` metres to every side, at heights from..to; for each the light
                                                from all round as Filament's nine numbers a colour (IndirectLight, irradiance)
    keyseen <m> <levels> <from> <to>            m x m points over the same ground: how much of the key light they see, 8 bits
    keyat <x> <y> <z>                           where the key light is, when it is a lamp in the place and not the sun
    """
    z = np.load(source / "probes.npz")
    light, good, calm = z["light"].astype(np.float64), z["good"], PLACES[place]["calm"]
    n, h = light.shape[:2]
    where = np.array([(i, j * 100, k) for i in range(n) for j in range(h) for k in range(n)]).reshape(n, h, n, 3)
    for at in np.argwhere(~good):                               # inside a thing: as beside it
        d = np.where(good, np.linalg.norm(where - where[tuple(at)], axis=-1), np.inf)
        near = d <= d.min() + .01
        light[tuple(at)] = light[near].mean(0)
    light = light * (1 - calm) + light.mean(-1, keepdims=True) * calm         # as light.hdr in make()
    # From sums of radiance times 1, y, z, x, xy, yz, 3z^2-1, zx, x^2-y^2 to what the shader multiplies the same with: the basis
    # functions' squares times the cosine's share of each band (1, 2/3, 1/4). The scene turns the light half round (`ibl ... 180`).
    pi = np.pi
    scale = np.array([1 / (4 * pi)] + [1 / (2 * pi)] * 3 + [15 / (16 * pi)] * 2 + [5 / (64 * pi), 15 / (16 * pi), 15 / (64 * pi)])
    turned = np.array([1, 1, -1, -1, -1, -1, 1, 1, 1])
    window = np.array([1] + [.96] * 3 + [.85] * 5)              # cmgen's own softening of the bands, so that the middle is as the .ktx has it
    light = light * (scale * turned * window)[:, None]
    share = z["seen"] / max(float(z["seen"].max()), 1e-6)       # what covers a part of the lamp from everywhere is its own holder (galeri)
    seen = np.round(share * 255).astype(np.uint8)
    (OUT / f"{place}_probes.bin").write_bytes(light.astype("<f4").tobytes() + seen.tobytes())
    side, high, tall = float(z["side"][-1]), z["high"], z["heights"]
    lines = [f"probes {n} {h} {side:g} {tall[0]:g} {tall[-1]:g}", f"keyseen {seen.shape[0]} {seen.shape[1]} {high[0]:g} {high[-1]:g}"]
    if not bool(z["sun"]):
        lines.append("keyat " + " ".join("%.4f" % x for x in z["key"]))
    about = OUT / f"{place}.place"
    kept = [line for line in about.read_text().splitlines() if line.split()[0] not in ("probes", "keyseen", "keyat")]
    about.write_text("\n".join(kept + lines) + "\n")
    print(place, "light for", int(good.sum()), "points; the key light reaches", f"{seen.mean() / 255:.0%} of them")


def mirror(place: str, source: Path, work: Path, gain: float) -> None:
    """`<place>_shine.ktx`: the room as its shining things show it; sharper where a panorama was made for that (wet ground)."""
    sharp = (source / "mirror.hdr").exists()
    room = cv2.imread(str(source / ("mirror.hdr" if sharp else "light.hdr")), -1)
    cv2.imwrite(str(work / f"{place}_shine.hdr"), (room * gain).astype(np.float32))
    subprocess.run([str(BIN / "cmgen"), "-q", "-x", str(work / "shine"), "--format=ktx", f"--size={1024 if sharp else 256}", str(work / f"{place}_shine.hdr")], check=True)
    next((work / "shine").rglob("*_ibl.ktx")).replace(OUT / f"{place}_shine.ktx")


def lamps(source: Path, gain: float) -> list[str]:
    """The lamps the panorama does not show, as lines of the .place file: where, how large, the light a metre away in the
    pictures' measure, and for a spot the way it points, the cosine at its edge and how softly it ends."""
    if not (source / "lamps.json").exists():
        return []
    return ["lamp " + " ".join("%.5g" % v for v in (*l["at"], l["size"], *(c * gain for c in l["light"]), *l["way"], l["edge"], l["soft"]))
            for l in json.loads((source / "lamps.json").read_text())[:12]]


def make(place: str, source: Path, work: Path) -> None:
    pool = concurrent.futures.ThreadPoolExecutor(3)          # packing a picture takes minutes: all three at once
    jobs = []
    about = PLACES[place]
    OUT.mkdir(parents=True, exist_ok=True)
    key = json.loads((source / "key.json").read_text())
    gain = 2 ** key["exposure"]
    # ---- the light on him
    light = cv2.imread(str(source / "light.hdr"), -1)
    shines = (source / "floor_surface.npy").exists()
    if shines:
        mirror(place, source, work, gain)
    light = light * (1 - about["calm"]) + light.mean(2, keepdims=True) * about["calm"]
    cv2.imwrite(str(work / f"{place}.hdr"), light.astype(np.float32))
    subprocess.run([str(BIN / "cmgen"), "-q", "-x", str(work / "ibl"), "--format=ktx", "--size=256", str(work / f"{place}.hdr")], check=True)
    next((work / "ibl").rglob("*_ibl.ktx")).replace(OUT / f"{place}_ibl.ktx")
    level = 39322 * gain                                       # what 1 in the picture is in Filament's units at this exposure
    color = [c + (1 - c) * about["white"] for c in key["color"]]
    skin = next(line for line in (ROOT / "assets/core/scenes/ofis.scene").read_text().splitlines() if line.startswith("skin "))
    lux = key["e"] * level * about["gain"]
    # (the .place file keeps the light its pictures were made with: a scene with the light changed by hand changes them by as much)
    made = f"made {level:.0f} {lux:.0f} " + " ".join("%.4f" % x for x in color) + f" {about['soft']}"
    (OUT / f"{place}.scene").write_text("\n".join([
        f"place {{res}}/{place}", f"ibl {{res}}/{place}_ibl.ktx {level:.0f} 180", "skybox -", "background 0 0 0", "exposure 16 0.008 100",
        f"look pbrNeutral 1.0 1.0 0.0 0.0 {about['soft']}", skin, "lens 85.0 1.05 2.0", f"bodylens {BODY_LENS}",
        "light " + " ".join("%.4f" % x for x in (*key["dir"], *color)) + f" {lux:.0f} 1"]) + "\n")
    if (source / "thumb.png").exists():
        thumb(cv2.imread(str(source / "thumb.png")), place)
    # ---- the pictures
    for name in ("props", "floor"):
        a = np.load(source / f"{name}.npy").astype(np.float32)
        if name == "floor":
            a[..., 3] = cv2.bilateralFilter(cv2.medianBlur(a[..., 3], 5), 7, .25, 3)
        jobs.append(pool.submit(ktx2, filled(a), OUT / f"{place}_{name}.ktx2", work))
        if shines:
            jobs.append(pool.submit(surface, np.load(source / f"{name}_surface.npy"), place, name, work))
    pieces = [line.split() for line in (source / "parts.txt").read_text().splitlines()]
    blob, at, meshes, lines = (source / "mesh.bin").read_bytes(), 0, [], []
    for picture, kind, nv, ni in pieces:
        v = np.frombuffer(blob, np.float32, int(nv) * 5, at).reshape(-1, 5)
        i = np.frombuffer(blob, np.uint32, int(ni), at + v.nbytes)
        at += v.nbytes + i.nbytes
        meshes.append((picture, kind, v, i))
    if (source / "dome.hdr").exists():
        d = cv2.imread(str(source / "dome.hdr"), -1)[..., ::-1] * gain
        if "lift" in about:
            light = np.maximum(d @ np.array([.2126, .7152, .0722], np.float32), 1e-4)
            d = d * np.minimum(light ** (about["lift"] - 1), 4)[..., None]
        jobs.append(pool.submit(ktx2, np.dstack([d, np.zeros(d.shape[:2])]).astype(np.float32), OUT / f"{place}_dome.ktx2", work))
        meshes.append(("dome", "solid", *dome(-1.5 if place == "iskele" else None)))
    # ---- the mesh: all the pieces' vertices (24 + 4 bytes each), then all the triangles
    first, start, vs, ins = 0, 0, [], []
    for picture, kind, v, i in (m for m in meshes if len(m[3])):
        raw = np.zeros(len(v), np.dtype([("p", "<f4", 5), ("q", "<i2", 4)]))
        raw["p"], raw["q"] = v, frames(v, i)
        vs.append(raw.tobytes())
        ins.append((i + first).astype(np.uint32).tobytes())
        lines.append(f"piece {picture} {kind} {start} {len(i)}")
        first, start = first + len(v), start + len(i)
    (OUT / f"{place}_mesh.bin").write_bytes(b"".join(vs + ins))
    if shines:                                                # the key light's strength in the pictures' own measure, and the walls
        linear = [c / 12.92 if c <= .04045 else ((c + .055) / 1.055) ** 2.4 for c in key["color"]]
        lines.append("shine " + " ".join("%.5g" % (c * key["e"] * gain) for c in linear) + "".join(" %g" % v for v in about.get("box", ())))
        lines += lamps(source, gain)
    old = OUT / f"{place}.place"                              # the light on him was worked out by itself (--probes): kept
    lines += [line for line in old.read_text().splitlines() if line.split()[0] in ("probes", "keyseen", "keyat")] if old.exists() else []
    (OUT / f"{place}.place").write_text("\n".join([f"range {RANGE}", f"light {about['size']}", made, "room " + " ".join("%g" % x for x in about["room"]), f"mesh {first} {start}", *lines]) + "\n")
    for job in jobs:
        job.result()
    print(place, f"{first} vertices, {start // 3} triangles,", " ".join(f"{p.name} {p.stat().st_size / 1e6:.1f}" for p in sorted(OUT.glob(f"{place}*"))), flush=True)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("places", nargs="*", default=[])
    ap.add_argument("--from", dest="source", type=Path)
    ap.add_argument("--keep", type=Path)
    ap.add_argument("--probes", action="store_true", help="only the light on him wherever he stands, for places made before (under a minute each)")
    ap.add_argument("--mirror", action="store_true", help="only the room as wet ground shows it, for a place whose raw files were kept (--keep)")
    ap.add_argument("--lamps", action="store_true", help="only the lamps whose shine is worked out by itself, likewise")
    ap.add_argument("--quality", type=float, default=1)
    a = ap.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    photograph_thumbs()
    for place in a.places or PLACES:
        if place not in PLACES:
            sys.exit(f"unknown place {place}: {', '.join(PLACES)}")
        with tempfile.TemporaryDirectory() as t:
            source = a.source / place if a.source else (a.keep or Path(t)) / place
            if a.probes:
                if not a.source:
                    source = source.resolve()
                    source.mkdir(parents=True, exist_ok=True)
                    q = subprocess.run([BLENDER, "-b", "--factory-startup", "--disable-autoexec", "-P", str(ROOT / "tools/places.py"), "--", place, str(source), "1", "probes"],
                                       capture_output=True, text=True)
                    if not (source / "probes.npz").exists():
                        sys.exit(q.stdout[-3000:] + q.stderr[-3000:])
                probes(place, source)
                continue
            if a.mirror or a.lamps:
                source, only = source.resolve(), "mirror" if a.mirror else "lamps"
                if not a.source:
                    q = subprocess.run([BLENDER, "-b", "--factory-startup", "--disable-autoexec", "-P", str(ROOT / "tools/places.py"), "--", place, str(source), "1", only],
                                       capture_output=True, text=True)
                    if f"DONE {only}" not in q.stdout:
                        sys.exit(q.stdout[-3000:] + q.stderr[-3000:])
                gain = 2 ** json.loads((source / "key.json").read_text())["exposure"]
                if a.mirror:
                    mirror(place, source, Path(t), gain)
                else:
                    about = OUT / f"{place}.place"
                    lines = [line for line in about.read_text().splitlines() if line.split()[0] != "lamp"] + lamps(source, gain)
                    about.write_text("\n".join(lines) + "\n")
                    print(place, "lamps:", len(lamps(source, gain)))
                continue
            if not a.source:
                q = subprocess.run([BLENDER, "-b", "--factory-startup", "--disable-autoexec", "-P", str(ROOT / "tools/places.py"), "--", place, str(source), str(a.quality)],
                                   capture_output=True, text=True)
                if not (source / "parts.txt").exists() or "BAKE" in q.stdout and "DONE" not in q.stdout:
                    sys.exit(q.stdout[-3000:] + q.stderr[-3000:])
            make(place, source, Path(t))


if __name__ == "__main__":
    main()
