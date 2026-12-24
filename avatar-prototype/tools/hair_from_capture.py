"""A trial: a person's hair as the 3D model Apple's Object Capture builds from a video taken round the head,
laid on the person's avatar and drawn with the phones' renderer beside the hair made from the three photos
(README, "Saç: videodan Object Capture ile").

    hair_from_capture.py <object capture folder> --frames <frames folder> --avatar <folder of tools/hair_avatar.py>
                         [--name capture] [--texture 2048] [--shell] [--still-after seconds] [--gain light|colour]
                         [--plain-edge] [--own-colour] [--scene ev] [--size 640] [--distance 1.35]

The object capture folder is what out/bin/object_capture (tools/object_capture.swift) wrote from the frames of
tools/video_frames.py: model/ (OBJ and its texture) and poses.json (where each frame's camera stood).

What happens to the model:

1. It is laid on the avatar's head. The model has no size and no direction of its own. A first guess comes from a
   picture of it drawn from the camera of a frame in which the person faces the camera: MediaPipe's landmarks on
   that picture, read back to the model's surface, against the same landmarks on the fitted head. Then pictures from
   the front of the laid-on model repeat that, and last the fitted face's surface is slid onto the model's (ICP,
   with a size).
2. Its colours are brought to the avatar's: the two show the same face, each in its own camera and light, and the
   middle colour of that face in each gives a gain for the hair's texture (in brightness only, unless --gain colour).
3. The hair is told from the rest: pictures of the laid-on model from all round are marked by the segmenter (the
   phones' model), and each vertex takes the mean of what the pictures that see it say. A small patch with hair all
   round it is hair.
4. The hair's part of the model is written in the renderer's hair layout, with the model's own texture, and named
   in the avatar by a `scan` line (drawn with materials/hairscan.mat: as it was photographed, its edge laid over the
   head). The cut between hair and the rest runs through the texture's alpha; round the segmenter's edge the
   texture's own colour decides texel by texel what is hair and what is skin (unless --plain-edge). Where the
   fitted head's guessed skull would stand out through the hair, the hair is lifted to just above it.

The frames' lens is worked out as well (Object Capture gives the cameras' places but not their lens), from the
fitted head's landmarks against where MediaPipe sees them in the frames; the frames' cameras are then known in the
head's own axes. They are used for the sheet's first row, for --shell and for the comparison in numbers.

Written into the avatar folder: hair_<name>.u8 and .rgba. The sheet (hair_<name>.jpg beside the avatar folder)
has frames of the video in its first row, the hair made from the three photos in the second and the Object
Capture hair in the last: from the front, 35 degrees to either side, in profile, from behind and from above.
With --shell a row between them has the hair made by today's method (the shell over the scalp) from the video's
own frames, so that the two methods are compared on the same pictures.

In numbers: each hair is drawn from the frames' own cameras, and the pixels it covers are held against the pixels
the segmenter marks as hair in the frame (overlap over union; 1 when the two are the same). --still-after leaves
out the frames before the head held still, for this and for --shell.

Pictures of people stay under out/ (not in the repository).
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import cv2
import numpy as np
from PIL import Image
from scipy.ndimage import distance_transform_edt
from scipy.spatial import cKDTree

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tools"))

import render_device_avatar  # noqa: E402
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.landmarks import IRIS, class_masks, detect_face  # noqa: E402
from avatarproto.pack import read_pack  # noqa: E402
from avatarproto.render import Camera, DrawItem, orbit_camera, render  # noqa: E402
from avatarproto.scene import template_items  # noqa: E402
from avatarproto import hair as shell_hair, spread  # noqa: E402
from avatarproto.fit import View  # noqa: E402
from avatarproto.templates import binding_cache, get_template  # noqa: E402

Image.MAX_IMAGE_PIXELS = None
ANGLES = [0.0, 35.0, -35.0, 90.0, 180.0]
FRAMES = [(a, {}) for a in ANGLES]
ABOVE = 50.0


def read_model(folder: Path):
    """The OBJ: vertices, texture coordinates, triangles (vertex indices, texture-coordinate indices), texture."""
    obj = next(folder.glob("*.obj"))
    v, vt, tris, tri_uv = [], [], [], []
    for line in open(obj):
        t = line.split()
        if not t:
            continue
        if t[0] == "v":
            v.append([float(x) for x in t[1:4]])
        elif t[0] == "vt":
            vt.append([float(x) for x in t[1:3]])
        elif t[0] == "f":
            c = [x.split("/") for x in t[1:]]
            for k in range(1, len(c) - 1):
                tris.append([int(c[0][0]) - 1, int(c[k][0]) - 1, int(c[k + 1][0]) - 1])
                tri_uv.append([int(c[0][1]) - 1, int(c[k][1]) - 1, int(c[k + 1][1]) - 1])
    picture = None
    for line in open(next(folder.glob("*.mtl"))):
        if line.split()[:1] == ["map_Kd"]:
            picture = folder / line.split()[1]
    texture = np.asarray(Image.open(picture).convert("RGB"))
    return np.array(v), np.array(vt), np.array(tris), np.array(tri_uv), texture


def normals_of(v: np.ndarray, tris: np.ndarray) -> np.ndarray:
    fn = np.cross(v[tris[:, 1]] - v[tris[:, 0]], v[tris[:, 2]] - v[tris[:, 0]])
    n = np.zeros_like(v)
    for k in range(3):
        np.add.at(n, tris[:, k], fn)
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)


def similarity(a: np.ndarray, b: np.ndarray):
    """The turn R, size s and shift t that lay the points a on b: b ~ s * a @ R.T + t (Umeyama)."""
    ma, mb = a.mean(0), b.mean(0)
    u, d, vt = np.linalg.svd((b - mb).T @ (a - ma) / len(a))
    sign = np.diag([1.0, 1.0, np.sign(np.linalg.det(u @ vt))])
    R = u @ sign @ vt
    s = np.trace(np.diag(d) @ sign) / ((a - ma) ** 2).sum(1).mean()
    return R, s, mb - s * ma @ R.T


class Lay:
    """model -> avatar: p * s @ R.T + t."""

    def __init__(self, R, s, t):
        self.R, self.s, self.t = R, s, t

    def __call__(self, p):
        return self.s * p @ self.R.T + self.t

    def back(self, p):
        return (p - self.t) @ self.R / self.s

    def then(self, R, s, t):
        return Lay(R @ self.R, s * self.s, s * self.t @ R.T + t)


def pose_camera(matrix: np.ndarray, f: float, cx: float, cy: float, width: int, height: int, near: float, far: float,
                flipped: bool = False) -> Camera:
    """A frame's camera. matrix: camera -> model. The camera looks down its -Z with Y up (flipped: down +Z, Y down)."""
    view = np.linalg.inv(matrix)
    if flipped:
        view = np.diag([1.0, -1.0, -1.0, 1.0]) @ view
    p = np.zeros((4, 4))
    p[0, 0], p[1, 1] = 2 * f / width, 2 * f / height
    p[0, 2], p[1, 2] = 1 - 2 * cx / width, 2 * cy / height - 1
    p[2, 2], p[2, 3] = (far + near) / (near - far), 2 * far * near / (near - far)
    p[3, 2] = -1.0
    return Camera(view, p, width, height)


def item_of(v, tris, vt, tri_uv, n, texture) -> DrawItem:
    return DrawItem(positions=v[tris], normals=n[tris], uvs=vt[tri_uv], tri_ids=np.arange(len(tris), dtype=np.float32), texture=texture)


def landmarks_from(rr):
    """MediaPipe's landmarks on a picture of the model, read back to the surface: positions, and whether on it."""
    seen = detect_face(rr.color)
    if seen is None:
        return None
    h, w = rr.color.shape[:2]
    px = np.round(seen.points).astype(int)
    inside = (px[:, 0] >= 0) & (px[:, 0] < w) & (px[:, 1] >= 0) & (px[:, 1] < h)
    px = np.clip(px, 0, [w - 1, h - 1])
    return rr.position[px[:, 1], px[:, 0]].astype(np.float64), rr.mask[px[:, 1], px[:, 0]] & inside


def turned(seen) -> float:
    """How far from facing the camera: 0 when the nose is midway between the cheeks' edges."""
    nose, left, right = seen.points[1], seen.points[234], seen.points[454]
    a, b = np.linalg.norm(nose - left), np.linalg.norm(nose - right)
    return abs(a - b) / (a + b)


class Reach:
    """How far a surface reaches from a middle point, by direction: the furthest of its points in each direction."""

    def __init__(self, v: np.ndarray, tris: np.ndarray, centre: np.ndarray, down: int = 120, around: int = 240):
        self.centre, self.down, self.around = centre, down, around
        steps = 5                       # points all over the triangles, so that no direction falls between vertices
        weights = np.array([[i, j, steps - i - j] for i in range(steps + 1) for j in range(steps + 1 - i)], float) / steps
        row, col, far = self._cell(np.einsum("wk,tkd->twd", weights, v[tris]).reshape(-1, 3))
        grid = np.zeros((down, around))
        np.maximum.at(grid, (np.clip(np.round(row).astype(int), 0, down - 1), np.round(col).astype(int) % around), far)
        for _ in range(8):              # a direction nothing falls in takes its neighbours'
            if (grid > 0).all():
                break
            beside = np.maximum(np.roll(grid, 1, 1), np.roll(grid, -1, 1))
            above = np.maximum(np.vstack([grid[:1], grid[:-1]]), np.vstack([grid[1:], grid[-1:]]))
            grid = np.where(grid > 0, grid, np.maximum(beside, above))
        self.grid = grid

    def _cell(self, p: np.ndarray):
        d = p - self.centre
        far = np.linalg.norm(d, axis=1)
        row = np.arccos(np.clip(d[:, 2] / np.maximum(far, 1e-9), -1, 1)) / np.pi * (self.down - 1)
        col = (np.arctan2(d[:, 0], -d[:, 1]) + np.pi) / (2 * np.pi) * self.around
        return row, col, far

    def towards(self, p: np.ndarray) -> np.ndarray:
        """The surface's reach in the direction of each point p."""
        row, col, _ = self._cell(p)
        r0 = np.clip(np.floor(row).astype(int), 0, self.down - 2)
        c0 = np.floor(col).astype(int)
        fr, fc = row - r0, col - c0
        g = self.grid
        a, b = g[r0, c0 % self.around], g[r0, (c0 + 1) % self.around]
        c, d = g[r0 + 1, c0 % self.around], g[r0 + 1, (c0 + 1) % self.around]
        return (a * (1 - fc) + b * fc) * (1 - fr) + (c * (1 - fc) + d * fc) * fr


