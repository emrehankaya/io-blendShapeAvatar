"""Fits the template to a person seen in a few photos.

1. Camera pose per photo from the landmark correspondences (PnP).
2. 3D position of every landmark by weighted multi-view triangulation.
3. Alternate 1 and 2 a few times, then remove the global similarity so that
   only the *shape* difference to the template remains.
4. Turn the landmark displacements into a smooth warp of space (RBF) and move
   every template vertex through it.
5. Push each blendshape target through the same warp, so contacts that hold on
   the template (lids meeting, lips sealing) still hold on the new face.

Everything here is small dense linear algebra: no training, no GPU.
"""
from __future__ import annotations

from dataclasses import dataclass, field

import cv2
import numpy as np
from scipy.interpolate import RBFInterpolator

from .binding import Binding
from .landmarks import FaceObservation
from .render import Camera
from .template import Template



@dataclass
class View:
    image: np.ndarray
    obs: FaceObservation
    fov_y_deg: float
    K: np.ndarray = None
    R: np.ndarray = None           # OpenCV convention: x_cam = R @ X + t
    t: np.ndarray = None
    weights: np.ndarray = None     # (478,) how well each landmark is seen
    rms_px: float = float("nan")
    # Optional per-pixel surface normals for this photo, in the camera's own axes
    # (x right, y down, z away from the camera), and where they can be trusted.
    normals: np.ndarray = None     # (H,W,3)
    normal_mask: np.ndarray = None  # (H,W) 0..1
    # Optional measured depth for this photo (iPhone TrueDepth): metres along the optical
    # axis, NaN where the sensor saw nothing, with the intrinsics of the depth map's own grid.
    depth: np.ndarray = None       # (Hd,Wd)
    depth_K: np.ndarray = None     # (3,3)
    intr: np.ndarray = None        # (3,3) intrinsics of the photo itself, when known exactly

    def camera(self, near: float = 0.05, far: float = 5.0) -> Camera:
        h, w = self.image.shape[:2]
        view = np.eye(4)
        flip = np.diag([1.0, -1.0, -1.0])
        view[:3, :3], view[:3, 3] = flip @ self.R, flip @ self.t
        fx, fy, cx, cy = self.K[0, 0], self.K[1, 1], self.K[0, 2], self.K[1, 2]
        proj = np.zeros((4, 4))
        proj[0, 0], proj[0, 2] = 2 * fx / w, 1 - 2 * cx / w
        proj[1, 1], proj[1, 2] = 2 * fy / h, 2 * cy / h - 1
        proj[2, 2], proj[2, 3] = (far + near) / (near - far), 2 * far * near / (near - far)
        proj[3, 2] = -1.0
        return Camera(view, proj, w, h)

    def yaw_deg(self) -> float:
        """Head yaw relative to the camera (0 = frontal), for reporting."""
        fwd = self.R @ np.array([0.0, -1.0, 0.0])     # template faces -Y
        return float(np.degrees(np.arctan2(fwd[0], -fwd[2])))


@dataclass
class FitResult:
    points: np.ndarray                 # (N,3) new neutral
    blend_offsets: np.ndarray          # (B,N,3) new blendshape deltas
    views: list[View]
    landmarks_target: np.ndarray       # (478,3) triangulated, in template frame
    used: np.ndarray                   # (478,) landmarks that drove the warp
    log: dict = field(default_factory=dict)
    identity: np.ndarray | None = None      # identity coefficients, when the template has a basis


def intrinsics(width: int, height: int, fov_y_deg: float) -> np.ndarray:
    f = (height / 2) / np.tan(np.radians(fov_y_deg) / 2)
    return np.array([[f, 0, width / 2], [0, f, height / 2], [0, 0, 1.0]])


def _solve_pose(X: np.ndarray, x2d: np.ndarray, K: np.ndarray, guess=None):
    X, x2d = np.ascontiguousarray(X, dtype=np.float64), np.ascontiguousarray(x2d, dtype=np.float64)
    if guess is None:
        ok, rvec, tvec = cv2.solvePnP(X, x2d, K, None, flags=cv2.SOLVEPNP_EPNP)
    else:
        rvec, tvec = cv2.Rodrigues(guess[0])[0], guess[1].reshape(3, 1).copy()
    ok, rvec, tvec = cv2.solvePnP(X, x2d, K, None, rvec, tvec, useExtrinsicGuess=True,
                                  flags=cv2.SOLVEPNP_ITERATIVE)
    return cv2.Rodrigues(rvec)[0], tvec.reshape(3)


