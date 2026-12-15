"""The person's own front teeth on an avatar, from a video in which they bare them close to the camera (README, "Kendi dişleri").

    own_teeth.py <video> <library avatar folder> <new library avatar folder> [--name "..."] [--frame n] [--sheet s.jpg]
                 [--tongue outline.json]

The avatar's teeth are the template's: 32 separate meshes, alike for everyone, in one colour. Object Capture was tried on
such a video first (15 Dec 2026): the phone saw the teeth from within 16 degrees only, and what came out was one curtain of
upper teeth, lower teeth and lips, which cannot open. But its picture, and the video's, hold every tooth sharp. So the
template's teeth stay what moves and what is seen from the side, and the six front teeth of each row take from the picture:

  - where each tooth stands and how wide it is (the template's is moved and scaled sideways, the gums with it),
  - the line of its biting edge with its corners (the crown's lower part follows it),
  - its picture: every point of the tooth's surface looks up the pixel it is seen at, in the teeth's own texture
    coordinates (assets/core/render_ict/uvs.f32), written as M_Teeth.rgba (2048 x 2048). What the picture does not show
    (the back, the sides, the root) takes the tooth's nearest pixel, the teeth further back the canine's colour.

The picture's light is the room's (here warm): the texture is scaled so that the upper front teeth have the template's
tooth colour on average; what differs from tooth to tooth and within a tooth stays the person's.

The frame: of those with the teeth together and bared towards the camera, the sharpest between the lips. Teeth are
told from the rest by their redness (as core/src/control.cpp, avc_mouth_inside) and from each other by where they
narrow. How large: the pupils' distance on the avatar and in the picture, with the teeth nearer to the camera by what
their size against the eyes' says over frames from different distances.

--tongue: the tongue's picture too, from a frame in which it is put out flat. The file says where: {"frame": n, "rows": [[y,
left x, right x], ...]}, in the frame's pixels from the tip (largest y) to as far back as it shows; marked by hand. The
template's tongue keeps its shape and takes the picture between those lines, tip to tip, side to side (M_GumsTongue.rgba);
the gums keep the template's colour.

Needs a close, sharp picture: the mouth some 500 px across, the gum line visible. It does not flip the video: a mirrored
one would swap left and right.
"""
from __future__ import annotations

import argparse
import heapq
import json
import shutil
import sys
from pathlib import Path

import cv2
import numpy as np
from scipy import ndimage
from scipy.spatial import cKDTree

ROOT = Path(__file__).resolve().parent.parent
STATIC = ROOT / "assets/core/render_ict"
MODEL = ROOT / "ios-capture/Resources/face_landmarker.task"
sys.path.insert(0, str(ROOT / "tools"))
INNER = [78, 191, 80, 81, 82, 13, 312, 311, 310, 415, 308, 324, 318, 402, 317, 14, 87, 178, 88, 95]
WIDE, HIGH, ZOOM = 1600, 700, 2.5          # the levelled close-up, px, and how far it is enlarged
TEX = 2048



def landmarks(video: Path):
    """Frame number, picture, 478 points (px), jawOpen, for the frames with the teeth bared."""
    import mediapipe as mp
    from mediapipe.tasks import python as tasks
    from mediapipe.tasks.python import vision
    finder = vision.FaceLandmarker.create_from_options(vision.FaceLandmarkerOptions(
        base_options=tasks.BaseOptions(model_asset_path=str(MODEL)), num_faces=1, output_face_blendshapes=True,
        output_facial_transformation_matrixes=True))
    film, k = cv2.VideoCapture(str(video)), -1
    while True:
        ok, frame = film.read()
        if not ok:
            return
        k += 1
        rgb = cv2.cvtColor(frame, cv2.COLOR_BGR2RGB)
        seen = finder.detect(mp.Image(image_format=mp.ImageFormat.SRGB, data=rgb))
        if not seen.face_landmarks:
            continue
        h, w = rgb.shape[:2]
        p = np.array([[q.x * w, q.y * h] for q in seen.face_landmarks[0]])
        shapes = {c.category_name: c.score for c in seen.face_blendshapes[0]}
        turn = seen.facial_transformation_matrixes[0][:3, :3]
        yaw, pitch = np.degrees(np.arctan2(turn[0, 2], turn[2, 2])), np.degrees(np.arcsin(-turn[1, 2]))
        yield k, rgb, p, shapes, yaw, pitch


