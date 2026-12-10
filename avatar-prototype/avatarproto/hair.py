"""A person's own hair as a shell over the fitted head, from the capture itself (a trial on the Mac, 9 Dec 2026).

The avatar had no hair at all: the fitted head is the template's bald one, and a bald head with the person's face
on it reads as a large head with a very high forehead, although the skull itself fits the photos (README, "Saç").
Hair strands cannot be rebuilt from three photos on a phone, and there is no library of hair to choose from. What
the capture does hold is enough for a surface:

* where the hair is: the segmenter the texture already uses marks hair in every photo;
* how far it stands off the scalp: the iPhone's depth sensor measures the hair's surface (on 99 to 100 % of the
  hair's pixels in the first capture looked at), and the fitted skull says where the scalp is under it; where the
  hair shows beyond the skull's outline in a photo, the outline says the same without any depth;
* what it looks like: the photos, as for the face.

So: a thickness for every vertex of the scalp (measured where a photo sees it, carried smoothly over the top and
the back of the head, which no photo of a capture sees), the scalp's own triangles pushed out along their normals
by it, and the photos projected onto that surface. It is a surface, not strands: it follows short hair well and
cannot follow hair that hangs free of the head.
"""
from __future__ import annotations

from dataclasses import dataclass

import cv2
import numpy as np
import scipy.sparse as sp
from scipy.ndimage import distance_transform_edt, gaussian_filter
from scipy.spatial import cKDTree
from scipy.sparse.linalg import spsolve

from .fit import View
from .render import DrawItem, render
from .scene import template_items
from .template import Template

# The segmenter's classes (MediaPipe's multiclass selfie segmenter).
HAIR, BODY_SKIN, FACE_SKIN = 1, 2, 3

EDGE = 0.06             # the shell reaches down to this (smoothed) amount of hair: a centimetre or so past the hair's edge
MOST = 0.06             # metres: hair on the head stands no further off the scalp than this (a measurement that says so is wrong)
MOST_LONG = 0.10        # ...and hair that hangs down beside the neck no further off the neck and the shoulders than this
LONG_LEAST = 25         # hair seen over this many vertices below the mouth's height is hair that hangs down: long hair
FACING_LEAST = 0.35     # how squarely a piece of scalp has to face a camera for that photo to say anything about it


def classes_from_confidence(hair: np.ndarray, body: np.ndarray, face: np.ndarray) -> np.ndarray:
    """The class of every pixel from the segmenter's confidences, as the phones have them (they keep the three
    confidences, not the segmenter's own choice among its six classes): a pixel is of a class where that class's
    confidence is above a half. The same rule as core/src/hair.cpp."""
    cls = np.zeros(hair.shape, np.uint8)
    cls[hair > 0.5] = HAIR
    cls[body > 0.5] = BODY_SKIN
    cls[face > 0.5] = FACE_SKIN
    return cls


@dataclass
class HairShell:
    vertices: np.ndarray        # indices into the head's points: the scalp's vertices that carry hair
    positions: np.ndarray       # (len(vertices), 3) where each stands, pushed out by its thickness
    normals: np.ndarray         # (len(vertices), 3)
    tris: np.ndarray            # (T, 3) indices into `vertices`
    tri_uv: np.ndarray          # (T, 3, 2) the shell's texture coordinates, a corner at a time
    cover: np.ndarray           # (len(vertices),) 0..1: how surely there is hair at each of them; the hair ends where it is 0.5
    thickness: np.ndarray       # (N,) metres, for every point of the head (0 where there is no hair)
    amount: np.ndarray          # (N,) 0..1: how surely there is hair at every point of the head
    measured: np.ndarray        # (N,) bool: a photo said so itself (the rest is carried over from those)
    notes: dict


def _head_triangles(tpl: Template) -> np.ndarray:
    names = (tpl.skin,) + tuple(tpl.skin_extra)
    return np.nonzero(np.isin(tpl.tri_subset, [tpl.subset_id(n) for n in names]))[0]


def ear_vertices(tpl: Template, points: np.ndarray) -> np.ndarray:
    """(N,) bool: the ears. They are the head's thin parts at its sides: a vertex whose own back lies a few
    millimetres behind it, well off the head's middle; with the two rings of vertices round those, for the ear's root.

    Hair does not grow on an ear, but in a photo it shows past the ear's outline (the hair behind it), and a shell
    that took that for hair standing off the ear painted a dark patch on the ear."""
    tris = tpl.tris[_head_triangles(tpl)]
    on_head = np.zeros(len(points), bool)
    on_head[np.unique(tris)] = True
    idx = np.nonzero(on_head)[0]
    normals = tpl.vertex_normals(points)
    thin = np.zeros(len(points), bool)
    for a, near in zip(idx, cKDTree(points[idx]).query_ball_point(points[idx], 0.012)):
        q = idx[near]
        d = points[q] - points[a]
        behind = -(d @ normals[a])
        beside = np.linalg.norm(d + behind[:, None] * normals[a], axis=1)
        thin[a] = bool(np.any((behind > 0.001) & (behind < 0.009) & (beside < 0.004) & (normals[q] @ normals[a] < -0.2)))
    side = np.abs(points[:, 0] - np.median(points[on_head, 0])) > 0.055
    ear = thin & side
    for _ in range(2):
        ring = np.zeros(len(points), bool)
        ring[tris[np.any(ear[tris], axis=1)].ravel()] = True
        ear |= ring & side
    return ear