def _project(X, K, R, t):
    c = X @ R.T + t
    return (c[:, :2] / c[:, 2:3]) * np.array([K[0, 0], K[1, 1]]) + K[:2, 2], c


def _triangulate(views: list[View], prior: np.ndarray, mu: float) -> np.ndarray:
    """Per-landmark weighted least squares over all views, lightly tied to `prior`."""
    n = len(prior)
    A = np.tile(np.eye(3) * mu, (n, 1, 1))
    b = prior * mu
    for v in views:
        f = v.K[0, 0]
        P = v.K @ np.c_[v.R, v.t]
        u, w = v.obs.points, v.weights
        for row, coord in ((0, u[:, 0]), (1, u[:, 1])):
            # (coord * P[2] - P[row]) . [X, 1] = 0, scaled by 1/f so the residual is metric.
            a = (coord[:, None] * P[2] - P[row]) / f
            A += w[:, None, None] * a[:, :3, None] * a[:, None, :3]
            b += w[:, None] * a[:, :3] * (-a[:, 3:4])
    return np.linalg.solve(A, b[..., None])[..., 0]


def _similarity(src: np.ndarray, dst: np.ndarray, w: np.ndarray):
    """Weighted Umeyama: s, R, t minimising sum w |s R src + t - dst|^2."""
    w = w / w.sum()
    mu_s, mu_d = (w[:, None] * src).sum(0), (w[:, None] * dst).sum(0)
    a, b = src - mu_s, dst - mu_d
    U, S, Vt = np.linalg.svd((b * w[:, None]).T @ a)
    d = np.sign(np.linalg.det(U @ Vt))
    D = np.diag([1.0, 1.0, d])
    R = U @ D @ Vt
    s = (S * np.diag(D)).sum() / (w[:, None] * a * a).sum()
    return s, R, mu_d - s * R @ mu_s


class SpaceWarp:
    """Smooth map of 3D space that carries the template landmarks onto the targets."""

    def __init__(self, src: np.ndarray, dst: np.ndarray, smoothing: float):
        self._rbf = RBFInterpolator(src, dst - src, kernel="linear", degree=1, smoothing=smoothing)

    def __call__(self, pts: np.ndarray) -> np.ndarray:
        pts = np.asarray(pts, dtype=np.float64)
        out = np.empty_like(pts)
        for i in range(0, len(pts), 50000):
            out[i:i + 50000] = pts[i:i + 50000] + self._rbf(pts[i:i + 50000])
        return out


def push_through(tpl: Template, base_points: np.ndarray, base_offsets: np.ndarray, warp):
    """Moves a rigged head (neutral + blendshape deltas) through a warp of space.

    Skin follows the warp exactly, and each blendshape target is warped too, so the
    deltas adapt to the new proportions. Parts that must stay rigid (eyeballs, teeth)
    follow by the best similarity transform instead.
    """
    points = warp(base_points)
    rigid_mask = np.zeros(len(points), dtype=bool)
    rigid: list[tuple[np.ndarray, np.ndarray]] = []
    for name in tpl.rigid:
        if name not in tpl.subset_names:
            continue
        idx = tpl.subset_vertices(name)
        cs, cR, ct = _similarity(base_points[idx], points[idx], np.ones(len(idx)))
        points[idx] = cs * base_points[idx] @ cR.T + ct
        rigid.append((idx, cs * cR))
        rigid_mask[idx] = True

    offsets = np.zeros_like(base_offsets)
    for b in range(len(base_offsets)):
        off = base_offsets[b].astype(np.float64)
        moving = np.nonzero((np.abs(off).max(1) > 1e-7) & ~rigid_mask)[0]
        if len(moving):
            offsets[b, moving] = warp(base_points[moving] + off[moving]) - points[moving]
        for idx, lin in rigid:
            offsets[b, idx] = off[idx] @ lin.T
    return points, offsets


