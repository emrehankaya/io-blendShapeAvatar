"""Bakes the photos into the template's skin texture.

For every texel of the skin UV map we know the 3D point on the fitted mesh.
That point is projected into each photo; a photo contributes where the point
is visible and faces the camera. Texels no photo sees well fall back to the
template texture, colour-matched to the person's skin.
"""
from __future__ import annotations

import cv2
import numpy as np
from scipy.spatial import cKDTree

from .fit import View
from .render import load_image, render
from .scene import template_items
from .template import Template


def _linear_depth(ndc_z: np.ndarray, near: float, far: float) -> np.ndarray:
    return 2 * near * far / (far + near - ndc_z * (far - near))


def _sample(img: np.ndarray, uv: np.ndarray, linear: bool = True) -> np.ndarray:
    """Sample an image at pixel coordinates (u right, v down; pixel centres at +0.5)."""
    h, w = img.shape[:2]
    x = np.clip(uv[:, 0] - 0.5, 0, w - 1.001)
    y = np.clip(uv[:, 1] - 0.5, 0, h - 1.001)
    if not linear:
        return img[np.round(y).astype(int), np.round(x).astype(int)]
    x0, y0 = x.astype(int), y.astype(int)
    fx, fy = x - x0, y - y0
    if img.ndim == 3:
        fx, fy = fx[:, None], fy[:, None]
    top = img[y0, x0] * (1 - fx) + img[y0, x0 + 1] * fx
    bot = img[y0 + 1, x0] * (1 - fx) + img[y0 + 1, x0 + 1] * fx
    return top * (1 - fy) + bot * fy


def _sh_basis(n: np.ndarray) -> np.ndarray:
    """The nine second-order spherical-harmonic functions of unit normals (N,3) -> (N,9)."""
    x, y, z = n[:, 0], n[:, 1], n[:, 2]
    return np.stack([np.ones_like(x), x, y, z, x * y, y * z, 3 * z * z - 1, x * z, x * x - y * y], axis=1)


def remove_shading(color: np.ndarray, normals: np.ndarray, weight: np.ndarray, strength: float = 0.75) -> np.ndarray:
    """Takes the smooth lighting out of one photo's skin samples.

    Light on a face varies slowly with the direction the surface faces, so the
    brightness is fitted as a second-order spherical-harmonic function of the mesh
    normal and divided out. Brows, beard, lashes and highlights do not follow the
    surface direction; they are down-weighted while fitting and survive the division.
    What is left is closer to the skin's own colour, so the avatar can be lit by
    the scene instead of carrying the room the photo was taken in.
    """
    sel = weight > 0.15
    if sel.sum() < 2000:
        return color
    lum = color[sel].mean(1)
    Y = _sh_basis(normals[sel])
    w = weight[sel].copy()
    coeff = None
    for _ in range(4):
        sw = np.sqrt(w)
        coeff = np.linalg.lstsq(Y * sw[:, None], lum * sw, rcond=None)[0]
        r = lum - Y @ coeff
        scale = 1.4826 * np.median(np.abs(r)) + 1e-6
        w = weight[sel] / (1.0 + (r / (2.0 * scale)) ** 2)
    shade = _sh_basis(normals) @ coeff
    shade = shade / np.median(shade[sel])                           # 1 = typical brightness of this photo
    # Partial and bounded: surfaces that are dark because they are tucked away (under the nose,
    # under the lip) are not just badly lit, and brightening them fully makes them glow.
    shade = np.clip(1.0 + strength * (shade - 1.0), 0.72, 1.45)
    return color / shade[:, None]


def occlusion_falloff(depth_map: np.ndarray, radius: int, step: float = 0.008) -> np.ndarray:
    """(H,W) in 0..1: how far a photo can be trusted next to something that hides the surface behind it.

    A texel is taken from a photo where nothing lies in front of it. The fitted head never lines up with
    the photo to the pixel, so right beside the outline of something nearer (the bridge of the nose in
    front of the inner corner of the eye, the nostril in front of the cheek) a texel that should be
    hidden still counts as seen, and takes its colour from the thing in front: a bright sliver of nose
    on the eye corner. And where a photo's share ends at such an outline it ends abruptly, leaving a
    stair-stepped line between two photos' lighting.

    So every pixel that has a surface at least `step` metres nearer within `radius` pixels is marked,
    the marks are averaged over the same radius, and the weight falls from 1 (no mark within the
    radius) to 0 (half the surroundings marked, which is where the marked region begins). Deliberately
    simple and exactly defined, so the phone's C++ version (core/src/texture.cpp) gives the same numbers.
    """
    from scipy.ndimage import minimum_filter
    side = 2 * radius + 1
    nearest = minimum_filter(depth_map, size=side, mode="nearest")
    marked = ((depth_map - nearest) > step).astype(np.float64)
    h, w = marked.shape
    total = np.zeros((h + 1, w + 1))
    total[1:, 1:] = marked.cumsum(0).cumsum(1)
    y0, y1 = np.clip(np.arange(h) - radius, 0, h), np.clip(np.arange(h) + radius + 1, 0, h)
    x0, x1 = np.clip(np.arange(w) - radius, 0, w), np.clip(np.arange(w) + radius + 1, 0, w)
    summed = total[y1][:, x1] - total[y0][:, x1] - total[y1][:, x0] + total[y0][:, x0]
    share = summed / ((y1 - y0)[:, None] * (x1 - x0)[None, :])
    return np.clip(1.0 - 2.0 * share, 0.0, 1.0).astype(np.float32)