def _grid(a: np.ndarray, width: int, height: int, nearest: bool = True) -> np.ndarray:
    return cv2.resize(a, (width, height), interpolation=cv2.INTER_NEAREST if nearest else cv2.INTER_LINEAR)


def observe(tpl: Template, points: np.ndarray, views: list[View], classes: list[np.ndarray], use_depth: bool = True,
            outline_above: float | None = None) -> dict:
    """What each photo says about the hair over every vertex of the head.

    classes: per view, the segmenter's class of every pixel (any size; it is brought to the photo's).
    Returns sums per vertex: hair (how much the photos saw hair over it), skin (how much they saw bare skin),
    thick (the weighted sum of the thickness the depth sensor gives), thick_weight, outline (the furthest the hair
    shows beyond the skull's outline next to it, metres), the height of the mouth (the hair's floor), and
    hair_points: where the depth sensor measured hair, in the head's own axes (for hair that hangs free, curtain).
    outline_above: hair that shows beyond the outline below this height is not the scalp's (it hangs, and is the
    curtain's to carry).
    """
    n = len(points)
    head_tris = _head_triangles(tpl)
    is_head_tri = np.zeros(len(tpl.tris), bool)
    is_head_tri[head_tris] = True
    out = {k: np.zeros(n) for k in ("hair", "skin", "thick", "thick_weight", "outline")}
    ears = ear_vertices(tpl, points)
    ear_tri = np.any(ears[tpl.tris], axis=1)
    notes = []
    mouth_height = None
    brow_height = None
    hair_points = []
    for k, v in enumerate(views):
        h, w = v.image.shape[:2]
        rr = render(template_items(tpl, points), v.camera())
        seen = rr.mask & is_head_tri[np.clip(rr.tri_id, 0, len(tpl.tris) - 1)]
        cam = rr.position.astype(np.float64) @ v.R.T + v.t          # the scalp's point under every pixel, in the camera's axes
        distance = np.linalg.norm(cam, axis=2)
        facing = -((rr.normal.astype(np.float64) @ v.R.T) * cam).sum(2) / np.maximum(distance, 1e-9)
        cls = _grid(classes[k].astype(np.uint8), w, h)
        usable = seen & (facing > FACING_LEAST)
        weight = np.where(usable, facing ** 2, 0.0)
        corners = tpl.tris[np.clip(rr.tri_id, 0, len(tpl.tris) - 1)]      # (H, W, 3) the vertices under every pixel

        def splat(target: np.ndarray, pixels: np.ndarray, values: np.ndarray):
            for c in range(3):
                np.add.at(target, corners[pixels][:, c], values[pixels] / 3)

        hair_px = usable & (cls == HAIR)
        skin_px = usable & ((cls == FACE_SKIN) | (cls == BODY_SKIN))
        splat(out["hair"], hair_px, weight)
        splat(out["skin"], skin_px, weight)
        note = {"view": k, "hair_pixels": int(hair_px.sum())}

        # Where the hair stands, from the depth sensor: the scalp's own depth under the pixel, less the depth
        # measured there, along the scalp's normal. What the same difference is over bare skin, squarely seen, is
        # the measurement's own offset in this photo and is taken off.
        if use_depth and v.depth is not None:
            measured = _grid(v.depth.astype(np.float32), w, h)
            ok = np.isfinite(measured) & (measured > 0.05)
            off = cam[..., 2] - measured
            skin_ok = seen & ok & (cls == FACE_SKIN) & (facing > 0.7)
            offset = float(np.median(off[skin_ok])) if skin_ok.sum() > 500 else 0.0
            thick = np.clip((off - offset) * facing, 0.0, MOST_LONG)
            good = hair_px & ok & ((off - offset) < MOST_LONG * 1.5)
            splat(out["thick"], good, weight * thick)
            splat(out["thick_weight"], good, weight)
            note.update(depth_offset_mm=offset * 1000, depth_on_hair=float(good.sum() / max(hair_px.sum(), 1)),
                        thickness_mm=[float(x) for x in np.percentile(thick[good] * 1000, [10, 50, 90])] if good.any() else None)
            # Every pixel of hair the sensor measured, as a point in the head's own axes (the same offset taken off).
            hy, hx = np.nonzero((cls == HAIR) & ok)
            hy, hx = hy[::3], hx[::3]
            z = measured[hy, hx] + offset
            in_camera = np.stack([(hx - v.K[0, 2]) / v.K[0, 0] * z, (hy - v.K[1, 2]) / v.K[1, 1] * z, z], 1)
            hair_points.append((in_camera - v.t) @ v.R)

        # Where the hair shows beyond the skull's outline: every such pixel belongs to the nearest pixel of the
        # skull, and tells the scalp there how far the hair reaches past it. The whole drawn head counts as "skull"
        # here (shoulders too), so hair over the shoulders is not taken for hair standing off them.
        beyond = (cls == HAIR) & ~rr.mask
        if beyond.any() and seen.any():
            far, nearest = distance_transform_edt(~rr.mask, return_indices=True)
            ys, xs = np.nonzero(beyond)
            ny, nx = nearest[0][ys, xs], nearest[1][ys, xs]
            reach = far[ys, xs] * cam[ny, nx, 2] / v.K[0, 0]                 # pixels to metres at that depth
            # Not what shows past an ear: that is the hair behind the ear, and says nothing of the ear.
            keep = seen[ny, nx] & (reach < MOST_LONG) & ~ear_tri[np.clip(rr.tri_id[ny, nx], 0, len(tpl.tris) - 1)]
            if outline_above is not None:
                keep &= rr.position[ny, nx, 2] > outline_above
            for c in range(3):
                np.maximum.at(out["outline"], corners[ny[keep], nx[keep], c], reach[keep])
            note.update(beyond_pixels=int(keep.sum()), beyond_mm=float(np.percentile(reach[keep] * 1000, 90)) if keep.any() else 0.0)

        # The mouth's height on the head, from the most frontal photo's own landmarks: nothing below it is hair.
        if mouth_height is None and v.obs is not None:
            u, r = np.round(v.obs.points[13]).astype(int)
            if 0 <= r < h and 0 <= u < w and rr.mask[r, u]:
                mouth_height = float(rr.position[r, u, 2])
            brows = [rr.position[int(round(y)), int(round(x)), 2] for x, y in v.obs.points[[105, 334]]
                     if 0 <= int(round(y)) < h and 0 <= int(round(x)) < w and rr.mask[int(round(y)), int(round(x))]]
            if brows:
                brow_height = float(np.mean(brows))
        notes.append(note)
    out["floor"] = mouth_height
    out["brows"] = brow_height
    out["hair_points"] = np.concatenate(hair_points) if hair_points else np.zeros((0, 3))
    out["ears"] = ears
    out["notes"] = notes
    return out