def solve_final_cameras(tpl: Template, binding: Binding, views: list[View], points: np.ndarray) -> list[dict]:
    """Re-estimates every camera against the fitted mesh; returns the per-view report."""
    fitted_lm = binding.positions(tpl, points)
    rows = []
    for v in views:
        sel = v.weights > 0.25
        v.R, v.t = _solve_pose(fitted_lm[sel], v.obs.points[sel], v.K, (v.R, v.t))
        uv, _ = _project(fitted_lm[sel], v.K, v.R, v.t)
        v.rms_px = float(np.sqrt(((uv - v.obs.points[sel]) ** 2).sum(1).mean()))
        face_px = float(np.ptp(v.obs.points[:, 1]))
        rows.append({"yaw_deg": round(v.yaw_deg(), 1), "landmarks": int(sel.sum()),
                     "rms_px": round(v.rms_px, 2), "rms_pct_of_face": round(100 * v.rms_px / face_px, 2)})
    return rows


def fit(tpl: Template, binding: Binding, views: list[View], iterations: int = 6,
        prior_weight: float = 0.1, smoothing: float = 2e-2, min_weight: float = 0.35) -> FitResult:
    P0 = binding.positions(tpl)
    N0 = binding.normals(tpl)
    valid = binding.valid
    for v in views:
        h, w = v.image.shape[:2]
        v.K = v.intr if v.intr is not None else intrinsics(w, h, v.fov_y_deg)
        v.weights = valid.astype(np.float64)

    X = P0.copy()
    for it in range(iterations):
        for v in views:
            sel = v.weights > 0.25
            v.R, v.t = _solve_pose(X[sel], v.obs.points[sel], v.K,
                                   None if v.R is None else (v.R, v.t))
            # A landmark counts in a view in proportion to how squarely it faces the camera.
            cam_pts = X @ v.R.T + v.t
            to_cam = -cam_pts / np.linalg.norm(cam_pts, axis=1, keepdims=True)
            facing = ((N0 @ v.R.T) * to_cam).sum(1)
            v.weights = np.where(valid, np.clip(facing, 0.0, 1.0) ** 2, 0.0)
        X = _triangulate(views, P0, prior_weight)

    total_w = sum(v.weights for v in views)
    used = valid & (total_w > min_weight)

    # Remove head size / pose so the avatar keeps the template's scale and orientation.
    s, R, t = _similarity(X[used], P0[used], total_w[used])
    target = s * X @ R.T + t

    warp = SpaceWarp(P0[used], target[used], smoothing)
    points, offsets = push_through(tpl, tpl.points, tpl.blend_offsets, warp)

    log = {"similarity_scale": float(s), "landmarks_used": int(used.sum()),
           "views": solve_final_cameras(tpl, binding, views, points)}
    disp = np.linalg.norm(target[used] - P0[used], axis=1)
    log["landmark_shift_mm"] = {"mean": round(1000 * float(disp.mean()), 2), "max": round(1000 * float(disp.max()), 2)}
    return FitResult(points, offsets, views, target, used, log)


class _LocalNormals:
    """Vertex normals for a subset of vertices, without touching the rest of the mesh."""

    def __init__(self, tris: np.ndarray, verts: np.ndarray, n_points: int):
        self.tris = tris[np.isin(tris, verts).any(1)]
        lookup = np.full(n_points, -1)
        lookup[verts] = np.arange(len(verts))
        self.slot = lookup[self.tris]            # (T,3) index into the subset, or -1
        self.count = len(verts)

    def __call__(self, points: np.ndarray) -> np.ndarray:
        a, b, c = points[self.tris[:, 0]], points[self.tris[:, 1]], points[self.tris[:, 2]]
        fn = np.cross(b - a, c - a)
        n = np.zeros((self.count, 3))
        for k in range(3):
            m = self.slot[:, k] >= 0
            np.add.at(n, self.slot[m, k], fn[m])
        return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)


