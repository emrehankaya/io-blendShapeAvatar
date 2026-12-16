"""A trial: the avatar from one video round the head, not from three photos (README, "Avatar: tek videodan").

    avatar_from_video.py <object capture folder> --frames <frames folder> --out out/video_avatar/<name>
                         [--views "0 35 -35"] [--no-depth] [--face-only] [--template-ears] [--skin-beyond] [--distance 0.45]
                         [--scene ev] [--size 640]

The object capture folder is what out/bin/object_capture (tools/object_capture.swift) wrote from the frames of
tools/video_frames.py: a model of the person's head with its texture, built from every frame of the video.

The avatar is still made by the shared code the phones run (core/build/capture_cli: fit, skin texture, eyes); what
changes is what it is given. A phone hands it three photos, each with the depth map its sensor measured. Here the
model stands in for both:

1. The model is laid on the template's head by the face's landmarks, so that its size is a usual head's and it
   faces the way the template does (tools/hair_from_capture.py, lay_by_landmarks). A model built from pictures alone
   has no size of its own.
2. It is drawn from the front and from either side by a camera we choose: a picture of its texture as it is (no
   light of ours on it) and, from the same camera, how far each pixel is. These stand in for the photos and their
   depth maps. The camera is ours, so its lens is known and picture and depth agree exactly; and the face in the
   model is one face, where three frames of a video may each have caught another look.
3. MediaPipe's landmarks are found in those pictures, and pictures, landmarks, masks and depths go to the shared
   code in the pack a phone would write.
4. The shared code brings the skin to the measured depth only round the face's landmarks (30 mm, by 6 mm at most):
   a phone's depth map is good for no more. The model is the whole head, so the rest of the bare skin is brought
   to it here as well (reshape): under the chin, the jaw, the cheeks' sides, the neck above the collar. Where the
   model is clothing the head keeps its guessed shape, and so do the ears and the eyes' and mouth's surroundings.
   Under the hair the head gives way to the model too: where the hair is thin (short sides) it goes to the hair's
   surface, and where it is thick it is kept at least 2 mm under it, so that the hair lies on the head.
5. The skin texture is made again on the new shape (core/build/avatar_cli), now from the model drawn from more
   sides: the front and 35 degrees to either side as before, 70 degrees to either side (the cheeks back to the
   ears) and from below (under the chin, which no picture from the front sees). The model is laid on the finished
   head for this, so each picture's camera is known exactly. The phones' rule "nothing from lower than 5 mm under
   the jaw line" is kept: further down the avatar's neck does not lie on the model's.

The frames' masks matter. Object Capture models what the masks show, as one rigid thing. A person turning the head
moves it against the shoulders, and with the whole person in the mask the model came out with a second chin: a shelf
of beard standing out under the real one. With the head alone in the mask (tools/video_frames.py --masks head) it is
the head that is modelled, and the chin is right.

Written into --out: avatar/ and result.pack as tools/hair_avatar.py writes them (so tools/hair_from_capture.py
takes the folder as its --avatar and adds the model's hair), views.jpg (the pictures the shared code was given) and
sheet.jpg (the avatar without and with the hair the shared code makes from those pictures).

   What the shared code fills with one flat tone (the ears, the neck, the back of the head) then takes the tone of
   the skin beside it (tone_by_place): the face is not one colour, and beside a pale cheek the middle colour reads
   as another head's.
   With --skin-beyond, what the shared code leaves in one flat tone (the neck, the back of the head) is coloured
   from the model as well. A trial, off unless asked for: the avatar's neck is not the person's, little of it lies
   on the model's, and what was coloured came out as patches on the neck.
6. The lids at rest: how far open the person's eyes are is measured in the frames, and the avatar holds as much of
   the blink shapes at rest as brings its own eyes to that (`rest` lines in the avatar's job).

--no-depth leaves the depths out: the fit then has the landmarks and the pictures' shading alone, as with photos
from a phone without a depth sensor. --face-only leaves step 4 out.

Pictures of people stay under out/ (not in the repository).
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

import cv2
import numpy as np
from PIL import Image
from scipy.ndimage import distance_transform_edt, label
from scipy.sparse import coo_matrix, diags
from scipy.sparse.linalg import spsolve
from scipy.spatial import cKDTree

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tools"))

import render_device_avatar  # noqa: E402
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.capture import Shot  # noqa: E402
from avatarproto.landmarks import IRIS, class_masks, detect_face  # noqa: E402
from avatarproto import hair as shell_hair  # noqa: E402
from avatarproto.pack import read_pack, write_pack  # noqa: E402
from avatarproto.render import DrawItem, orbit_camera, render  # noqa: E402
from avatarproto.templates import binding_cache, get_template  # noqa: E402
from eval_people import capture_pack  # noqa: E402
from hair_avatar import FRAMES  # noqa: E402
from hair_from_capture import (faces_in, item_of, lay_by_landmarks, lay_by_surface, like_hair_colour, normals_of, pose_camera,  # noqa: E402
                               read_model, seen_as, similarity, turned)

Image.MAX_IMAGE_PIXELS = None
WIDTH, HEIGHT, FOV = 1200, 1600, 36.0       # the camera the model is drawn with: upright, the whole head in it
EYE_RINGS = [[263, 249, 390, 373, 374, 380, 381, 382, 362, 398, 384, 385, 386, 387, 388, 466],      # the lids' outlines in MediaPipe's
             [33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246]]            # landmarks (core/src/texture.cpp)
BAKE = [(0.0, 0.0), (35.0, 0.0), (-35.0, 0.0), (70.0, 0.0), (-70.0, 0.0), (8.0, -38.0)]    # the skin texture's pictures: degrees round the head, and up


def fit_ears(tpl, points: np.ndarray, laid: np.ndarray, tris: np.ndarray, skin_score: np.ndarray) -> np.ndarray:
    """The avatar's ears laid on the model's: the new points.

    The fitted head's ears are the template's: the fit has no landmark on an ear, and the depth step does not reach
    them. Each ear is first carried to the model's as one piece (a turn, a size and a shift; ICP against the model's
    skin near it), which puts it in the right place at the right size. Then it is let go to the model's surface
    vertex by vertex, each vertex to the nearest of the model's skin that faces its way, while the moves of
    neighbouring vertices are held alike: stiffly at first, then less and less, so that the ear takes the person's
    folds without creasing. The moves are solved for the ear together with three rings of the skin round it, and
    are nothing at the outermost ring, so the ear joins the head without a step. (Carried as one piece and blended
    into the head over a centimetre, the ear crumpled where it joins.)"""
    ears = shell_hair.ear_vertices(tpl, points)
    head_tris = tpl.tris[np.isin(tpl.tri_subset, [tpl.subset_id(x) for x in (tpl.skin,) + tuple(tpl.skin_extra)])]
    edges = np.unique(np.sort(np.concatenate([head_tris[:, [0, 1]], head_tris[:, [1, 2]], head_tris[:, [2, 0]]]), axis=1), axis=0)
    steps = 3
    w3 = np.array([[i, j, steps - i - j] for i in range(steps + 1) for j in range(steps + 1 - i)], float) / steps
    is_skin = np.einsum("wk,tk->tw", w3, skin_score[tris]).ravel() > 0.5
    cloud = np.einsum("wk,tkd->twd", w3, laid[tris]).reshape(-1, 3)[is_skin]
    facing = np.cross(laid[tris[:, 1]] - laid[tris[:, 0]], laid[tris[:, 2]] - laid[tris[:, 0]])
    facing = np.repeat(facing / np.maximum(np.linalg.norm(facing, axis=1, keepdims=True), 1e-12), len(w3), axis=0)[is_skin]
    tree = cKDTree(cloud)
    out = points.copy()

    def grown(flags: np.ndarray) -> np.ndarray:
        more = flags.copy()
        more[edges[:, 0]] |= flags[edges[:, 1]]
        more[edges[:, 1]] |= flags[edges[:, 0]]
        return more

    for side, name in ((-1, "one ear"), (1, "the other ear")):
        core = ears & (points[:, 0] * side > 0)
        if core.sum() < 50:
            print("%s: not found on the head (%d vertices)" % (name, core.sum()))
            continue
        region = grown(grown(grown(core)))
        border = grown(region) & ~region
        idx = np.nonzero(region | border)[0]
        slot = np.full(len(points), -1)
        slot[idx] = np.arange(len(idx))
        inner = edges[(slot[edges] >= 0).all(1)]
        a, b = slot[inner[:, 0]], slot[inner[:, 1]]
        lap = coo_matrix((np.concatenate([np.ones(len(a)), np.ones(len(a)), -np.ones(len(a)), -np.ones(len(a))]),
                          (np.concatenate([a, b, a, b]), np.concatenate([a, b, b, a]))), shape=(len(idx), len(idx))).tocsr()
        P, is_core, fixed = points[idx], core[idx], border[idx]

        # As one piece.
        N = tpl.vertex_normals(points)[idx]
        R, size, shift = np.eye(3), 1.0, np.zeros(3)
        before = float(np.median(tree.query(P[is_core])[0]))
        for _ in range(40):
            Q, turned_n = size * P @ R.T + shift, N @ R.T
            far, found = tree.query(Q)
            ok = is_core & (far < min(0.015, max(0.004, 2.5 * np.median(far[is_core])))) & ((facing[found] * turned_n).sum(1) > 0.2)
            if ok.sum() < 50:
                break
            dR, ds, _ = similarity(Q[ok], cloud[found[ok]])
            ds = float(np.clip(ds * size, 0.6, 1.4) / size)
            dt = cloud[found[ok]].mean(0) - ds * Q[ok].mean(0) @ dR.T
            R, size, shift = dR @ R, ds * size, ds * shift @ dR.T + dt
        carried = size * P @ R.T + shift
        piece = float(np.median(tree.query(carried[is_core])[0]))
        if piece >= before:
            carried, piece = P.copy(), before

        # Vertex by vertex, the neighbours' moves held alike.
        move = np.zeros_like(P)
        for stiff, reach in ((20.0, None), (10.0, None), (6.0, 0.008), (3.0, 0.006), (1.5, 0.005), (1.0, 0.004), (1.0, 0.004)):
            X = P + move
            if reach is None:
                wanted, weight = carried, is_core.astype(float)
            else:
                now = out.copy()
                now[idx] = X
                normal = tpl.vertex_normals(now)[idx]
                far, found = tree.query(X)
                weight = (~fixed & (far < reach) & ((facing[found] * normal).sum(1) > 0.2)).astype(float)
                wanted = cloud[found]
            system = (diags(weight + 1000.0 * fixed + 1e-4) + stiff * lap).tocsc()
            move = np.stack([spsolve(system, weight * (wanted - P)[:, c]) for c in range(3)], 1)
        out[idx] = P + move
        after = float(np.median(tree.query(out[idx][is_core])[0]))
        print("%s laid on the model: %.1f mm from it before, %.1f as one piece (turned %.0f degrees, size x %.2f), %.1f let go (median); most moved %.1f mm" % (
            name, before * 1000, piece * 1000, np.degrees(np.arccos(np.clip((np.trace(R) - 1) / 2, -1, 1))), size, after * 1000,
            np.linalg.norm(move, axis=1).max() * 1000))
    return out


def reshape(tpl, points: np.ndarray, mine: np.ndarray, laid: np.ndarray, tris: np.ndarray, skin_score: np.ndarray,
            hair_score: np.ndarray, thin: np.ndarray) -> np.ndarray:
    """The head brought to the laid-on model's surface, where the model says where the head is: the new points.

    Each vertex of the head's skin looks for the model's surface along its own normal (the nearest of points spread
    over the model's triangles, if it lies close to the normal's line, faces the same way and is skin by the
    segmenter). How far each vertex moves along its normal is then solved for all of them together: near what was
    found where something was found, and smooth over the mesh everywhere, so that what found nothing (under the
    hair, under the collar) follows its neighbours and dies away. The ears, the eyes' surroundings, the mouth's and
    the nostrils' are held where they are. Three rounds, 25 mm at most in all.

    Under the hair the model shows the hair's surface, not the head's, but it still says two things. Where the hair
    is thin (cut short at the sides, so that the skin shows: `thin`, by its colour) the surface is the head's, and
    the head goes to it as to bare skin. Where it is thick the head is somewhere under it: a head that stands out
    through the hair, or less than 2 mm under it, is taken in to 2 mm under, and one further in is left alone. So the
    guessed skull gives way to the measured hair, and the hair lies on the head it was measured on."""
    head_tris = tpl.tris[np.isin(tpl.tri_subset, [tpl.subset_id(x) for x in (tpl.skin,) + tuple(tpl.skin_extra)])]
    head = np.unique(head_tris)
    slot = np.full(len(points), -1)
    slot[head] = np.arange(len(head))
    edges = np.unique(np.sort(np.concatenate([head_tris[:, [0, 1]], head_tris[:, [1, 2]], head_tris[:, [2, 0]]]), axis=1), axis=0)
    a, b = slot[edges[:, 0]], slot[edges[:, 1]]
    n = len(head)
    smooth = coo_matrix((np.concatenate([np.ones(len(a)), np.ones(len(a)), -np.ones(len(a)), -np.ones(len(a))]),
                         (np.concatenate([a, b, a, b]), np.concatenate([a, b, b, a]))), shape=(n, n)).tocsr()

    # The model's surface as points, each with its normal and whether it is skin.
    steps = 3
    w3 = np.array([[i, j, steps - i - j] for i in range(steps + 1) for j in range(steps + 1 - i)], float) / steps
    cloud = np.einsum("wk,tkd->twd", w3, laid[tris]).reshape(-1, 3)
    face_normal = np.cross(laid[tris[:, 1]] - laid[tris[:, 0]], laid[tris[:, 2]] - laid[tris[:, 0]])
    face_normal /= np.maximum(np.linalg.norm(face_normal, axis=1, keepdims=True), 1e-12)
    cloud_normal = np.repeat(face_normal, len(w3), axis=0)
    cloud_skin = np.einsum("wk,tk->tw", w3, skin_score[tris]).ravel()
    cloud_hair = np.einsum("wk,tk->tw", w3, hair_score[tris]).ravel()
    cloud_thin = np.einsum("wk,tk->tw", w3, thin.astype(float)[tris]).ravel()
    tree = cKDTree(cloud)

    eyes = [mine[[33, 133]].mean(0), mine[[362, 263]].mean(0)]
    mouth = mine[[13, 14]].mean(0)
    held = shell_hair.ear_vertices(tpl, points)[head]
    nostrils = [mine[98], mine[327], mine[2]]                 # the nose's wings and underside: the model is poor inside the nostrils
    for centre, reach in [(eyes[0], 0.020), (eyes[1], 0.020), (mouth, 0.018)] + [(c, 0.014) for c in nostrils]:
        held |= np.linalg.norm(points[head] - centre, axis=1) < reach
    start = points.copy()
    points = points.copy()
    moved = np.zeros(n)
    for round_ in range(3):
        normal = tpl.vertex_normals(points)[head]
        p = points[head]
        far, at = tree.query(p)
        to = cloud[at] - p
        along = (to * normal).sum(1)
        beside = np.linalg.norm(to - along[:, None] * normal, axis=1)
        close = (far < 0.020) & (beside < 0.004 + 0.5 * abs(along)) & ((cloud_normal[at] * normal).sum(1) > 0.4) & ~held
        found = close & (cloud_skin[at] > 0.6)
        haired = close & ~found & (cloud_hair[at] > 0.5)
        sparse = haired & (cloud_thin[at] > 0.5)
        under = haired & ~sparse & (along < 0.002)                 # the head stands out through thick hair, or nearly
        wanted = np.where(sparse, along - 0.0005, np.where(under, along - 0.002, along))
        weight = (found | sparse | under).astype(float)
        shift = spsolve((diags(weight + 0.02 + 1000.0 * held) + 2.0 * smooth).tocsc(), weight * wanted)
        shift = np.clip(moved + shift, -0.025, 0.025) - moved
        moved += shift
        points[head] = p + shift[:, None] * normal
        print("  round %d: the model's skin found for %d of %d vertices, %.1f mm from it (median), %.1f (90 %%); thin hair for %d, the head out through thick hair at %d" % (
            round_ + 1, found.sum(), n, np.median(abs(along[found])) * 1000, np.percentile(abs(along[found]), 90) * 1000, sparse.sum(), under.sum()))
    gone = np.linalg.norm(points[head] - start[head], axis=1) * 1000
    print("the skin beyond the face brought to the model: %d vertices moved more than 1 mm, %d more than 5 mm; most %.1f mm" % (
        (gone > 1).sum(), (gone > 5).sum(), gone.max()))
    return points


def smooth_neck(tpl, points: np.ndarray, chin: np.ndarray, rounds: int = 200) -> np.ndarray:
    """The neck in the template's own shape, only as wide and as long as this person's.

    What the shared code's fit makes of a head is the template's mean shape plus a mix of its hundred identity shapes.
    On the face that mix is this person; on the neck, which no picture measures, it is whatever the face's mix brings
    along, and the identity shapes carry their scanned people's neck detail: an Adam's apple, the neck's cords, folds
    under the jaw. Mixed with large weights these came out as ridges and lumps down the avatar's neck and a line down
    its middle (11 December 2026), which the template's own neck does not have. So from 5 mm under the chin down
    (fully from 30 mm) the head's difference from the template is smoothed over the mesh: the neck keeps this head's
    broad size and slope and loses the lumps. The texture is made afterwards, on the smoothed shape."""
    a = tpl.points.astype(np.float64)
    ma, mb = a.mean(0), points.mean(0)
    u, sv, vt = np.linalg.svd((a - ma).T @ (points - mb))
    if np.linalg.det(u @ vt) < 0:
        u[:, -1] *= -1
    turn = (u @ vt).T
    laid = (a - ma) @ turn.T * (sv.sum() / ((a - ma) ** 2).sum()) + mb        # the template where this head is
    tris = tpl.tris
    edges = np.unique(np.sort(np.concatenate([tris[:, [0, 1]], tris[:, [1, 2]], tris[:, [2, 0]]]), axis=1), axis=0)
    n = len(points)
    near = coo_matrix((np.ones(2 * len(edges)), (np.concatenate([edges[:, 0], edges[:, 1]]), np.concatenate([edges[:, 1], edges[:, 0]]))), shape=(n, n)).tocsr()
    count = np.maximum(np.asarray(near.sum(1)).ravel(), 1)[:, None]
    share = np.clip((chin[2] - 0.005 - points[:, 2]) / 0.025, 0.0, 1.0)          # the template's axes: Z is up
    share = (share * share * (3 - 2 * share))[:, None]
    own = points - laid
    for _ in range(rounds):
        own += 0.5 * share * (near @ own / count - own)
    out = laid + own
    moved = np.linalg.norm(out - points, axis=1) * 1000
    print("the neck smoothed: %d vertices, %.1f mm moved (median), %.1f at most" % ((share[:, 0] > 0.5).sum(), np.median(moved[share[:, 0] > 0.5]), moved.max()))
    return out


def skin_beyond(avatar: Path, tpl, points: np.ndarray, laid: np.ndarray, tris: np.ndarray, vt: np.ndarray, tri_uv: np.ndarray,
                texture: np.ndarray, skin_score: np.ndarray) -> None:
    """The skin the shared code leaves in one flat tone, coloured from the model: the neck and what shows of the
    back of the head (the part M_BackHead, which has no picture of its own), and of the face's part what lies
    beyond the reach of its pictures. Not the ears: the avatar's are the template's, not this person's, and do not
    lie on the model's (coloured from it they came out in patches).

    No pictures are needed for this: after `reshape` the avatar's skin lies on the model's, so each texel of the
    avatar takes the colour the model has at the nearest place of its surface, if that is within 6 mm, faces the same
    way and is skin by the segmenter. The model's colours are brought to the avatar's tone by the middle colour of
    its skin, and most of their slow change over the surface is taken out (the shadow under the jaw is the room's
    light, and the renderer lights the avatar itself); the fine detail stays. Towards where the model has nothing to
    give (under the hair, under the collar) the colour fades to the tone."""
    static = ROOT / "assets/core/render_ict"
    uv = np.fromfile(static / "uvs.f32", "<f4").reshape(-1, 2).astype(np.float64)
    uv[:, 1] = 1 - uv[:, 1]            # the avatar's coordinates count down its pictures; the uv drawing here counts up
    index = np.fromfile(static / "indices.u32", "<u4")
    source = read_pack(ROOT / "assets/core/template_ict.pack")["render_src_v"]
    place = points[source]
    parts = {l.split()[0]: (int(l.split()[2]), int(l.split()[3])) for l in (static / "parts.txt").read_text().splitlines() if l.strip()}

    # The model's surface as points with what they are: where, which way they face, skin or not, what colour.
    steps = 3
    w3 = np.array([[i, j, steps - i - j] for i in range(steps + 1) for j in range(steps + 1 - i)], float) / steps
    cloud = np.einsum("wk,tkd->twd", w3, laid[tris]).reshape(-1, 3)
    facing = np.cross(laid[tris[:, 1]] - laid[tris[:, 0]], laid[tris[:, 2]] - laid[tris[:, 0]])
    facing = np.repeat(facing / np.maximum(np.linalg.norm(facing, axis=1, keepdims=True), 1e-12), len(w3), axis=0)
    is_skin = np.einsum("wk,tk->tw", w3, skin_score[tris]).ravel() > 0.6
    at_uv = np.einsum("wk,tkd->twd", w3, vt[tri_uv]).reshape(-1, 2)
    side = texture.shape[0]
    px = np.clip((np.stack([1 - at_uv[:, 1], at_uv[:, 0]], 1) * side).astype(int), 0, side - 1)
    colour = texture[px[:, 0], px[:, 1]].astype(np.float64)
    tree = cKDTree(cloud)

    ears = shell_hair.ear_vertices(tpl, points)
    job = (avatar / "avatar.job").read_text().splitlines()
    face_picture = np.fromfile(avatar / "M_Face.rgba", np.uint8)
    face_side = int(round((len(face_picture) / 4) ** 0.5))
    face_picture = face_picture.reshape(face_side, face_side, 4).copy()
    tone = np.median(face_picture[-face_side // 20:, face_side // 3: 2 * face_side // 3, :3].reshape(-1, 3), axis=0).astype(np.float64)   # the fill, from the picture's foot
    gain = tone / np.maximum(np.median(colour[is_skin], axis=0), 1.0)
    for name, size in (("M_BackHead", 1024), ("M_Face", face_side)):
        first, count = parts[name]
        t = index[first:first + count].reshape(-1, 3)
        normal = np.cross(place[t[:, 1]] - place[t[:, 0]], place[t[:, 2]] - place[t[:, 0]])
        normal /= np.maximum(np.linalg.norm(normal, axis=1, keepdims=True), 1e-12)
        where = render([DrawItem(positions=place[t], normals=np.repeat(normal[:, None], 3, axis=1), uvs=uv[t], tri_ids=np.arange(len(t), dtype=np.float32))],
                       None, size=(size, size), uv_space=True)
        ids = np.clip(np.round(where.tri_id).astype(int), 0, len(t) - 1)
        wanted = where.mask & ~ears[source][t].any(1)[ids]
        if name == "M_Face":           # only what the shared code left as the tone
            wanted &= np.abs(face_picture[..., :3].astype(np.float64) - tone).max(2) < 3
        rows, cols = np.nonzero(wanted)
        far, hit = tree.query(where.position[rows, cols].astype(np.float64))
        good = (far < 0.006) & is_skin[hit] & ((facing[hit] * normal[ids[rows, cols]]).sum(1) > 0.3)
        given = np.zeros((size, size), np.float32)
        given[rows[good], cols[good]] = 1.0
        drawn = np.zeros((size, size, 3))
        drawn[rows[good], cols[good]] = colour[hit[good]] * gain
        if not good.any():
            continue
        _, (ny, nx) = distance_transform_edt(given < 0.5, return_indices=True)      # beside what was given: its nearest colour,
        drawn = drawn[ny, nx]                                                       # so that the fade at the edge has a colour to fade from
        # The slow change over the surface, mostly taken out; then the fade to the tone at the edge of what was given.
        blur = lambda a, sigma: cv2.GaussianBlur(a, (0, 0), sigma)
        low = blur((drawn @ np.array([0.2126, 0.7152, 0.0722])).astype(np.float32), size / 25)
        drawn *= (np.clip(tone @ np.array([0.2126, 0.7152, 0.0722]) / np.maximum(low, 1.0), 0.5, 2.0) ** 0.7)[..., None]
        weight = np.clip((blur(cv2.erode(given, np.ones((5, 5), np.uint8)), size / 90) - 0.35) / 0.5, 0.0, 1.0)[..., None]
        picture = face_picture[..., :3].astype(np.float64) if name == "M_Face" else np.tile(tone, (size, size, 1))
        picture = np.clip(weight * np.clip(drawn, 0, 255) + (1 - weight) * picture, 0, 255).astype(np.uint8)
        print("%s: %.0f %% of its texels coloured from the model" % (name, 100 * (weight[..., 0] > 0.5).sum() / max(1, where.mask.sum())))
        if name == "M_Face":
            face_picture[..., :3] = picture
            (avatar / "M_Face.rgba").write_bytes(face_picture.tobytes())
        else:
            (avatar / f"{name}.rgba").write_bytes(np.dstack([picture, np.full((size, size), 255, np.uint8)]).tobytes())
            for k, line in enumerate(job):
                f = line.split()
                if f[:2] == ["part", name]:
                    f[9:12] = [str(avatar / f"{name}.rgba"), str(size), str(size)]
                    job[k] = " ".join(f)
    (avatar / "avatar.job").write_text("\n".join(job) + "\n")


def model_rim(tris: np.ndarray, laid: np.ndarray) -> cKDTree:
    """The model's open edge (where the frames' masks cut it: round the neck, and any hole), as points to measure
    the distance from. Near it the model's surface is ragged and its colours are the mask's edge."""
    edges = np.sort(np.concatenate([tris[:, [0, 1]], tris[:, [1, 2]], tris[:, [2, 0]]]), axis=1)
    edges, uses = np.unique(edges, axis=0, return_counts=True)
    rim = np.unique(edges[uses == 1])
    return cKDTree(laid[rim] if len(rim) else laid[:1] + 1e3)


# The jaw's line in the face's landmarks (as the shared code's texture.cpp has it), from the left jaw's corner by the
# chin (152) to the right one's.
JAW_LINE = [172, 136, 150, 149, 176, 148, 152, 377, 400, 378, 379, 365, 397]


def jaw_height(jaw: np.ndarray, x: np.ndarray) -> np.ndarray:
    """The height (Z, the template's up) of the jaw's line over each place across the head (X), from the jaw line's
    landmarks on the avatar; beyond its corners, the corners' own. Under the chin's point this is the chin's height;
    to the sides the jaw rises to its corners, some 4 cm higher. Measured by the chin's height alone, the parts under
    the jaw to the sides were left out (12 December 2026)."""
    order = np.argsort(jaw[:, 0])
    return np.interp(x, jaw[order, 0], jaw[order, 2])


def fit_under_chin(tpl, points: np.ndarray, laid: np.ndarray, tris: np.ndarray, jaw: np.ndarray) -> np.ndarray:
    """Under the chin and down the throat, the head brought to the model's surface.

    `reshape` takes only what the segmenter calls skin and looks 20 mm at most. Under the chin the model is beard
    (the person's beard covers it to the throat, filmed from below), and the avatar's throat stood 7 to 10 mm
    outside the model's, up to 35 mm from it lower down: so the shared code's pictures could not be laid there, and
    the avatar's throat, seen from below, was bare (11 December 2026). Here every vertex of the skin from 10 mm above
    the jaw's line down goes towards the nearest place of the model's surface, whatever it is (beard or skin), within 40 mm,
    facing the same way and not within 10 mm of the model's open edge. The moves are solved together, smooth over
    the mesh and stiff against bending; where the model ends the head follows its neighbours and the move dies away.
    Six rounds."""
    head_tris = tpl.tris[np.isin(tpl.tri_subset, [tpl.subset_id(x) for x in (tpl.skin,) + tuple(tpl.skin_extra)])]
    head = np.unique(head_tris)
    slot = np.full(len(points), -1)
    slot[head] = np.arange(len(head))
    edges = np.unique(np.sort(np.concatenate([head_tris[:, [0, 1]], head_tris[:, [1, 2]], head_tris[:, [2, 0]]]), axis=1), axis=0)
    a, b = slot[edges[:, 0]], slot[edges[:, 1]]
    n = len(head)
    smooth = coo_matrix((np.concatenate([np.ones(len(a)), np.ones(len(a)), -np.ones(len(a)), -np.ones(len(a))]),
                         (np.concatenate([a, b, a, b]), np.concatenate([a, b, b, a]))), shape=(n, n)).tocsr()
    steps = 3
    w3 = np.array([[i, j, steps - i - j] for i in range(steps + 1) for j in range(steps + 1 - i)], float) / steps
    cloud = np.einsum("wk,tkd->twd", w3, laid[tris]).reshape(-1, 3)
    facing = np.cross(laid[tris[:, 1]] - laid[tris[:, 0]], laid[tris[:, 2]] - laid[tris[:, 0]])
    facing = np.repeat(facing / np.maximum(np.linalg.norm(facing, axis=1, keepdims=True), 1e-12), len(w3), axis=0)
    # The model's open edge (the mask's cut round the neck): nothing within 10 mm of it counts.
    usable = model_rim(tris, laid).query(cloud)[0] > 0.010
    cloud, facing = cloud[usable], facing[usable]
    tree = cKDTree(cloud)
    # From 10 mm above the jaw's line down (the face above it is the shared code's fit, kept).
    region = np.clip((jaw_height(jaw, points[head, 0]) + 0.010 - points[head, 2]) / 0.010, 0.0, 1.0)   # Z is up
    region = region * region * (3 - 2 * region)
    # Each vertex is moved in all three directions, towards its nearest place on the model, and the moves are solved
    # together, smooth over the mesh and stiff against bending (the Laplacian squared). Moved along its own normal
    # instead, each by its own amount, the vertices crowded where the throat curves in and the skin there folded and
    # tore; the colours laid on it smeared.
    bend = 4.0 * (smooth.T @ smooth).tocsr()
    # Held where they are: the face above the region, and what lies beyond the model's reach (the rest of the neck
    # and the shoulders): a vertex whose nearest place on the model is its open edge, or more than 25 mm off. That
    # hold is spread a little over the mesh, so that it comes in softly. Free, they dragged the shoulders up by 8 cm;
    # held under the model's lowest place (at the nape), the beard ended in a hard line in front, where the model
    # stops higher.
    whole = cKDTree(laid[np.unique(tris)])
    far0, at0 = whole.query(points[head])
    beyond = ((far0 > 0.025) | (model_rim(tris, laid).query(laid[np.unique(tris)][at0])[0] < 0.006)).astype(float)
    count = np.maximum(np.asarray(abs(smooth).sum(1)).ravel() / 2, 1)
    near = (abs(smooth) - diags(abs(smooth).diagonal())).tocsr()
    for _ in range(6):
        beyond = np.maximum(beyond, 0.7 * (near @ beyond) / count)
    held = 0.02 + 100.0 * np.maximum(1.0 - region, beyond)
    points = points.copy()
    start = points.copy()
    for round_ in range(6):
        normal = tpl.vertex_normals(points)[head]
        p = points[head]
        far, at = tree.query(p)
        to = cloud[at] - p
        found = (region > 0) & (far < 0.040) & ((facing[at] * normal).sum(1) > 0.3)
        weight = found * region
        system = (diags(weight + held) + 2.0 * smooth + bend).tocsc()
        shift = np.stack([spsolve(system, weight * to[:, c]) for c in range(3)], 1)
        points[head] = p + shift
        print("  under the chin, round %d: the model found for %d vertices, %.1f mm from it (median), %.1f (90 %%)" % (
            round_ + 1, found.sum(), np.median(far[found]) * 1000 if found.any() else 0, np.percentile(far[found], 90) * 1000 if found.any() else 0))
    gone = np.linalg.norm(points[head] - start[head], axis=1) * 1000
    print("under the chin brought to the model: %d vertices moved more than 2 mm, most %.1f mm" % ((gone > 2).sum(), gone.max()))
    return points


def neck_colour(avatar: Path, tpl, points: np.ndarray, laid: np.ndarray, tris: np.ndarray, vt: np.ndarray, tri_uv: np.ndarray,
                texture: np.ndarray, skin_score: np.ndarray, jaw: np.ndarray) -> None:
    """Under the chin and the throat, the colour straight from the model, as for the ears (`ear_colour`): after
    `fit_under_chin` the avatar lies on the model there, so each texel of the face's part below the chin takes the
    colour of the model's texture at the nearest place of its surface (beard or skin; within 4 mm, fading out by 8),
    read at that place's own texture coordinates (nearest of points spread over the triangles came out blurred),
    brought to the avatar's tone by the middle colour of the model's skin. It comes in from 4 mm over the jaw's line
    to 2 mm under it, where the shared code's pictures end, and goes out from 10 to 35 mm off the model's open edge (the mask's
    cut round the neck, ragged and with the background's colour in it), into the tone of the place. The model's
    surfaces that face down are lit less by the room (its downward neck skin is 0.88 of the skin facing ahead); they
    are lifted by as much, so that the renderer's own light is not added to the room's shadow. The share's edge is
    softened over the texture, and the model's colour by region (a lamp's tint) is taken out. Only the beard is
    taken (the model's bare skin is left to the avatar's tone), all along under the jaw's line, and each texel's place
    on the model is found along the surface's normal."""
    static = ROOT / "assets/core/render_ict"
    uv = np.fromfile(static / "uvs.f32", "<f4").reshape(-1, 2).astype(np.float64)
    uv[:, 1] = 1 - uv[:, 1]            # the avatar's coordinates count down its pictures; the uv drawing here counts up
    index = np.fromfile(static / "indices.u32", "<u4")
    source = read_pack(ROOT / "assets/core/template_ict.pack")["render_src_v"]
    first, count = next((int(l.split()[2]), int(l.split()[3])) for l in (static / "parts.txt").read_text().splitlines() if l.split()[:1] == ["M_Face"])
    t = index[first:first + count].reshape(-1, 3)
    steps = 3
    w3 = np.array([[i, j, steps - i - j] for i in range(steps + 1) for j in range(steps + 1 - i)], float) / steps
    cloud = np.einsum("wk,tkd->twd", w3, laid[tris]).reshape(-1, 3)
    is_skin = np.einsum("wk,tk->tw", w3, skin_score[tris]).ravel() > 0.5
    at_uv = np.einsum("wk,tkd->twd", w3, vt[tri_uv]).reshape(-1, 2)
    size = texture.shape[0]
    px = np.clip((np.stack([1 - at_uv[:, 1], at_uv[:, 0]], 1) * size).astype(int), 0, size - 1)
    colour = texture[px[:, 0], px[:, 1]].astype(np.float64)
    facing = np.cross(laid[tris[:, 1]] - laid[tris[:, 0]], laid[tris[:, 2]] - laid[tris[:, 0]])
    facing /= np.maximum(np.linalg.norm(facing, axis=1, keepdims=True), 1e-12)
    rim = model_rim(tris, laid)

    face = np.fromfile(avatar / "M_Face.rgba", np.uint8)
    side = int(round((len(face) / 4) ** 0.5))
    face = face.reshape(side, side, 4).copy()
    tone = np.median(face[-side // 20:, side // 3: 2 * side // 3, :3].reshape(-1, 3), axis=0).astype(np.float64)
    gain = tone / np.maximum(np.median(colour[is_skin], axis=0), 1.0)
    where = render([DrawItem(positions=points[source][t], normals=np.zeros((len(t), 3, 3)), uvs=uv[t],
                             tri_ids=np.arange(len(t), dtype=np.float32))], None, size=(side, side), uv_space=True)
    z = where.position[..., 2].astype(np.float64)
    ramp = lambda x: np.clip(x, 0.0, 1.0) ** 2 * (3 - 2 * np.clip(x, 0.0, 1.0))
    # Under the jaw's line, all along it: from 4 mm over it, whole 2 mm under. The shared code's pictures reach 5 mm
    # under it, seen there almost edge on and smeared. Coming in from 2 mm over to 8 mm under (and its edge softened
    # over 6 mm besides), the model's beard was whole only some 15 mm under the line, where the pictures' had long
    # faded: a band in the skin's tone under the jaw, the beard there seemed wiped off (11 December 2026, the user's
    # video, its left side most). Over the line the pictures and the model show the same beard, so the two meet there.
    rise = jaw_height(jaw, where.position[..., 0].astype(np.float64))
    amount = where.mask * ramp((rise + 0.004 - z) / 0.006)
    # Where on the model each vertex of the face lies: along its own normal, the nearest crossing within 20 mm either
    # way of a model surface facing the same way. The texels' places on the model are then drawn between their
    # vertices' (the second drawing, in the texture's own layout). Each texel's nearest place on the model instead
    # piled the texels of a whole stretch onto one line of the model where the two stood apart, and the beard smeared.
    mine = np.unique(source[t])
    normal = tpl.vertex_normals(points)
    on = points.copy()
    got = np.zeros(len(points))
    # Each vertex against the model's triangles near it (their middles within 25 mm), the crossing of the line
    # through it along its normal with each (Moller and Trumbore's way), all at once.
    middles = cKDTree(laid[tris].mean(1))
    close = middles.query_ball_point(points[mine], 0.025, workers=-1)
    many = np.array([len(ks) for ks in close])
    if many.sum():
        vi, ti = np.repeat(mine, many), np.concatenate([np.asarray(ks, np.int64) for ks in close])
        a0, e1, e2 = laid[tris[ti, 0]], laid[tris[ti, 1]] - laid[tris[ti, 0]], laid[tris[ti, 2]] - laid[tris[ti, 0]]
        d = normal[vi]
        h = np.cross(d, e2)
        det = (e1 * h).sum(1)
        ok = np.abs(det) > 1e-12
        inv = 1.0 / np.where(ok, det, 1.0)
        sv = points[vi] - a0
        bu = (sv * h).sum(1) * inv
        q = np.cross(sv, e1)
        bv = (d * q).sum(1) * inv
        along = (e2 * q).sum(1) * inv
        good = ok & (bu >= 0) & (bv >= 0) & (bu + bv <= 1) & (np.abs(along) < 0.020) & ((facing[ti] * d).sum(1) > 0.3)
        vi, along = vi[good], along[good]
        order = np.lexsort((np.abs(along), vi))                # per vertex, the nearest crossing first
        vi, along = vi[order], along[order]
        first = np.r_[True, vi[1:] != vi[:-1]]
        on[vi[first]] = points[vi[first]] + along[first, None] * normal[vi[first]]
        got[vi[first]] = 1.0
    print("under the chin: %d of the face's %d vertices found on the model along their normals" % (got[mine].sum(), len(mine)))
    laid_on = render([DrawItem(positions=on[source][t], normals=np.stack([got, 1 - got, np.zeros(len(got))], 1)[source][t], uvs=uv[t],
                               tri_ids=np.arange(len(t), dtype=np.float32))], None, size=(side, side), uv_space=True)
    # Whether found, carried in the drawing's normals (which the drawing scales to length one): as their share.
    pair = np.abs(laid_on.normal[..., :2].astype(np.float64))
    found_on = pair[..., 0] / np.maximum(pair.sum(-1), 1e-6)
    rows, cols = np.nonzero(amount > 0.01)
    at = laid_on.position[rows, cols].astype(np.float64)
    far, hit = cKDTree(cloud).query(at)
    tri = hit // len(w3)
    # The place on that triangle, and its texture coordinates: the texture read there, between its four texels.
    a, b, c = laid[tris[tri, 0]], laid[tris[tri, 1]], laid[tris[tri, 2]]
    e1, e2, d = b - a, c - a, at - a
    d11, d12, d22 = (e1 * e1).sum(1), (e1 * e2).sum(1), (e2 * e2).sum(1)
    d1, d2 = (d * e1).sum(1), (d * e2).sum(1)
    det = np.maximum(d11 * d22 - d12 * d12, 1e-18)
    bv, bw = np.clip((d22 * d1 - d12 * d2) / det, 0, 1), np.clip((d11 * d2 - d12 * d1) / det, 0, 1)
    over = np.maximum(bv + bw, 1.0)
    bv, bw = bv / over, bw / over
    tuv = vt[tri_uv[tri]]
    u = (1 - bv - bw)[:, None] * tuv[:, 0] + bv[:, None] * tuv[:, 1] + bw[:, None] * tuv[:, 2]
    y, x = (1 - u[:, 1]) * size - 0.5, u[:, 0] * size - 0.5
    y0, x0 = np.clip(np.floor(y).astype(int), 0, size - 2), np.clip(np.floor(x).astype(int), 0, size - 2)
    fy, fx = np.clip(y - y0, 0, 1)[:, None], np.clip(x - x0, 0, 1)[:, None]
    tex = texture.astype(np.float32)
    picked = ((1 - fy) * ((1 - fx) * tex[y0, x0] + fx * tex[y0, x0 + 1]) + fy * ((1 - fx) * tex[y0 + 1, x0] + fx * tex[y0 + 1, x0 + 1])).astype(np.float64)
    picked *= (1 + 0.14 * np.clip(-facing[tri, 2], 0, 1))[:, None]           # the room's shadow on what faces down
    # Where the model is reached (found along the normals, near, away from its open edge), smoothed over some 2 mm:
    # texel by texel it followed the avatar's triangles and the beard's foot on the throat ended in teeth.
    reach = np.zeros((side, side), np.float32)
    reach[rows, cols] = ramp((found_on[rows, cols] - 0.5) / 0.5) * ramp((0.004 - far) / 0.002) * ramp((rim.query(at)[0] - 0.010) / 0.025)
    inside = np.zeros((side, side), np.float32)
    inside[rows, cols] = 1.0
    reach = cv2.GaussianBlur(reach, (0, 0), 12) / np.maximum(cv2.GaussianBlur(inside, (0, 0), 12), 1e-3)
    share = reach[rows, cols].astype(np.float64)
    # Two things over the texture itself (about 6.6 texels a millimetre here). The share's edges are softened over
    # some 4 mm, inwards: where the avatar leaves the model the beard ended in a hard line. Not the jaw line's side:
    # there `amount` alone brings it in (softened as well, the band under the jaw stayed bare). And the model's colour by
    # region (a lamp's yellow on one side of the neck) is taken out, its brightness by place kept: each texel's colour
    # is divided by its surroundings' hue (some 18 mm round) and given the hue of the whole.
    # Nor up to the face part's own edge in the texture (past it the neck is another part, in the tone): 10 mm in.
    share *= ramp(distance_transform_edt(where.mask)[rows, cols] / 66.0)
    sheet = np.zeros((side, side), np.float32)
    sheet[rows, cols] = share
    sheet = np.minimum(sheet, cv2.GaussianBlur(sheet, (0, 0), 25))
    share = (sheet[rows, cols].astype(np.float64) * amount[rows, cols])[:, None]
    lit = np.zeros((side, side, 3), np.float32)
    lit[rows, cols] = picked * gain
    seen = np.zeros((side, side), np.float32)
    seen[rows, cols] = 1.0
    round_ = cv2.GaussianBlur(lit, (0, 0), 120) / np.maximum(cv2.GaussianBlur(seen, (0, 0), 120), 1e-3)[..., None]
    hue = round_ / np.maximum(round_ @ np.array([0.2126, 0.7152, 0.0722], np.float32), 1.0)[..., None]
    whole = np.median(hue[rows, cols], axis=0)
    picked = (picked * gain) / np.maximum(hue[rows, cols], 0.05) * whole
    # As bright as the pictures where the two meet: the band from 2 mm over the chin's line to 4 mm under it, where
    # the shared code's pictures still reach. The model's beard under the chin came out much darker than the
    # pictures' beard on the chin above it.
    luma = np.array([0.2126, 0.7152, 0.0722])
    # The beard only: where the model's colour, some 2 mm round, is darker than the skin's tone. The model's bare
    # skin, laid in as it was, stood out of the neck's tone round it, pale and edged (12 December 2026); there the
    # avatar keeps its own.
    sheet = np.zeros((side, side), np.float32)
    sheet[rows, cols] = picked @ luma
    fill = np.zeros((side, side), np.float32)
    fill[rows, cols] = 1.0
    sheet = cv2.GaussianBlur(sheet, (0, 0), 13) / np.maximum(cv2.GaussianBlur(fill, (0, 0), 13), 1e-3)
    beard = ramp((tone @ luma - sheet[rows, cols]) / (0.25 * (tone @ luma)))
    share = share * beard[:, None]
    near_jaw = z[rows, cols] - rise[rows, cols]
    band = (near_jaw < 0.002) & (near_jaw > -0.004) & (far < 0.002) & (beard > 0.5)
    if band.sum() > 500:
        match = float(np.clip(np.median(face[rows[band], cols[band], :3].astype(np.float64) @ luma) / max(np.median(picked[band] @ luma), 1.0), 0.8, 1.6))
        # On the beard only: by `beard`, how much darker than the skin's tone the model is some 2 mm round, so that
        # the hairs and the skin between them are lifted alike and the beard keeps its grain. Lifted by each texel's
        # own darkness, the dark hairs went up more than the light between them: the beard came out pale and
        # flaky, as if wiped (11 December 2026). Nothing is lifted past nine tenths of the skin's tone (a soft knee):
        # at the beard's foot the light skin between the hairs went pale, a fringe round the beard.
        before = picked @ luma
        lifted = before * (1 + (match - 1) * beard)
        top = 0.9 * (tone @ luma)
        knee = np.where(lifted > top, top + 0.1 * (tone @ luma) * np.tanh((lifted - top) / (0.1 * (tone @ luma))), lifted)
        picked *= (np.maximum(np.minimum(knee, lifted), before) / np.maximum(before, 1.0))[:, None]
        print("under the chin: the model's beard brought to the pictures' brightness (x %.2f)" % match)
    share, picked = np.nan_to_num(share), np.nan_to_num(picked)
    face[rows, cols, :3] = np.clip(share * picked + (1 - share) * face[rows, cols, :3], 0, 255).astype(np.uint8)
    (avatar / "M_Face.rgba").write_bytes(face.tobytes())
    print("under the chin: %d texels coloured from the model" % (share[:, 0] > 0.5).sum())


def ear_colour(avatar: Path, tpl, points: np.ndarray, laid: np.ndarray, tris: np.ndarray, vt: np.ndarray, tri_uv: np.ndarray,
               texture: np.ndarray, skin_score: np.ndarray) -> None:
    """The ears' colour, straight from the model: after fit_ears the avatar's ears lie on the model's to under a
    millimetre, so each texel of an ear takes the colour the model has at the nearest place of its skin (within
    4 mm), brought to the avatar's tone by the middle colour of the model's skin. No pictures are projected for
    this: an ear is all folds and edges, and pictures from several sides did not agree on it (it came out in
    patches). Over the ring of skin round the ear the colour goes over to what the texture has there."""
    static = ROOT / "assets/core/render_ict"
    uv = np.fromfile(static / "uvs.f32", "<f4").reshape(-1, 2).astype(np.float64)
    uv[:, 1] = 1 - uv[:, 1]            # the avatar's coordinates count down its pictures; the uv drawing here counts up
    index = np.fromfile(static / "indices.u32", "<u4")
    source = read_pack(ROOT / "assets/core/template_ict.pack")["render_src_v"]
    first, count = next((int(l.split()[2]), int(l.split()[3])) for l in (static / "parts.txt").read_text().splitlines() if l.split()[:1] == ["M_Face"])
    t = index[first:first + count].reshape(-1, 3)

    head_tris = tpl.tris[np.isin(tpl.tri_subset, [tpl.subset_id(x) for x in (tpl.skin,) + tuple(tpl.skin_extra)])]
    edges = np.unique(np.sort(np.concatenate([head_tris[:, [0, 1]], head_tris[:, [1, 2]], head_tris[:, [2, 0]]]), axis=1), axis=0)
    share = shell_hair.ear_vertices(tpl, points).astype(float)
    for step in (0.5,):                                        # one ring round the ear: half of the model's colour (further out the
                                                               # model is hair above the ear, and its colour left a mark on the skin)
        more = share.copy()
        np.maximum.at(more, edges[:, 0], (share[edges[:, 1]] > 0) * step)
        np.maximum.at(more, edges[:, 1], (share[edges[:, 0]] > 0) * step)
        share = np.maximum(share, more)

    steps = 3
    w3 = np.array([[i, j, steps - i - j] for i in range(steps + 1) for j in range(steps + 1 - i)], float) / steps
    is_skin = np.einsum("wk,tk->tw", w3, skin_score[tris]).ravel() > 0.5
    cloud_all = np.einsum("wk,tkd->twd", w3, laid[tris]).reshape(-1, 3)
    at_uv = np.einsum("wk,tkd->twd", w3, vt[tri_uv]).reshape(-1, 2)
    size = texture.shape[0]
    px = np.clip((np.stack([1 - at_uv[:, 1], at_uv[:, 0]], 1) * size).astype(int), 0, size - 1)
    colour_all = texture[px[:, 0], px[:, 1]].astype(np.float64)
    cloud, colour = cloud_all[is_skin], colour_all[is_skin]

    face = np.fromfile(avatar / "M_Face.rgba", np.uint8)
    side = int(round((len(face) / 4) ** 0.5))
    face = face.reshape(side, side, 4).copy()
    tone = np.median(face[-side // 20:, side // 3: 2 * side // 3, :3].reshape(-1, 3), axis=0).astype(np.float64)
    gain = tone / np.maximum(np.median(colour, axis=0), 1.0)
    draw = lambda values: render([DrawItem(positions=values[source][t], normals=np.zeros((len(t), 3, 3)), uvs=uv[t],
                                           tri_ids=np.arange(len(t), dtype=np.float32))], None, size=(side, side), uv_space=True)
    where = draw(points)
    amount = draw(np.stack([share, share, share], 1)).position[..., 0]
    rows, cols = np.nonzero(where.mask & (amount > 0.01))
    at = where.position[rows, cols].astype(np.float64)
    far, hit = cKDTree(cloud).query(at)
    picked = colour[hit]
    # The ring round the ear takes the model's colour at its own place, hair or skin. Taken from the skin alone, the
    # nearest skin above the ear was the ear's rim, and its pink lay as a pale band in the hair's fade over the ear.
    ring = amount[rows, cols] < 0.99
    far_all, hit_all = cKDTree(cloud_all).query(at[ring])
    far[ring], picked[ring] = far_all, colour_all[hit_all]
    amount = np.where(far < 0.004, amount[rows, cols], 0.0)[:, None]
    face[rows, cols, :3] = np.clip(amount * picked * gain + (1 - amount) * face[rows, cols, :3], 0, 255).astype(np.uint8)
    # Of the ear itself, what the model does not show (its back, which faces the head) takes the colour of the nearest
    # part of the ear the model does show, not the fill's tone: an orange patch stood on the ear's top otherwise.
    coloured = np.zeros((side, side), bool)
    coloured[rows[amount[:, 0] > 0.5], cols[amount[:, 0] > 0.5]] = True
    whole_ear = draw(np.repeat(shell_hair.ear_vertices(tpl, points).astype(float)[:, None], 3, axis=1)).position[..., 0] > 0.99
    if coloured.any():
        _, (ny, nx) = distance_transform_edt(~coloured, return_indices=True)
        bare = where.mask & whole_ear & ~coloured
        face[bare, :3] = face[ny[bare], nx[bare], :3]
    (avatar / "M_Face.rgba").write_bytes(face.tobytes())
    print("the ears' colour: %d texels from the model" % (amount[:, 0] > 0.5).sum())


def tone_by_place(avatar: Path, tpl, points: np.ndarray, chin: np.ndarray) -> None:
    """The flat tone of the skin beyond the pictures' reach, made to follow the skin beside it.

    The shared code fills what no picture reaches (the ears, the neck, the back of the head) with one colour: the
    middle colour of the face. A face is not one colour: in a room with a warm lamp on one side and a window on the
    other, the two cheeks differ, and an ear and a neck in the middle colour sit beside a pale cheek like parts of
    another head. Here the tone becomes a colour for every vertex of the head: where the pictures reached plain skin
    (no beard, brow or shadow) it is that skin's colour, and from there it spreads over the mesh, evenly, going over
    to the one tone some centimetres on. Where the shared code fades its pictures into the tone, the tone's share
    is changed likewise. The part M_BackHead, which is drawn in the flat tone, gets a picture of its own for this."""
    static = ROOT / "assets/core/render_ict"
    uv = np.fromfile(static / "uvs.f32", "<f4").reshape(-1, 2).astype(np.float64)
    uv[:, 1] = 1 - uv[:, 1]            # the avatar's coordinates count down its pictures; the uv drawing here counts up
    index = np.fromfile(static / "indices.u32", "<u4")
    source = read_pack(ROOT / "assets/core/template_ict.pack")["render_src_v"]
    parts = {l.split()[0]: (int(l.split()[2]), int(l.split()[3])) for l in (static / "parts.txt").read_text().splitlines() if l.strip()}

    def in_uv(name: str, size: int, values: np.ndarray):
        first, count = parts[name]
        t = index[first:first + count].reshape(-1, 3)
        return render([DrawItem(positions=values[source][t], normals=np.zeros((len(t), 3, 3)), uvs=uv[t], tri_ids=np.arange(len(t), dtype=np.float32))],
                      None, size=(size, size), uv_space=True)

    face = np.fromfile(avatar / "M_Face.rgba", np.uint8)
    side = int(round((len(face) / 4) ** 0.5))
    face = face.reshape(side, side, 4).copy()
    colour = face[..., :3].astype(np.float64)
    tone = np.median(colour[-side // 20:, side // 3: 2 * side // 3].reshape(-1, 3), axis=0)
    on_face = in_uv("M_Face", side, points)
    filled = (np.abs(colour - tone).max(2) < 3) | ~on_face.mask                       # the tone itself: no picture reached
    # ... but only the tone round the face. The shared code also paints the eyes' and nostrils' openings in the tone,
    # and those are not skin beyond the pictures' reach: given the tone of their place (the shadow round the eye),
    # the lids came out violet.
    islands, _ = label(filled)
    rim = np.unique(np.concatenate([islands[0], islands[-1], islands[:, 0], islands[:, -1]]))
    filled = np.isin(islands, rim[rim > 0])
    reached = np.clip(distance_transform_edt(~filled) / (0.07 * side), 0.0, 1.0)      # the pictures' share: 0 at the tone, 1 well inside
    reached = reached * reached * (3 - 2 * reached)
    # Kept for tools/hair_from_capture.py (paint_scalp): where the face's pictures, not the fill, made the skin.
    (avatar / "M_Face_reached.u8").write_bytes((np.where(on_face.mask, reached, 0.0) * 255).astype(np.uint8).tobytes())

    # Plain skin the pictures reached in full: where it is and what colour.
    weights = np.array([0.2126, 0.7152, 0.0722])
    plain = (reached > 0.98) & on_face.mask & (colour @ weights > 0.8 * (tone @ weights))
    rows, cols = np.nonzero(plain)
    keep = np.random.default_rng(0).choice(len(rows), min(len(rows), 80000), replace=False)
    spots, tints = on_face.position[rows[keep], cols[keep]].astype(np.float64), colour[rows[keep], cols[keep]]

    # A colour for every vertex of the head: that of such skin within 12 mm where there is any, spread over the mesh.
    head_tris = tpl.tris[np.isin(tpl.tri_subset, [tpl.subset_id(x) for x in (tpl.skin,) + tuple(tpl.skin_extra)])]
    head = np.unique(head_tris)
    slot = np.full(len(points), -1)
    slot[head] = np.arange(len(head))
    edges = np.unique(np.sort(np.concatenate([head_tris[:, [0, 1]], head_tris[:, [1, 2]], head_tris[:, [2, 0]]]), axis=1), axis=0)
    a, b = slot[edges[:, 0]], slot[edges[:, 1]]
    n = len(head)
    smooth = coo_matrix((np.concatenate([np.ones(len(a)), np.ones(len(a)), -np.ones(len(a)), -np.ones(len(a))]),
                         (np.concatenate([a, b, a, b]), np.concatenate([a, b, b, a]))), shape=(n, n)).tocsr()
    near = cKDTree(spots).query_ball_point(points[head], 0.012)
    known = np.array([len(k) >= 5 for k in near])
    given = np.array([tints[k].mean(0) if len(k) >= 5 else tone for k in near])
    system = (diags(1000.0 * known + 0.003) + smooth).tocsc()
    field = np.tile(tone, (len(points), 1))
    field[head] = np.stack([spsolve(system, 1000.0 * known * given[:, c] + 0.003 * tone[c]) for c in range(3)], 1)

    # The face's part: the tone's share of every texel goes from the one tone to the tone of its place.
    local = in_uv("M_Face", side, field / 255.0).position.astype(np.float64) * 255.0
    share = np.where(on_face.mask, 1 - reached, 0.0)[..., None]
    toned = colour + share * (local - tone)
    # Under the chin the pictures end at a line the shared code cuts (5 mm under the jaw line), and the beard's dark
    # foot ended there in a hard, jagged edge against the fill: a dark tooth under the chin from every side (11 December
    # 2026). Below the chin the picture itself is faded into the tone of its place over the same distance.
    below = np.clip((chin[2] + 0.01 - on_face.position[..., 2].astype(np.float64)) / 0.015, 0.0, 1.0)     # Z is up
    below = np.where(on_face.mask, below * below * (3 - 2 * below), 0.0)[..., None]
    faded = (1 - share) * colour + share * local
    colour = np.clip(toned + below * (faded - toned), 0, 255)
    face[..., :3] = colour.astype(np.uint8)
    (avatar / "M_Face.rgba").write_bytes(face.tobytes())

    # The back of the head and the neck: a picture of the tone of each place.
    size = 512
    back = in_uv("M_BackHead", size, field / 255.0)
    picture = np.where(back.mask[..., None], back.position.astype(np.float64) * 255.0, tone)
    _, (ny, nx) = distance_transform_edt(~back.mask, return_indices=True)           # past the part's edges in the picture: the nearest texel's
    picture = picture[ny, nx]
    (avatar / "M_BackHead.rgba").write_bytes(np.dstack([np.clip(picture, 0, 255).astype(np.uint8), np.full((size, size), 255, np.uint8)]).tobytes())
    job = (avatar / "avatar.job").read_text().splitlines()
    for k, line in enumerate(job):
        f = line.split()
        if f[:2] == ["part", "M_BackHead"]:
            f[9:12] = [str(avatar / "M_BackHead.rgba"), str(size), str(size)]
            job[k] = " ".join(f)
    (avatar / "avatar.job").write_text("\n".join(job) + "\n")
    off = np.abs(field[head] - tone).max(1)
    print("the tone by place: %d of the head's %d vertices lie on plain skin the pictures reached; elsewhere the tone differs from the one tone "
          "by up to %.0f of 255 (median %.0f)" % (known.sum(), n, off[~known].max(), np.median(off[~known])))


EYES = [(33, 133, 160, 144, 158, 153), (362, 263, 385, 380, 387, 373)]     # MediaPipe: an eye's corners, and two pairs of upper and lower lid


def openness(points: np.ndarray) -> float:
    """How far open the eyes are in a picture's landmarks: the gap between the lids over the eye's width, both eyes."""
    gap = lambda a, b: np.linalg.norm(points[a] - points[b])
    return float(np.mean([(gap(u1, l1) + gap(u2, l2)) / (2 * gap(a, b)) for a, b, u1, l1, u2, l2 in EYES]))


def rest_lids(avatar: Path, person: float, scene: str) -> float:
    """How much of the blink shapes the avatar must hold at rest for its eyes to be as far open as the person's
    (`person`: openness in the video's frames). The avatar is drawn with more and more of the shapes and MediaPipe
    measures each picture as it measured the frames, so the two are measured alike. Written to the avatar's job as
    `rest` lines (filament_renderer/avatar_renderer.h); 0 when the person's eyes are no less open than the avatar's."""
    job = (avatar / "avatar.job").read_text()
    job = "".join(l + "\n" for l in job.splitlines() if not l.startswith("rest "))
    doses = [0.0, 0.15, 0.3, 0.45, 0.6]
    try:
        (avatar / "avatar.job").write_text(job + "showhair 0\nlens 85.0 0.8 0.0\n")
        pictures = render_device_avatar.render(avatar, scene, 800, [(0.0, {"eyeBlinkLeft": d, "eyeBlinkRight": d}) for d in doses])
    finally:
        (avatar / "avatar.job").write_text(job)
    seen = [detect_face(picture) for picture in pictures]
    open_at = [(d, openness(o.points)) for d, o in zip(doses, seen) if o is not None]
    if len(open_at) < 2:
        print("the lids: MediaPipe did not find the avatar's face; left as they are")
        return 0.0
    d, o = np.array(open_at).T
    dose = float(np.clip(np.interp(-person, -o, d), 0.0, 0.6)) if person < o[0] else 0.0     # openness falls as the dose grows
    print("the lids: the person's eyes are %.3f open (gap over width), the avatar's %.3f; %.2f of the blink shapes held at rest (%s)" % (
        person, o[0], dose, ", ".join("%.2f: %.3f" % pair for pair in open_at)))
    if dose > 0.01:
        with open(avatar / "avatar.job", "a") as f:
            f.write("rest eyeBlinkLeft %.3f\nrest eyeBlinkRight %.3f\n" % (dose, dose))
    return dose


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("capture", type=Path)
    ap.add_argument("--frames", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--views", default="0 35 -35", help="the angles round the head the model is drawn from, degrees; the first is the front")
    ap.add_argument("--no-depth", action="store_true")
    ap.add_argument("--face-only", action="store_true", help="leave the head's shape beyond the face as the shared code made it")
    ap.add_argument("--template-ears", action="store_true", help="leave the ears as the template's (see fit_ears, ear_colour)")
    ap.add_argument("--skin-beyond", action="store_true", help="a trial: colour the neck and the back of the head from the model, "
                    "where the shared code leaves one flat tone (see skin_beyond; in the one video tried it came out in patches)")
    ap.add_argument("--distance", type=float, default=0.45, help="the drawing camera, metres from the face")
    ap.add_argument("--scene", default="ev")
    ap.add_argument("--size", type=int, default=640)
    args = ap.parse_args()
    out = args.out if args.out.is_absolute() else ROOT / args.out
    avatar, debug = out / "avatar", args.capture / "debug"
    avatar.mkdir(parents=True, exist_ok=True)
    debug.mkdir(exist_ok=True)

    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    mine = binding.positions(tpl)                       # the template's own face: a usual head's size and direction
    usable = binding.valid.copy()
    usable[IRIS] = False

    v, vt, tris, tri_uv, texture = read_model(args.capture / "model")
    small = np.asarray(Image.fromarray(texture).resize((2048, 2048), Image.LANCZOS))
    n = normals_of(v, tris)
    poses = {p["file"]: np.array(p["matrix"]) for p in json.loads((args.capture / "poses.json").read_text())["poses"]}
    files = sorted(poses)
    print("model: %d vertices, %d triangles, texture %dx%d; %d frames placed" % (len(v), len(tris), texture.shape[1], texture.shape[0], len(files)))
    faces = faces_in(args.frames, files)
    if not faces:
        raise SystemExit("no frame shows the face: the model cannot be laid on the head")
    frontal = sorted(faces, key=lambda k: turned(faces[k]))
    lay, flipped = lay_by_landmarks((v, tris, vt, tri_uv, n, small), poses, frontal, (faces[frontal[0]].width, faces[frontal[0]].height), mine, usable, debug)

    # The pictures and depths the shared code is given: the laid-on model from the front and the sides.
    laid, centre = lay(v), mine[usable].mean(0)
    close = (np.linalg.norm(laid - centre, axis=1) < 0.35)[tris].all(1)
    item = item_of(laid, tris[close], vt, tri_uv[close], n @ lay.R.T, texture)
    focal = HEIGHT / 2 / np.tan(np.radians(FOV) / 2)
    K = np.array([[focal, 0, WIDTH / 2], [0, focal, HEIGHT / 2], [0, 0, 1.0]])
    shots = []
    for yaw in [float(x) for x in args.views.split()]:
        cam = orbit_camera(centre, yaw, 0.0, distance=args.distance, fov_y_deg=FOV, width=WIDTH, height=HEIGHT)
        rr = render([item], cam, ambient=1.0, light_dir=(0, 0, 1))
        obs = detect_face(rr.color)
        if obs is None:
            print("from %+.0f degrees: no face found in the model's picture; left out" % yaw)
            continue
        depth = -(rr.position.astype(np.float64) @ cam.view[:3, :3].T + cam.view[:3, 3])[..., 2]
        depth = np.where(rr.mask, depth, np.nan).astype(np.float32)
        shots.append(Shot("%+.0f" % yaw, "front" if not shots else "side", np.ascontiguousarray(rr.color), K,
                          None if args.no_depth else depth, None if args.no_depth else K, obs, {}))
    if len(shots) < 2:
        raise SystemExit("fewer than two usable pictures of the model")
    marked = []
    for s in shots:
        picture = s.image.copy()
        for x, y in np.round(s.obs.points[::3]).astype(int):
            if 1 <= x < WIDTH - 1 and 1 <= y < HEIGHT - 1:
                picture[y - 1:y + 2, x - 1:x + 2] = (0, 255, 120)
        marked.append(np.concatenate([s.image, picture])[::2, ::2])
    Image.fromarray(np.concatenate(marked, axis=1)).save(out / "views.jpg", quality=90)

    pack = capture_pack(shots)
    # No skin grain from the shared code here: tone_by_place below finds the flat tone by its colour, and
    # tools/skin_detail.py lays the grain afterwards, over the tone by place (the phones lay it in the shared code).
    pack["skin_grain"] = np.array([0.0], np.float32)
    write_pack(out / "capture_input.pack", pack)
    run = subprocess.run([str(ROOT / "core/build/capture_cli"), str(ROOT / "assets/core/template_ict.pack"), str(out / "capture_input.pack"),
                          str(ROOT / "assets/core/render_ict"), str(avatar), str(out / "result.pack")], capture_output=True, text=True)
    (out / "capture_input.pack").unlink()              # the pictures: not kept twice
    if run.returncode != 0:
        raise SystemExit("capture_cli failed: " + run.stderr.strip())
    print(run.stdout.strip())

    if not args.face_only:
        # 4. The rest of the bare skin is brought to the model, and the avatar is written again on the new shape.
        result = read_pack(out / "result.pack")
        points = result["points"].astype(np.float64)
        fitted = binding.positions(tpl, points)
        lay, _ = lay_by_surface(lay, v, tris, tpl, points, fitted, usable)
        laid, turned_n = lay(v), n @ lay.R.T
        head = np.unique(tpl.tris[np.isin(tpl.tri_subset, [tpl.subset_id(x) for x in (tpl.skin,) + tuple(tpl.skin_extra)])])
        middle = points[head][points[head, 2] > fitted[13, 2]].mean(0)
        near = (np.linalg.norm(laid - middle, axis=1) < 0.40)[tris].all(1)
        (face_skin, body_skin, hair), _ = seen_as(laid, turned_n, item_of(laid, tris[near], vt, tri_uv[near], turned_n, small), middle, (3, 2, 1))
        # Thin hair, by colour: what the segmenter calls hair but is coloured like this skin more than like this hair
        # (the colours learnt from the model: its hair far from the hair's edge, the skin of its face).
        corner_uv = np.zeros((len(v), 2))
        corner_uv[tris.ravel()] = vt[tri_uv.ravel()]
        at = np.clip((np.stack([1 - corner_uv[:, 1], corner_uv[:, 0]], 1) * small.shape[0]).astype(int), 0, small.shape[0] - 1)
        lab = cv2.cvtColor(small, cv2.COLOR_RGB2LAB).astype(np.float64)[at[:, 0], at[:, 1]]
        haired = hair > 0.5
        inside = np.zeros(len(v))
        inside[haired] = cKDTree(laid[~haired]).query(laid[haired])[0]
        thick = haired & (inside > 0.04) if (haired & (inside > 0.04)).sum() > 500 else haired & (inside > 0.02)
        thin = haired & (like_hair_colour(lab, lab[thick], lab[face_skin > 0.9]) < 0.5)
        print("the model's hair: %d vertices, %d of them thin (the skin shows through)" % (haired.sum(), thin.sum()))
        skin = np.clip(face_skin + body_skin - hair, 0.0, 1.0)
        if not args.template_ears:
            points = fit_ears(tpl, points, laid, tris[near], skin)
        new = reshape(tpl, points, fitted, laid, tris[near], skin, hair, thin)
        new = smooth_neck(tpl, new, binding.positions(tpl, new)[152])
        new = fit_under_chin(tpl, new, laid, tris[near], binding.positions(tpl, new)[JAW_LINE])
        hair_lines = [l for l in (avatar / "avatar.job").read_text().splitlines() if l.startswith("hair ")]

        # 5. The texture's pictures: the model, laid on the finished head, from all of BAKE. A camera of ours is
        # known exactly; the shared code wants it as "camera = R head + t" with the camera looking down +Z, Y down.
        flip = np.diag([1.0, -1.0, -1.0])
        landmarks = binding.positions(tpl, new)
        item = item_of(laid, tris[near], vt, tri_uv[near], turned_n, texture)
        views = BAKE
        again = {"view_count": np.array([len(views)], np.int32), "points": new.astype(np.float32),
                 "texture_reach": pack["texture_reach"],
                 "texture_detail_sigma": np.array([8.0], np.float32),
                 # The phones' rule, kept: nothing from lower than 5 mm under the jaw line. With the picture from below
                 # it was tried at 30 mm, for the beard under the chin: the avatar's neck is the template's and does not
                 # lie on the model's, so the beard there landed as a second strip on the neck, with a gap above it.
                 "texture_below_chin": pack["texture_below_chin"]}
        shown = []
        for i, (yaw, pitch) in enumerate(views):
            cam = orbit_camera(centre, yaw, pitch, distance=args.distance, fov_y_deg=FOV, width=WIDTH, height=HEIGHT)
            rr = render([item], cam, ambient=1.0, light_dir=(0, 0, 1))
            R, t = flip @ cam.view[:3, :3], flip @ cam.view[:3, 3]
            if i == 0:          # the same camera as the fit's first picture: the two should nearly agree
                turn = np.degrees(np.arccos(np.clip((np.trace(R @ result["R"][0].T.astype(np.float64)) - 1) / 2, -1, 1)))
                print("the front camera against the fit's: %.1f degrees apart, %.1f mm" % (turn, np.linalg.norm(t - result["t"][0]) * 1000))
            c = landmarks @ R.T + t
            projected = np.stack([focal * c[:, 0] / c[:, 2] + WIDTH / 2, focal * c[:, 1] / c[:, 2] + HEIGHT / 2], 1)
            # Not every landmark has a place on the head (binding.valid): the rest would fall anywhere. The shared code
            # paints the eye openings over inside the outline of each eye's sixteen landmarks, and with strays among
            # them it painted over half the picture. The strays go to the middle of their eye's sound ones (of the
            # face's, for the others).
            projected[~binding.valid] = projected[binding.valid].mean(0)
            for ring in EYE_RINGS:
                sound = [k for k in ring if binding.valid[k]]
                projected[[k for k in ring if not binding.valid[k]]] = projected[sound].mean(0)
            obs = detect_face(rr.color) if pitch == 0 and abs(yaw) < 40 else None      # MediaPipe's own where it is sure: the eyes are read from them
            face_mark, hair_mark, body_mark = class_masks(rr.color, (3, 1, 2))
            again[f"v{i}_image"] = np.ascontiguousarray(rr.color)
            again[f"v{i}_K"] = np.array([focal, focal, WIDTH / 2, HEIGHT / 2], np.float32)
            again[f"v{i}_R"], again[f"v{i}_t"] = R.astype(np.float32), t.astype(np.float32)
            again[f"v{i}_landmarks"] = (obs.points if obs is not None else projected).astype(np.float32)
            again[f"v{i}_skin_mask"] = np.minimum(face_mark + body_mark, 1).astype(np.float32)
            again[f"v{i}_hair_mask"] = hair_mark.astype(np.float32)
            marked = rr.color.copy()                 # where the finished head's landmarks fall in the picture: a check of the camera
            for x, y in np.round(projected[::2]).astype(int):
                if 2 <= x < WIDTH - 2 and 2 <= y < HEIGHT - 2:
                    marked[y - 2:y + 3, x - 2:x + 3] = (0, 255, 120)
            shown.append(marked[::2, ::2])
        Image.fromarray(np.concatenate(shown, axis=1)).save(out / "views_texture.jpg", quality=90)
        write_pack(out / "texture_input.pack", again)
        run = subprocess.run([str(ROOT / "core/build/avatar_cli"), str(ROOT / "assets/core/template_ict.pack"), str(out / "texture_input.pack"),
                              str(ROOT / "assets/core/render_ict"), str(avatar)], capture_output=True, text=True)
        (out / "texture_input.pack").unlink()
        if run.returncode != 0:
            raise SystemExit("avatar_cli failed: " + run.stderr.strip())
        print(run.stdout.strip())
        with open(avatar / "avatar.job", "a") as f:            # the hair the shared code made from the pictures stays
            f.writelines(l + "\n" for l in hair_lines)
        result["points_fit"], result["points"] = result["points"], new.astype(np.float32)
        write_pack(out / "result.pack", result)
        tone_by_place(avatar, tpl, new, binding.positions(tpl, new)[152])
        if not args.template_ears:
            ear_colour(avatar, tpl, new, laid, tris[near], vt, tri_uv[near], texture, skin)
        neck_colour(avatar, tpl, new, laid, tris[near], vt, tri_uv[near], texture, skin, binding.positions(tpl, new)[JAW_LINE])
        if args.skin_beyond:
            skin_beyond(avatar, tpl, new, laid, tris[near], vt, tri_uv[near], texture, np.clip(face_skin + body_skin - hair, 0.0, 1.0))

    # 6. The lids at rest. The shapes are the template's and leave every avatar's eyes as far open as the template's;
    # how far open this person's are is read from the frames that look at the face from straight on, and of those
    # only the ones in which the person looks into the lens, without blinking (MediaPipe's eyeLookDown, eyeLookUp
    # and eyeBlink, both eyes, under 0.15, 0.15 and 0.2). The upper lid follows the eye down: in most frames of a video
    # filmed with the phone in hand the person looks at its screen, below the lens, and those frames made the eyes
    # look less open than they are (in the second video 0.279 against 0.29-0.31 looking into the lens, and the avatar
    # was given 15 % of the blink at rest: sleepy eyes). Of those, the more open end (90th percentile): a frame shows
    # the lids lower than they rest, never higher (a blink coming or going, blur), and even the middle of the frames
    # looking into the lens (0.281) left the avatar's lids lower than the person's in the pictures side by side. Where
    # there are fewer than three, the more open of all the frames from straight on, as before.
    ahead, straight = [], []
    both = lambda seen, shape: 0.5 * (seen.blendshapes.get(shape + "Left", 0.0) + seen.blendshapes.get(shape + "Right", 0.0))
    for name, seen in faces.items():
        eye = lay(np.linalg.inv(pose_camera(poses[name], 1000.0, 0, 0, 2, 2, 0.1, 10, flipped).view)[:3, 3][None])[0] - centre
        if abs(np.degrees(np.arctan2(eye[0], -eye[1]))) < 15 and abs(np.degrees(np.arcsin(eye[2] / np.linalg.norm(eye)))) < 12:
            ahead.append(openness(seen.points))
            if both(seen, "eyeLookDown") < 0.15 and both(seen, "eyeLookUp") < 0.15 and both(seen, "eyeBlink") < 0.2:
                straight.append(ahead[-1])
    print("the lids: %d frames from straight on, %d of them looking into the lens (%s)" % (len(ahead), len(straight), " ".join("%.3f" % o for o in sorted(straight))))
    if len(straight) >= 3:
        rest_lids(avatar, float(np.percentile(straight, 90)), args.scene)
    elif len(ahead) >= 3:
        rest_lids(avatar, float(np.percentile(ahead, 75)), args.scene)
    else:
        print("the lids: fewer than three frames from straight on; left as they are")

    job = (avatar / "avatar.job").read_text()
    try:
        with_hair = render_device_avatar.render(avatar, args.scene, args.size, FRAMES)
        (avatar / "avatar.job").write_text(job + "showhair 0\n")
        bald = render_device_avatar.render(avatar, args.scene, args.size, FRAMES)
    finally:
        (avatar / "avatar.job").write_text(job)
    Image.fromarray(np.concatenate([np.concatenate(list(bald), axis=1), np.concatenate(list(with_hair), axis=1)])).save(out / "sheet.jpg", quality=90)
    print("wrote", out / "sheet.jpg")


if __name__ == "__main__":
    main()