def _laplacian(n: int, tris: np.ndarray) -> sp.csr_matrix:
    a = np.concatenate([tris[:, [0, 1]], tris[:, [1, 2]], tris[:, [2, 0]]])
    a = np.unique(np.sort(a, axis=1), axis=0)
    w = sp.coo_matrix((np.ones(len(a)), (a[:, 0], a[:, 1])), shape=(n, n))
    w = (w + w.T).tocsr()
    return (sp.diags(np.asarray(w.sum(1)).ravel()) - w).tocsr()


def _carry(lap: sp.csr_matrix, known: np.ndarray, values: np.ndarray, among: np.ndarray, pull: float = 0.0, towards: float = 0.0) -> np.ndarray:
    """Values on the vertices `among` that are not `known`, as smooth as the surface allows between the known ones
    (and pulled, a little, towards `towards`)."""
    out = values.astype(np.float64).copy()
    free = np.nonzero(among & ~known)[0]
    if len(free) == 0:
        return out
    fixed = np.nonzero(known)[0]
    a = lap[free][:, free] + pull * sp.eye(len(free))
    b = -lap[free][:, fixed] @ out[fixed] + pull * towards
    out[free] = spsolve(a.tocsc(), b)
    return out


def shell(tpl: Template, points: np.ndarray, seen: dict, least_weight: float = 1.5, carry_hanging: bool = True) -> HairShell:
    """The hair's surface over the head, from what the photos said (observe).

    carry_hanging: hair that hangs down is carried by the neck and the shoulders (the first way that was tried).
    False when a curtain carries it: the shell then ends at the mouth's height, as for short hair."""
    n = len(points)
    head_tris = tpl.tris[_head_triangles(tpl)]
    on_head = np.zeros(n, bool)
    on_head[np.unique(head_tris)] = True
    lap = _laplacian(n, head_tris)
    normals = tpl.vertex_normals(points)

    # Is there hair over a vertex? Where the photos looked: by what they saw more of. Below the mouth: never.
    looked = (seen["hair"] + seen["skin"]) > least_weight
    said_hair = looked & (seen["hair"] > 0.6 * (seen["hair"] + seen["skin"]))
    said_skin = looked & ~said_hair
    said_hair |= on_head & (seen["outline"] > 0.004)             # hair shows past the skull's outline next to it
    said_skin &= ~said_hair
    # No hair on the face itself: below the brows and within 55 degrees of straight ahead, a lock that lies across a
    # cheek in one photo is not hair growing there (it came out as a patch on the cheek, seen from every side).
    if seen.get("brows") is not None:
        axis = points[on_head & (points[:, 2] > (seen["floor"] or -np.inf))][:, :2].mean(0)
        ahead = np.abs(np.degrees(np.arctan2(points[:, 0] - axis[0], -(points[:, 1] - axis[1])))) < 55
        face = on_head & ahead & (points[:, 2] < seen["brows"])
        said_hair &= ~face
        said_skin |= face
    # An ear the photos saw bare is bare all over, its back too (which no photo sees, and which the hair above it
    # would otherwise be carried onto); an ear they saw under hair (long hair) is under it all over.
    ears = seen["ears"] & on_head
    middle = np.median(points[on_head, 0])
    for side in (points[:, 0] < middle, points[:, 0] >= middle):
        ear = ears & side
        covered = seen["hair"][ear].sum() > 0.6 * (seen["hair"][ear].sum() + seen["skin"][ear].sum()) and seen["hair"][ear].sum() > least_weight
        said_hair[ear & ~looked] = covered
        said_skin[ear & ~looked] = not covered
    # Below the mouth's height there is no hair on a head with short hair (the nape's hairline is about there, and
    # no photo sees the back of the neck). Hair that hangs down shows itself: the photos see it over the neck and
    # the shoulders, and then the neck and the shoulders carry it like the scalp does.
    # What faces the ground and no photo looked at (under the chin and the jaw) is bare: hair that hangs down on
    # both sides of the neck was otherwise carried across under the chin, as a strap.
    # (Not what faces backwards as well: the back of the head slopes in towards the nape, and is no chin.)
    said_skin |= on_head & ~looked & ~said_hair & (normals[:, 2] < -0.3) & (normals[:, 1] < 0.1)
    floor = seen["floor"] if seen["floor"] is not None else -np.inf
    below = on_head & (points[:, 2] < floor)
    hangs = int((said_hair & below & ~ears).sum()) >= LONG_LEAST
    low = np.zeros(n, bool) if hangs and carry_hanging else below
    most = MOST_LONG if hangs and carry_hanging else MOST
    said_hair &= ~low
    if hangs and carry_hanging:
        # Hair that hangs down beside the neck hangs down behind it too: what faces backwards and no photo looked at
        # is under hair, down to as far as the hair was seen to reach. (Carried over from the sides alone, the back
        # of the head came out bare in the middle.)
        reach = np.percentile(points[said_hair & on_head & ~ears, 2], 5)
        said_hair |= on_head & ~looked & ~said_skin & (normals[:, 1] > 0.2) & (points[:, 2] > reach)
    known = on_head & (said_hair | said_skin | low)
    amount = _carry(lap, known, np.where(said_hair & ~low, 1.0, 0.0), on_head)
    amount = np.clip(amount, 0.0, 1.0)
    hairy = on_head & (amount > 0.5)
    # Where the photos looked, a vertex is either under hair or not, so the amount steps from 1 to 0 along the
    # mesh's own edges. Spread over a few rings of vertices (about a centimetre) it becomes a slope the shell can
    # end on, and the photos say where on that slope the hair really ends (bake).
    soft = amount.copy()
    for _ in range(6):
        soft = soft - 0.5 * (lap @ soft) / np.maximum(lap.diagonal(), 1)
    soft = np.where(low, 0.0, np.clip(soft, 0.0, 1.0))

    # How far does it stand off? Where the depth sensor measured it: that; where the outline shows it: at least that.
    measured = hairy & (seen["thick_weight"] > least_weight)
    thick = np.where(measured, seen["thick"] / np.maximum(seen["thick_weight"], 1e-9), 0.0)
    by_outline = hairy & (seen["outline"] > 0)
    thick = np.where(by_outline, np.maximum(thick, seen["outline"]), thick)
    measured |= by_outline
    typical = float(np.median(thick[measured])) if measured.any() else 0.0
    fixed = (on_head & ~hairy) | measured
    thick = _carry(lap, fixed, thick, on_head, pull=0.02, towards=typical)
    # The measurements tremble from vertex to vertex, and one stray pixel of "hair" beyond the outline lifts a
    # vertex by itself: smoothing, then to nothing at the hair's edge.
    for _ in range(12):
        thick = thick - 0.5 * (lap @ thick) / np.maximum(lap.diagonal(), 1)
    # The shell reaches a little past the hair's edge (down to an amount of EDGE), lying on the skin there: where
    # exactly the hair ends inside those triangles is the texture's matter (bake), which can follow the photos'
    # own hairline pixel by pixel instead of the mesh's triangles.
    rise = np.clip((soft - 0.3) / 0.4, 0.0, 1.0)
    thick = np.clip(thick, 0.0, most) * rise
    covered = on_head & (soft > EDGE)
    thick = np.where(covered, np.maximum(thick, 0.0004 + 0.0012 * rise), 0.0)      # clear of the scalp, so the two do not flicker

    keep = np.nonzero(covered)[0]
    index = -np.ones(n, np.int64)
    index[keep] = np.arange(len(keep))
    which = _head_triangles(tpl)
    which = which[np.all(covered[tpl.tris[which]], axis=1)]
    tris = tpl.tris[which]
    positions = points[keep] + thick[keep, None] * normals[keep]

    # The shell's texture coordinates are the head's own, a triangle for a triangle: the face's map (which holds
    # the front of the scalp, the neck and the shoulders too, at about 7 texels a millimetre at 2048) in the left
    # half of the shell's texture and the back of the head's, which the template keeps one map further along, in
    # the right half. (A map of its own, the hair unrolled round the top of the head, served hair on the head; with
    # hair on the neck and the shoulders too it folded over itself, and the hair on the head was lost.)
    tri_uv = tpl.uv[tpl.tri_corners[which]].astype(np.float64)
    tri_uv[..., 0] = np.clip(tri_uv[..., 0], 0.0, 2.0) / 2

    shell_normals = np.zeros_like(positions)
    local = index[tris]
    a, b, c = positions[local[:, 0]], positions[local[:, 1]], positions[local[:, 2]]
    fn = np.cross(b - a, c - a)
    for k in range(3):
        np.add.at(shell_normals, local[:, k], fn)
    shell_normals /= np.maximum(np.linalg.norm(shell_normals, axis=1, keepdims=True), 1e-12)
    notes = {"hangs_down": bool(hangs), "ear_vertices": int(ears.sum()), "hair_vertices": int(hairy.sum()), "measured_vertices": int(measured.sum()), "head_vertices": int(on_head.sum()),
             "typical_mm": typical * 1000, "most_mm": float(thick.max() * 1000) if hairy.any() else 0.0,
             "views": seen["notes"]}
    return HairShell(keep, positions, shell_normals, local, tri_uv, soft[keep], thick, amount, measured, notes)