def _bilinear(img: np.ndarray, uv: np.ndarray) -> np.ndarray:
    h, w = img.shape[:2]
    x = np.clip(uv[:, 0] - 0.5, 0, w - 1.001)
    y = np.clip(uv[:, 1] - 0.5, 0, h - 1.001)
    x0, y0 = x.astype(int), y.astype(int)
    fx, fy = x - x0, y - y0
    if img.ndim == 3:
        fx, fy = fx[:, None], fy[:, None]
    return (img[y0, x0] * (1 - fx) + img[y0, x0 + 1] * fx) * (1 - fy) + (img[y0 + 1, x0] * (1 - fx) + img[y0 + 1, x0 + 1] * fx) * fy


def _depth_residuals(v: View, pc: np.ndarray, n_cam: np.ndarray, absolute: bool):
    """Point-to-plane distance (mm) between model points and the depth the sensor measured
    along the same pixel rays. Returns (residual, weight, depth bias in mm)."""
    hd, wd = v.depth.shape
    fx, fy, cx, cy = v.depth_K[0, 0], v.depth_K[1, 1], v.depth_K[0, 2], v.depth_K[1, 2]
    z = pc[:, 2]
    u, w_ = pc[:, 0] / z * fx + cx, pc[:, 1] / z * fy + cy
    inside = (u >= 0) & (u < wd - 1) & (w_ >= 0) & (w_ < hd - 1)
    ui, vi = np.clip(np.round(u - 0.5).astype(int), 0, wd - 1), np.clip(np.round(w_ - 0.5).astype(int), 0, hd - 1)
    d = v.depth[vi, ui]
    look = (n_cam * (-pc / np.linalg.norm(pc, axis=1, keepdims=True))).sum(1)
    ok = inside & np.isfinite(d) & (d > 0.05) & (look > 0.3)
    gap = np.where(ok, d - z, 0.0)
    bias = 0.0
    if not absolute and ok.sum() > 50:
        # Use the sensor for the face's relief only: a constant offset is as likely to be
        # head size or camera distance as shape, and landmarks already fix those.
        bias = float(np.median(gap[ok]))
    scale = np.where(ok, (d - bias) / z, 1.0)
    r = (n_cam * (pc * (scale - 1.0)[:, None])).sum(1) * 1000.0
    wgt = np.where(ok & (np.abs(r) < 20.0), 1.0 / (1.0 + (r / 4.0) ** 2), 0.0)
    return r, wgt, bias * 1000.0


def _refine_pose(v: View, X: np.ndarray, samples_pts: np.ndarray, samples_nrm: np.ndarray, absolute: bool,
                 depth_share: float, steps: int = 3) -> None:
    """Small rigid correction of one camera so the model agrees with landmarks AND measured depth.
    Landmarks alone leave a degree or two of tilt, which over the width of a face is millimetres."""
    f = v.K[0, 0]
    for _ in range(steps):
        cam = X @ v.R.T + v.t
        z = cam[:, 2]
        uv = cam[:, :2] / z[:, None] * f + v.K[:2, 2]
        res = (v.obs.points - uv) * (z / f)[:, None] * 1000.0                 # (L,2) mm
        lhs, rhs = 1e-3 * np.eye(6), np.zeros(6)
        # d(camera point)/d(rotation, translation) = [-[P]x, I]
        def motion(P):
            J = np.zeros((len(P), 3, 6))
            J[:, 0, 1], J[:, 0, 2] = P[:, 2], -P[:, 1]
            J[:, 1, 0], J[:, 1, 2] = -P[:, 2], P[:, 0]
            J[:, 2, 0], J[:, 2, 1] = P[:, 1], -P[:, 0]
            J[:, 0, 3] = J[:, 1, 4] = J[:, 2, 5] = 1.0
            return J
        M = motion(cam)
        Jl = (M[:, :2, :] - (cam[:, :2] / z[:, None])[:, :, None] * M[:, 2:3, :]) * 1000.0     # (L,2,6)
        lhs += np.einsum("l,lci,lcj->ij", v.weights, Jl, Jl)
        rhs += np.einsum("l,lci,lc->i", v.weights, Jl, res)
        pc = samples_pts @ v.R.T + v.t
        nc = samples_nrm @ v.R.T
        r, wd, _ = _depth_residuals(v, pc, nc, absolute)
        Jd = np.einsum("sc,sci->si", nc, motion(pc)) * 1000.0                 # (S,6)
        share = depth_share * (v.weights.sum() * 2.0 / max(len(pc), 1))
        lhs += share * np.einsum("s,si,sj->ij", wd, Jd, Jd)
        rhs += share * np.einsum("s,si,s->i", wd, Jd, r)
        step = np.linalg.solve(lhs, rhs)
        dR = cv2.Rodrigues(step[:3])[0]
        v.R, v.t = dR @ v.R, dR @ v.t + step[3:]