def pick(video: Path, wanted: int | None):
    best = None
    for k, rgb, p, shapes, yaw, pitch in landmarks(video):
        if wanted is not None:
            if k == wanted:
                return k, rgb, p, yaw, pitch
            continue
        eyes = np.linalg.norm(p[33] - p[263])
        if shapes["jawOpen"] > 0.12 or np.linalg.norm(p[13] - p[14]) / eyes < 0.15 or abs(yaw) > 4 or abs(pitch) > 7:
            continue
        x0, x1, y0, y1 = int(p[78][0]), int(p[308][0]), int(p[13][1]), int(p[14][1])
        mouth = cv2.resize(cv2.cvtColor(rgb[y0:y1, x0:x1], cv2.COLOR_RGB2GRAY), (400, 90))
        sharp = cv2.Laplacian(mouth, cv2.CV_64F).var()
        if best is None or sharp > best[0]:
            best = (sharp, k, rgb, p, yaw, pitch)
    if best is None:
        raise SystemExit("own teeth: no frame with the teeth together, bared and towards the camera")
    return best[1:]


def level(rgb, p):
    across = p[263] - p[33]
    middle = (p[78] + p[308]) / 2
    m = cv2.getRotationMatrix2D(tuple(map(float, middle)), np.degrees(np.arctan2(across[1], across[0])), ZOOM)
    m[:, 2] += np.array([WIDE / 2, HIGH / 2 - 20]) - middle
    return cv2.warpAffine(rgb, m, (WIDE, HIGH), flags=cv2.INTER_CUBIC), p @ m[:, :2].T + m[:, 2]


def separate(picture, q):
    """A label per pixel: 1..6 the upper front teeth from the picture's left, 7..12 the lower ones; 0 none."""
    soft = cv2.GaussianBlur(picture.astype(np.float32), (0, 0), 2)
    red = (soft[..., 0] - soft[..., 1]) / np.maximum(soft[..., 0], 1)
    light = soft @ np.float32([0.299, 0.587, 0.114])
    lips = np.zeros(red.shape, np.uint8)
    cv2.fillPoly(lips, [q[INNER].astype(np.int32)], 1)
    lips = cv2.dilate(lips, np.ones((41, 41)))        # the lip over the upper teeth is found a little low
    tooth = (red < 0.405) & (light > 70) & (lips > 0)
    deep = ndimage.gaussian_filter(ndimage.distance_transform_edt(ndimage.binary_opening(tooth, iterations=3)), 5)
    tops = (deep == ndimage.maximum_filter(deep, size=(95, 61))) & (deep > 12)
    seeds, n = ndimage.label(ndimage.binary_dilation(tops, iterations=3))
    if n < 12:
        raise SystemExit(f"own teeth: only {n} teeth were told apart in the picture")
    centres = np.array(ndimage.center_of_mass(tops, seeds, range(1, n + 1)))
    size = ndimage.maximum(deep, seeds, range(1, n + 1))
    midline = np.median(centres[:, 1])
    # The rows: the line where the teeth meet is the darkest way across between them.
    split = np.median(centres[:, 0])
    rows = [np.where(centres[:, 0] < split)[0], np.where(centres[:, 0] >= split)[0]]
    marks = np.zeros(red.shape, np.int32)
    chosen = []
    for r, row in enumerate(rows):
        row = row[np.argsort(centres[row, 1])]
        # The six about the midline: three to either side of the gap nearest to the mouth's middle.
        gap = min(range(1, len(row)), key=lambda i: abs((centres[row[i - 1], 1] + centres[row[i], 1]) / 2 - (q[78, 0] + q[308, 0]) / 2))
        six = row[max(gap - 3, 0):gap + 3]
        if len(six) != 6:
            raise SystemExit("own teeth: the six front teeth of the %s row were not all told apart" % ("upper" if r == 0 else "lower"))
        others = [k for k in row if k not in six]
        for j, k in enumerate(six):
            marks[seeds == k + 1] = 1 + 6 * r + j
        for j, k in enumerate(others):
            marks[seeds == k + 1] = 20 + 6 * r + j
        chosen.append(six)
    # Every tooth pixel goes to the seed it reaches without leaving the teeth, over the widest places first.
    wide = red < 0.435
    body = ndimage.binary_opening((wide & (light > 62) & (lips > 0)), iterations=2)
    inner = ndimage.gaussian_filter(ndimage.distance_transform_edt(body), 2)
    hill = red * 60 - np.minimum(inner, 40)
    flooded = np.where(body & (marks < 99), marks, 0)
    edge = [(hill[y, x], y, x) for y, x in np.argwhere(flooded > 0)]
    heapq.heapify(edge)
    while edge:                                 # a flood from the seeds, the lowest place first
        level_now, y, x = heapq.heappop(edge)
        for v, u in ((y - 1, x), (y + 1, x), (y, x - 1), (y, x + 1)):
            if 0 <= v < HIGH and 0 <= u < WIDE and body[v, u] and not flooded[v, u]:
                flooded[v, u] = flooded[y, x]
                heapq.heappush(edge, (max(level_now, hill[v, u]), v, u))
    flooded[flooded > 12] = 0
    for k in range(1, 13):                      # one piece each, without holes
        parts, n = ndimage.label(ndimage.binary_opening(flooded == k, iterations=3))
        if n:
            largest = 1 + int(np.argmax(ndimage.sum(parts > 0, parts, range(1, n + 1))))
            flooded[flooded == k] = 0
            flooded[ndimage.binary_fill_holes(parts == largest)] = k
    # A tooth behind a canine, as bright as it and without a dark line between them, flows into it: the canine then is
    # much wider than the one on the other side, and is cut to that one's width.
    for left, right in ((1, 6), (7, 12)):
        x = [np.percentile(np.argwhere(flooded == k)[:, 1], [1, 99]) for k in (left, right)]
        width = [b - a for a, b in x]
        column = np.arange(WIDE)[None, :]
        if width[0] > 1.35 * width[1]:
            flooded[(flooded == left) & (column < x[0][1] - width[1])] = 0
        elif width[1] > 1.35 * width[0]:
            flooded[(flooded == right) & (column > x[1][0] + width[0])] = 0
    return flooded, red