def shell_item(s: HairShell, texture: np.ndarray | None = None, color=(0.25, 0.22, 0.2)) -> DrawItem:
    """texture: (S, S, 4) as bake gives it; its alpha says where there is hair (cut at a half)."""
    return DrawItem(positions=s.positions[s.tris], normals=s.normals[s.tris], uvs=s.tri_uv,
                    tri_ids=np.full(len(s.tris), 1e6, np.float32), texture=texture, color=color,
                    alpha_cut=0.5 if texture is not None and texture.shape[2] == 4 else 0.0)


def bake(tpl: Template, points: np.ndarray, s: HairShell, views: list[View], classes: list[np.ndarray], size: int = 1024,
         sharpness: float = 3.0, others: list[DrawItem] | None = None) -> tuple[np.ndarray, float]:
    """The shell's texture from the photos: colour and, in its alpha, where there is hair at all (see _bake).
    Returns the texture (size, 2 * size, 4) uint8 (see shell for its two halves) and the share of the hair's texture
    that came from a photo. others: what else hides the shell from a camera (the curtain)."""
    return _bake(tpl, points, shell_item(s), s.positions, s.tris, s.normals, s.tri_uv, s.cover, views, classes, (2 * size, size), sharpness, others or [])


def _bake(tpl: Template, points: np.ndarray, item: DrawItem, positions: np.ndarray, tris: np.ndarray, normals: np.ndarray,
          tri_uv: np.ndarray, cover: np.ndarray, views: list[View], classes: list[np.ndarray], size: tuple[int, int],
          sharpness: float, others: list[DrawItem]) -> tuple[np.ndarray, float]:
    """A hair surface's texture from the photos.

    Every piece of the surface takes its colour from the photos that see it as hair, the one that faces it most
    squarely counting most. Whether there is hair on a piece is the photos' to say where they see it (the share of
    them that show hair there: so the hairline is the photos' own, not the mesh's), and the surface's own amount
    (cover, a value a vertex) where none does. What no photo sees is coloured from what lies next to it.
    size: (width, height)."""
    width, height = size
    uvr = render([item], None, size=size, uv_space=True)
    texel = uvr.mask
    pos = uvr.position[texel].astype(np.float64)
    nrm = uvr.normal[texel].astype(np.float64)
    # The surface's amount of hair on every texel: drawn with the amount in the place of the position.
    as_position = np.stack([cover, np.zeros(len(cover)), np.zeros(len(cover))], 1)
    carried = render([DrawItem(positions=as_position[tris], normals=normals[tris], uvs=tri_uv,
                               tri_ids=np.zeros(len(tris), np.float32))], None, size=size, uv_space=True).position[texel][:, 0]
    total = np.zeros((len(pos), 3))
    weight = np.zeros(len(pos))
    looked = np.zeros(len(pos))
    saw_hair = np.zeros(len(pos))
    for k, v in enumerate(views):
        h, w = v.image.shape[:2]
        drawn = render(template_items(tpl, points) + [item] + others, v.camera())  # the head with its hair, for what hides what
        cam = pos @ v.R.T + v.t
        u = v.K[0, 0] * cam[:, 0] / cam[:, 2] + v.K[0, 2]
        r = v.K[1, 1] * cam[:, 1] / cam[:, 2] + v.K[1, 2]
        inside = (u > 1) & (u < w - 2) & (r > 1) & (r < h - 2)
        ui, ri = np.clip(np.round(u).astype(int), 0, w - 1), np.clip(np.round(r).astype(int), 0, h - 1)
        front = drawn.position[ri, ui].astype(np.float64) @ v.R.T + v.t
        visible = drawn.mask[ri, ui] & (cam[:, 2] < front[:, 2] + 0.004)
        facing = np.clip(-((nrm @ v.R.T) * cam).sum(1) / np.linalg.norm(cam, axis=1), 0.0, 1.0)
        cls = _grid(classes[k].astype(np.uint8), w, h)
        is_hair = gaussian_filter((cls == HAIR).astype(np.float32), 2.0)[ri, ui]
        # A pixel the segmenter calls hair but whose colour is far from this photo's hair (the jumper under hair that
        # hangs over it) gives no colour: far is beyond two and a half times the hair's own spread, in the two
        # colour axes of CIELAB, lightness left out (hair is light and dark).
        lab = cv2.cvtColor(v.image, cv2.COLOR_RGB2LAB)[..., 1:].astype(np.float32)
        own = lab[cls == HAIR]
        like_hair = np.ones((h, w), np.float32)
        if len(own) > 200:
            middle = np.median(own, axis=0)
            spread = np.maximum(1.4826 * np.median(np.abs(own - middle), axis=0), 4.0)
            like_hair = np.clip(1 - (np.max(np.abs(lab - middle) / spread, axis=2) - 2.5) / 1.5, 0.0, 1.0)
        # A piece seen nearly edge-on is not seen: its pixels are smeared along the hair, and say little of where it ends.
        sees = np.where(inside & visible & (facing > FACING_LEAST), facing ** sharpness, 0.0)
        looked += sees
        saw_hair += sees * is_hair
        # The colour only from well inside the hair: at its edge a pixel is half the hair's and half what lies behind
        # it (a red jumper came into the hair that hangs over it).
        inner = sees * np.clip((is_hair - 0.75) / 0.2, 0.0, 1.0) * like_hair[ri, ui]
        total += inner[:, None] * v.image[ri, ui].astype(np.float64)
        weight += inner
    got = weight > 0.02
    seen = looked > 0.02
    there = np.where(seen, saw_hair / np.maximum(looked, 1e-9), np.clip((carried - 0.5) / 0.1 + 0.5, 0.0, 1.0))
    # The photos' word counts only on the surface's slope: at its very edge nothing is hair (a "hair" pixel that falls
    # on the forehead is the background's, or a mistake of the segmenter's), and well inside it everything is (a
    # speck of skin colour there is a mistake too).
    there *= np.clip((carried - EDGE) / 0.1, 0.0, 1.0)
    there = np.maximum(there, np.clip((carried - 0.9) / 0.08, 0.0, 1.0))
    colour = np.zeros((height, width, 3))
    have = np.zeros((height, width))
    alpha = np.zeros((height, width))
    colour[texel] = np.where(got[:, None], total / np.maximum(weight, 1e-9)[:, None], 0.0)
    have[texel] = got
    alpha[texel] = there
    # What no photo saw: the colour of what lies next to it, wider and wider, with the grain of the hair that was
    # seen laid over it so that it is not a smooth cap.
    filled = colour.copy()
    known = have.copy()
    for sigma in (3, 8, 20, 50, 120):
        num = gaussian_filter(colour * have[..., None], (sigma, sigma, 0))
        den = gaussian_filter(have, sigma)
        take = (known < 0.5) & (den > 1e-3)
        filled[take] = num[take] / den[take][:, None]
        known[take] = 1
    seen_colour = colour[have > 0.5]
    if len(seen_colour):
        smooth = gaussian_filter(colour * have[..., None], (4, 4, 0)) / np.maximum(gaussian_filter(have, 4), 1e-3)[..., None]
        grain = (colour - smooth)[have > 0.5]
        rng = np.random.default_rng(7)
        unseen = (have < 0.5) & texel
        filled[unseen] += grain[rng.integers(0, len(grain), int(unseen.sum()))] * 0.8
        filled[~(known > 0.5)] = np.median(seen_colour, axis=0)
    out = np.dstack([np.clip(filled, 0, 255), 255 * np.clip(gaussian_filter(alpha, 0.7), 0, 1)]).astype(np.uint8)
    hairy = there > 0.5
    return out, float(got[hairy].mean()) if hairy.any() else 0.0