def falloff_radius(landmarks: np.ndarray) -> int:
    """The radius, in photo pixels, over which a photo is trusted less beside an occluding outline:
    1.5 % of the face's height in the photo (about 3 mm), at least 2."""
    return max(2, int(round(0.015 * float(np.ptp(landmarks[:, 1])))))


def _fill(img: np.ndarray, mask: np.ndarray, sigma: float) -> np.ndarray:
    """Spread valid pixels into invalid ones (normalised blur)."""
    m = mask.astype(np.float32)
    num = cv2.GaussianBlur(img * m[..., None], (0, 0), sigma)
    den = cv2.GaussianBlur(m, (0, 0), sigma)[..., None]
    out = num / np.maximum(den, 1e-6)
    return np.where(mask[..., None], img, out)


def bake_texture(tpl: Template, points: np.ndarray, views: list[View], size: int = 2048,
                 skin_masks: list[np.ndarray] | None = None, sharpness: float = 3.0,
                 face_points: np.ndarray | None = None, face_radius: float = 0.024, delight: bool = True,
                 near: float = 0.05, far: float = 5.0):
    """Returns (texture uint8 (S,S,3), per-texel coverage (S,S) in [0,1], share of skin texels taken from photos)."""
    uvr = render(template_items(tpl, points, only=(tpl.skin,)), None, size=(size, size), uv_space=True)
    texel = uvr.mask
    pos = uvr.position[texel].astype(np.float64)
    nrm = uvr.normal[texel].astype(np.float64)

    # Only the face itself is taken from the photos: within `face_radius` of a fitted
    # landmark, fading out over the last centimetre. Neck, ears and scalp keep the
    # template texture, so collars, hair and shadows under the chin are not baked in.
    region = 1.0
    if face_points is not None:
        dist = cKDTree(face_points).query(pos)[0]
        region = np.clip((face_radius - dist) / 0.01, 0.0, 1.0)

    colors, weights, frontal = [], [], []
    for k, v in enumerate(views):
        cam = v.camera(near, far)
        depth_map = _linear_depth(render(template_items(tpl, points), cam).depth, near, far)
        uv, ndc_z = cam.project(pos)
        h, w = v.image.shape[:2]
        inside = (uv[:, 0] > 1) & (uv[:, 0] < w - 2) & (uv[:, 1] > 1) & (uv[:, 1] < h - 2)
        seen_depth = _sample(depth_map, uv, linear=False)
        visible = _linear_depth(ndc_z, near, far) < seen_depth + 0.004
        towards = (nrm * cam.view_dirs(pos)).sum(1)
        frontal.append(float(np.sum(region * towards)))     # how squarely this camera faces the face as a whole
        facing = np.clip(towards, 0.0, 1.0)
        wgt = np.where(inside & visible, facing ** sharpness, 0.0) * region
        wgt *= _sample(occlusion_falloff(depth_map, falloff_radius(v.obs.points)), uv, linear=False)
        if skin_masks is not None:
            wgt *= _sample(skin_masks[k].astype(np.float32), uv)
        sampled = _sample(v.image.astype(np.float32), uv)
        colors.append(remove_shading(sampled, nrm, wgt) if delight else sampled)
        weights.append(wgt)

    # Match every photo's exposure and colour to the front photo's where they overlap. The front photo
    # sees both sides of the face under the same light; a side photo taken as the reference would pass
    # the colour of whatever lit that one side on to the whole face.
    ref = int(np.argmax(frontal))
    for k in range(len(views)):
        both = (weights[k] > 0.15) & (weights[ref] > 0.15)
        if k != ref and both.sum() > 500:
            gain = colors[ref][both].mean(0) / np.maximum(colors[k][both].mean(0), 1.0)
            colors[k] = colors[k] * np.clip(gain, 0.6, 1.6)

    wsum = np.sum(weights, axis=0)
    baked = np.sum([c * w[:, None] for c, w in zip(colors, weights)], axis=0) / np.maximum(wsum, 1e-6)[:, None]

    photo = np.zeros((size, size, 3), np.float32)
    cover = np.zeros((size, size), np.float32)
    photo[texel] = baked
    cover[texel] = np.clip(wsum / 0.25, 0.0, 1.0)

    good = cover > 0.8
    # Median, not mean: a beard or brows must not darken the tone used outside the face.
    tone = np.median(photo[good], axis=0) if good.sum() > 1000 else np.array(tpl.flat_colors.get(tpl.skin, (0.8, 0.62, 0.52))) * 255
    src = tpl.base_color.get(tpl.skin)
    if src is not None and src.exists():       # tint the template texture toward the person's skin tone
        base = cv2.resize(load_image(src), (size, size)).astype(np.float32)
        if good.sum() > 1000:
            base = np.clip(base * (tone / np.maximum(base[good].mean(0), 1.0)), 0, 255)
    else:                                      # the template has no skin texture: use the person's average tone
        base = np.broadcast_to(tone.astype(np.float32), (size, size, 3)).copy()
    photo = _fill(photo, cover > 0.05, 6.0)
    alpha = cv2.GaussianBlur(np.clip((cover - 0.1) / 0.6, 0, 1), (0, 0), 28.0)     # wide, soft edge
    alpha = np.minimum(alpha, np.clip(cover / 0.05, 0, 1))[..., None]
    out = alpha * photo + (1 - alpha) * base
    out = _fill(out, texel, 3.0)            # bleed over UV seams
    return np.clip(out, 0, 255).astype(np.uint8), cover, float((cover[texel] > 0.5).mean())