def mesh():
    count = int((STATIC / "mesh.txt").read_text().split()[0])
    index = np.fromfile(STATIC / "indices.u32", "<u4")
    part = {}
    for line in (STATIC / "parts.txt").read_text().splitlines():
        f = line.split()
        part[f[0]] = index[int(f[2]):int(f[2]) + int(f[3])].reshape(-1, 3).astype(np.int64)
    names = (STATIC / "blendshapes.txt").read_text().split()
    jaw = np.memmap(STATIC / "deltas.f32", "<f4", mode="r").reshape(len(names), count, 3)[names.index("jawOpen")]
    return count, part, np.linalg.norm(np.asarray(jaw), axis=1), np.fromfile(STATIC / "uvs.f32", "<f4").reshape(-1, 2)


def single_teeth(triangles, pos, travel):
    """The template's 32 teeth: for each row, from the picture's left (the avatar's right), the vertices of each tooth."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    used = np.unique(triangles)
    to = np.full(triangles.max() + 1, -1)
    to[used] = np.arange(len(used))
    t = to[triangles]
    a, b = np.r_[t[:, 0], t[:, 1]], np.r_[t[:, 1], t[:, 2]]
    n, which = connected_components(coo_matrix((np.ones(len(a)), (a, b)), shape=(len(used),) * 2), directed=False)
    teeth = [used[which == k] for k in range(n)]
    rows = [[], []]
    for v in teeth:
        rows[int(travel[v].mean() > 0.3 * travel[used].max())].append(v)
    # Round the arch: by the angle about a point behind the front teeth.
    for r in (0, 1):
        back = min(pos[v][:, 2].mean() for v in rows[r])
        rows[r].sort(key=lambda v: np.arctan2(pos[v][:, 0].mean(), pos[v][:, 2].mean() - back + 0.001))
    return rows


def profile(x, y, at, lowest):
    """The furthest y (lowest or highest) of points within each of the bins round `at`."""
    half = (at[1] - at[0]) * 0.8
    out = np.full(len(at), np.nan)
    for k, c in enumerate(at):
        near = np.abs(x - c) <= half
        if near.any():
            out[k] = y[near].min() if lowest else y[near].max()
    good = np.isfinite(out)
    return np.interp(at, at[good], out[good])


def texels(triangles, uv, value, owner_of):
    """For every texel of a part: the value (3 numbers a vertex) there, and whose it is (-1: nobody's)."""
    where = np.zeros((TEX, TEX, value.shape[1]), np.float32)
    owner = np.full((TEX, TEX), -1, np.int32)
    for t in triangles:
        c = uv[t].astype(np.float64) * TEX - 0.5
        x0, y0 = np.maximum(np.floor(c.min(0)).astype(int) - 1, 0)
        x1, y1 = np.minimum(np.ceil(c.max(0)).astype(int) + 1, TEX - 1)
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
        d = (c[1, 1] - c[2, 1]) * (c[0, 0] - c[2, 0]) + (c[2, 0] - c[1, 0]) * (c[0, 1] - c[2, 1])
        if abs(d) < 1e-9:
            continue
        w0 = ((c[1, 1] - c[2, 1]) * (gx - c[2, 0]) + (c[2, 0] - c[1, 0]) * (gy - c[2, 1])) / d
        w1 = ((c[2, 1] - c[0, 1]) * (gx - c[2, 0]) + (c[0, 0] - c[2, 0]) * (gy - c[2, 1])) / d
        w2 = 1 - w0 - w1
        inside = (w0 >= -0.02) & (w1 >= -0.02) & (w2 >= -0.02)
        where[gy[inside], gx[inside]] = (w0[..., None] * value[t[0]] + w1[..., None] * value[t[1]] + w2[..., None] * value[t[2]])[inside]
        owner[gy[inside], gx[inside]] = owner_of[t[0]]
    return where, owner


def as_rgba(linear, owner):
    nearest = ndimage.distance_transform_edt(owner < 0, return_distances=False, return_indices=True)
    out = np.full((TEX, TEX, 4), 255, np.uint8)
    out[..., :3] = np.round(np.clip(linear[nearest[0], nearest[1]], 0, 1) ** (1 / 2.2) * 255)
    return out


def part_colour(name):
    line = next(l for l in (STATIC / "parts.txt").read_text().splitlines() if l.startswith(name + " "))
    return np.array([float(x) for x in line.split()[4:7]]) ** 2.2


def tongue_picture(video: Path, marks: dict, triangles, uv, pos):
    """M_GumsTongue.rgba: the tongue from the video's frame, the rest in the template's colour."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    film = cv2.VideoCapture(str(video))
    film.set(cv2.CAP_PROP_POS_FRAMES, marks["frame"])
    ok, frame = film.read()
    if not ok:
        raise SystemExit("own teeth: the tongue's frame is not in the video")
    rgb = (cv2.cvtColor(frame, cv2.COLOR_BGR2RGB).astype(np.float32) / 255) ** 2.2
    outline = np.array(sorted(marks["rows"]), float)                       # by y: from the back to the tip
    n = len(pos)
    a, b = np.r_[triangles[:, 0], triangles[:, 1]], np.r_[triangles[:, 1], triangles[:, 2]]
    _, piece = connected_components(coo_matrix((np.ones(len(a)), (a, b)), shape=(n, n)), directed=False)
    # The tongue: the piece that rises highest in the middle of the lower jaw, behind its teeth.
    best = None
    for k in np.unique(piece[triangles]):
        q = pos[piece == k]
        if np.abs(q[:, 0]).max() < 24 and np.ptp(q[:, 0]) > 30 and (best is None or q[:, 1].max() > best[0]):
            best = (q[:, 1].max(), k)
    tongue = piece == best[1]
    where, owner = texels(triangles, uv, pos, np.where(tongue, 1, 0))
    out = np.zeros((TEX, TEX, 3), np.float32)
    out[owner == 0] = part_colour("M_GumsTongue")
    at, q = where[owner == 1], pos[tongue]
    steps = np.linspace(q[:, 2].min(), q[:, 2].max(), 24)
    half = np.array([np.abs(q[np.abs(q[:, 2] - z) < 4.0][:, 0]).max() for z in steps])
    along = (at[:, 2] - steps[0]) / (steps[-1] - steps[0])                   # 0 at the back, 1 at the tip
    aside = np.clip(at[:, 0] / np.interp(at[:, 2], steps, half), -1, 1)
    y = outline[0, 0] + np.clip(along, 0, 0.99) * (outline[-1, 0] - outline[0, 0])
    left, right = np.interp(y, outline[:, 0], outline[:, 1]), np.interp(y, outline[:, 0], outline[:, 2])
    x = (left + right) / 2 + aside * 0.95 * (right - left) / 2
    colour = np.stack([ndimage.map_coordinates(rgb[..., c], [y, x], order=1, mode="nearest") for c in range(3)], 1)
    # Its wet gleams, but not its grain: what is brighter than its surroundings by much is brought down to them.
    blurred = np.stack([ndimage.map_coordinates(ndimage.gaussian_filter(rgb[..., c], 12), [y, x], order=1, mode="nearest") for c in range(3)], 1)
    made = np.minimum(colour, 1.25 * blurred)
    # Put out, it was lit far more than the teeth: it gets nearly twice the brightness of the template's
    # dark red tongue (the mouth's shade is the renderer's), with its own colour and grain.
    weight = np.float32([0.2126, 0.7152, 0.0722])
    out[owner == 1] = made * 1.9 * (part_colour("M_GumsTongue") @ weight) / (np.median(made, axis=0) @ weight)
    return as_rgba(out, owner)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("video", type=Path)
    ap.add_argument("avatar", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--name")
    ap.add_argument("--frame", type=int)
    ap.add_argument("--sheet", type=Path)
    ap.add_argument("--tongue", type=Path)
    a = ap.parse_args()
    source, target = a.avatar / "avatar", a.out / "avatar"
    if a.out.resolve() == a.avatar.resolve():
        raise SystemExit("own teeth: give another folder for the new avatar")

    k, rgb, p, yaw, pitch = pick(a.video, a.frame)
    picture, q = level(rgb, p)
    label, _ = separate(picture, q)
    print(f"own teeth: frame {k}, head turned {yaw:.1f} and {pitch:.1f} degrees, eyes {np.linalg.norm(p[33] - p[263]):.0f} px apart")

    count, part, travel, uv = mesh()
    pos = np.fromfile(source / "positions.f32", "<f4").reshape(-1, 3)[:count].astype(np.float64) * 1000
    nrm = np.fromfile(source / "normals.f32", "<f4").reshape(-1, 3)[:count].copy()
    teeth = part["M_Teeth"]
    rows = single_teeth(teeth, pos, travel)
    from teeth_from_video import avatar_pupils_mm
    pupils = avatar_pupils_mm(source)
    # px per mm at the front teeth. The eyes' px per mm, times how much nearer the teeth are: 1.146 at 235 mm from the
    # eyes (the central incisors' width against the eyes', over frames with the eyes 632 to 757 px apart), as 30 mm nearer.
    eye_scale = ZOOM * np.linalg.norm(p[468] - p[473]) / pupils
    far = 235.0 * (730.0 / np.linalg.norm(p[33] - p[263]))
    scale = eye_scale * far / (far - 30.0)
    near = far - 30.0
    print(f"own teeth: {scale:.1f} px per mm at the front teeth, pupils {pupils:.1f} mm apart")

    new = pos.copy()
    rng = np.random.default_rng(0)
    moved_at, moved_by = [[], []], [[], []]
    fits = []                                    # per fitted tooth: vertices, label, mapping
    tilt = None
    plans = []
    for r in (0, 1):
        six = rows[r][5:11]                       # of the sixteen: canine to canine
        mid = np.concatenate([six[2], six[3]])
        edge = pos[mid][:, 1].min() if r == 0 else pos[mid][:, 1].max()
        front = pos[mid][:, 2].max()
        at = [np.argwhere(label == 1 + 6 * r + j) for j in range(6)]           # (row, column)
        cx = (at[2][:, 1].max() + at[3][:, 1].min()) / 2
        cy = np.mean([np.percentile(at[j][:, 0], 99 if r == 0 else 1) for j in (2, 3)])
        centre = (pos[six[2]][:, 0].max() + pos[six[3]][:, 0].min()) / 2
        plans.append(dict(r=r, six=six, at=at, cx=cx, cy=cy, edge=edge, front=front, centre=centre))
    # A head tipped towards or away from the camera raises or lowers the teeth further back, in both rows alike; the
    # template's canines say how much: what both rows differ by in the same direction is the tip.
    off = []
    for g in plans:
        for j in (0, 5):
            v, px = g["six"][j], g["at"][j]
            deep = g["front"] - pos[v][:, 2].max()
            tip = pos[v][:, 1].min() if g["r"] == 0 else pos[v][:, 1].max()
            seen = g["edge"] - (np.percentile(px[:, 0], 99 if g["r"] == 0 else 1) - g["cy"]) / scale * (1 + deep / near)
            off.append((g["r"], (seen - tip) / deep))
    tilt = np.mean([np.mean([o for r, o in off if r == 0]), np.mean([o for r, o in off if r == 1])])
    print(f"own teeth: the head's tip towards the camera: {np.degrees(np.arctan(tilt)):.1f} degrees")

    for g in plans:
        r, six = g["r"], g["six"]

        def to_mm(X, Y, deep, g=g):
            f = (1 + deep / near) / scale
            return g["centre"] + (X - g["cx"]) * f, g["edge"] - (Y - g["cy"]) * f - tilt * deep

        for j, v in enumerate(six):
            px = g["at"][j]
            deep = g["front"] - pos[v][:, 2].max()
            X, Y = to_mm(px[:, 1].astype(float), px[:, 0].astype(float), deep)
            tip = pos[v][:, 1].min() if r == 0 else pos[v][:, 1].max()
            crown = np.abs(pos[v][:, 1] - tip) < 8.5
            own = pos[v][crown]
            f = teeth[np.isin(teeth[:, 0], v)]                       # points all over it: its corners are far apart
            u = rng.random((len(f), 60, 2))
            u = np.where(u.sum(2, keepdims=True) > 1, 1 - u, u)
            dense = (pos[f[:, 0]][:, None] * (1 - u.sum(2, keepdims=True)) + pos[f[:, 1]][:, None] * u[..., :1] + pos[f[:, 2]][:, None] * u[..., 1:]).reshape(-1, 3)
            # Sideways, height by height: the template's teeth narrow towards the gum sooner than a person's, and one
            # width for all of a tooth left gaps between them. Below 2 mm from the biting edge the width at 2 mm holds
            # (the corners are the edge's), above what the picture shows its last one.
            toward = 1 if r == 0 else -1
            tall = np.ptp(np.percentile(Y, [1, 99]))
            steps = np.arange(2.0, max(tall - 0.8, 3.0), 0.5)
            seen_edge = np.percentile(Y, 1 if r == 0 else 99)
            sides = []
            for points_x, points_y, start in ((X, Y, seen_edge), (dense[:, 0], dense[:, 1], tip)):
                up = (points_y - start) * toward
                sides.append(np.array([np.percentile(points_x[np.abs(up - h) < 0.5], [1, 99]) for h in steps]))
            theirs, mine = (ndimage.gaussian_filter1d(s, 1.5, axis=0) for s in sides)
            # Round the arch each tooth stands partly behind the one nearer to the middle, where the picture does not see
            # it: that side reaches as much further in as the template's does, less a third.
            theirs = theirs + np.array([-0.2, 0.2])
            # Towards the gum a tooth only seems to narrow where the gum's point comes between it and the next; the avatar's
            # gums have no such points, and a dark gap stood there. So from the edge up it does not get narrower.
            theirs = np.stack([np.minimum.accumulate(theirs[:, 0]), np.maximum.accumulate(theirs[:, 1])], 1)
            if j < 2:
                theirs[:, 1] += 0.67 * max(pos[v][crown, 0].max() - pos[six[j + 1]][:, 0].min(), 0)
            elif j > 3:
                theirs[:, 0] -= 0.67 * max(pos[six[j - 1]][:, 0].max() - pos[v][crown, 0].min(), 0)

            def sideways(x, y):
                h = np.clip((y - tip) * toward, steps[0], steps[-1])
                a0, a1 = np.interp(h, steps, mine[:, 0]), np.interp(h, steps, mine[:, 1])
                b0, b1 = np.interp(h, steps, theirs[:, 0]), np.interp(h, steps, theirs[:, 1])
                return b0 + (x - a0) * (b1 - b0) / np.maximum(a1 - a0, 1.0)
            x = sideways(pos[v][:, 0], pos[v][:, 1])
            wide, was = theirs[0], mine[0]
            # The biting edge, with its corners.
            bins = np.linspace(X.min(), X.max(), 17)                 # the part of it the picture shows
            seen = profile(X, Y, bins, r == 0)
            have = profile(sideways(dense[:, 0], dense[:, 1]), dense[:, 1], bins, r == 0)
            inside = slice(1, -1)
            change = np.interp(x, bins[inside], ndimage.gaussian_filter1d(np.clip(seen - have, -2.5, 2.5), 0.8)[inside])
            whole = np.median((seen - have)[4:-4])
            up = np.abs(pos[v][:, 1] - tip)
            fade = np.clip(1 - up / 6.0, 0, 1)
            fade = fade * fade * (3 - 2 * fade)
            new[v, 0] = x
            new[v, 1] = pos[v][:, 1] + whole * (1 - fade) * np.clip(1 - (up - 12) / 8, 0, 1) + change * fade
            shift = wide.mean() - was.mean()
            moved_at[r].append(was.mean())
            moved_by[r].append(shift)
            fits.append((v, 1 + 6 * r + j, g, deep))
            print("  %s %d: %.1f mm wide (the template's %.1f), moved %+.1f mm sideways, its edge %+.1f mm" % (
                "upper" if r == 0 else "lower", j + 1, wide[1] - wide[0], was[1] - was[0], shift, whole))
        # The teeth behind the canines and the gums follow sideways, less and less.
        xs = np.r_[-36, moved_at[r], 36]
        by = np.r_[0, moved_by[r], 0]
        for v in rows[r][:5] + rows[r][11:]:
            new[v, 0] += np.interp(pos[v][:, 0].mean(), xs, by)
        soft = np.unique(part["M_GumsTongue"])
        lower = travel[soft] > 0.3 * travel[soft].max()
        soft = soft[lower == bool(r)]
        near_teeth = cKDTree(pos[np.concatenate(rows[r])]).query(pos[soft])[0]
        new[soft, 0] += np.interp(pos[soft][:, 0], xs, by) * np.clip(1 - (near_teeth - 2) / 6, 0, 1)

    # Normals of the teeth anew (the same where the mesh is cut for its texture).
    used = np.unique(teeth)
    keys = np.unique(np.round(pos[used], 3), axis=0, return_inverse=True)[1].ravel()
    place = np.full(count, -1)
    place[used] = keys
    total = []
    for shape in (pos, new):
        face = np.cross(shape[teeth[:, 1]] - shape[teeth[:, 0]], shape[teeth[:, 2]] - shape[teeth[:, 0]])
        s = np.zeros((keys.max() + 1, 3))
        for c in range(3):
            np.add.at(s, place[teeth[:, c]], face)
        total.append((s / np.maximum(np.linalg.norm(s, axis=1, keepdims=True), 1e-12))[keys])
    turned = nrm[used] + (total[1] - total[0])
    nrm[used] = turned / np.maximum(np.linalg.norm(turned, axis=1, keepdims=True), 1e-9)

    # ---- the texture -------------------------------------------------------------------------------------------------
    tooth_of = np.full(count, -1)
    everyone = rows[0] + rows[1]
    for n, v in enumerate(everyone):
        tooth_of[v] = n
    where, owner = texels(teeth, uv, new, tooth_of)             # each texel's place on the new teeth

    linear = (picture.astype(np.float32) / 255.0) ** 2.2
    fitted = {}
    texture = np.zeros((TEX, TEX, 3), np.float32)
    colour = {lab: np.median(linear[ndimage.binary_erosion(label == lab, iterations=8)], axis=0) for lab in range(1, 13)}
    middle = np.mean([colour[lab] for lab in colour], axis=0)
    weight = np.float32([0.2126, 0.7152, 0.0722])
    even = {}                                       # each tooth's own colour, brought half way to the others'
    for lab in colour:
        off = np.log(colour[lab] / middle)
        even[lab] = middle * np.exp(0.5 * (off @ weight) + 0.35 * (off - off @ weight))
    for v, lab, g, deep in fits:
        n = tooth_of[v[0]]
        fitted[n] = lab
        # Not the wet gleams: the renderer lays its own light on the teeth.
        gleam = ndimage.binary_dilation(linear @ weight > 1.45 * (colour[lab] @ weight), iterations=3)
        mask = ndimage.binary_erosion(label == lab, iterations=2) & ~gleam       # with the shade at its sides
        gum = np.argwhere(label == lab)[:, 0]                                 # and not the last mm before the gum
        line = np.percentile(gum, 2) + 0.8 * scale if g["r"] == 0 else np.percentile(gum, 98) - 0.8 * scale
        mask &= (np.arange(HIGH)[:, None] > line) if g["r"] == 0 else (np.arange(HIGH)[:, None] < line)
        nearest = ndimage.distance_transform_edt(~mask, return_distances=False, return_indices=True)
        clean = linear[nearest[0], nearest[1]]                              # the tooth's own pixels, carried outwards
        # Away from them, in what the picture does not show, the tooth's own middle colour: next to the gum the last
        # pixels are pink.
        share = np.clip((ndimage.distance_transform_edt(~mask) - 2) / 14, 0, 1)[..., None].astype(np.float32)
        outside = colour[lab].astype(np.float32)
        clean = clean * (1 - share) + outside * share
        mine = owner == n
        at = where[mine]
        back = np.clip(g["front"] - at[:, 2], 0, None)
        f = scale / (1 + np.minimum(back, deep + 3.0) / near)
        X = g["cx"] + (at[:, 0] - g["centre"]) * f
        Y = g["cy"] - (at[:, 1] - g["edge"] + tilt * np.minimum(back, deep + 3.0)) * f
        texture[mine] = np.stack([ndimage.map_coordinates(clean[..., c], [Y, X], order=1, mode="nearest") for c in range(3)], 1)
        # The room's light differs from one side of the mouth to the other (a window's blue, a lamp's yellow), and bringing
        # its colour to the avatar's makes such tints stronger. So light and dark stay as they are in a tooth (what is
        # brighter than its middle colour by much is a gleam: to a ninth more at most) and tints lose half.
        off = np.log(np.maximum(texture[mine], 1e-4) / colour[lab])
        light = (off @ weight)[:, None]
        texture[mine] = even[lab] * np.exp(np.clip(light, -1.2, 0.11) + 0.45 * (off - light))
    for n in range(len(everyone)):
        if n not in fitted:
            r = int(n >= len(rows[0]))
            texture[owner == n] = (even[1 + 6 * r] + even[6 + 6 * r]) / 2          # the canines'
    have = np.mean([even[k] for k in (2, 3, 4, 5)], axis=0)
    gain = part_colour("M_Teeth") / have
    rgba = as_rgba(texture * gain, owner)
    mouth = tongue_picture(a.video, json.loads(a.tongue.read_text()), part["M_GumsTongue"], uv, pos) if a.tongue else None

    # How much the gums leave bare at the midline, from the same picture.
    bare = []
    for g in plans:
        bare.append(np.median([np.ptp(np.percentile(g["at"][j][:, 0], [1, 99])) for j in (2, 3)]) / scale + 0.3)
    print(f"own teeth: bare at the midline: upper {bare[0]:.1f} mm, lower {bare[1]:.1f} mm")

    # ---- the new avatar ----------------------------------------------------------------------------------------------
    if a.out.exists():
        shutil.rmtree(a.out)
    shutil.copytree(a.avatar, a.out, ignore=shutil.ignore_patterns("work", "*.mp4"))
    everything = np.fromfile(source / "positions.f32", "<f4").reshape(-1, 3)
    everything[:count] = new / 1000
    everything.astype("<f4").tofile(target / "positions.f32")
    normals = np.fromfile(source / "normals.f32", "<f4").reshape(-1, 3)
    normals[:count] = nrm
    normals.astype("<f4").tofile(target / "normals.f32")
    pictures = {"M_Teeth": rgba} | ({"M_GumsTongue": mouth} if mouth is not None else {})
    for name, made in pictures.items():
        made.tofile(target / f"{name}.rgba")
    lines = []
    for line in (source / "avatar.job").read_text().splitlines():
        f = line.split()
        if f and f[0] == "part" and f[1] in pictures:
            f[9:12] = [str((target / f"{f[1]}.rgba").resolve()), str(TEX), str(TEX)]
            line = " ".join(f)
        if line.startswith("teeth "):
            continue
        lines.append(line)
    lines.append(f"teeth {bare[0]:.2f} {bare[1]:.2f}")
    (target / "avatar.job").write_text("\n".join(lines) + "\n")
    info = json.loads((a.out / "info.json").read_text())
    info["name"] = a.name or info["name"] + " (kendi dişleri)"
    info["own_teeth"] = dict(video=a.video.name, frame=k, bare_mm=[round(float(b), 2) for b in bare])
    (a.out / "info.json").write_text(json.dumps(info, indent=1, ensure_ascii=False))
    if a.sheet:
        shown = picture.copy()
        for lab in range(1, 13):
            edges, _ = cv2.findContours((label == lab).astype(np.uint8), cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
            cv2.drawContours(shown, edges, -1, tuple(int(c) for c in cv2.cvtColor(np.uint8([[[lab * 37 % 180, 220, 255]]]), cv2.COLOR_HSV2RGB)[0, 0]), 2)
        a.sheet.parent.mkdir(parents=True, exist_ok=True)
        cv2.imwrite(str(a.sheet), np.vstack([shown, cv2.resize(rgba[..., :3], (WIDE, WIDE))])[..., ::-1])
    print(f"own teeth: wrote {a.out}")


if __name__ == "__main__":
    main()