# ---------------------------------------------------------------------------------------------------------------
# Hair that hangs down

@dataclass
class Curtain:
    positions: np.ndarray       # (V, 3)
    normals: np.ndarray         # (V, 3), pointing away from the neck
    tris: np.ndarray            # (T, 3)
    uv: np.ndarray              # (V, 2): round the neck from the front, and down
    cover: np.ndarray           # (V,) 0..1: how surely there is hair at each vertex
    notes: dict


def curtain(tpl: Template, points: np.ndarray, seen: dict, around: int = 96, step: float = 0.005) -> Curtain | None:
    """Hair that hangs down, as a surface of its own round the neck: for every direction round the head's upright axis
    and every height from the ears down, how far out the hair's outer face is.

    The shell stands on the head: it can lift the scalp's surface, and long hair leaves the head at the ears. Carried
    by the neck and the shoulders instead (the first way tried), it came out as a collar pushed off the neck, in
    lumps from the side and the back. What the depth sensor measures of such hair is its outer face, from the front
    and from both sides, and that face is a simple thing: a curtain. Where the sensor measured it, it hangs there;
    behind the head, where no photo looks, it is carried round from the two sides, down to as far as the hair was
    seen to reach at the sides. In front, where the photos would have seen it, there is none unless they did.
    Returns None when the capture has no depth or no hair below the ears."""
    hair = seen.get("hair_points")
    floor = seen["floor"]
    if hair is None or len(hair) < 500 or floor is None:
        return None
    on_head = np.zeros(len(points), bool)
    on_head[np.unique(tpl.tris[_head_triangles(tpl)])] = True
    body = points[on_head]
    # From the middle of the ears down: there long hair leaves the head. (Begun at the ears' tops, the curtain's
    # upper edge stood in front of the temple and the cheekbone, as specks beside the eye.)
    top = floor + 0.035
    bottom = max(float(body[:, 2].min()) + 0.01, float(np.percentile(hair[:, 2], 1)))
    rows = int((top - bottom) / step)
    if rows < 6:
        return None
    axis = body[body[:, 2] > floor][:, :2].mean(0)       # the head's upright axis: through the middle of the skull

    def cells(p):
        d = p[:, :2] - axis
        angle = np.mod(np.arctan2(d[:, 0], -d[:, 1]), 2 * np.pi)        # 0 at the front, growing round the head
        col = np.minimum((angle / (2 * np.pi) * around).astype(int), around - 1)
        row = ((top - p[:, 2]) / step).astype(int)
        return row, col, np.linalg.norm(d, axis=1)

    def mean_per_cell(p, least):
        row, col, radius = cells(p)
        ok = (row >= 0) & (row < rows)
        flat = row[ok] * around + col[ok]
        count = np.bincount(flat, minlength=rows * around).reshape(rows, around)
        total = np.bincount(flat, weights=radius[ok], minlength=rows * around).reshape(rows, around)
        return np.where(count >= least, total / np.maximum(count, 1), 0.0), count >= least

    out, measured = mean_per_cell(hair, 4)
    if measured.sum() < 30:
        return None
    # The body's own outer face in the same cells (the furthest vertex of the head, the neck and the shoulders):
    # the curtain hangs outside it.
    row, col, radius = cells(body)
    inside = np.zeros((rows, around))
    ok = (row >= 0) & (row < rows)
    np.maximum.at(inside, (row[ok], col[ok]), radius[ok])
    # A cell no vertex falls in is not a hole in the body: it takes its neighbours' (the curtain passed through the
    # back of the shoulders there, and the skin showed through it in squares).
    for _ in range(3):
        around_it = np.concatenate([inside[:, -1:], inside, inside[:, :1]], axis=1)
        around_it = np.maximum(np.maximum(around_it[:, :-2], around_it[:, 2:]), inside)
        up_down = np.maximum(np.vstack([around_it[:1], around_it[:-1]]), np.vstack([around_it[1:], around_it[-1:]]))
        inside = np.where(inside > 0, inside, np.maximum(around_it, up_down))
    # No curtain in front of the face: above the chin's height (about 3 cm below the mouth's), hair measured within
    # 65 degrees of straight ahead is hair that lies on the face or the forehead, and is the head's hair or nothing
    # (pieces of curtain stood in front of the cheek).
    in_front = (np.minimum((np.arange(around) + 0.5) / around * 360, 360 - (np.arange(around) + 0.5) / around * 360) < 65)
    face_rows = (top - (np.arange(rows) + 0.5) * step) > floor - 0.03
    measured &= ~(face_rows[:, None] & in_front[None, :])

    # Behind the head no photo looks: the hair is there, down to as far as it was seen to reach at the sides.
    angle = (np.arange(around) + 0.5) / around * 360
    behind = (angle > 100) & (angle < 260)
    beside = ((angle > 60) & (angle < 120)) | ((angle > 240) & (angle < 300))
    side_rows = np.nonzero(measured[:, beside].any(1))[0]
    reach = int(np.percentile(side_rows, 90)) if len(side_rows) else 0
    present = measured.copy()
    present[: reach + 1, behind] = True
    # How far out, where it was not measured: carried round from the measured cells of the same height (round the
    # back, the short way), and from the row above where a height has none.
    for r_ in range(rows):
        known = np.nonzero(measured[r_])[0]
        if len(known) >= 2:
            x = np.concatenate([known - around, known, known + around])
            y = np.tile(out[r_, known], 3)
            free = np.nonzero(present[r_] & ~measured[r_])[0]
            out[r_, free] = np.interp(free, x, y)
        elif r_ > 0:
            free = present[r_] & ~measured[r_]
            out[r_, free] = out[r_ - 1, free]
    out = np.where(present, np.maximum(out, inside + 0.008), 0.0)
    # Smoothing over the cells that hold hair (round the head, the two ends of a row are neighbours).
    weight = present.astype(float)
    wide = lambda a: gaussian_filter(np.concatenate([a, a, a], axis=1), (1.2, 1.5), mode="nearest")[:, around: 2 * around]
    out = np.where(present, wide(out * weight) / np.maximum(wide(weight), 1e-6), 0.0)
    cover = np.clip(wide(weight), 0.0, 1.0)
    out = np.where(cover > 0.02, np.where(present, out, wide(out * weight) / np.maximum(wide(weight), 1e-6)), 0.0)
    out = np.maximum(out, np.where(cover > 0.02, inside + 0.008, 0.0))

    # One vertex a cell; the seam of the surface's map is at the front, where a face is and no hair hangs.
    heights = top - (np.arange(rows) + 0.5) * step
    turn = np.radians(angle)
    positions = np.stack([axis[0] + out * np.sin(turn)[None, :], axis[1] - out * np.cos(turn)[None, :],
                          np.repeat(heights[:, None], around, 1)], 2).reshape(-1, 3)
    uv = np.stack([np.tile((np.arange(around) + 0.5) / around, rows), 1 - np.repeat((np.arange(rows) + 0.5) / rows, around)], 1)
    index = np.arange(rows * around).reshape(rows, around)
    a, b, c, d = index[:-1, :-1], index[:-1, 1:], index[1:, :-1], index[1:, 1:]
    holds = (cover[:-1, :-1] > 0.02) & (cover[:-1, 1:] > 0.02) & (cover[1:, :-1] > 0.02) & (cover[1:, 1:] > 0.02)
    tris = np.concatenate([np.stack([a[holds], c[holds], b[holds]], 1), np.stack([b[holds], c[holds], d[holds]], 1)])
    if len(tris) == 0:
        return None
    normals = np.zeros_like(positions)
    fn = np.cross(positions[tris[:, 1]] - positions[tris[:, 0]], positions[tris[:, 2]] - positions[tris[:, 0]])
    for k in range(3):
        np.add.at(normals, tris[:, k], fn)
    outward = positions - np.array([axis[0], axis[1], 0.0])
    outward[:, 2] = 0
    normals *= np.sign((normals * outward).sum(1, keepdims=True) + 1e-12)
    normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-12)
    notes = {"cells_measured": int(measured.sum()), "cells_with_hair": int(present.sum()), "rows": rows, "top": top, "bottom": bottom,
             "reach_behind_m": float(top - (reach + 1) * step), "radius_mm": [float(x) for x in np.percentile(out[present] * 1000, [10, 50, 90])]}
    return Curtain(positions, normals, tris, uv, cover.reshape(-1), notes)