def iris_color(views: list[View]) -> np.ndarray:
    """Median colour of the iris ring in the most frontal photo (MediaPipe iris landmarks 468-477)."""
    v = min(views, key=lambda v: abs(v.yaw_deg()))
    img = v.image.astype(np.float32)
    samples = []
    for c, ring in ((468, (469, 470, 471, 472)), (473, (474, 475, 476, 477))):
        centre = v.obs.points[c]
        radius = float(np.mean([np.linalg.norm(v.obs.points[i] - centre) for i in ring]))
        r = int(np.ceil(radius))
        x0, y0 = int(centre[0]), int(centre[1])
        patch = img[max(y0 - r, 0):y0 + r + 1, max(x0 - r, 0):x0 + r + 1]
        yy, xx = np.mgrid[0:patch.shape[0], 0:patch.shape[1]]
        d = np.hypot(xx - (centre[0] - max(x0 - r, 0)), yy - (centre[1] - max(y0 - r, 0))) / max(radius, 1.0)
        samples.append(patch[(d > 0.45) & (d < 0.85)])
    px = np.concatenate(samples) if samples else np.zeros((0, 3))
    if len(px) < 20:
        return np.array([90.0, 65.0, 45.0])
    lum = px.mean(1)
    keep = (lum > np.percentile(lum, 20)) & (lum < np.percentile(lum, 85))      # drop lashes and highlights
    return np.median(px[keep], axis=0)


def eye_texture(tpl: Template, points: np.ndarray, iris_rgb: np.ndarray, size: int = 512) -> np.ndarray:
    """The template ships without its eye texture, so paint one: sclera, an iris in the
    person's eye colour, and a pupil, placed by each texel's angle to the gaze direction."""
    name = "Eyeball_L"
    r = render(template_items(tpl, points, only=(name,)), None, size=(size, size), uv_space=True)
    centre = points[tpl.subset_vertices(name)].mean(0)
    d = r.position.astype(np.float64) - centre
    ang = np.degrees(np.arccos(np.clip(-d[..., 1] / np.maximum(np.linalg.norm(d, axis=-1), 1e-9), -1, 1)))
    sclera = np.array([232.0, 226.0, 220.0])
    iris = np.asarray(iris_rgb, dtype=np.float64)

    def step(edge, width=1.5):
        return np.clip((ang - edge) / width + 0.5, 0, 1)[..., None]

    shade = (0.75 + 0.35 * np.clip((ang - 9) / 17, 0, 1))[..., None]            # darker toward the pupil
    col = np.array([12.0, 10.0, 10.0]) * (1 - step(9)) + iris * shade * step(9)
    col = col * (1 - step(25)) + iris * 0.45 * step(25)                          # limbal ring
    col = col * (1 - step(27)) + sclera * step(27)
    out = np.where(r.mask[..., None], col, sclera)
    return np.clip(out, 0, 255).astype(np.uint8)