def read_hair(avatar: Path, line: str) -> DrawItem:
    """A piece of hair as the renderer's `hair` line names it, for the Python renderer (the head's axes)."""
    _, mesh, count, indices, picture, width, height = line.split()[:7]
    count, indices, width, height = int(count), int(indices), int(width), int(height)
    data = (avatar / mesh).read_bytes()
    grid = lambda at, cols: np.frombuffer(data, "<f4", count * cols, at).reshape(count, cols).astype(np.float64)
    back = lambda p: np.stack([p[:, 0], -p[:, 2], p[:, 1]], 1)
    pos, nrm, uv = back(grid(0, 3)), back(grid(count * 12, 3)), grid(count * 24, 2)
    tri = np.frombuffer(data, "<u4", indices, count * 36).reshape(-1, 3)
    texture = np.frombuffer((avatar / picture).read_bytes(), np.uint8).reshape(height, width, 4)
    if max(width, height) > 2048:
        texture = np.asarray(Image.fromarray(texture).resize((width // 2, height // 2), Image.BILINEAR))
    return DrawItem(positions=pos[tri], normals=nrm[tri], uvs=np.stack([uv[:, 0], 1 - uv[:, 1]], 1)[tri],
                    tri_ids=np.full(len(tri), 1e6, np.float32), texture=texture, alpha_cut=0.5)


def lay_by_landmarks(model, poses: dict, frontal: list, size: tuple, mine: np.ndarray, usable: np.ndarray, debug: Path):
    """The model laid on a head by the face's landmarks: (Lay, whether the frames' cameras look down +Z).
    model: vertices, triangles, texture coordinates, their triangles, normals, texture. frontal: the frames in which
    a face is found, most frontal first. size: the frames' width and height. mine: the head's 478 landmarks in its
    own axes, usable: which of them count.

    A first guess comes from a picture of the model drawn from the camera of a frame in which the person faces the
    camera: MediaPipe's landmarks on that picture, read back to the model's surface, against the head's. Then
    pictures from the front of the laid-on model repeat that, twice."""
    v, tris, vt, tri_uv, n, small = model
    width, height = size
    span = float(np.linalg.norm(v.max(0) - v.min(0)))
    guess = 1600.0 * height / 1920.0
    best = None
    for name in frontal[:6]:
        for flipped in (False, True):
            cam = pose_camera(poses[name], guess / 2, width / 4, height / 4, width // 2, height // 2, span * 0.005, span * 10, flipped)
            rr = render([item_of(v, tris, vt, tri_uv, n, small)], cam, ambient=1.0, light_dir=(0, 0, 1))
            got = landmarks_from(rr)
            if got is None:
                continue
            use = got[1] & usable
            if use.sum() < 100:
                continue
            R, s, t = similarity(got[0][use], mine[use])
            left = np.linalg.norm(s * got[0][use] @ R.T + t - mine[use], axis=1)
            if best is None or np.median(left) < best[0]:
                best = (float(np.median(left)), Lay(R, s, t), flipped, name)
                Image.fromarray(rr.color).save(debug / "first_guess.jpg")
    if best is None:
        raise SystemExit("MediaPipe found no face on the pictures of the model")
    _, lay, flipped, name = best
    print("first guess from %s: size x %.4f, landmarks apart %.1f mm (median)%s" % (name, lay.s, best[0] * 1000, "; cameras look down +Z" if flipped else ""))

    centre = mine[usable].mean(0)
    for _ in range(2):
        laid = lay(v)
        near = np.linalg.norm(laid - centre, axis=1) < 0.35
        keep = near[tris].all(1)
        item = item_of(laid, tris[keep], vt, tri_uv[keep], n @ lay.R.T, small)
        found = []
        for yaw in (-25, 0, 25):
            rr = render([item], orbit_camera(centre, yaw, 0, distance=0.7, fov_y_deg=22, width=1280, height=1280), ambient=1.0, light_dir=(0, 0, 1))
            got = landmarks_from(rr)
            if got is not None:
                found.append(got)
            if yaw == 0:
                Image.fromarray(rr.color).save(debug / "laid_front.jpg")
        if not found:
            break
        stack = np.stack([np.where(on[:, None], p, np.nan) for p, on in found])
        count = np.isfinite(stack[..., 0]).sum(0)
        theirs = np.nanmedian(np.where(count[None, :, None] > 0, stack, 0.0), axis=0)
        use = (count > 0) & usable
        R, s, t = similarity(theirs[use], mine[use])
        lay = lay.then(R, s, t)
        left = np.linalg.norm(s * theirs[use] @ R.T + t - mine[use], axis=1) * 1000
        print("by %d landmarks: size x %.4f, landmarks apart %.1f mm (median), %.1f mm (95 %%)" % (use.sum(), lay.s, np.median(left), np.percentile(left, 95)))
    return lay, flipped


def lay_by_surface(lay: Lay, v: np.ndarray, tris: np.ndarray, tpl, points: np.ndarray, mine: np.ndarray, usable: np.ndarray):
    """A lay made better by sliding the fitted face's surface onto the model's (ICP, with a size): the new Lay, and
    the head's vertices that count as its face (skin within 12 mm of a landmark)."""
    centre = mine[usable].mean(0)
    skin = np.unique(tpl.tris[tpl.tri_subset == tpl.subset_id(tpl.skin)])
    face = skin[cKDTree(mine[usable]).query(points[skin])[0] < 0.012]
    steps = 3
    w3 = np.array([[i, j, steps - i - j] for i in range(steps + 1) for j in range(steps + 1 - i)], float) / steps
    for it in range(12):
        laid = lay(v)
        near = (np.linalg.norm(laid - centre, axis=1) < 0.16)[tris].all(1)
        cloud = np.einsum("wk,tkd->twd", w3, laid[tris[near]]).reshape(-1, 3)
        dist, at = cKDTree(cloud).query(points[face])
        ok = dist < min(0.008, 2.5 * np.median(dist))
        R, s, t = similarity(cloud[at[ok]], points[face[ok]])
        lay = lay.then(R, s, t)
    laid = lay(v)
    cloud = np.einsum("wk,tkd->twd", w3, laid[tris[near]]).reshape(-1, 3)
    dist = cKDTree(cloud).query(points[face])[0] * 1000
    print("by the face's surface (%d of %d vertices): size x %.4f; the fitted face is %.1f mm from the model (median), %.1f mm (90 %%)" % (
        ok.sum(), len(face), lay.s, np.median(dist), np.percentile(dist, 90)))
    return lay, face


def seen_as(laid: np.ndarray, normals: np.ndarray, item: DrawItem, middle: np.ndarray, classes: tuple, shown: Path | None = None, below: bool = False):
    """What the segmenter (the phones' model) takes each of the laid-on model's vertices for: pictures of the model from
    all round are marked, and a vertex takes the mean of what the pictures that see it say. One row of scores (0..1)
    for each of `classes` (1 hair, 2 the body's skin, 3 the face's skin), and how much each vertex was seen.
    shown: a picture of the first class marked on six of the views, for looking at.
    below: the pictures end some 20 cm under the head's middle. Long hair goes on under them; what none of them saw is asked again of
    pictures from further away, which show the head and the shoulders. (Unseen it counted as no hair, and the hair ended in rags.)"""
    total, weight = np.zeros((len(classes), len(laid))), np.zeros(len(laid))
    near_views = [(yaw, pitch) for pitch in (-15, 10, 35, 60) for yaw in range(0, 360, 20)] + [(0, 88), (180, 88)]
    wide_views = [(yaw, pitch) for pitch in (-10, 15) for yaw in range(0, 360, 20)] if below else []
    wide_total, wide_weight = np.zeros_like(total), np.zeros_like(weight)
    views = [(yaw, pitch, False) for yaw, pitch in near_views] + [(yaw, pitch, True) for yaw, pitch in wide_views]
    pictures = []

    def drawn():                                # (drawn here, one after the other; marked beside it)
        for yaw, pitch, wide in views:
            cam = (orbit_camera(middle - [0, 0, 0.12], yaw, pitch, distance=1.5, fov_y_deg=30, width=1024, height=1024) if wide else
                   orbit_camera(middle, yaw, pitch, distance=0.9, fov_y_deg=28, width=768, height=768))
            yield yaw, pitch, cam, render([item], cam, ambient=1.0, light_dir=(0, 0, 1)), wide
    for (yaw, pitch, cam, rr, wide), marks in spread.stream(drawn(), lambda x: class_masks(x[3].color, classes), workers=5):
        px, _ = cam.project(laid)
        col, row = np.floor(px[:, 0]).astype(int), np.floor(px[:, 1]).astype(int)
        inside = (col >= 0) & (col < cam.width) & (row >= 0) & (row < cam.height)
        col, row = np.clip(col, 0, cam.width - 1), np.clip(row, 0, cam.height - 1)
        facing = (cam.view_dirs(laid) * normals).sum(1)
        seen = inside & (np.linalg.norm(rr.position[row, col] - laid, axis=1) < 0.003) & (facing > 0.25)
        for k, mark in enumerate(marks):
            (wide_total if wide else total)[k] += np.where(seen, facing * mark[row, col], 0.0)
        (wide_weight if wide else weight)[:] += np.where(seen, facing, 0.0)
        if not wide and shown is not None and pitch == 10 and yaw % 60 == 0:
            marked = rr.color.astype(float)
            marked[marks[0] > 0.5] = 0.5 * marked[marks[0] > 0.5] + 0.5 * np.array([255.0, 0.0, 255.0])
            pictures.append(np.concatenate([rr.color, marked.astype(np.uint8)])[::2, ::2])
    if shown is not None:
        Image.fromarray(np.concatenate(pictures, axis=1)).save(shown, quality=88)
    missed = weight <= 0
    total[:, missed], weight[missed] = wide_total[:, missed], wide_weight[missed]
    return np.where(weight > 0, total / np.maximum(weight, 1e-9), 0.0), weight


def like_hair_colour(lab: np.ndarray, hair: np.ndarray, skin: np.ndarray) -> np.ndarray:
    """How much each colour (L a b, any shape x 3) is this hair's and not this skin's, 0..1. The two colours are
    learnt from samples of each (n x 3): a middle and a spread, and a colour goes to the one it lies nearer by them."""
    rng = np.random.default_rng(0)

    def learnt(sample):
        sample = sample[rng.choice(len(sample), min(len(sample), 200000), replace=False)]
        mean, cov = sample.mean(0), np.cov(sample.T) + np.eye(3) * 4.0
        return mean, np.linalg.inv(cov), np.log(np.linalg.det(cov))

    (hm, hi, hd), (sm, si, sd) = learnt(hair), learnt(skin)
    apart = lambda mean, inv: np.einsum("...i,ij,...j->...", lab - mean, inv, lab - mean)
    return 1.0 / (1.0 + np.exp(np.clip(-0.25 * (apart(sm, si) - apart(hm, hi) + sd - hd), -40, 40)))


def faces_in(frames: Path, files: list) -> dict:
    """MediaPipe's face in each frame that shows one."""
    seen = spread.each(files, lambda name: detect_face(np.asarray(Image.open(frames / name).convert("RGB"))), workers=6)
    return {name: face for name, face in zip(files, seen) if face is not None}


STATIC = ROOT / "assets" / "core" / "render_ict"
W3 = np.array([[i, j, 3 - i - j] for i in range(4) for j in range(4 - i)], float) / 3     # points spread over a triangle


def job_parts(avatar: Path) -> dict:
    """The avatar's `part` lines, by name, split into their fields."""
    return {f[1]: f for f in (l.split() for l in (avatar / "avatar.job").read_text().splitlines()) if f[:1] == ["part"]}


def paint_scalp(avatar: Path, tpl, points: np.ndarray, laid: np.ndarray, tris: np.ndarray, vt: np.ndarray, tri_uv: np.ndarray,
                colour: np.ndarray, alpha: np.ndarray, raw: np.ndarray, hairish: np.ndarray | None = None) -> int:
    """The hair painted onto the avatar's own skin: the number of texels that are hair now.

    The hair and the head are two surfaces, and wherever the hair is thin (short at the sides, the sideburns, the
    hairline) the head showed through it in its skin colour: a pale band where the hair ran out, and a gap wherever
    the two did not lie exactly on each other. Here every texel of the head's skin (M_Face, M_BackHead) takes what the
    hair has right above it: the model's surface along the texel's normal, within 3 cm, its colour and its alpha
    (how much hair) from the hair's texture, laid over the skin's colour by that alpha. Under thick hair the skin is
    then the hair's colour; where the hair is short the skin carries it, as a shaved head does.
    Beyond the face's pictures (M_Face_reached.u8, written by tools/avatar_from_video.py) the skin also takes the
    model's own colour wherever the model lies on it (within 3 mm, fading out by 6 mm), hair or not: above and behind
    the ear the hair is cut so short that the segmenter does not call it hair, and that skin was left in the fill's
    one tone, a bare patch between the hair and the ear. The model's colours there (raw: its texture as it is, not the
    hair's, in which skin beside the hair was given the hair's colour) are brought to the skin's by one gain per
    channel, from the skin the pictures did make. The ears are left as tools/avatar_from_video.py coloured them. The
    pictures are
    written beside the skin's own (<part>_scalp.rgba) and the avatar's job is pointed at them; the skin's own are
    left as they are, so that this can be made again."""
    source = read_pack(ROOT / "assets" / "core" / "template_ict.pack")["render_src_v"]
    uv = np.fromfile(STATIC / "uvs.f32", "<f4").reshape(-1, 2).astype(np.float64)
    uv[:, 1] = 1 - uv[:, 1]                          # the avatar's coordinates count down its pictures; render() counts up
    index = np.fromfile(STATIC / "indices.u32", "<u4").astype(np.int64)
    place, facing = points[source], tpl.vertex_normals(points)[source]
    # The ear: its skin is the model's, from ear_colour, and no hair is painted on it. ear_vertices takes in two rings
    # of the head round the ear's root as well; hair may be painted there (short hair comes down to the ear), so for
    # the hair those two rings are taken off again.
    whole = shell_hair.ear_vertices(tpl, points)
    head_tris = tpl.tris[np.isin(tpl.tri_subset, [tpl.subset_id(x) for x in (tpl.skin,) + tuple(tpl.skin_extra)])]
    core = whole.copy()
    for _ in range(2):
        edge = np.zeros(len(core), bool)
        edge[head_tris[~core[head_tris].all(1)].ravel()] = True
        core &= ~edge
    ear, ear_core = whole.astype(float)[source], core.astype(float)[source]
    # The model's own skin colour goes on the head, not the neck: from the ear lobes down the model is the neck in the
    # collar's shadow, and painted on the avatar it was a grey patch on the front of the neck. Full from 5 mm above
    # the lowest point of the ears, none from 10 mm below it.
    lobe = points[whole, 2].min()
    above = np.clip((points[:, 2] - (lobe - 0.010)) / 0.015, 0.0, 1.0)[source]
    side = colour.shape[0]
    cloud = np.einsum("wk,tkd->twd", W3, laid[tris]).reshape(-1, 3)
    owner = np.repeat(np.arange(len(tris)), len(W3))
    # How far apart the points spread over each triangle lie: where the model's triangles are large (at its open
    # edges) a texel can fall between them, and taken for "nothing there" the skin came out in dots.
    spacing = np.repeat(np.max(np.linalg.norm(laid[tris] - laid[tris][:, [1, 2, 0]], axis=2), axis=1) / 3.0, len(W3))
    fn = np.cross(laid[tris[:, 1]] - laid[tris[:, 0]], laid[tris[:, 2]] - laid[tris[:, 0]])
    fn /= np.maximum(np.linalg.norm(fn, axis=1, keepdims=True), 1e-12)
    tree = cKDTree(cloud)
    parts = job_parts(avatar)
    lines = (avatar / "avatar.job").read_text().splitlines()
    painted, done = 0, []
    for name in ("M_Face", "M_BackHead"):
        f = parts[name]
        t = index[int(f[3]):int(f[3]) + int(f[4])].reshape(-1, 3)
        if name == "M_Face":
            base = np.fromfile(avatar / "M_Face.rgba", np.uint8)
            size = int(round((len(base) / 4) ** 0.5))
            base = base.reshape(size, size, 4)[..., :3].astype(np.float64)
        else:
            size = 1024
            if (avatar / "M_BackHead.rgba").exists():
                own = np.fromfile(avatar / "M_BackHead.rgba", np.uint8)
                n0 = int(round((len(own) / 4) ** 0.5))
                base = np.asarray(Image.fromarray(own.reshape(n0, n0, 4)[..., :3]).resize((size, size), Image.BILINEAR)).astype(np.float64)
            else:
                base = np.tile(np.array([float(x) for x in f[5:8]]) * 255.0, (size, size, 1))
        draw = lambda values: render([DrawItem(positions=values[t], normals=np.zeros((len(t), 3, 3)), uvs=uv[t],
                                               tri_ids=np.arange(len(t), dtype=np.float32))], None, size=(size, size), uv_space=True)
        at, towards = draw(place), draw(facing).position
        reached = np.zeros((size, size))
        if name == "M_Face" and (avatar / "M_Face_reached.u8").exists():
            reached = np.fromfile(avatar / "M_Face_reached.u8", np.uint8).reshape(size, size) / 255.0
        on_ear = draw(np.repeat(ear[:, None], 3, axis=1)).position[..., 0]
        on_ear_core = draw(np.repeat(ear_core[:, None], 3, axis=1)).position[..., 0]
        on_head = draw(np.repeat(above[:, None], 3, axis=1)).position[..., 0]
        rows, cols = np.nonzero(at.mask)
        P = at.position[rows, cols].astype(np.float64)
        N = towards[rows, cols].astype(np.float64)
        N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-12)
        got_c, got_a, got_on, got_raw = np.zeros((len(rows), 3)), np.zeros(len(rows)), np.zeros(len(rows)), np.zeros((len(rows), 3))
        got_h = np.zeros(len(rows))

        def texels(sl: slice) -> None:
            dist, found = tree.query(P[sl], k=12, distance_upper_bound=0.03)
            found = np.minimum(found, len(cloud) - 1)
            d = cloud[found] - P[sl][:, None]
            along = (d * N[sl][:, None]).sum(2)
            beside = np.linalg.norm(d - along[..., None] * N[sl][:, None], axis=2)
            valid = (np.isfinite(dist) & (along > -0.004) & (beside < 0.003 + spacing[found] + 0.3 * np.maximum(along, 0.0))
                     & ((fn[owner[found]] * N[sl][:, None]).sum(2) > 0.3))
            tri = owner[found[np.arange(len(found)), valid.argmax(1)]]
            # Where on that triangle: the texel's point laid on its plane, in barycentric terms; then the hair texture there.
            A, B, C = laid[tris[tri, 0]], laid[tris[tri, 1]], laid[tris[tri, 2]]
            e0, e1, e2 = B - A, C - A, P[sl] - A
            d00, d01, d11 = (e0 * e0).sum(1), (e0 * e1).sum(1), (e1 * e1).sum(1)
            d20, d21 = (e2 * e0).sum(1), (e2 * e1).sum(1)
            den = np.maximum(d00 * d11 - d01 * d01, 1e-18)
            bv, bw = (d11 * d20 - d01 * d21) / den, (d00 * d21 - d01 * d20) / den
            bary = np.clip(np.stack([1 - bv - bw, bv, bw], 1), 0.0, None)
            bary /= np.maximum(bary.sum(1, keepdims=True), 1e-12)
            u = (bary[..., None] * vt[tri_uv[tri]]).sum(1)
            r = np.clip(((1 - u[:, 1]) * side).astype(int), 0, side - 1)
            c = np.clip((u[:, 0] * side).astype(int), 0, side - 1)
            got_c[sl] = colour[r, c]
            got_raw[sl] = raw[r, c]
            if hairish is not None:
                got_h[sl] = np.where(valid.any(1), (bary * hairish[tris[tri]]).sum(1), 0.0)
            got_a[sl] = np.where(valid.any(1), alpha[r, c], 0.0)
            gap = np.abs(along[np.arange(len(found)), valid.argmax(1)])
            got_on[sl] = np.where(valid.any(1), np.clip((0.006 - gap) / 0.003, 0.0, 1.0), 0.0)

        spread.over(len(rows), 40000, texels)
        got_a = got_a * (1.0 - on_ear_core[rows, cols])
        # In and within 15 mm of the hair, the skin under the hair is the model's too, even where the face's pictures
        # reached it: there the skin is the pale scalp that the short hair is seen against, and the face's warm tone
        # under thin hair made the fade at the temples and the nape orange brown.
        near_hair = np.zeros((size, size), np.float32)
        near_hair[rows, cols] = got_a
        near_hair = np.clip(cv2.GaussianBlur(cv2.dilate(near_hair, np.ones((5, 5), np.uint8), iterations=max(1, size // 200)), (0, 0), size / 150) * 3.0, 0.0, 1.0)
        # (Only the ear itself is left out: the two rings round its root are scalp, where the hair's fade comes down.)
        # ... and wherever the segmenter takes the model's surface for hair at all (the short fade at the temples, cut so
        # short that the hair's mesh leaves it out): the face's pictures do not give it (the shared code clears hair out
        # of the skin and fills it from the skin beside it), and the temples came out in the face's warm tone.
        free = np.maximum(np.maximum(1.0 - reached[rows, cols], near_hair[rows, cols]), got_h) * (1.0 - on_ear_core[rows, cols]) * on_head[rows, cols]
        # Under hair that stands off the head (more than the 6 mm within which the model is taken for the skin), what
        # shows between the hairs is more hair, not the skin: with the skin's fill under it, thin hair at the back of
        # the head came out reddish brown.
        got_a = got_a + (1.0 - got_a) * (1.0 - got_on) * np.clip(got_a / 0.3, 0.0, 1.0)
        made = (reached[rows, cols] > 0.9) & (got_on > 0.9) & (got_a < 0.1)          # skin both the pictures and the model show
        if name == "M_Face":
            # The model's colours against the face's, place by place. Object Capture blends frames taken in different
            # light (one side of the head towards a warm lamp, the other towards a window), and one gain for the whole
            # head left one temple yellow. Where the face's pictures and the model both show bare skin, the ratio of
            # the two is measured; anywhere on the head the gain is that of the skin within a few centimetres
            # (weighted, 2 cm), and the one gain where there is none near.
            face_gain = (np.median(base[rows[made], cols[made]], axis=0) / np.maximum(np.median(got_raw[made], axis=0), 1.0)
                         if made.sum() > 2000 else np.ones(3))
            pick = np.nonzero(made)[0]
            pick = pick[np.random.default_rng(0).choice(len(pick), min(len(pick), 60000), replace=False)] if len(pick) else pick
            if len(pick) > 500:
                sample_p, sample_base, sample_raw = P[pick], base[rows[pick], cols[pick]], got_raw[pick]
                sample_tree = cKDTree(sample_p)

                def local_gain(at: np.ndarray) -> np.ndarray:
                    gains = np.tile(face_gain, (len(at), 1))

                    def piece(sl: slice) -> None:
                        dist, idx = sample_tree.query(at[sl], k=48, distance_upper_bound=0.08)
                        idx = np.minimum(idx, len(sample_p) - 1)
                        w = np.where(np.isfinite(dist), np.exp(-0.5 * (dist / 0.02) ** 2), 0.0)[..., None]
                        g = (w * sample_base[idx]).sum(1) / np.maximum((w * sample_raw[idx]).sum(1), 1e-6)
                        sure = 1.0 - np.exp(-w[..., 0].sum(1, keepdims=True))
                        gains[sl] = np.clip(sure * g + (1 - sure) * face_gain, 0.6, 1.6)

                    spread.over(len(at), 20000, piece)
                    return gains
            else:
                local_gain = lambda at: np.tile(face_gain, (len(at), 1))
        place_gain = local_gain(P)
        on_skin = got_on * free * (1.0 - got_a)
        out = base.copy()
        out[rows, cols] = (got_a[:, None] * np.clip(got_c * place_gain, 0, 255) + on_skin[:, None] * np.clip(got_raw * place_gain, 0, 255)
                           + (1 - got_a - on_skin)[:, None] * base[rows, cols])
        if name == "M_Face":
            print("the model's colours on the head, by place: gain %.2f %.2f %.2f over the face (%.2f..%.2f in blue), %d texels of skin from it" % (
                *face_gain, place_gain[:, 2].min(), place_gain[:, 2].max(), (on_skin > 0.5).sum()))
        painted += int((got_a > 0.5).sum())
        hair_map = np.zeros((size, size))
        hair_map[rows, cols] = got_a
        # For the material (the picture's alpha, skin.mat), the scalp in and round the hair counts as hair too: what is
        # painted there is the model's photograph of short hair on the scalp, and lit as skin (light scattered under it,
        # reddened) the fade at the temples and the nape came out orange.
        scalp_map = np.zeros((size, size))
        scalp_map[rows, cols] = np.maximum(got_a, 0.85 * np.maximum(near_hair[rows, cols], got_h) * on_head[rows, cols] * (1.0 - on_ear_core[rows, cols]))
        done.append(dict(name=name, size=size, at=at, rows=rows, cols=cols, P=P, out=out, share=got_a + on_skin, hair_map=hair_map, scalp_map=scalp_map,
                         free=free, ear=on_ear[rows, cols], ear_core=on_ear_core[rows, cols]))

    # What the model does not reach, near what it does: the colour of the nearest texel (in space, across both parts)
    # that was painted, fading out from 15 to 30 mm. Behind the ear's top the model has nothing (the video never saw
    # the skin between ear and head), and that skin stood in the fill's tone, an orange patch between hair and ear.
    # The ear's back (it faces the head; part of M_BackHead) takes the colour of the nearest of the ear's front.
    src_p = np.concatenate([d["P"][d["share"] > 0.6] for d in done])
    src_c = np.concatenate([d["out"][d["rows"], d["cols"]][d["share"] > 0.6] for d in done])
    ear_src = [d for d in done if d["name"] == "M_Face"][0]
    ear_p, ear_c = ear_src["P"][ear_src["ear_core"] > 0.5], ear_src["out"][ear_src["rows"], ear_src["cols"]][ear_src["ear_core"] > 0.5]
    for d in done:
        rows, cols, out = d["rows"], d["cols"], d["out"]
        if len(ear_p) and d["name"] == "M_BackHead":
            back = d["ear_core"] > 0.5
            out[rows[back], cols[back]] = ear_c[cKDTree(ear_p).query(d["P"][back])[1]]
        gap = (d["share"] < 0.3) & (d["free"] > 0.5) & (d["ear_core"] < 0.5)
        far, hit = cKDTree(src_p).query(d["P"][gap], distance_upper_bound=0.03)
        w = np.clip((0.03 - far) / 0.015, 0.0, 1.0)[:, None]
        hit = np.minimum(hit, len(src_p) - 1)
        out[rows[gap], cols[gap]] = w * src_c[hit] + (1 - w) * out[rows[gap], cols[gap]]
        # Past the edges of each piece of the picture, the colour of the nearest texel inside it: the renderer blends
        # neighbouring texels (and smaller copies of the picture), and the skin's colour beyond an edge came in as a
        # pale line along the seam where the face's piece meets the back of the head's.
        # The material's hair share round the hair (near_hair, the segmenter's hair) only as far as the texel's colour is
        # the hair's: the strip beside the hair is skin, painted in the skin's colour, and lit as hair (own light, which
        # shadow does not dim) it glowed as a pale orange band round the hair's edge behind the ear, on the side away
        # from the light. Hair-like is told by how red the colour is against its brightness: skin is far redder than
        # the fade and the hair, which are greys and browns.
        red = lambda c: (c[..., 0] - c[..., 2]) / np.maximum(c[..., 0], 1.0)
        hairy = red(out[rows, cols])
        if d["name"] == "M_Face":
            skin_red = float(np.median(red(out[rows, cols][(d["share"] > 0.9) & (d["hair_map"][rows, cols] < 0.05) & (d["free"] < 0.5)]))) \
                if ((d["share"] > 0.9) & (d["hair_map"][rows, cols] < 0.05) & (d["free"] < 0.5)).sum() > 1000 else float(np.median(hairy))
            thick = d["hair_map"][rows, cols] > 0.8
            hair_red = float(np.median(hairy[thick])) if thick.sum() > 1000 else skin_red - 0.2
            look = (skin_red, hair_red)
            print("the hair's light round the hair: by colour, skin %.2f red, hair %.2f" % look)
        greyness = np.clip((look[0] - 0.02 - hairy) / max(0.5 * (look[0] - look[1]), 0.03), 0.0, 1.0)   # full from halfway to the hair
        d["scalp_map"][rows, cols] = np.maximum(d["hair_map"][rows, cols], d["scalp_map"][rows, cols] * greyness)
        _, (ny_, nx_) = distance_transform_edt(~d["at"].mask, return_indices=True)
        out = out[ny_, nx_]
        size, name = d["size"], d["name"]
        # The alpha: how much of the texel is skin (skin.mat lights the painted hair as hair, not as skin).
        skin_share = 1.0 - np.clip(d["scalp_map"][ny_, nx_], 0, 1)
        (avatar / f"{name}_scalp.rgba").write_bytes(np.dstack([np.clip(out, 0, 255).astype(np.uint8), (skin_share * 255).astype(np.uint8)]).tobytes())
        # How much of each texel is hair (for tools/export_hair.py: the short hair, as a cap, without the skin).
        (avatar / f"{name}_scalp_hair.u8").write_bytes((np.clip(d["hair_map"][ny_, nx_], 0, 1) * 255).astype(np.uint8).tobytes())
        for k, line in enumerate(lines):
            g = line.split()
            if g[:2] == ["part", name]:
                g[9:12] = [str(avatar / f"{name}_scalp.rgba"), str(size), str(size)]
                lines[k] = " ".join(g)
    (avatar / "avatar.job").write_text("\n".join(lines) + "\n")
    return painted, local_gain


def tie_to_head(avatar: Path, hair: np.ndarray) -> np.ndarray:
    """For each vertex of the hair (renderer's axes), the avatar's drawn vertex it moves with: the nearest of the skin.
    The renderer moves it by what every blendshape does to that vertex, so the hair follows the brows, the forehead
    and the head (filament_renderer/avatar_renderer.cpp, hair)."""
    index = np.fromfile(STATIC / "indices.u32", "<u4").astype(np.int64)
    skin = np.concatenate([index[int(f[3]):int(f[3]) + int(f[4])] for f in job_parts(avatar).values() if f[2] == "skin"])
    drawn = np.fromfile(avatar / "positions.f32", "<f4").reshape(-1, 3).astype(np.float64)
    verts = np.unique(skin)
    return verts[cKDTree(drawn[verts]).query(hair)[1]]


def check_hold(avatar: Path, hair: np.ndarray, anchors: np.ndarray) -> dict:
    """How far the hair's edge leaves the skin when the face moves: every blendshape at full weight, the skin as the
    renderer moves it, the hair moved by its anchors, against the hair left where it was. Only the hair within 5 mm of
    the skin at rest (its edge, the short hair) is measured; a gap that grows is the hair coming off the head."""
    index = np.fromfile(STATIC / "indices.u32", "<u4").astype(np.int64)
    skin = np.concatenate([index[int(f[3]):int(f[3]) + int(f[4])] for f in job_parts(avatar).values() if f[2] == "skin"]).reshape(-1, 3)
    drawn = np.fromfile(avatar / "positions.f32", "<f4").reshape(-1, 3).astype(np.float64)
    names = (STATIC / "blendshapes.txt").read_text().split()
    deltas = np.fromfile(STATIC / "deltas.f32", "<f4").reshape(len(names), len(drawn), 3).astype(np.float64)
    gaps = lambda verts, at: cKDTree(np.einsum("wk,tkd->twd", W3, verts[skin]).reshape(-1, 3)).query(at)[0]
    rest = gaps(drawn, hair)
    edge = rest < 0.005

    def under(k: int):                          # the shape's worst gap, tied and not; None where it moves no hair
        moved = drawn + deltas[k]
        moving = np.abs(deltas[k][anchors[edge]]).max(1) > 1e-5
        if not moving.any():
            return None
        return ((float(np.abs(gaps(moved, hair[edge] + deltas[k][anchors[edge]]) - rest[edge]).max()), names[k]),
                (float(np.abs(gaps(moved, hair[edge]) - rest[edge]).max()), names[k]))
    worst = [w for w in spread.each(range(len(names)), under) if w]
    tied, free = [w[0] for w in worst], [w[1] for w in worst]
    worst_tied, worst_free = max(tied), max(free)
    print("the hair on the head: its edge (%d vertices) %.1f mm from the skin at rest (median); under every blendshape at full weight it "
          "moves off or into the skin by %.2f mm at most (%s), and by %.1f mm if it were not tied (%s)" % (
              edge.sum(), np.median(rest[edge]) * 1000, worst_tied[0] * 1000, worst_tied[1], worst_free[0] * 1000, worst_free[1]))
    return {"edge_vertices": int(edge.sum()), "rest_mm": float(np.median(rest[edge]) * 1000), "tied_worst_mm": worst_tied[0] * 1000,
            "tied_worst_shape": worst_tied[1], "untied_worst_mm": worst_free[0] * 1000, "untied_worst_shape": worst_free[1]}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("capture", type=Path)
    ap.add_argument("--frames", type=Path, required=True)
    ap.add_argument("--avatar", type=Path, required=True, help="the folder tools/hair_avatar.py made for the person")
    ap.add_argument("--scene", default="ev")
    ap.add_argument("--size", type=int, default=640)
    ap.add_argument("--texture", type=int, default=2048)
    ap.add_argument("--shell", action="store_true", help="also make the hair by today's method (a shell over the scalp) from the video's frames")
    ap.add_argument("--still-after", type=float, default=0.0, help="the second of the video from which the head holds still: earlier "
                    "frames are not used for the shell or for the comparison with the frames")
    ap.add_argument("--name", default="capture", help="the written files are hair_<name>.u8, hair_<name>.rgba and hair_<name>.jpg")
    ap.add_argument("--own-colour", action="store_true", help="leave the model's texture as it is, not matched to the avatar's face")
    ap.add_argument("--gain", choices=("light", "colour"), default="light", help="how the texture is matched to the avatar's face: "
                    "in brightness only, or each of red, green and blue by itself")
    ap.add_argument("--no-sheet", action="store_true", help="write the hair and stop: no comparison sheet, no likeness numbers (the Mac app)")
    ap.add_argument("--no-scalp", action="store_true", help="leave the head's skin as it is: the hair is drawn by its own mesh alone, "
                    "short hair included, and is not tied to the head")
    ap.add_argument("--plain-edge", action="store_true", help="cut the hair's edge where the segmenter puts it, not strand by strand by colour")
    ap.add_argument("--distance", type=float, default=1.35, help="the sheet's camera, metres from the head")
    args = ap.parse_args()
    avatar = args.avatar / "avatar"
    debug = args.capture / "debug"
    debug.mkdir(exist_ok=True)

    tpl = get_template("ict")
    points = read_pack(args.avatar / "result.pack")["points"].astype(np.float64)
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    mine = binding.positions(tpl, points)
    usable = binding.valid.copy()
    usable[IRIS] = False

    v, vt, tris, tri_uv, texture = read_model(args.capture / "model")
    small = np.asarray(Image.fromarray(texture).resize((2048, 2048), Image.LANCZOS))
    n = normals_of(v, tris)
    span = float(np.linalg.norm(v.max(0) - v.min(0)))
    poses = {p["file"]: np.array(p["matrix"]) for p in json.loads((args.capture / "poses.json").read_text())["poses"]}
    files = sorted(poses)
    print("model: %d vertices, %d triangles, texture %dx%d; %d frames placed" % (len(v), len(tris), texture.shape[1], texture.shape[0], len(files)))

    # The frames in which a face is found, most frontal first.
    faces = faces_in(args.frames, files)
    frontal = sorted(faces, key=lambda k: turned(faces[k]))
    print("a face is found in %d frames" % len(faces))
    if not faces:
        raise SystemExit("no frame shows the face: the model cannot be laid on the head")
    width, height = faces[frontal[0]].width, faces[frontal[0]].height

    # 1. The model is laid on the head by the face's landmarks (lay_by_landmarks).
    lay, flipped = lay_by_landmarks((v, tris, vt, tri_uv, n, small), poses, frontal, (width, height), mine, usable, debug)
    centre = mine[usable].mean(0)

    # ... and last the fitted face's surface is slid onto the model's.
    lay, face = lay_by_surface(lay, v, tris, tpl, points, mine, usable)

    # The model's colours against the avatar's: both show the same face, each in its own camera and light. The
    # middle colour of the face in pictures of the two from the front (in linear light) gives a gain per channel,
    # and the hair's texture takes it, so that hair and face sit in one light on the avatar.
    front = orbit_camera(centre, 0, 0, distance=0.7, fov_y_deg=22, width=1024, height=1024)
    skin_texture = np.fromfile(avatar / "texture.rgb", np.uint8)
    skin_side = int(round((len(skin_texture) / 3) ** 0.5))
    ours = render(template_items(tpl, points, textures={tpl.skin: skin_texture.reshape(skin_side, skin_side, 3)}, only=(tpl.skin,)),
                  front, ambient=1.0, light_dir=(0, 0, 1))
    laid = lay(v)
    close = (np.linalg.norm(laid - centre, axis=1) < 0.35)[tris].all(1)
    theirs = render([item_of(laid, tris[close], vt, tri_uv[close], n @ lay.R.T, small)], front, ambient=1.0, light_dir=(0, 0, 1))
    hull = np.zeros((1024, 1024), np.uint8)
    cv2.fillConvexPoly(hull, cv2.convexHull(np.round(front.project(mine[usable])[0]).astype(np.int32)), 1)
    both = (hull > 0) & ours.mask & theirs.mask & (np.linalg.norm(ours.position - theirs.position, axis=2) < 0.003)
    linear = lambda c: (c.astype(np.float64) / 255.0) ** 2.2
    gain = np.median(linear(ours.color[both]), axis=0) / np.maximum(np.median(linear(theirs.color[both]), axis=0), 1e-4)
    Image.fromarray(np.concatenate([ours.color, theirs.color, np.where(both[..., None], theirs.color, 0)], axis=1)).save(debug / "faces.jpg", quality=88)
    print("colour: the avatar's face over the model's, in linear light: %.2f %.2f %.2f (%d pixels)" % (*gain, both.sum()))
    if args.gain == "light":
        # Brightness only. The two faces differ in more than the light's colour (each camera draws skin its own way),
        # and a gain per channel that brings one skin to the other tints the hair's grey glints.
        gain = np.full(3, float(gain @ np.array([0.2126, 0.7152, 0.0722])))
        print("        used in brightness only: %.2f" % gain[0])

    # 2. The frames' lens, from the fitted head's landmarks in the model's space.
    a, b, uv = [], [], []
    world = lay.back(mine)
    for name in frontal[:20]:
        view = np.linalg.inv(poses[name])
        if flipped:
            view = np.diag([1.0, -1.0, -1.0, 1.0]) @ view
        c = world @ view[:3, :3].T + view[:3, 3]
        a.append((c[:, 0] / -c[:, 2])[usable])
        b.append((-c[:, 1] / -c[:, 2])[usable])
        uv.append(faces[name].points[usable])
    a, b, uv = np.concatenate(a), np.concatenate(b), np.concatenate(uv)
    A = np.zeros((2 * len(a), 3))
    A[: len(a), 0], A[: len(a), 1] = a, 1
    A[len(a):, 0], A[len(a):, 2] = b, 1
    f, cx, cy = np.linalg.lstsq(A, np.concatenate([uv[:, 0], uv[:, 1]]), rcond=None)[0]
    off = np.linalg.norm(np.stack([f * a + cx, f * b + cy], 1) - uv, axis=1)
    print("lens: focal %.0f px (%.1f degrees across %d px), centre %.0f, %.0f; landmarks land %.1f px from MediaPipe's (median), %.1f px (95 %%)" % (
        f, np.degrees(2 * np.arctan(height / 2 / f)), height, cx, cy, np.median(off), np.percentile(off, 95)))

    # 3. Which of the model is hair: pictures of the laid-on model from all round, each marked by the segmenter
    #    (the phones' model); a vertex takes the mean of what the pictures that see it say. (The frames themselves
    #    are not used for this: where the head moved during the video they do not lie on the model.)
    laid, turned_n = lay(v), n @ lay.R.T
    head_tris = tpl.tris[np.isin(tpl.tri_subset, [tpl.subset_id(x) for x in (tpl.skin,) + tuple(tpl.skin_extra)])]
    on_head = np.unique(head_tris)
    middle = points[on_head][points[on_head, 2] > mine[13, 2]].mean(0)
    near = (np.linalg.norm(laid - middle, axis=1) < 0.40)[tris].all(1)
    item = item_of(laid, tris[near], vt, tri_uv[near], turned_n, small)
    (score, on_face, on_clothes), weight = seen_as(laid, turned_n, item, middle, (1, 3, 4), debug / "hair_marked.jpg", below=True)
    print("hair: %d of %d vertices (seen by a picture: %d)" % ((score > 0.5).sum(), len(v), (weight > 0).sum()))

    # A small patch that is not hair but has hair all round it is hair (a highlight, a gap in the pictures).
    other = score <= 0.5
    edges = np.concatenate([tris[:, [0, 1]], tris[:, [1, 2]], tris[:, [2, 0]]])
    edges = edges[other[edges].all(1)]
    patch = np.arange(len(v))
    for _ in range(300):
        before = patch.copy()
        low = patch[edges].min(1)
        np.minimum.at(patch, edges[:, 0], low)
        np.minimum.at(patch, edges[:, 1], low)
        patch = patch[patch]
        if (patch == before).all():
            break
    count = np.bincount(patch[other], minlength=len(v))
    closed = other & (count[patch] < 0.03 * max(1, (~other).sum()))
    hairy = np.zeros(len(v), bool)                # ... if most of what it touches is hair
    touch = np.concatenate([tris[:, [0, 1]], tris[:, [1, 2]], tris[:, [2, 0]]])
    border = np.zeros(len(v)), np.zeros(len(v))
    for x, y in ((0, 1), (1, 0)):
        cross = closed[touch[:, x]] & ~closed[touch[:, y]]
        np.add.at(border[0], patch[touch[cross, x]], score[touch[cross, y]] > 0.5)
        np.add.at(border[1], patch[touch[cross, x]], 1.0)
    hairy = closed & (border[0][patch] > 0.8 * np.maximum(border[1][patch], 1))
    score[hairy] = 1.0
    print("patches closed inside the hair: %d vertices" % hairy.sum())
    # What is worn in the hair behind the head (a bow, a clip) belongs to it, however large: cut out, it left a hole with the bare
    # head in it. Told by its place: behind the ears, above the shoulders, nearly all of its border hair.
    ears_at = points[shell_hair.ear_vertices(tpl, points)]
    behind_ears, lobes = np.percentile(ears_at[:, 1], 90), ears_at[:, 2].min()
    left = score <= 0.5
    worn = np.zeros(len(v), bool)
    reach_ = np.bincount(patch[left], minlength=len(v))
    for one in np.nonzero(reach_ >= 40)[0]:
        inside_it = left & (patch == one)
        if reach_[one] > 0.25 * (score > 0.5).sum() or np.percentile(laid[inside_it, 1], 10) < behind_ears or np.percentile(laid[inside_it, 2], 10) < lobes - 0.10:
            continue
        rim = np.concatenate([touch[inside_it[touch[:, 0]] & ~inside_it[touch[:, 1]], 1], touch[inside_it[touch[:, 1]] & ~inside_it[touch[:, 0]], 0]])
        if len(rim) and (score[rim] > 0.5).mean() > 0.8:
            worn |= inside_it
    score[worn] = 1.0
    print("worn in the hair: %d vertices" % worn.sum())
    # Lower than the jaw the hair lies on the shoulders, and the model has the two in one surface: narrow strips and rags of it, half
    # collar and shadow, stood round the shoulders' edge. There only what is wide enough to be a lock stays: an opening, the places
    # 9 mm and more inside the hair and what lies within 12 mm of them.
    low_down = (laid[:, 2] < lobes - 0.05) & (weight > 0)
    long_hair = ((score > 0.5) & low_down).sum() > 0.08 * (score > 0.5).sum()
    if not long_hair:                             # a dark collar taken for hair: black strokes on the back of the neck
        score[low_down] = 0.0
    # (Not of what hangs down the back, seen from behind: there it lies on no shoulder. Nor of what is worn in it.)
    down_back = (score > 0.5) & (laid[:, 1] > behind_ears) & (turned_n[:, 1] > 0.2)
    if worn.any():
        down_back |= (score > 0.5) & (cKDTree(laid[worn]).query(laid)[0] < 0.03)
    kept_ = (score > 0.5) & ((on_clothes < 0.25) | down_back)
    if (kept_ & low_down).sum() > 100:
        within_ = np.zeros(len(v))
        within_[kept_] = cKDTree(laid[~kept_]).query(laid[kept_])[0]
        # What is coloured like the clothes there, not like the hair that hangs there, is no lock either.
        shade_uv = np.zeros((len(v), 2))
        shade_uv[tris.ravel()] = vt[tri_uv.ravel()]
        texel = np.clip((np.stack([1 - shade_uv[:, 1], shade_uv[:, 0]], 1) * small.shape[0]).astype(int), 0, small.shape[0] - 1)
        soft = cv2.cvtColor(cv2.GaussianBlur(small, (0, 0), 3), cv2.COLOR_RGB2LAB).astype(np.float64)[texel[:, 0], texel[:, 1]]
        hanging, cloth = low_down & kept_ & (within_ > 0.025), low_down & (on_clothes > 0.5) & (score < 0.2)
        if hanging.sum() > 200 and cloth.sum() > 200:
            as_hair = like_hair_colour(soft, soft[hanging], soft[cloth])
            down_back &= ~low_down | worn | (within_ > 0.03) | (as_hair > 0.35)
            kept_ &= ~low_down | down_back | (within_ > 0.03) | (as_hair > 0.5)
            within_[:] = 0
            within_[kept_] = cKDTree(laid[~kept_]).query(laid[kept_])[0]
        solid = kept_ & (within_ > 0.009)
        rag = low_down & ~down_back & (score > 0.2) & (cKDTree(laid[solid]).query(laid)[0] > 0.012)
        score[rag] = 0.0
        print("rags about the shoulders: %d vertices" % rag.sum())

    # 4. The hair's part, in the renderer's layout; the cut runs through the texture's alpha.
    # How far inside the hair each vertex is (metres along a straight line to the nearest vertex of the other kind;
    # less than nothing outside it).
    inside = score > 0.5
    near_vertices = np.zeros(len(v), bool)
    near_vertices[np.unique(tris[near])] = True
    depth = np.zeros(len(v))
    depth[inside] = cKDTree(laid[~inside & near_vertices]).query(laid[inside])[0]
    depth[~inside] = -cKDTree(laid[inside & near_vertices]).query(laid[~inside])[0]
    keep = near & (score[tris].max(1) > 0.35) if args.plain_edge else near & (depth[tris].max(1) > -0.008)
    # Only the largest joined piece and pieces a tenth of it: specks are left out.
    label = np.arange(len(v))
    kt = tris[keep]
    for _ in range(300):
        low = label[kt].min(1)
        before = label.copy()
        for k in range(3):
            np.minimum.at(label, kt[:, k], low)
        label = label[label]
        if (label == before).all():
            break
    piece = label[kt[:, 0]]
    sizes = np.bincount(piece, minlength=len(v))
    big = sizes >= max(20, 0.1 * sizes.max())
    kt, kuv = kt[big[piece]], tri_uv[keep][big[piece]]
    print("hair mesh: %d triangles in %d pieces (%d specks left out)" % (len(kt), big.sum(), (sizes > 0).sum() - big.sum()))
    # Long hair ends where the model ends, or at the reach of what is looked at (40 cm): a straight cut. How far each vertex is
    # from that lower edge: over the last 4 cm the hair thins out, strand by strand (below, with the edge's colours).
    sides_ = np.sort(np.concatenate([kt[:, [0, 1]], kt[:, [1, 2]], kt[:, [2, 0]]]), axis=1)
    rims, times = np.unique(sides_, axis=0, return_counts=True)
    end = np.unique(rims[times == 1])
    end = end[(laid[end, 2] < lobes - 0.12) & (score[end] > 0.5)]
    to_end = cKDTree(laid[end]).query(laid)[0] if len(end) > 20 else np.full(len(v), 1.0)

    # Alpha over the whole texture, from every triangle's vertices; then alpha and colour are carried a few pixels
    # past each patch's edge, so that the texture's seams do not open as cracks.
    side = args.texture
    amount = render([DrawItem(positions=np.repeat(score[tris][..., None], 3, axis=2), normals=np.zeros((len(tris), 3, 3)), uvs=vt[tri_uv],
                              tri_ids=np.arange(len(tris), dtype=np.float32))], None, size=(side, side), uv_space=True)
    alpha = np.clip((amount.position[..., 0] - 0.35) / 0.30, 0.0, 1.0)
    colour = np.asarray(Image.fromarray(texture).resize((side, side), Image.LANCZOS))
    if not args.plain_edge:
        # The segmenter's edge is a smooth line a few millimetres wide of the truth: it cuts through locks and keeps
        # the skin between them. Within a band round that edge the texture's own colour decides, texel by texel: what
        # is coloured like this hair stays, what is coloured like this skin goes, and the head shows through. The two
        # colours are learnt from this model: the hair well inside the edge, the skin of the fitted face.
        # (The band reaches 30 mm into the hair and 6 mm out of it.)
        skin_vertex = (cKDTree(points[face]).query(laid)[0] < 0.006) & (score < 0.05)
        # The colour of the bare skin beside each place in the hair (the skin at the temple is not lit as the middle of
        # the face is, and thin hair is measured against the skin it lies on): the middle colour of the nearest
        # bare-skin vertices, each vertex's colour read from the texture; the face's own where none is within 40 mm.
        corner_uv = np.zeros((len(v), 2))
        corner_uv[tris.ravel()] = vt[tri_uv.ravel()]
        at = np.clip((np.stack([1 - corner_uv[:, 1], corner_uv[:, 0]], 1) * small.shape[0]).astype(int), 0, small.shape[0] - 1)
        vertex_lab = cv2.cvtColor(small, cv2.COLOR_RGB2LAB).astype(np.float64)[at[:, 0], at[:, 1]]
        thick_hair = inside & (depth > 0.04) if (inside & (depth > 0.04)).sum() > 500 else inside & (depth > 0.02)
        bare = ~inside & near_vertices & (score < 0.2) & (like_hair_colour(vertex_lab, vertex_lab[thick_hair], vertex_lab[skin_vertex]) < 0.3)
        beside = np.tile(np.median(vertex_lab[skin_vertex], axis=0), (len(v), 1))
        if bare.sum() > 50:
            far, found = cKDTree(laid[bare]).query(laid, k=6)
            closeness = np.clip((0.04 - far[:, 0]) / 0.02, 0.0, 1.0)[:, None]
            beside = closeness * np.median(vertex_lab[bare][found], axis=1) + (1 - closeness) * beside
        in_uv = lambda values: render([DrawItem(positions=values[tris], normals=np.zeros((len(tris), 3, 3)), uvs=vt[tri_uv],
                                                tri_ids=np.arange(len(tris), dtype=np.float32))], None, size=(side, side), uv_space=True)
        maps = in_uv(np.stack([depth, skin_vertex.astype(float), np.zeros(len(v))], 1))
        deep, on_skin = maps.position[..., 0], maps.position[..., 1]
        skin_colour = in_uv(beside / 255.0).position * 255.0
        lab = cv2.cvtColor(colour, cv2.COLOR_RGB2LAB).astype(np.float64)
        well_inside = maps.mask & (deep > 0.04)                  # thick hair, past where short sides thin out
        hair_lab = lab[well_inside if well_inside.sum() > 20000 else maps.mask & (deep > 0.02)]
        skin_lab = lab[maps.mask & (on_skin > 0.95)]
        hm, sm = hair_lab.mean(0), skin_lab.mean(0)
        like_hair = like_hair_colour(lab, hair_lab, skin_lab)
        like_hair = cv2.GaussianBlur(like_hair, (0, 0), 0.8 * side / 4096)
        step = lambda lo, hi_, x: np.clip((x - lo) / (hi_ - lo), 0.0, 1.0) ** 2 * (3 - 2 * np.clip((x - lo) / (hi_ - lo), 0.0, 1.0))
        # Far inside it is hair whatever its colour (a glint is not skin). Not sooner than 30 mm in, though: hair cut
        # short at the sides thins out to bare skin over centimetres, and kept solid there it was a pale patch of the
        # photographed skin lying on the avatar's own. Left to its colour it comes out thin, and the head shows through.
        # Hair that hangs below the jaw (long_hair) is not cut short at the sides: what shows skin inside it is its parting, and that belongs to the
        # picture. Painted over in the hair's colour like a thin side, the parting was a brown smear, and the hairline beside it mud.
        band = (0.008, 0.016) if long_hair else (0.030, 0.045)
        surely = step(*band, deep)
        # Inside the hair, a texel between the two colours is short hair with skin showing through it, and how dark it
        # is says how much hair: halfway from the skin's lightness to the hair's is half hair. Drawn so thin in the
        # hair's own colour, it lies on the avatar's skin as the same shade it had in the photo, and hair cut short at
        # the sides fades out as it does on the person. "The way" is taken in lightness and in the two colour
        # channels alike, and from the colour of the bare skin beside the place (skin_colour): short hair over a pale
        # scalp is hardly darker than the cheek next to it, but it is greyer; and shadow darkens skin without greying
        # it. (By lightness alone and against the middle of the face, the shadowed skin of the temples counted as hair
        # and lay there as a grey film, and with a margin to stop that the short hair itself went.)
        way = np.mean([(skin_colour[..., c] - lab[..., c]) / np.maximum(skin_colour[..., c] - hm[c], span)
                       for c, span in ((0, 25.0), (1, 8.0), (2, 8.0))], axis=0)
        # It comes in over the first 12 mm from the hair's edge: at the edge itself the hair has run out, and what the
        # measure still finds there (the scalp is a little paler than the cheek) would end in a line.
        # Light stubble (the last of the fade above the ear, the sideburn) is only a little of the way, and drawn at that
        # share it could not be seen on the avatar's skin; the share is raised somewhat for the thin end (a power under 1).
        shade = np.clip(way / 0.9, 0.0, 1.0) ** 0.7 * step(0.0, 0.008, deep)
        # Where the segmenter is sure of hair, there is hair, however pale: never less than 0.45 of it. Without this
        # floor the palest of the short hair (above and behind the ear) went altogether, and a band of bare skin lay
        # between the hair and the ear.
        sure_hair = np.clip((amount.position[..., 0] - 0.6) / 0.3, 0.0, 1.0) * step(0.0, 0.008, deep)
        strand = np.maximum(np.maximum(like_hair, shade), 0.45 * sure_hair) * (1 - surely) + surely
        strand *= step(-0.006, -0.004, deep)                     # outside the band: not hair
        if to_end.min() < 0.04:
            grey = cv2.cvtColor(colour, cv2.COLOR_RGB2GRAY).astype(np.float32)
            fine = cv2.GaussianBlur(grey, (0, 0), 1.0 * side / 2048) - cv2.GaussianBlur(grey, (0, 0), 6.0 * side / 2048)
            fine = np.clip(fine / max(float(fine[maps.mask].std()), 1e-3), -2, 2)
            ending = in_uv(np.repeat(to_end[:, None], 3, axis=1)).position[..., 0]
            strand *= step(0.25, 0.75, ending / 0.04 + 0.22 * fine * (ending < 0.04))
        print("the edge by colour: hair %s, skin %s (L a b); in the band %.0f %% of the texels stay" % (
            np.round(hm).astype(int), np.round(sm).astype(int), 100 * (strand[maps.mask & (deep > -0.006) & (deep < 0.030)] > 0.5).mean()))
        # A texel half hair and half skin holds a mix of the two colours, and would edge every strand with skin; so
        # would the skin's texels beside the hair, which the renderer blends in between texels. In and outside the
        # band, whatever is not hair alone takes the colour of the nearest texel that is.
        mixed = maps.mask & (like_hair < 0.6) & (deep < band[1])
        pure = maps.mask & (like_hair >= 0.6)
        _, (py, px_) = distance_transform_edt(~pure, return_indices=True)
        colour = np.where(mixed[..., None], colour[py, px_], colour)
        alpha = strand
        Image.fromarray((np.dstack([like_hair, strand, np.clip(deep * 50 + 0.5, 0, 1)]) * 255).astype(np.uint8)).resize((1024, 1024)).save(debug / "edge.jpg", quality=85)
    if not args.own_colour:
        colour = (np.clip(linear(colour) * gain, 0.0, 1.0) ** (1 / 2.2) * 255).astype(np.uint8)
    covered = cv2.erode(amount.mask.astype(np.uint8), np.ones((3, 3), np.uint8)) > 0
    far, (ny, nx) = distance_transform_edt(~covered, return_indices=True)
    spread = far <= 16 * side / 2048
    alpha = np.where(covered, alpha, np.where(spread, alpha[ny, nx], 0.0))
    colour = np.where((covered | ~spread)[..., None], colour, colour[ny, nx])
    # The model's texture as it is (but for the same light), filled past the edges of its pieces: the skin's colour.
    raw = np.asarray(Image.fromarray(texture).resize((side, side), Image.LANCZOS))
    if not args.own_colour:
        raw = (np.clip(linear(raw) * gain, 0.0, 1.0) ** (1 / 2.2) * 255).astype(np.uint8)
    raw = np.where(covered[..., None], raw, raw[ny, nx])
    rgba = np.dstack([colour, (alpha * 255).astype(np.uint8)])
    pairs, index = np.unique(np.stack([kt.ravel(), kuv.ravel()], 1), axis=0, return_inverse=True)
    pos, nrm, uv2 = laid[pairs[:, 0]], turned_n[pairs[:, 0]], vt[pairs[:, 1]]
    # The fitted head's skull is a guess where no photo saw it (the top and the back), and it can stand out through
    # the measured hair. Where it would, the hair is lifted to two millimetres above it. (Above the ears only: below
    # them the head has no one middle to measure from; the ears themselves are left out of the skull.)
    ears = shell_hair.ear_vertices(tpl, points)                 # the ears stand out from the skull: not part of its reach
    skull = Reach(points, head_tris[~ears[head_tris].any(1)], middle)
    d = pos - middle
    far = np.linalg.norm(d, axis=1)
    least = skull.towards(pos) + 0.002
    lift = (d[:, 2] / np.maximum(far, 1e-9) > -0.2) & (far < least)
    print("hair lifted off the skull: %d of %d vertices, by %.1f mm (middle), %.1f mm at most" % (
        lift.sum(), len(pos), np.median((least - far)[lift]) * 1000 if lift.any() else 0.0, (least - far)[lift].max() * 1000 if lift.any() else 0.0))
    pos = np.where(lift[:, None], middle + d / np.maximum(far, 1e-9)[:, None] * least[:, None], pos)
    # ... and off the head's own surface wherever it lies in or under it (round the ears above all: the measure from
    # the head's middle leaves the ears out, and the hair beside and behind an ear was drawn under the skin, a band of
    # bare skin between hair and ear). Each hair vertex is held 1.5 mm outside the nearest place of the head's skin.
    w3s = np.array([[i, j, 3 - i - j] for i in range(4) for j in range(4 - i)], float) / 3
    skin_cloud = np.einsum("wk,tkd->twd", w3s, points[head_tris]).reshape(-1, 3)
    skin_normal = np.cross(points[head_tris[:, 1]] - points[head_tris[:, 0]], points[head_tris[:, 2]] - points[head_tris[:, 0]])
    skin_normal = np.repeat(skin_normal / np.maximum(np.linalg.norm(skin_normal, axis=1, keepdims=True), 1e-12), len(w3s), axis=0)
    for _ in range(2):
        gap, hit = cKDTree(skin_cloud).query(pos)
        above = ((pos - skin_cloud[hit]) * skin_normal[hit]).sum(1)
        low = (gap < 0.012) & (above < 0.0015)
        pos = np.where(low[:, None], pos + (0.0015 - above)[:, None] * skin_normal[hit], pos)
    print("hair held off the head's surface: %d vertices" % low.sum())
    # The short hair goes onto the skin, and the hair's own mesh keeps what stands off it. How high the hair stands
    # over the head at each of the model's vertices: under 1.5 mm it is the skin's (painted on it, paint_scalp), over
    # 4 mm the mesh's, between the two it passes from one to the other.
    if not args.no_scalp and (avatar / "M_Face.rgba").exists():
        gap_v, hit_v = cKDTree(skin_cloud).query(laid)
        over = ((laid - skin_cloud[hit_v]) * skin_normal[hit_v]).sum(1)          # (not `height`: that is the frames')
        stands = np.clip((over - 0.0015) / 0.0025, 0.0, 1.0)
        stands = np.where(gap_v > 0.03, 1.0, stands * stands * (3 - 2 * stands))
        painted, local_gain = paint_scalp(avatar, tpl, points, laid, tris[near], vt, tri_uv[near], colour, alpha, raw,
                                          hairish=np.clip((score - 0.1) / 0.3, 0.0, 1.0))
        # The same correction, place by place, on the hair's own texture (see paint_scalp).
        by_place = render([DrawItem(positions=local_gain(laid)[tris], normals=np.zeros((len(tris), 3, 3)), uvs=vt[tri_uv],
                                    tri_ids=np.arange(len(tris), dtype=np.float32))], None, size=(side, side), uv_space=True)
        gain_map = np.where(by_place.mask[..., None], by_place.position, by_place.position[ny, nx])
        colour = np.clip(colour * gain_map, 0, 255).astype(np.uint8)
        held = render([DrawItem(positions=np.repeat(stands[tris][..., None], 3, axis=2), normals=np.zeros((len(tris), 3, 3)), uvs=vt[tri_uv],
                                tri_ids=np.arange(len(tris), dtype=np.float32))], None, size=(side, side), uv_space=True).position[..., 0]
        held = np.where(covered, held, held[ny, nx])
        # Thick hair stays with the mesh even where it lies close to the head: the skin's material lights what is painted
        # on it as skin (light scattered under it, reddened), and dark hair painted there came out reddish brown at the
        # back of the head. The skin carries the thin hair only, the mesh the rest.
        held = np.maximum(held, np.clip((alpha - 0.75) / 0.2, 0.0, 1.0))
        rgba = np.dstack([colour, (alpha * held * 255).astype(np.uint8)])
        print("the hair onto the skin: %d texels of the head's skin are hair now; the hair's mesh keeps %.0f %% of its hair (where it stands "
              "off the head)" % (painted, 100 * (alpha * held).sum() / max(alpha.sum(), 1e-9)))
    to_renderer = lambda p: np.stack([p[:, 0], p[:, 2], -p[:, 1]], 1).astype("<f4")
    hold = None
    if args.no_scalp:
        anchors = np.full(len(pairs), -1)
    else:
        anchors = tie_to_head(avatar, to_renderer(pos).astype(np.float64))
        hold = check_hold(avatar, to_renderer(pos).astype(np.float64), anchors)
    (avatar / f"hair_{args.name}.u8").write_bytes(b"".join([
        to_renderer(pos).tobytes(), to_renderer(nrm).tobytes(), np.stack([uv2[:, 0], 1 - uv2[:, 1]], 1).astype("<f4").tobytes(),
        anchors.astype("<i4").tobytes(), index.astype("<u4").tobytes()]))
    (avatar / f"hair_{args.name}.rgba").write_bytes(rgba.tobytes())
    # A `scan` line, not `hair`: drawn as it was photographed, its edge laid over the head (materials/hairscan.mat).
    line = f"scan hair_{args.name}.u8 {len(pairs)} {index.size} hair_{args.name}.rgba {side} {side}\n"
    eyes = {name: lay(np.linalg.inv(pose_camera(poses[name], f, cx, cy, width, height, 0.1, 10, flipped).view)[:3, 3][None])[0] for name in files}
    (args.capture / "lay.json").write_text(json.dumps({
        "R": lay.R.tolist(), "s": lay.s, "t": lay.t.tolist(), "focal": f, "cx": cx, "cy": cy, "flipped": flipped,
        "hair_line": line.strip(), "hold": hold, "eyes": {k: e.tolist() for k, e in eyes.items()}}, indent=1))
    if args.no_sheet:
        print("hair written; no sheet (--no-sheet)")
        return

    flip = np.diag([1.0, -1.0, -1.0])

    def frame_view(name: str, shrink: int = 2) -> View:
        """A frame as a view of the head: its picture and its camera in the head's axes, in metres."""
        picture = Image.open(args.frames / name).convert("RGB")
        picture = picture.resize((picture.width // shrink, picture.height // shrink), Image.LANCZOS)
        view = np.linalg.inv(poses[name])
        if flipped:
            view = np.diag([1.0, -1.0, -1.0, 1.0]) @ view
        R = flip @ view[:3, :3] @ lay.R.T
        t = flip @ (lay.s * view[:3, 3] - view[:3, :3] @ lay.R.T @ lay.t)
        K = np.array([[f / shrink, 0, cx / shrink], [0, f / shrink, cy / shrink], [0, 0, 1]])
        return View(image=np.asarray(picture), obs=None, fov_y_deg=float(np.degrees(2 * np.arctan(picture.height * shrink / 2 / f))), K=K, R=R, t=t)

    listing = {x["file"]: x["seconds"] for x in json.loads((args.frames / "frames.json").read_text())["frames"]}
    still = [k for k in files if listing.get(k, 0.0) >= args.still_after]

    # Today's method fed with the same video: the shell over the scalp (avatarproto/hair.py, what the phones make
    # from the three photos), from frames all round the head. Their cameras are the model's, carried to the head.
    shell_line = None
    if args.shell:
        import hair_shell
        from types import SimpleNamespace

        def angles(name):
            d = eyes[name] - middle
            return np.degrees(np.arctan2(d[0], -d[1])), np.degrees(np.arcsin(d[2] / np.linalg.norm(d)))

        chosen = []
        for yaw, pitch in [(y, 12.0) for y in range(-180, 180, 30)] + [(y, 50.0) for y in (0, 90, 180, -90)]:
            apart = lambda k: abs((angles(k)[0] - yaw + 180) % 360 - 180) + abs(angles(k)[1] - pitch)
            name = min(still, key=apart)
            if apart(name) < 25 and name not in chosen:
                chosen.append(name)
        views = []
        for name in chosen:
            one = frame_view(name)
            if (one.R @ np.array([0.0, -1.0, 0.0]))[2] < -0.6:             # the face looks at this camera
                c = mine @ one.R.T + one.t
                one.obs = SimpleNamespace(points=np.stack([one.K[0, 0] * c[:, 0] / c[:, 2] + one.K[0, 2], one.K[1, 1] * c[:, 1] / c[:, 2] + one.K[1, 2]], 1))
            views.append(one)
        views.sort(key=lambda x: x.obs is None)                           # a frontal one first: the mouth's height is read from it
        # avatarproto/hair.py make()'s steps; hair that hangs below the head is left out (with no depth sensor there
        # is no curtain to carry it, and laid on the neck and shoulders it is not this hair).
        classes = hair_shell.segment(views)
        seen_hair = shell_hair.observe(tpl, points, views, classes, use_depth=False)
        sh = shell_hair.shell(tpl, points, seen_hair)
        if sh.notes["hangs_down"]:
            sh = shell_hair.shell(tpl, points, shell_hair.observe(tpl, points, views, classes, use_depth=False, outline_above=seen_hair["floor"] + 0.02),
                                  carry_hanging=False)
        shell_texture, shell_share = shell_hair.bake(tpl, points, sh, views, classes, size=1024)
        corner_uv = sh.tri_uv.reshape(-1, 2)
        keys, where = np.unique(np.concatenate([sh.tris.reshape(-1, 1).astype(np.float64), np.round(corner_uv * 16384)], 1), axis=0, return_inverse=True)
        first = np.zeros(len(keys), int)
        first[where] = np.arange(len(where))
        at = sh.tris.ravel()[first]
        (avatar / f"hair_{args.name}_shell.u8").write_bytes(b"".join([
            to_renderer(sh.positions[at]).tobytes(), to_renderer(sh.normals[at]).tobytes(),
            np.stack([corner_uv[first, 0], 1 - corner_uv[first, 1]], 1).astype("<f4").tobytes(),
            np.full(len(keys), -1, "<i4").tobytes(), where.astype("<u4").tobytes()]))
        (avatar / f"hair_{args.name}_shell.rgba").write_bytes(np.ascontiguousarray(shell_texture).tobytes())
        shell_line = f"hair hair_{args.name}_shell.u8 {len(keys)} {where.size} hair_{args.name}_shell.rgba {shell_texture.shape[1]} {shell_texture.shape[0]}\n"
        print("shell from %d frames: hair on %d vertices, typical thickness %.1f mm, most %.1f mm; %.0f %% of its texture from the frames" % (
            len(views), sh.notes["hair_vertices"], sh.notes["typical_mm"], sh.notes["most_mm"], 100 * shell_share))

    # The sheet: the video's frames, the hair from the three photos, the hair from the model. The camera stands
    # further back than the scene's own, so that the whole hair is in the picture; the last column looks from above.
    job = (avatar / "avatar.job").read_text()
    without = "".join(l + "\n" for l in job.splitlines() if not l.startswith(("hair ", "scan ")))
    own = "".join(l + "\n" for l in job.splitlines() if l.startswith("hair "))

    def draw(hair_lines: str) -> np.ndarray:
        (avatar / "avatar.job").write_text(without + hair_lines + "lens 85.0 %.2f 2.0\n" % args.distance)
        level = render_device_avatar.render(avatar, args.scene, args.size, FRAMES)
        (avatar / "avatar.job").write_text(without + hair_lines + "lens 85.0 %.2f %.1f\n" % (args.distance, ABOVE))
        above = render_device_avatar.render(avatar, args.scene, args.size, [(0.0, {})])
        return np.concatenate(list(level) + list(above), axis=1)

    try:
        today, captured = draw(own), draw(line)
        from_frames = draw(shell_line) if shell_line else None
    finally:
        (avatar / "avatar.job").write_text(job)

    # How much each hair is the video's: drawn from the frames' own cameras, the pixels it covers against the
    # pixels the segmenter marks as hair in the frame (the overlap over the union, 1 when they are the same).
    bald = template_items(tpl, points)
    rows = [("the three photos", own), ("the video, today's method", shell_line), ("the video, Object Capture", line)]
    scores = {label: [] for label, text in rows if text}
    pieces = {label: [read_hair(avatar, l) for l in text.splitlines()] for label, text in rows if text}
    for name in still[::3]:
        one = frame_view(name, 4)
        marked = class_masks(one.image, (1,))[0] > 0.5
        if marked.sum() < 500:
            continue
        for label, items in pieces.items():
            drawn = render(bald + items, one.camera()).tri_id >= 999999
            scores[label].append((drawn & marked).sum() / max(1, (drawn | marked).sum()))
    for label, values in scores.items():
        print("like the video's hair, %s: %.2f (middle of %d frames; worst tenth %.2f)" % (label, np.median(values), len(values), np.percentile(values, 10)))
    (args.capture / "likeness.json").write_text(json.dumps({k: [float(x) for x in vals] for k, vals in scores.items()}))

    tiles = []
    for angle, height_angle in [(a, 8.0) for a in ANGLES] + [(0.0, ABOVE)]:
        def apart(name):
            d = eyes[name] - middle
            yaw = np.degrees(np.arctan2(d[0], -d[1]))
            pitch = np.degrees(np.arcsin(d[2] / np.linalg.norm(d)))
            return abs((yaw - angle + 180) % 360 - 180) + abs(pitch - height_angle)
        name = min(eyes, key=apart)
        picture = np.asarray(Image.open(args.frames / name).convert("RGB"))
        view = np.linalg.inv(poses[name])
        if flipped:
            view = np.diag([1.0, -1.0, -1.0, 1.0]) @ view
        c = lay.back(middle[None])[0] @ view[:3, :3].T + view[:3, 3]
        u, w_ = f * c[0] / -c[2] + cx, f * -c[1] / -c[2] + cy
        half = int(f * (0.20 / lay.s) / -c[2])
        padded = np.pad(picture, ((half * 2, half * 2), (half * 2, half * 2), (0, 0)), constant_values=40)
        x0, y0 = int(u) + half, int(w_) + half
        tiles.append(np.asarray(Image.fromarray(padded[y0:y0 + 2 * half, x0:x0 + 2 * half]).resize((args.size, args.size), Image.LANCZOS)))
    sheet = np.concatenate([np.concatenate(tiles, axis=1), today] + ([from_frames] if from_frames is not None else []) + [captured])
    Image.fromarray(sheet).save(args.avatar / f"hair_{args.name}.jpg", quality=90)
    print("wrote", args.avatar / f"hair_{args.name}.jpg")


if __name__ == "__main__":
    main()