def curtain_item(c: Curtain, texture: np.ndarray | None = None, color=(0.25, 0.22, 0.2)) -> DrawItem:
    return DrawItem(positions=c.positions[c.tris], normals=c.normals[c.tris], uvs=c.uv[c.tris],
                    tri_ids=np.full(len(c.tris), 2e6, np.float32), texture=texture, color=color,
                    alpha_cut=0.5 if texture is not None and texture.shape[2] == 4 else 0.0)


def bake_curtain(tpl: Template, points: np.ndarray, c: Curtain, views: list[View], classes: list[np.ndarray], size: tuple[int, int] = (1024, 512),
                 sharpness: float = 3.0, others: list[DrawItem] | None = None) -> tuple[np.ndarray, float]:
    """The curtain's texture from the photos (see _bake): (height, width, 4) uint8, and the share of it from a photo."""
    return _bake(tpl, points, curtain_item(c), c.positions, c.tris, c.normals, c.uv[c.tris], c.cover, views, classes, size, sharpness, others or [])


# ---------------------------------------------------------------------------------------------------------------
# All of it

@dataclass
class Hair:
    shell: HairShell
    texture: np.ndarray                 # (size, 2 * size, 4)
    from_photos: float
    curtain: Curtain | None = None
    curtain_texture: np.ndarray | None = None
    curtain_from_photos: float = 0.0
    floor: float | None = None


