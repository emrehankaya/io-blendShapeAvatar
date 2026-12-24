"""One head of hair from two models of the same video (README, "Saç: iki modelden").

    join_hair.py <avatar folder> <object capture folder> --name scan --crown <other avatar folder> --crown-name tepe [--debug folder]

A person who films themselves shows the top of the head by bending it, and then short hair that stands up at the front
falls the other way. Object Capture takes the head for one stiff thing: from the whole video it makes the forehead's hair a
lump, from the part with the head upright the front and the sides come out well and the top of the head is missing. So
the hair is made twice (tools/hair_from_capture.py, both laid on the same avatar): `--name` from the upright part, kept as
it is, and `--crown` from the whole video, of which only what the first lacks is taken.

What the first lacks is filled by one more piece, a cap. It is worked out on a disc: the directions from the middle of the
head, flattened about the crown (the middle of the disc is where the hair grows from, its rim towards the neck), so that
it has no seam and the hair runs outwards everywhere. There every mesh is a height over the skull and a colour:

  - where the whole video's model has hair: its height and its colour, brought to the first model's where both are;
  - the back of the head, which no frame shows: the sides' hair, turned about the crown to the back (its relief and its
    strands; the height and the tone run smoothly from one side to the other), down to the hairline the sides have;
  - under the first model's edge the cap goes on for a centimetre, a little lower, and the first model's edge is faded
    over it, so that there is no step and no gap.

Also here: the wall behind the person, which had got into the texture at the hair's edge (pale grey, between the hairs), is
taken out; and the skin under the cap is given the hair's colour, so that nothing pale shows through.

Only for short hair: its back is taken to end at the nape. Hair that hangs lower is refused (exit 3) before anything is
changed.

Writes hair_crown.u8 and .rgba into the avatar, and both pieces' `scan` lines into the avatar's job and the capture's
lay.json (which tools/mac_make_avatar.py adopt reads).
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import cv2
import numpy as np
from PIL import Image
from scipy.ndimage import binary_fill_holes, distance_transform_edt, gaussian_filter
from scipy.spatial import cKDTree

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tools"))
STATIC = ROOT / "assets/core/render_ict"

SIDE = 1024                         # the disc, pixels
REACH = np.radians(145.0)           # from the crown to the disc's rim
BACK = np.radians(28.0)             # the crown: so far behind straight up
WALL = 140.0                        # paler than hair shines: a wall (lightness, 0 to 255)


def read_piece(folder: Path, name: str, line: str | None):
    """positions, normals, uv (counting down the picture), anchors, triangles, picture"""
    data, pix = (folder / f"hair_{name}.u8").read_bytes(), np.fromfile(folder / f"hair_{name}.rgba", np.uint8)
    n, m = [int(x) for x in line.split()[2:4]]
    a = np.frombuffer(data, np.float32)
    side = int(round((len(pix) / 4) ** 0.5))
    return (a[:3 * n].reshape(n, 3).astype(np.float64), a[3 * n:6 * n].reshape(n, 3), a[6 * n:8 * n].reshape(n, 2).astype(np.float64),
            np.frombuffer(data, np.int32, n, 32 * n), np.frombuffer(data, np.uint32, m, 36 * n).reshape(-1, 3).astype(np.int64), pix.reshape(side, side, 4).copy())


class Disc:
    def __init__(self, centre: np.ndarray):
        self.c = centre
        up = np.array([0.0, np.cos(BACK), -np.sin(BACK)])
        right = np.array([1.0, 0.0, 0.0])
        self.axes = np.stack([right, np.cross(up, right), up])            # x: the avatar's left, y: towards the back, z: the crown
        y, x = np.mgrid[0:SIDE, 0:SIDE]
        x, y = (x + 0.5) / SIDE * 2 - 1, (y + 0.5) / SIDE * 2 - 1
        self.rho = np.hypot(x, y)                                         # 1 at the rim
        a = self.rho * REACH
        self.phi = np.arctan2(x, y)                                       # 0 at the back, + towards the avatar's left
        if self.axes[1, 2] > 0:
            raise AssertionError("the disc's y must point to the back")
        self.dirs = np.stack([np.sin(a) * np.sin(self.phi), np.sin(a) * np.cos(self.phi), np.cos(a)], -1) @ self.axes

    def at(self, p: np.ndarray):
        """points -> the disc's pixels (x, y) and their distance from the centre"""
        d = (p - self.c) @ self.axes.T
        r = np.linalg.norm(d, axis=-1)
        a = np.arccos(np.clip(d[..., 2] / np.maximum(r, 1e-9), -1, 1)) / REACH
        f = np.arctan2(d[..., 0], d[..., 1])
        return (a * np.sin(f) + 1) / 2 * SIDE - 0.5, (a * np.cos(f) + 1) / 2 * SIDE - 0.5, r

    def flat(self, p: np.ndarray, tris: np.ndarray, uv: np.ndarray | None = None, picture: np.ndarray | None = None, solid: float = 0.5):
        """A mesh on the disc: how far its outermost surface is from the centre (nan: nothing there), and its colour."""
        edge = np.linalg.norm(p[tris] - p[tris][:, [1, 2, 0]], axis=2).max(1)
        height, colour = np.full(SIDE * SIDE, -np.inf), np.zeros((SIDE * SIDE, 3))
        step = 0.11 * REACH / (SIDE / 2) * 0.6
        for k in np.unique(np.minimum(np.ceil(edge / step), 60)).astype(int):
            t = tris[np.minimum(np.ceil(edge / step), 60) == k]
            i, j = np.meshgrid(np.arange(k + 1), np.arange(k + 1), indexing="ij")
            keep = i + j <= k
            w = np.stack([i[keep], j[keep], k - i[keep] - j[keep]], 1) / k
            for a in range(0, len(t), max(1, 3_000_000 // len(w))):
                s = t[a:a + max(1, 3_000_000 // len(w))]
                q = np.einsum("wk,tkd->twd", w, p[s]).reshape(-1, 3)
                x, y, r = self.at(q)
                ok = (x >= 0) & (y >= 0) & (x < SIDE - 0.5) & (y < SIDE - 0.5)
                if uv is not None:
                    u = np.einsum("wk,tkd->twd", w, uv[s]).reshape(-1, 2)
                    side = picture.shape[0]
                    c = picture[np.clip((u[:, 1] * side).astype(int), 0, side - 1), np.clip((u[:, 0] * side).astype(int), 0, side - 1)]
                    ok &= c[:, 3] > solid * 255
                cell = (np.round(y[ok]).astype(int) * SIDE + np.round(x[ok]).astype(int))
                order = np.argsort(r[ok], kind="stable")
                cell, far = cell[order], r[ok][order]
                better = far > height[cell]
                cell, far = cell[better], far[better]
                height[cell] = far                                        # ascending: the furthest of a cell is written last
                if uv is not None:
                    colour[cell] = c[ok][order][better][:, :3]
        h = np.where(np.isfinite(height), height, np.nan).reshape(SIDE, SIDE)
        return h, colour.reshape(SIDE, SIDE, 3)


def close_dots(h: np.ndarray, c: np.ndarray | None, reach: int = 3):
    """Single pixels that no sample fell on take their neighbour's."""
    have = np.isfinite(h)
    solid = cv2.morphologyEx(have.astype(np.uint8), cv2.MORPH_CLOSE, np.ones((2 * reach + 1,) * 2, np.uint8)) > 0
    _, (iy, ix) = distance_transform_edt(~have, return_indices=True)
    return np.where(solid, h[iy, ix], np.nan), None if c is None else c[iy, ix]


def spread(values: np.ndarray, known: np.ndarray, where: np.ndarray) -> np.ndarray:
    """Smoothly into `where` from the known pixels (harmonic, coarse to fine)."""
    v = values.astype(np.float64)
    flat = v.ndim == 2
    v = v[..., None] if flat else v
    size = SIDE
    levels = []
    k = known.astype(np.float64)
    vv = np.where(known[..., None], v, 0)
    while size > 8:
        levels.append((vv, k))
        size //= 2
        ks = cv2.resize(k, (size, size), interpolation=cv2.INTER_AREA)
        vs = cv2.resize(vv * k[..., None], (size, size), interpolation=cv2.INTER_AREA).reshape(size, size, -1)
        vv, k = np.where(ks[..., None] > 1e-6, vs / np.maximum(ks, 1e-6)[..., None], 0), (ks > 1e-6).astype(np.float64)
    mean = (vv * k[..., None]).sum((0, 1)) / max(k.sum(), 1)
    out = np.where(k[..., None] > 0, vv, mean)
    for vv, k in reversed(levels):
        n = vv.shape[0]
        out = cv2.resize(out, (n, n), interpolation=cv2.INTER_LINEAR).reshape(n, n, -1)
        out = np.where(k[..., None] > 0, vv, out)
        for _ in range(60 if n <= 256 else 25):
            out = np.where(k[..., None] > 0, vv, cv2.blur(out, (3, 3)).reshape(n, n, -1))
    out = np.where((known | ~where)[..., None], v, out)
    return out[..., 0] if flat else out


def soft(mask: np.ndarray, pixels: float) -> np.ndarray:
    """0 at the mask's edge, 1 so many pixels inside."""
    x = np.clip(distance_transform_edt(mask) / pixels, 0, 1)
    return x * x * (3 - 2 * x)


def wall_light(brightness: np.ndarray, picture: np.ndarray) -> float:
    """Whether the wall behind it shines through the hair (1) or not (0), from the brightness of the thick hair at the front
    and the hair's texture. Either sign will do.

    Light that comes through lies over everything: the gaps between the strands are pale too, and the darkest twentieth is half
    as bright as the middle. And it has the wall's colour, none: the brightest fifth of the texture is grey, where hair that
    shines is brown. Without either, what is pale is the hair's own shine. (Told before by how much brighter
    the front is than the darkest hair of the whole head. That held while the back was never filmed; with the nape in the model,
    nearly black in its own shade, all hair counted as pale, and glossy hair lost its strands and two thirds of its light.)"""
    if len(brightness) < 500:
        return 1.0
    low, middle = np.percentile(brightness, [5, 50])
    lab = cv2.cvtColor(picture[..., :3], cv2.COLOR_RGB2LAB).astype(np.float64)[picture[..., 3] > 200]
    bright = lab[lab[:, 0] > np.percentile(lab[:, 0], 80)]
    colour = float(np.median(np.hypot(bright[:, 1] - 128, bright[:, 2] - 128))) if len(bright) else 0.0
    return float(max(np.clip((low / max(middle, 1.0) - 0.15) / 0.25, 0, 1), np.clip((9.0 - colour) / 1.5, 0, 1)))


def clean_edge(picture: np.ndarray, wall: float = 1.0) -> tuple[np.ndarray, int]:
    """The wall taken out of a hair texture: pale, colourless texels are no hair and no skin. wall: wall_light's; without that
    light only what is as pale as a wall itself goes (WALL), and grey glints stay as they are."""
    lab = cv2.cvtColor(picture[..., :3], cv2.COLOR_RGB2LAB).astype(np.float64)
    there = picture[..., 3] > 127
    dark = np.median(lab[there & (lab[..., 0] < np.median(lab[there][:, 0]))], axis=0)
    chroma = np.hypot(lab[..., 1] - 128, lab[..., 2] - 128)
    start = dark[0] + 45
    start += (1 - wall) * max(WALL - start, 0.0)
    pale = np.clip((lab[..., 0] - start) / 35, 0, 1) * np.clip((16 - chroma) / 6, 0, 1)
    pale = np.maximum(pale, cv2.GaussianBlur(pale, (0, 0), 1.5))
    out = picture.copy()
    good = there & (pale < 0.05)
    _, (iy, ix) = distance_transform_edt(~good, return_indices=True)
    near = picture[iy, ix, :3].astype(np.float64)
    w = np.clip(pale * 1.5, 0, 1)[..., None]
    out[..., :3] = np.clip(out[..., :3] * (1 - w) + near * w, 0, 255).astype(np.uint8)
    out[..., 3] = (out[..., 3] * (1 - np.clip(pale, 0, 1))).astype(np.uint8)
    # What is left of it between the hairs: greyish texels take the hair's own hue, and part of their paleness back.
    lab2 = cv2.cvtColor(out[..., :3], cv2.COLOR_RGB2LAB).astype(np.float64)
    strong = there & (chroma > 8) & (lab[..., 0] < dark[0] + 40)
    hue = np.median(lab[strong], axis=0) if strong.sum() > 1000 else dark
    w = np.clip((10 - chroma) / 5, 0, 1) * np.clip((lab2[..., 0] - dark[0] - 4) / 14, 0, 1) * wall
    lab2[..., 1:] += (hue[1:] - lab2[..., 1:]) * (w * 0.8)[..., None]
    lab2[..., 0] -= (lab2[..., 0] - dark[0]) * w * 0.4
    out[..., :3] = cv2.cvtColor(np.clip(lab2, 0, 255).astype(np.uint8), cv2.COLOR_LAB2RGB)
    return out, int((there & (pale > 0.5)).sum())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("avatar", type=Path)
    ap.add_argument("capture", type=Path)
    ap.add_argument("--name", default="scan")
    ap.add_argument("--crown", type=Path, required=True)
    ap.add_argument("--crown-capture", type=Path, required=True)
    ap.add_argument("--crown-name", default="tepe")
    ap.add_argument("--debug", type=Path)
    args = ap.parse_args()
    from hair_from_capture import job_parts, normals_of, tie_to_head
    from avatarproto.render import DrawItem, render

    lay = json.loads((args.capture / "lay.json").read_text())
    front_line = lay["hair_line"].splitlines()[0]
    crown_line = json.loads((args.crown_capture / "lay.json").read_text())["hair_line"].splitlines()[0]
    fp, fn, fuv, fa, ft, fpic = read_piece(args.avatar, args.name, front_line)
    cp, _, cuv, _, ct, cpic = read_piece(args.crown, args.crown_name, crown_line)
    keep = args.avatar / f"hair_{args.name}_own.rgba"                     # as hair_from_capture.py wrote it: this can be run again
    if keep.exists():
        fpic = np.fromfile(keep, np.uint8).reshape(fpic.shape).copy()
    as_made = fpic.copy()

    head = np.fromfile(args.avatar / "positions.f32", "<f4").reshape(-1, 3).astype(np.float64)
    index = np.fromfile(STATIC / "indices.u32", "<u4").astype(np.int64)
    uv = np.fromfile(STATIC / "uvs.f32", "<f4").reshape(-1, 2).astype(np.float64)
    parts = job_parts(args.avatar)
    skin = {k: index[int(parts[k][3]):int(parts[k][3]) + int(parts[k][4])].reshape(-1, 3) for k in ("M_Face", "M_BackHead")}
    all_skin = np.concatenate(list(skin.values()))

    centre = np.array([0.0, 0.020, -0.060])                                # between the ears, a little above the eyes
    disc = Disc(centre)
    mm = 0.11 * REACH / (SIDE / 2) * 1000                                  # a pixel, millimetres on the hair
    px = lambda millimetres: millimetres / mm

    skull, _ = close_dots(*disc.flat(head, all_skin))
    before, before_c = close_dots(*disc.flat(fp, ft, fuv, fpic))
    standing = np.isfinite(before) & (before - np.nan_to_num(skull, nan=np.inf) > 0.0075) & (np.abs(np.degrees(disc.phi)) > 100)
    wall = wall_light(before_c[standing].mean(-1), fpic)
    print("the wall's light in the thick hair at the front: %.2f of 1" % wall)
    fpic, taken = clean_edge(fpic, wall)
    print(f"the wall taken out of the front hair's texture: {taken} texels")
    front, front_c = close_dots(*disc.flat(fp, ft, fuv, fpic))
    front_any, _ = close_dots(*disc.flat(fp, ft, fuv, np.dstack([fpic[..., :3], np.full(fpic.shape[:2], 255, np.uint8)])))
    crown, crown_c = close_dots(*disc.flat(cp, ct, cuv, cpic, 0.85))
    skull = spread(np.nan_to_num(skull), np.isfinite(skull), ~np.isfinite(skull))
    F, C = np.isfinite(front), np.isfinite(crown)
    bare = cv2.dilate((~F).astype(np.uint8), np.ones((5, 5), np.uint8)) > 0          # no front hair is drawn here, or only its ragged edge
    # A hole in either is a hole in the model only when it is large; small ones are between the hairs.
    for m, h in ((F, front), (C, crown)):
        small = cv2.morphologyEx(m.astype(np.uint8), cv2.MORPH_CLOSE, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (int(px(8)) | 1,) * 2)) > 0
        m |= small
    front = spread(np.nan_to_num(front), np.isfinite(front), F)
    front_c = spread(front_c, F & (front_c.sum(-1) > 0), F)
    crown = spread(np.nan_to_num(crown), np.isfinite(crown), C)
    crown_c = spread(crown_c, C & (crown_c.sum(-1) > 0), C)
    # The outermost centimetre of the whole video's model is its frayed rim.
    C &= distance_transform_edt(C) > px(7)
    # Where the frames hardly saw a model's surface it has no strands, only a flat smear of colour: behind, that is as good as
    # not seen.
    marks = []
    for m, c in ((F, front_c), (C, crown_c)):
        light = np.log(c.mean(-1) + 4)
        w = np.maximum(gaussian_filter(m.astype(float), px(2.5)), 1e-3)
        low = gaussian_filter(np.where(m, light, 0), px(2.5)) / w
        detail = np.sqrt(np.maximum(gaussian_filter(np.where(m, (light - low) ** 2, 0), px(4)) / np.maximum(gaussian_filter(m.astype(float), px(4)), 1e-3), 0))
        marks.append(detail)
        # (Nearly black it is hair in its own shade, the nape's: no strands show there on the person either.)
        flat = m & (detail < 0.055) & (low > np.log(12 + 4)) & (np.abs(np.degrees(disc.phi)) < 105)
        flat = cv2.morphologyEx(flat.astype(np.uint8), cv2.MORPH_OPEN, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (int(px(7)) | 1,) * 2)) > 0
        flat = cv2.dilate(flat.astype(np.uint8), np.ones((int(px(6)) | 1,) * 2, np.uint8)) > 0
        m &= ~flat
        m &= cv2.morphologyEx(m.astype(np.uint8), cv2.MORPH_OPEN, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (int(px(6)) | 1,) * 2)) > 0

    # The top of the head as well, towards the forehead, where the first model has such a smear and the whole video's has strands:
    # with the head held upright no frame looks down on it. (It was there before, hidden while all pale hair was darkened.)
    smear = F & C & (marks[0] < 0.14) & (marks[1] > 1.5 * marks[0]) & (front_c.mean(-1) > 12)
    smear = cv2.morphologyEx(smear.astype(np.uint8), cv2.MORPH_OPEN, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (int(px(5)) | 1,) * 2)) > 0
    smear = cv2.dilate(smear.astype(np.uint8), cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * int(px(6)) + 1,) * 2)) > 0
    print("a smear on the first model's top, taken from the whole video's: %.0f cm2" % ((F & smear & C).sum() * mm * mm / 100))
    F &= ~(smear & C)

    # ---- the whole domain of the cap: from the crown down to the sides' hairline --------------------------------------
    # Seen from the crown, how far down each side's hair reaches (either model), on the side sectors; at the back the line
    # between the two.
    phi, rho = disc.phi, disc.rho
    hair = F | C
    sectors = np.linspace(-np.pi, np.pi, 181)
    down = np.full(180, np.nan)
    for k in range(180):
        s = hair & (phi >= sectors[k]) & (phi < sectors[k + 1])
        if s.sum() > 50:
            down[k] = np.percentile(rho[s], 99.5)
    mid = 0.5 * (sectors[:-1] + sectors[1:])
    sides = (np.abs(np.degrees(mid)) > 55) & (np.abs(np.degrees(mid)) < 100) & np.isfinite(down)
    nape_l, nape_r = np.median(down[sides & (mid > 0)]), np.median(down[sides & (mid < 0)])
    nape_l = nape_r = max(nape_l, nape_r)                                       # one side may be badly seen; a haircut is even
    print("the hair's lower edge from the crown: left %.0f, right %.0f degrees" % tuple(np.degrees(REACH) * np.array([nape_l, nape_r])))
    # At the back the hair grows further down than above the ears: to the height of the ears' lobes.
    lobe = head[np.unique(all_skin)]
    lobe = lobe[(np.abs(lobe[:, 0]) > 0.072) & (lobe[:, 1] > -0.085) & (lobe[:, 2] > -0.11)][:, 1]
    nape_height = float(np.percentile(lobe, 2)) if len(lobe) else -0.045
    lowest = min(np.percentile(fp[:, 1], 2), np.percentile(cp[:, 1], 2))
    print("the hair comes down to %.0f mm under the ears' lobes" % (1000 * (nape_height - lowest)))
    if lowest < nape_height - 0.035:
        print("the hair is too long for this: its back is not a short haircut's")
        sys.exit(3)
    if not keep.exists():
        as_made.tofile(keep)
    skull_p = centre + disc.dirs * skull[..., None]
    back = np.abs(np.degrees(phi)) < 75
    nape = np.clip((skull_p[..., 1] - (nape_height - 0.008)) / 0.040, 0, 1)          # 0 under the hairline, 1 above its fade
    nape = nape * nape * (3 - 2 * nape)
    # How far down the hair goes, by direction: to the nape at the back, above the ears at the sides.
    d = np.abs(np.degrees(phi))
    ear_line = np.where(phi > 0, nape_l, nape_r) * 0.93
    turn = np.clip((d - 74) / 14, 0, 1)
    side_line = np.clip((ear_line - rho) / 0.05, 0, 1)
    nape = nape * (1 - turn) + nape * side_line * turn
    unseen = ((d < 100) | (rho * np.degrees(REACH) < 40)) & ~hair & (nape > 0) & (rho < 0.97)
    whole = binary_fill_holes(cv2.morphologyEx((hair | unseen).astype(np.uint8), cv2.MORPH_CLOSE, np.ones((int(px(6)) | 1,) * 2, np.uint8)) > 0)
    unseen |= whole & ~hair & (rho * np.degrees(REACH) < 75)                         # holes between the two models
    unseen |= binary_fill_holes(hair | unseen) & ~hair & (rho * np.degrees(REACH) < 100)
    nape = np.where(rho * np.degrees(REACH) < 60, 1.0, nape)
    print("of the cap's area %.0f cm2 from the whole video, %.0f cm2 never seen" % ((C & ~F).sum() * mm * mm / 100, unseen.sum() * mm * mm / 100))

    # ---- heights over the skull -----------------------------------------------------------------------------------------
    tf, tc = front - skull, crown - skull
    both = F & C
    if both.sum() > 500:
        step = gaussian_filter(np.where(both, tf - tc, 0), px(8)) / np.maximum(gaussian_filter(both.astype(float), px(8)), 1e-3)
        step = np.clip(spread(step, both, C & ~both), -0.012, 0.012)
        print("the front model stands %.1f mm further out than the whole video's where both are (median)" % (1000 * np.median((tf - tc)[both])))
        tc = tc + step
        ratio = lambda a: np.stack([gaussian_filter(np.where(both, a[..., k], 0), px(10)) for k in range(3)], -1)
        gain = np.clip((ratio(front_c) + 1) / (ratio(crown_c) + 1), 0.5, 2.0)
        gain = spread(gain, both, C & ~both)
        crown_c = np.clip(crown_c * gain, 0, 255)
        # Next to the front model the height is bridged, not the whole video's: the hair over the forehead lies otherwise in
        # it (it has fallen forwards, a lump). Its relief and colour stay.
        ahead = F & (np.abs(np.degrees(phi)) > 110)
        bridge = C & ~F & ((distance_transform_edt(~F) < px(8)) | ((distance_transform_edt(~ahead) < px(38)) if ahead.any() else False))
        low = gaussian_filter(np.where(C, tc, 0), px(9)) / np.maximum(gaussian_filter(C.astype(float), px(9)), 1e-3)
        rest = np.where(F, tf, tc)
        base = spread(np.where(F, gaussian_filter(np.where(F, tf, 0), px(5)) / np.maximum(gaussian_filter(F.astype(float), px(5)), 1e-3), low),
                      (F | C) & ~bridge, bridge)
        rest = np.where(bridge, base + np.clip(tc - low, -0.0025, 0.0025), rest)
        tc = np.where(C, rest, tc)
    known = F | C
    t = np.where(F, tf, np.where(C, tc, 0))
    colour = np.where(F[..., None], front_c, crown_c)
    # ---- the back, which no frame shows ----------------------------------------------------------------------------------
    # Its height runs smoothly from what is known round it down to nothing at the nape. Its tone is the sides', by how far down
    # from the crown to the hairline a place is (dark and long above, the short fade below), and meets what is known round it.
    # Its strands are drawn: they run from the crown to the nape, as unequal as the sides' own (the same spread of light and
    # dark). Patches copied from the sides were tried first: their edges showed.
    low_edge = (nape < 0.04) & ~known
    T = np.where(known, t, spread(np.where(known, gaussian_filter(np.where(known, t, 0), px(4)) / np.maximum(gaussian_filter(known.astype(float), px(4)), 1e-3), 0.0012),
                                  known | low_edge, unseen))
    seen_side = F & (np.abs(d - 85) < 25) & (distance_transform_edt(F) > px(4))
    shown = np.where(phi > 0, nape_l, nape_r)
    level = np.clip(rho / shown, 0, 1.2)
    rungs = np.linspace(0.35, 1.0, 14)
    tone = np.array([np.median(colour[seen_side & (np.abs(level - q) < 0.04)], axis=0) if (seen_side & (np.abs(level - q) < 0.04)).sum() > 200 else [np.nan] * 3 for q in rungs])
    ok = np.isfinite(tone[:, 0])
    tone = np.stack([np.interp(rungs, rungs[ok], tone[ok, k]) for k in range(3)], 1)
    tone = gaussian_filter(tone, (2.0, 0), mode="nearest")
    nape_rho = np.array([rho[(np.abs(np.degrees(phi) - at) < 2) & (nape > 0.3)].max() for at in range(-90, 91, 3)])
    here = np.clip(rho / np.interp(np.degrees(phi), np.arange(-90, 91, 3), gaussian_filter(nape_rho, 2)), 0, 1)
    made = np.stack([np.interp(here, rungs, tone[:, k]) for k in range(3)], -1)
    ring = known & (cv2.dilate(unseen.astype(np.uint8), np.ones((int(px(12)) * 2 + 1,) * 2, np.uint8)) > 0)
    mean = lambda a: gaussian_filter(np.where(known, a, 0), px(5)) / np.maximum(gaussian_filter(known.astype(float), px(5)), 1e-3)
    off = np.stack([np.where(ring, np.log((mean(colour[..., k]) + 4) / (made[..., k] + 4)), 0) for k in range(3)], -1)
    off = np.clip(spread(off, ring | low_edge, unseen), -0.8, 0.8) * np.exp(-distance_transform_edt(~known) / px(30))[..., None]
    rng = np.random.default_rng(5)
    noise = gaussian_filter(rng.standard_normal((SIDE, SIDE)), 0.7)
    wave = gaussian_filter(rng.standard_normal((SIDE, SIDE)), px(9))
    way = phi + 0.34 * wave / wave.std()
    y, x = np.mgrid[0:SIDE, 0:SIDE].astype(np.float32)
    run, reach = np.zeros((SIDE, SIDE)), int(px(3))
    for k in range(-reach, reach + 1):                                    # the noise drawn out along the strands
        run += cv2.remap(noise.astype(np.float32), (x + k * np.sin(way)).astype(np.float32), (y + k * np.cos(way)).astype(np.float32), cv2.INTER_LINEAR, borderMode=cv2.BORDER_REFLECT)
    locks = gaussian_filter(run, px(1.6))
    run = run / run.std() * 0.9 + locks / locks.std() * 0.35
    spread_of = float(np.std(np.log((colour[..., 1] + 4) / (mean(colour[..., 1]) + 4))[seen_side]))
    print("the sides' strands: light and dark by %.2f (log)" % spread_of)
    K = np.where(known[..., None], colour, np.clip((made + 4) * np.exp(off + np.clip(spread_of, 0.1, 0.35) * run[..., None]) - 4, 0, 255))
    # Thick hair, the seen too: standing hair is filmed against the wall, which shines through it, and from many sides, which
    # rubs its strands out. It came out as a pale brown felt. Its brightness is drawn together towards the hair's dark, and the
    # strands are drawn into it.
    grey = colour.mean(-1)
    deep = float(np.percentile(grey[known & (t > 0.008)], 20)) if (known & (t > 0.008)).sum() > 1000 else float(np.percentile(grey[known], 10))
    thick = np.clip((gaussian_filter(np.where(known | unseen, T, 0), 3) - 0.0035) / 0.005, 0, 1)

    # As far as the wall did get in: the front hair's middle brightness against the hair's dark. Hair that lies flat was filmed
    # against the head, and keeps its own light and dark and its own strands, with only a hint drawn over them.
    front_thick = F & (thick > 0.7) & (np.abs(np.degrees(phi)) > 100)
    middle = float(np.median(grey[front_thick])) if front_thick.sum() > 500 else deep
    haze = wall * float(np.clip((middle / max(deep, 1.0) - 1.15) / 0.45, 0, 1))
    hint = 0.09 * (0.3 + 0.7 * wall)
    print("the front hair's middle brightness %.0f against the dark %.0f: the wall in it %.2f of 1" % (middle, deep, haze))

    def darker(c: np.ndarray, how: np.ndarray, strand: np.ndarray) -> np.ndarray:
        light = np.maximum(c.mean(-1), 1.0)
        want = np.where(light > deep, deep + (light - deep) * (1 - 0.6 * haze * how), light) * np.exp((hint + 0.09 * haze) * how * strand)
        return np.clip(c * (want / light)[..., None], 0, 255)
    K = np.where(known[..., None], darker(K, thick, run), K)
    print("thick hair's dark: %.0f of 255" % deep)
    T = np.where(known, T, T + 0.0004 * np.clip(locks / locks.std(), -2, 2) * np.clip(T / 0.004, 0, 1))
    T = np.where(unseen, np.maximum(T, 0.0008), T)

    # ---- the cap ------------------------------------------------------------------------------------------------------------
    under = F & (distance_transform_edt(F) < px(14)) & (cv2.dilate(((C | unseen) & ~F).astype(np.uint8), np.ones((int(px(14)) * 2 + 1,) * 2, np.uint8)) > 0)
    cover = (C & ~F) | unseen | under | (cv2.dilate((F & bare).astype(np.uint8), np.ones((9, 9), np.uint8)) > 0) & (T > 0.004) & (d > 100)
    cover = cv2.morphologyEx(cover.astype(np.uint8), cv2.MORPH_OPEN, np.ones((5, 5), np.uint8)) > 0
    edge_in = distance_transform_edt(F)
    sink = np.where(F, np.clip(edge_in / px(8), 0, 1) * 0.0016, 0)                # below the front model, deeper further in
    T = np.maximum(T - sink, 0.0006)
    # Round the ears hair is short: what stands further off the head the nearer it is to the hairline is the model's frayed
    # rim, not hair.
    most = np.where((d > 45) & (d < 118), 0.0025 + np.maximum(ear_line + 0.02 - rho, 0) * REACH * 0.11 * 0.25, 1.0)
    T = np.minimum(T, most)
    # Its own edge fades: under the front model, down at the nape, and over the skin beside the ears.
    alpha = soft(cover, px(5)) * np.where(unseen | ~back, 1.0, 1.0)
    alpha = np.where(unseen, np.minimum(alpha, nape), alpha)
    inner_hole = soft(cover | F, px(5))
    alpha = np.maximum(alpha, np.where(cover & (~F | bare), np.minimum(inner_hole, np.where(unseen, nape, 1.0)), 0))
    T = gaussian_filter(np.where(cover, T, 0), 1.2) / np.maximum(gaussian_filter(cover.astype(float), 1.2), 1e-3)

    # The mesh: the disc's grid, every fourth pixel.
    g = 4
    gy, gx = np.mgrid[g // 2:SIDE:g, g // 2:SIDE:g]
    on = alpha[gy, gx] > 0.01
    on = cv2.dilate(on.astype(np.uint8), np.ones((3, 3), np.uint8)) > 0
    number = np.full(on.shape, -1)
    number[on] = np.arange(on.sum())
    P = (centre + disc.dirs[gy, gx] * (skull + T)[gy, gx][..., None])[on]
    UV = np.stack([(gx[on] + 0.5) / SIDE, (gy[on] + 0.5) / SIDE], 1)
    a, b, c_, d = number[:-1, :-1], number[:-1, 1:], number[1:, :-1], number[1:, 1:]
    quad = (a >= 0) & (b >= 0) & (c_ >= 0) & (d >= 0)
    tris = np.concatenate([np.stack([a, b, d], -1)[quad], np.stack([a, d, c_], -1)[quad]])
    long = np.max(np.linalg.norm(P[tris] - P[tris][:, [1, 2, 0]], axis=2), axis=1) > 0.009        # a direction that meets the shoulders
    tris = tris[~long]
    out_way = np.einsum("ij,ij->i", np.cross(P[tris[:, 1]] - P[tris[:, 0]], P[tris[:, 2]] - P[tris[:, 0]]), P[tris[:, 0]] - centre)
    if np.median(out_way) < 0:
        tris = tris[:, ::-1]
    N = normals_of(P, tris)
    picture = np.dstack([np.clip(spread(K, known | unseen, ~(known | unseen)), 0, 255), np.clip(alpha, 0, 1) * 255]).astype(np.uint8)
    anchors = tie_to_head(args.avatar, P)
    (args.avatar / "hair_crown.u8").write_bytes(P.astype("<f4").tobytes() + N.astype("<f4").tobytes() + UV.astype("<f4").tobytes()
                                                + np.asarray(anchors).astype("<i4").tobytes() + tris.astype("<u4").tobytes())
    picture.tofile(args.avatar / "hair_crown.rgba")
    print(f"the cap: {len(P)} vertices, {len(tris)} triangles")

    # ---- the front model's edge, faded over the cap ----------------------------------------------------------------------------
    size = fpic.shape[0]
    flip = fuv.copy()
    seen = render([DrawItem(positions=fp[ft], normals=np.zeros((len(ft), 3, 3)), uvs=np.stack([flip[ft][..., 0], 1 - flip[ft][..., 1]], -1),
                            tri_ids=np.arange(len(ft), dtype=np.float32))], None, size=(size, size), uv_space=True)
    r_, c2 = np.nonzero(seen.mask)
    ex, ey, _ = disc.at(seen.position[r_, c2].astype(np.float64))
    ix, iy = np.clip(np.round(ex).astype(int), 0, SIDE - 1), np.clip(np.round(ey).astype(int), 0, SIDE - 1)
    beside = ((C | unseen) & ~F)
    away = distance_transform_edt(~beside)                                           # how far inside the front model, from the cap's side
    fade = np.clip((away - 1) / px(7), 0, 1)
    fade = fade * fade * (3 - 2 * fade)
    out = fpic.copy()
    out[r_, c2, 3] = (out[r_, c2, 3] * fade[iy, ix]).astype(np.uint8)
    # A see-through spot well inside thick hair is a hole in the texture (the forehead showed through it), not an edge.
    inside_hair = np.clip((distance_transform_edt(F) - px(3)) / px(3), 0, 1) * np.clip((thick - 0.6) / 0.3, 0, 1)
    out[r_, c2, 3] = np.maximum(out[r_, c2, 3], (255 * inside_hair * (fade >= 1))[iy, ix]).astype(np.uint8)
    stands = disc.at(seen.position[r_, c2].astype(np.float64))[2] - skull[iy, ix]
    near = np.clip((most[iy, ix] + 0.0015 - stands) / 0.0015, 0, 1)
    out[r_, c2, 3] = (out[r_, c2, 3] * near).astype(np.uint8)
    strand = cv2.remap(run.astype(np.float32), ex.astype(np.float32)[None], ey.astype(np.float32)[None], cv2.INTER_CUBIC)[0] if len(ex) < 32000 else \
        np.concatenate([cv2.remap(run.astype(np.float32), ex[a:a + 30000].astype(np.float32)[None], ey[a:a + 30000].astype(np.float32)[None], cv2.INTER_CUBIC)[0]
                        for a in range(0, len(ex), 30000)])
    out[r_, c2, :3] = darker(out[r_, c2, :3].astype(np.float64), thick[iy, ix], strand).astype(np.uint8)
    out.tofile(args.avatar / f"hair_{args.name}.rgba")

    # ---- the skin under the cap -------------------------------------------------------------------------------------------------
    cap_share = np.where(cover & ~F, alpha, 0)
    for name, t_ in skin.items():
        f = parts[name]
        file = args.avatar / f"{name}_scalp.rgba"
        own = args.avatar / f"{name}_scalp_own.rgba"
        if not own.exists():
            own.write_bytes(file.read_bytes())
        s = int(f[10])
        pic = np.fromfile(own, np.uint8).reshape(s, s, 4).astype(np.float64)
        at = render([DrawItem(positions=head[t_], normals=np.zeros((len(t_), 3, 3)), uvs=np.stack([uv[t_][..., 0], uv[t_][..., 1]], -1),
                              tri_ids=np.arange(len(t_), dtype=np.float32))], None, size=(s, s), uv_space=True)
        # job pictures count down; render() counts up: the rows are turned when the coordinates are
        pos, mask = at.position[::-1], at.mask[::-1]
        r2, c3 = np.nonzero(mask)
        ex, ey, rr = disc.at(pos[r2, c3].astype(np.float64))
        good = (ex >= 0) & (ey >= 0) & (ex < SIDE - 1) & (ey < SIDE - 1)
        ix, iy = np.clip(np.round(ex).astype(int), 0, SIDE - 1), np.clip(np.round(ey).astype(int), 0, SIDE - 1)
        outer = rr > skull[iy, ix] - 0.004
        w = np.where(good & outer, cap_share[iy, ix], 0)[:, None]
        pic[r2, c3, :3] = pic[r2, c3, :3] * (1 - w) + picture[iy, ix, :3] * w
        pic[r2, c3, 3] = pic[r2, c3, 3] * (1 - w[:, 0])
        _, (ny, nx) = distance_transform_edt(~mask, return_indices=True)
        pic[~mask] = pic[ny[~mask], nx[~mask]]
        np.clip(pic, 0, 255).astype(np.uint8).tofile(file)

    lines = [front_line, f"scan hair_crown.u8 {len(P)} {tris.size} hair_crown.rgba {SIDE} {SIDE}"]
    lay["hair_line"] = "\n".join(lines)
    (args.capture / "lay.json").write_text(json.dumps(lay, indent=1))
    job = args.avatar / "avatar.job"
    job.write_text("\n".join([l for l in job.read_text().splitlines() if not l.startswith(("hair ", "scan "))] + lines) + "\n")
    if args.debug:
        show = np.concatenate([np.dstack([F * 255, C * 255, unseen * 255]).astype(np.uint8), picture[..., :3], np.repeat((np.clip(T / 0.04, 0, 1) * 255).astype(np.uint8)[..., None], 3, 2),
                               np.repeat((alpha * 255).astype(np.uint8)[..., None], 3, 2)], 1)
        Image.fromarray(show).save(args.debug / "birlesim.jpg")


if __name__ == "__main__":
    main()