def straighten_eyes(tpl: Template, points: np.ndarray) -> tuple[np.ndarray, list[dict]]:
    """Takes the sideways turn out of each fitted eyeball. Returns the points and what was done per eye.

    The identity basis moves the eyeballs' vertices along with the face, and what it does to an
    eyeball is exactly a turn and an (almost even) change of size: the people the basis was built from
    did not all look the same way. A fitted head therefore gets eyes turned a few degrees, each
    towards the nose more often than not, and it looks cross-eyed. Nothing in the photographs asks
    for that turn: the fit never looks at the eyeballs.

    So each eyeball's change is split into its turn and its stretch; the stretch and the place are
    kept, and of the turn only the part that looks up or down, which the two eyes share and which
    belongs with how far the fitted lids are open. Sideways both eyes look straight ahead.
    The template looks along -y, with +z up.
    """
    out = points.copy()
    log = []
    for group in tpl.eyes:
        verts = np.concatenate([tpl.subset_vertices(name) for name in group])
        rest, fitted = tpl.points[verts], points[verts]
        rest_c, fitted_c = rest.mean(0), fitted.mean(0)
        a, b = rest - rest_c, fitted - fitted_c
        change = (b.T @ a) @ np.linalg.inv(a.T @ a)                # fitted ~ change @ rest
        u, s, vt = np.linalg.svd(change)
        turn, stretch = u @ vt, vt.T @ np.diag(s) @ vt            # change = turn @ stretch
        gaze = turn @ np.array([0.0, -1.0, 0.0])
        sideways = float(np.degrees(np.arctan2(gaze[0], -gaze[1])))
        pitch = float(np.arctan2(gaze[2], np.hypot(gaze[0], gaze[1])))
        c, sn = np.cos(pitch), np.sin(pitch)
        kept = np.array([[1.0, 0.0, 0.0], [0.0, c, sn], [0.0, -sn, c]])     # about x: -y towards +z
        out[verts] = fitted_c + a @ (kept @ stretch).T
        log.append({"part": group[0], "sideways_turn_removed_deg": round(sideways, 2), "up_turn_kept_deg": round(float(np.degrees(pitch)), 2),
                    "stretch": [round(float(x), 4) for x in sorted(s)]})
    return out, log