def make(tpl: Template, points: np.ndarray, views: list[View], classes: list[np.ndarray], use_depth: bool = True, carried: bool = False,
         size: int = 1024) -> Hair:
    """The hair of a capture: the shell on the head, a curtain where the hair hangs down (and the depth sensor saw
    it), and their textures. The order of the steps is avc_add_hair's (core/src/hair.cpp).
    carried: hair that hangs down is carried by the neck and the shoulders instead of by a curtain."""
    seen = observe(tpl, points, views, classes, use_depth=use_depth)
    s = shell(tpl, points, seen)
    c = None
    if s.notes["hangs_down"] and not carried and use_depth:
        # Hair that hangs down: a curtain of its own carries it, and the head's hair stays on the head.
        high = observe(tpl, points, views, classes, outline_above=seen["floor"] + 0.02)
        c = curtain(tpl, points, high)
        if c is not None:
            s = shell(tpl, points, high, carry_hanging=False)
    texture, from_photos = bake(tpl, points, s, views, classes, size=size, others=[curtain_item(c)] if c else None)
    out = Hair(s, texture, from_photos, floor=seen["floor"])
    if c is not None:
        out.curtain = c
        out.curtain_texture, out.curtain_from_photos = bake_curtain(tpl, points, c, views, classes, size=(size, size // 2), others=[shell_item(s)])
    return out