# MediaPipe landmark rings around each eye opening.
_EYE_RINGS = ([263, 249, 390, 373, 374, 380, 381, 382, 362, 398, 384, 385, 386, 387, 388, 466],
              [33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246])


def eye_opening_mask(landmarks: np.ndarray, shape: tuple[int, int]) -> np.ndarray:
    """(H,W) bool: the two eye openings, grown a little (more vertically: lids move that way)."""
    h, w = shape
    mask = np.zeros((h, w), dtype=bool)
    for ring in _EYE_RINGS:
        pts = landmarks[ring]
        centre = pts.mean(0)
        grown = (centre + (pts - centre) * np.array([1.15, 1.6])).astype(np.int32)
        hull = cv2.convexHull(grown).reshape(-1, 2).astype(np.float64)
        x0, y0 = np.maximum(hull.min(0).astype(int), 0)
        x1, y1 = np.minimum(hull.max(0).astype(int), [w - 1, h - 1])
        if x1 < x0 or y1 < y0:
            continue
        xx, yy = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
        a, b = hull, np.roll(hull, -1, axis=0)
        # Inside a convex polygon = on the same side of every edge.
        cross = (b[:, 0] - a[:, 0])[:, None, None] * (yy - a[:, 1][:, None, None]) - (b[:, 1] - a[:, 1])[:, None, None] * (xx - a[:, 0][:, None, None])
        mask[y0:y1 + 1, x0:x1 + 1] |= (cross >= 0).all(0) | (cross <= 0).all(0)
    return mask


def fill_from_surroundings(image: np.ndarray, hole: np.ndarray, smooth_passes: int = 12) -> np.ndarray:
    """Paints the `hole` pixels of an image from the pixels around it.

    Grows inward one ring at a time (each new pixel is the mean of its already-known
    neighbours), then smooths the filled area. Deliberately simple and exactly defined,
    so the phone's C++ version (core/src/texture.cpp) gives the same pixels.
    """
    if not hole.any():
        return image
    h, w = hole.shape
    ys, xs = np.nonzero(hole)
    y0, y1, x0, x1 = max(ys.min() - 2, 0), min(ys.max() + 3, h), max(xs.min() - 2, 0), min(xs.max() + 3, w)
    img = image[y0:y1, x0:x1].astype(np.float32).copy()
    todo = hole[y0:y1, x0:x1].copy()
    known = ~todo

    def neighbours(arr):
        """Sum over the 8 neighbours, with nothing outside the crop."""
        pad = np.pad(arr, [(1, 1), (1, 1)] + [(0, 0)] * (arr.ndim - 2))
        out = np.zeros_like(arr)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                if dy or dx:
                    out += pad[1 + dy:1 + dy + arr.shape[0], 1 + dx:1 + dx + arr.shape[1]]
        return out

    while not known.all():
        count = neighbours(known.astype(np.float32))
        total = neighbours(img * known[..., None])
        ring = ~known & (count > 0)
        if not ring.any():
            break
        img[ring] = total[ring] / count[ring][:, None]
        known |= ring
    for _ in range(smooth_passes):
        box = (neighbours(img) + img) / (neighbours(np.ones(img.shape[:2], np.float32)) + 1.0)[..., None]
        img[todo] = box[todo]
    out = image.copy()
    out[y0:y1, x0:x1][todo] = np.clip(np.round(img[todo]), 0, 255).astype(np.uint8)
    return out


def without_eyeballs(view: View, method: str = "surroundings") -> View:
    """A copy of the view whose eye openings are painted over with the surrounding skin.

    The avatar has its own eyeballs, and its eye openings never line up exactly with
    the photo's. Without this, the photo's iris and lash line end up baked onto the
    avatar's eyelids and read as dark rings around the eyes.

    method "surroundings" is the simple fill the phone uses too; "telea" is OpenCV's
    inpainting, kept for comparison.
    """
    mask = eye_opening_mask(view.obs.points, view.image.shape[:2])
    if method == "telea":
        radius = max(3, int(0.01 * float(np.ptp(view.obs.points[:, 1]))))
        image = cv2.inpaint(view.image, mask.astype(np.uint8) * 255, radius, cv2.INPAINT_TELEA)
    else:
        image = fill_from_surroundings(view.image, mask)
    return View(image, view.obs, view.fov_y_deg, view.K, view.R, view.t, view.weights, view.rms_px)