def fit_identity(tpl: Template, binding: Binding, views: list[View], iterations: int = 8,
                 prior_weight: float = 10.0, modes: int | None = None,
                 normal_weight: float = 0.0, normal_samples: int = 1500,
                 depth_weight: float = 0.0, depth_absolute: bool = False,
                 measurable_only: bool = True) -> FitResult:
    """Fits a template that has a statistical identity basis (ICT-FaceKit).

    The face is `neutral + sum(a_k * mode_k)` with ONE coefficient vector `a` shared
    by all photos. Each round re-estimates every camera, then takes a Gauss-Newton
    step on `a` against the landmark reprojection error, pulled towards the average
    face (a = 0) with strength `prior_weight`. Because the basis only contains
    plausible head shapes, noisy landmarks cannot bend the face into odd shapes,
    and eyes, teeth and all blendshapes stay consistent without any transfer step.

    With `normal_weight` > 0 and per-photo normal maps on the views, the surface
    orientation of the face is fitted as well: landmarks say where features are in
    the image, normals say how the surface between them slopes, which is the cue
    for depth (nose projection, cheek fullness, forehead slope).

    With `depth_weight` > 0 and depth maps on the views (iPhone TrueDepth), the
    measured distance to the face is fitted too, and each camera pose is refined
    against it. Only the relief is used: the constant offset between measured and
    modelled distance is removed per photo, because it mostly reflects head size,
    which this fit normalises away. `depth_absolute=True` keeps the offset; it does
    not converge when the head's size differs from the template's and is left in
    only for experiments.
    """
    basis = (tpl.identity_modes if modes is None else tpl.identity_modes[:modes]).astype(np.float64)
    K = len(basis)
    P0 = binding.positions(tpl)
    N0 = binding.normals(tpl)
    valid = binding.valid
    # How every landmark moves per unit of each identity coefficient: (K, 478, 3).
    L = np.einsum("lk,mlkd->mld", binding.bary, basis[:, tpl.tris[binding.tri]])
    for v in views:
        h, w = v.image.shape[:2]
        v.K = v.intr if v.intr is not None else intrinsics(w, h, v.fov_y_deg)
        v.weights = valid.astype(np.float64)

    use_normals = normal_weight > 0 and any(v.normals is not None for v in views)
    use_depth = depth_weight > 0 and any(v.depth is not None for v in views)
    if use_normals or use_depth:       # skin vertices near the landmarks: the part of the face the photos show
        skin = tpl.subset_vertices(tpl.skin)
        near = np.linalg.norm(tpl.points[skin][:, None] - P0[valid][None], axis=2).min(1) < 0.02
        if measurable_only and tpl.name:
            # Skin inside the nostrils or behind the lips is never what a photo or depth map shows
            # at that pixel; comparing it with them pulls those cavities shut.
            from .templates import measurable
            near &= measurable(tpl.name)[skin]
        samples = skin[near][:: max(int(near.sum()) // normal_samples, 1)]
        local = _LocalNormals(tpl.tris, samples, len(tpl.points))
        # A normal error of 10 degrees should weigh about as much as 1 mm of landmark error,
        # and the whole normal term about as much as the landmark term.
        per_sample = normal_weight * (1.0 / 0.17) ** 2 * (valid.sum() * 2.0 / len(samples))
        # One millimetre of depth error weighs as much as one millimetre of landmark error.
        per_depth = depth_weight * (valid.sum() * 2.0 / len(samples))
    stats, depth_stats = [], []

    a = np.zeros(K)
    for it in range(iterations):
        X = P0 + np.einsum("m,mld->ld", a, L)
        lhs = prior_weight * np.eye(K)
        rhs = -prior_weight * a
        if use_normals or use_depth:
            full = tpl.points + np.einsum("m,mnd->nd", a, basis)
            n_model = local(full)
        if use_normals:
            eps = 0.5
            dn = np.stack([(local(full + eps * basis[k]) - n_model) / eps for k in range(K)])     # (K,S,3)
        for v in views:
            sel = v.weights > 0.25
            v.R, v.t = _solve_pose(X[sel], v.obs.points[sel], v.K, None if v.R is None else (v.R, v.t))
            cam = X @ v.R.T + v.t
            facing = ((N0 @ v.R.T) * (-cam / np.linalg.norm(cam, axis=1, keepdims=True))).sum(1)
            v.weights = np.where(valid, np.clip(facing, 0.0, 1.0) ** 2, 0.0)
            if use_depth and v.depth is not None:
                # Pose gets a fixed share of depth: letting it grow with depth_weight lets the
                # camera slide to absorb shape error that the identity coefficients should explain.
                _refine_pose(v, X, full[samples], n_model, depth_absolute, min(depth_weight, 0.5))
                cam = X @ v.R.T + v.t
            f, z = v.K[0, 0], cam[:, 2]
            uv = cam[:, :2] / z[:, None] * f + v.K[:2, 2]
            # Residual and Jacobian in millimetres at the landmark's depth (pixel error * z / f).
            res = (v.obs.points - uv) * (z / f)[:, None] * 1000.0
            dcam = np.einsum("mld,cd->mlc", L, v.R)                     # landmark motion in camera axes
            J = (dcam[:, :, :2] - dcam[:, :, 2:3] * (cam[:, :2] / z[:, None])[None]) * 1000.0     # (K,478,2)
            wgt = v.weights
            lhs += np.einsum("l,mlc,nlc->mn", wgt, J, J)
            rhs += np.einsum("l,mlc,lc->m", wgt, J, res)

            if use_normals and v.normals is not None:
                pc = full[samples] @ v.R.T + v.t
                pix = pc[:, :2] / pc[:, 2:3] * f + v.K[:2, 2]
                n_cam = n_model @ v.R.T
                to_cam = -pc / np.linalg.norm(pc, axis=1, keepdims=True)
                look = (n_cam * to_cam).sum(1)                         # 1 = facing the camera squarely
                hh, ww = v.normals.shape[:2]
                inside = (pix[:, 0] > 1) & (pix[:, 0] < ww - 2) & (pix[:, 1] > 1) & (pix[:, 1] < hh - 2)
                n_obs = _bilinear(v.normals, pix)
                n_obs /= np.maximum(np.linalg.norm(n_obs, axis=1, keepdims=True), 1e-9)
                trust = _bilinear(v.normal_mask, pix) if v.normal_mask is not None else 1.0
                r = n_obs - n_cam
                err = np.linalg.norm(r, axis=1)
                wn = np.where(inside & (look > 0.35), np.clip(look, 0, 1) * trust, 0.0)
                wn = wn / (1.0 + (err / 0.5) ** 2)                     # ignore normals that disagree wildly
                Jn = np.einsum("msd,cd->msc", dn, v.R)
                lhs += per_sample * np.einsum("s,msc,nsc->mn", wn, Jn, Jn)
                rhs += per_sample * np.einsum("s,msc,sc->m", wn, Jn, r)
                if it == iterations - 1 and wn.sum() > 0:
                    stats.append(round(float(np.degrees(2 * np.arcsin(np.clip((err * wn).sum() / wn.sum() / 2, 0, 1)))), 1))
            if use_depth and v.depth is not None:
                pc = full[samples] @ v.R.T + v.t
                nc = n_model @ v.R.T
                r, wd, bias = _depth_residuals(v, pc, nc, depth_absolute)
                # How the point-to-plane distance changes with each identity coefficient.
                Jd = np.einsum("sc,msc->ms", nc, np.einsum("msd,cd->msc", basis[:, samples], v.R)) * 1000.0
                lhs += per_depth * np.einsum("s,ms,ns->mn", wd, Jd, Jd)
                rhs += per_depth * np.einsum("s,ms,s->m", wd, Jd, r)
                if it == iterations - 1 and wd.sum() > 0:
                    depth_stats.append({"points": int((wd > 0).sum()), "mean_abs_mm": round(float((np.abs(r) * wd).sum() / wd.sum()), 2),
                                        "offset_removed_mm": round(bias, 1)})
        a = a + np.linalg.solve(lhs, rhs)

    points, eye_log = straighten_eyes(tpl, tpl.points + np.einsum("m,mnd->nd", a, basis))
    log = {"eyes": eye_log, "identity_modes": K, "coefficient_rms": round(float(np.sqrt((a ** 2).mean())), 3),
           "coefficient_max": round(float(np.abs(a).max()), 2),
           "views": solve_final_cameras(tpl, binding, views, points)}
    if use_normals:
        log["normal_term"] = {"samples": int(len(samples)), "mean_angle_to_photo_normals_deg": stats}
    if use_depth:
        log["depth_term"] = {"samples": int(len(samples)), "absolute": depth_absolute, "per_photo": depth_stats}
    shift = np.linalg.norm(points - tpl.points, axis=1)[tpl.subset_vertices(tpl.skin)]
    log["skin_shift_mm"] = {"mean": round(1000 * float(shift.mean()), 2), "max": round(1000 * float(shift.max()), 2)}
    res = FitResult(points, tpl.blend_offsets.copy(), views, P0 + np.einsum("m,mld->ld", a, L), valid.copy(), log)
    res.identity = a
    return res


def refine_surface_with_depth(tpl: Template, binding: Binding, res: FitResult, smoothness: float = 8.0,
                              rounds: int = 2, radius: float = 0.03, max_shift_mm: float = 6.0,
                              absolute: bool = False, measurable_only: bool = True) -> FitResult:
    """Moves the fitted skin along its normals towards the measured depth.

    The identity basis can only produce faces it has seen; real faces have features it
    cannot express. Where a depth sensor measured the surface, each skin vertex near the
    face is shifted along its normal by the (view-averaged) gap to the measurement, with
    a smoothness term so that sensor noise does not become bumps and the correction
    fades out at the edge of the measured area. Blendshape deltas are left unchanged.
    """
    from scipy.sparse import coo_matrix, diags
    from scipy.sparse.linalg import spsolve

    views = [v for v in res.views if v.depth is not None]
    if not views:
        return res
    points = res.points.copy()
    skin = tpl.subset_vertices(tpl.skin)
    lm = binding.positions(tpl, points)[binding.valid]
    region = skin[np.linalg.norm(points[skin][:, None] - lm[None], axis=2).min(1) < radius]
    slot = np.full(len(points), -1)
    slot[region] = np.arange(len(region))
    # Mesh edges inside the region (and to its border, which is held at zero shift).
    tri = tpl.tris[np.isin(tpl.tris, region).any(1)]
    edges = np.unique(np.sort(np.concatenate([tri[:, [0, 1]], tri[:, [1, 2]], tri[:, [2, 0]]]), axis=1), axis=0)
    a, b = slot[edges[:, 0]], slot[edges[:, 1]]
    n = len(region)
    rows, cols, vals = [], [], []
    for i, j in ((a, b), (b, a)):
        m = i >= 0
        rows.append(i[m]); cols.append(i[m]); vals.append(np.ones(m.sum()))            # degree
        both = m & (j >= 0)
        rows.append(i[both]); cols.append(j[both]); vals.append(-np.ones(both.sum()))
    lap = coo_matrix((np.concatenate(vals), (np.concatenate(rows), np.concatenate(cols))), shape=(n, n)).tocsr()
    local = _LocalNormals(tpl.tris, region, len(points))
    # Skin the sensor cannot see (inside the nostrils, behind the lips) gets no depth evidence:
    # along its pixel ray the sensor measured the rim in front of it. It follows its surroundings.
    can_measure, trust = np.ones(n, dtype=bool), np.ones(n)
    if measurable_only and tpl.name:
        from .templates import depth_trust, measurable
        can_measure = measurable(tpl.name)[region]
        trust = depth_trust(tpl.name)[region]
    history = []
    for _ in range(rounds):
        normals = local(points)
        num, den = np.zeros(n), np.zeros(n)
        for v in views:
            X = binding.positions(tpl, points)
            _refine_pose(v, X, points[region][can_measure], normals[can_measure], absolute, 0.5)
            r, w, _ = _depth_residuals(v, points[region] @ v.R.T + v.t, normals @ v.R.T, absolute)
            w = w * trust
            num += w * r
            den += w
        seen = den > 0.05
        target = np.where(seen, num / np.maximum(den, 1e-9), 0.0)
        shift = spsolve((diags(den) + smoothness * lap + 1e-3 * diags(np.ones(n))).tocsc(), den * target)
        shift = np.clip(shift, -max_shift_mm, max_shift_mm)
        move = normals * (shift / 1000.0)[:, None]
        if not can_measure.all():
            # Hidden skin moves with its neighbours as a whole (a smooth blend of their 3D moves),
            # not along its own normal, which points across the cavity.
            hid = ~can_measure
            inner = (lap[hid][:, hid] + 1e-6 * diags(np.ones(int(hid.sum())))).tocsc()
            move[hid] = -np.column_stack([spsolve(inner, lap[hid][:, can_measure] @ move[can_measure, k]) for k in range(3)])
        points[region] += move
        history.append({"vertices_with_depth": int(seen.sum()), "mean_gap_mm": round(float(np.abs(target[seen]).mean()), 2),
                        "mean_shift_mm": round(float(np.abs(shift).mean()), 2)})
    log = dict(res.log)
    log["depth_surface_refinement"] = history
    log["views"] = solve_final_cameras(tpl, binding, res.views, points)
    out = FitResult(points, res.blend_offsets, res.views, res.landmarks_target, res.used, log)
    out.identity = res.identity
    return out
