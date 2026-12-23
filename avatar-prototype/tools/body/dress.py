"""Step 6 of the body: its picture drawn, and the renderer's files written (README, "Beden").

    .venv/bin/python tools/body/dress.py [--quick]

The cloth's pieces (mesh.py) are laid on one 4096 x 4096 picture, all at one scale, and drawn from where each texel is in the
cut: the ribbed collar, hems and stitches of the T-shirt; the jeans' seams, topstitching, pockets and worn places; the shoes'
leather, stitches and eyelets. The weave itself, finer than a texel, is in two small tiles that the material repeats. The skin
of the arms and hands is MakeHuman's (CC0). --quick: the pictures as they are (.rgba), not packed for the graphics chip.

Writes assets/core/body/: body.txt, body.u8, body_folds.u8 and the pictures."""
import subprocess
import sys
import tempfile
from pathlib import Path

import cv2
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
ROOT = Path(__file__).resolve().parents[2]
BLEND, OUT = ROOT / "out/body_blend", ROOT / "assets/core/body"
SKIN = ROOT / "assets/makehuman/system_assets/skins/young_caucasian_male/young_lightskinned_male_diffuse.png"
SIDE, WEAVE = 4096, 512
QUICK = "--quick" in sys.argv
FINER = {"skin": 1.35, "sock": 0.5, "tread": 0.4, "lining": 0.6, "upper": 1.3, "sole": 1.2, "lace": 1.3, "tongue": 1.2}
to_avatar = lambda p: np.stack([p[..., 0], p[..., 2], -p[..., 1]], -1)
unit = lambda v: v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)
smooth = lambda x: np.clip(x, 0, 1) ** 2 * (3 - 2 * np.clip(x, 0, 1))
rng = np.random.default_rng(5)


def noise(texels, strength=1.0):
    """Even noise with bumps of about that many texels."""
    n = max(int(SIDE / texels) + 4, 4)
    a = rng.standard_normal((n, n)).astype(np.float32)
    a = cv2.resize(a, (int(n * texels), int(n * texels)), interpolation=cv2.INTER_CUBIC)[:SIDE, :SIDE]
    return a / a.std() * strength


def packed(sizes, masks):
    """Where each piece goes: bottom left first, the largest first, by the pieces' own outlines on a coarse grid."""
    n = SIDE // 8
    full = np.zeros((n, n), np.float32)
    at = {}
    for k in sorted(sizes, key=lambda k: -int(masks[k].sum())):
        m = masks[k].astype(np.float32)
        h, w = m.shape
        if h > n or w > n:
            return None
        hit = cv2.filter2D(full, -1, m, anchor=(0, 0), borderType=cv2.BORDER_CONSTANT)[:n - h + 1, :n - w + 1]
        free = np.argwhere(hit < 0.5)
        if not len(free):
            return None
        y, x = free[0]
        at[k] = (x * 8, y * 8)
        full[y:y + h, x:x + w] = np.maximum(full[y:y + h, x:x + w], m)
    return at


def main():
    d = np.load(BLEND / "mesh.npz")
    F, C, piece, material, old = d["F"], d["C"].copy(), d["piece"], d["material"], d["old"]
    kinds = [str(m) for m in d["materials"]]
    n_pieces = piece.max() + 1
    of = np.array([kinds[material[piece == k][0]] for k in range(n_pieces)])
    for k in range(n_pieces):
        mine = piece == k
        C[mine] -= [C[mine][..., 0].min(), 0]
        C[mine, :, 1] = C[mine][..., 1].max() - C[mine][..., 1]                              # rows count down
    # The hands finer than the arms, which are half under the sleeves.
    finer = [FINER.get(of[k], 1) * (0.62 if of[k] == "skin" and (piece == k).sum() < 3000 else 1) for k in range(n_pieces)]
    # As large as fits.
    lo, hi, best = 1200.0, 2900.0, None
    while hi - lo > 15:
        scale = (lo + hi) / 2
        sizes, masks = {}, {}
        for k in range(n_pieces):
            q = C[piece == k] * scale * finer[k]
            w, h = np.ceil(q.reshape(-1, 2).max(0) / 8).astype(int) + 2
            m = np.zeros((h, w), np.uint8)
            cv2.fillPoly(m, [np.round(p / 8 + 1).astype(np.int32) for p in q], 1)
            sizes[k], masks[k] = (w, h), cv2.dilate(m, np.ones((3, 3), np.uint8))
        got = packed(sizes, masks)
        if got:
            lo, best = scale, (scale, got)
        else:
            hi = scale
    scale, at = best
    print("DRESS: %.2f texels a millimetre" % (scale / 1000))
    X = np.zeros_like(C)
    for k in range(n_pieces):
        X[piece == k] = C[piece == k] * scale * finer[k] + np.array(at[k]) + 8

    # ---- what every texel is of
    tri = np.concatenate([np.stack([X[:, a], X[:, b], X[:, c]], 1) for a, b, c in ((0, 1, 2), (0, 2, 3))])
    values = np.concatenate([d["A"][F], C, old], 2)                                      # 8 + 2 + 2 a corner
    values = np.concatenate([values[:, [a, b, c]] for a, b, c in ((0, 1, 2), (0, 2, 3))])
    kind_of = np.tile(material, 2)
    inside_out = values[:, :, 7].max(1) > 0.5
    M = np.zeros((SIDE, SIDE, values.shape[2]), np.float32)
    K = np.full((SIDE, SIDE), -1, np.int8)
    low = np.floor(tri.min(1) - 1).astype(int)
    span = (np.ceil(tri.max(1) + 1).astype(int) - low).max(1)
    for turned in (True, False):                                                          # what is turned in first: the outside over it
        for size in (8, 16, 32, 64, 128):
            pick = np.nonzero((span <= size) & (span > (size // 2 if size > 8 else 0)) & (inside_out == turned))[0]
            gy, gx = np.mgrid[0:size, 0:size].reshape(2, -1)
            for s in range(0, len(pick), 400000 // size):
                t = pick[s:s + 400000 // size]
                q = tri[t]
                px, py = low[t, 0:1] + gx, low[t, 1:2] + gy
                det = (q[:, 1, 0] - q[:, 0, 0]) * (q[:, 2, 1] - q[:, 0, 1]) - (q[:, 2, 0] - q[:, 0, 0]) * (q[:, 1, 1] - q[:, 0, 1])
                det = np.where(np.abs(det) < 1e-6, 1e9, det)[:, None]
                x, y = px + 0.5 - q[:, 0:1, 0], py + 0.5 - q[:, 0:1, 1]
                a = (x * (q[:, 2:3, 1] - q[:, 0:1, 1]) - y * (q[:, 2:3, 0] - q[:, 0:1, 0])) / det
                b = (y * (q[:, 1:2, 0] - q[:, 0:1, 0]) - x * (q[:, 1:2, 1] - q[:, 0:1, 1])) / det
                near = 1.0 / np.maximum(np.sqrt(np.abs(det)), 1)                         # a little past its edge
                ok = (a > -near) & (b > -near) & (a + b < 1 + near) & (px >= 0) & (py >= 0) & (px < SIDE) & (py < SIDE) & (np.abs(det) < 1e8)
                i, j = np.nonzero(ok)
                v = values[t[i]]
                a, b = a[i, j][:, None], b[i, j][:, None]
                M[py[i, j], px[i, j]] = v[:, 0] * (1 - a - b) + v[:, 1] * a + v[:, 2] * b
                K[py[i, j], px[i, j]] = kind_of[t[i]]
    print("DRESS: %.0f %% of the picture is used" % (100 * (K >= 0).mean()))
    # Carried a little past the pieces' edges, for the smaller sizes of the picture.
    from scipy import ndimage
    far, (iy, ix) = ndimage.distance_transform_edt(K < 0, return_indices=True)
    inside = far < 14
    M, K = M[iy, ix], np.where(inside, K[iy, ix], -1)

    x, y, z, front, reach, edge, other, turned = (M[..., i] for i in range(8))
    u, v = M[..., 8], M[..., 9]
    is_ = lambda name: K == kinds.index(name)
    texel = 1 / scale                                                                       # metres
    colour = np.full((SIDE, SIDE, 3), 0.5, np.float32)
    height = np.zeros((SIDE, SIDE), np.float32)                                            # metres
    rough = np.full((SIDE, SIDE), 0.85, np.float32)
    n2, n6, n30, n120 = noise(2.2), noise(6), noise(30), noise(120)

    def line(dist, wide):                                                                   # 1 on the line, soft over a texel
        return np.clip((wide / 2 - np.abs(dist)) / texel + 0.5, 0, 1)

    def stitches(dist, along, length=0.0030, gap=0.0009, wide=0.0009):
        t = np.mod(along, length + gap)
        return line(dist, wide) * np.clip(np.minimum(t, length - t) / texel + 0.5, 0, 1)

    def off(f):                                                                             # how far from where f is 0, metres
        gy, gx = np.gradient(cv2.GaussianBlur(f, (0, 0), 3))
        return f / np.maximum(np.hypot(gx, gy), 1e-5) * texel

    # ---- the T-shirt
    m = is_("jersey")
    shirt = np.array([0.745, 0.74, 0.725])
    tone = np.ones((SIDE, SIDE), np.float32)
    round_ = np.arctan2(x, -(y - 0.035)) * 0.085                                            # along the collar
    band = 0.019
    collar = np.clip((band - other) / texel + 0.5, 0, 1) * (z > -0.3)
    h = 0.0007 * smooth((band + 0.0005 - other) / 0.0012) * (z > -0.3)
    h += collar * 0.00022 * np.cos(2 * np.pi * round_ / 0.0021)
    h -= 0.0006 * np.exp(-((other - band - 0.0006) / 0.0008) ** 2)
    trunk = reach < 0
    hems = np.where(trunk, edge, edge)
    h += 0.0004 * smooth((0.021 - hems) / 0.0015) - 0.00025 * np.exp(-((hems - 0.0215) / 0.0009) ** 2)
    along = np.where(trunk, u, v * 0 + u)
    thread = np.maximum(stitches(hems - 0.0195, along, 0.0026), stitches(hems - 0.0155, along + 0.001, 0.0026))
    h -= 0.00025 * np.maximum(np.exp(-((hems - 0.0195) / 0.0009) ** 2), np.exp(-((hems - 0.0155) / 0.0009) ** 2))
    arm_ = np.where(np.abs(reach) < 0.35, off(np.where(m, reach, 1)), 9)
    h += -0.0007 * np.exp(-((arm_) / 0.0009) ** 2) + 0.0004 * np.exp(-((arm_ + 0.004) / 0.003) ** 2)
    thread = np.maximum(thread, stitches(arm_ + 0.0055, u + v, 0.0026))
    seam = off(np.where(m, front, 1))
    h += (-0.0005 * np.exp(-(seam / 0.0008) ** 2) + 0.0002 * np.exp(-(seam / 0.004) ** 2)) * (edge > 0.004)
    h += thread * 0.00025
    pucker = np.exp(-((hems - 0.017) / 0.008) ** 2)
    h += 0.00016 * pucker * noise(14) + 0.00006 * n30 + 0.00002 * n6
    tone += 0.012 * n120 + 0.010 * n6 + 0.012 * n2 + 0.05 * thread
    tone -= 0.16 * np.exp(-((other - band - 0.0006) / 0.0008) ** 2) + 0.12 * np.exp(-((arm_) / 0.0009) ** 2) + 0.10 * np.exp(-(seam / 0.0009) ** 2) * (edge > 0.004)
    tone -= 0.05 * collar * (0.5 - 0.5 * np.cos(2 * np.pi * round_ / 0.0021))
    tone *= 1 - 0.35 * turned
    colour[m] = (shirt * np.clip(tone, 0, 1.2)[..., None])[m]
    height[m], rough[m] = h[m], 0.88

    # ---- the jeans
    m = is_("denim")
    ax = np.abs(x)
    ankle, hip = 0.187, 0.107
    line_x = np.interp(-z, [0.65, 1.07, 1.50], [hip, 0.145, ankle])                         # the leg's middle
    outer = ax > line_x
    seam = off(np.where(m, front, 1))
    behind = front < 0
    worn = 0.46 * np.exp(-((ax - line_x) / 0.052) ** 2) * (np.exp(-((z + 0.90) / 0.15) ** 2) + 0.75 * np.exp(-((z + 1.075) / 0.07) ** 2)) * ~behind
    worn += 0.40 * np.exp(-((ax - 0.085) / 0.06) ** 2 - ((z + 0.70) / 0.09) ** 2) * behind
    worn += 0.12 * np.exp(-((ax - line_x) / 0.06) ** 2) * np.exp(-((z + 1.25) / 0.2) ** 2)
    for k, (z0, tilt, w) in enumerate(((-0.715, 0.35, 0.007), (-0.737, 0.28, 0.0085), (-0.765, 0.2, 0.0095), (-0.798, 0.1, 0.0085))):      # the creases of sitting
        t = z - z0 - tilt * (ax - 0.05) + 0.004 * np.sin(ax * 90 + k) + 0.0022 * noise(130)
        worn += 0.15 * np.exp(-(t / w) ** 2) * smooth((ax - 0.02) / 0.02) * smooth((0.17 - ax) / 0.05) * ~behind
    for z0 in (-1.045, -1.075, -1.10):                                                       # and behind the knees
        worn += 0.13 * np.exp(-((z - z0 + 0.15 * (ax - line_x) ** 2 / 0.05) / 0.008) ** 2) * np.exp(-((ax - line_x) / 0.045) ** 2) * behind
    h = 0.00010 * n30 + 0.00004 * n6
    ridge = np.exp(-(seam / 0.0075) ** 2)
    h += 0.0009 * smooth((0.008 - np.abs(seam - 0.004)) / 0.002 + 0.5) - 0.0008 * np.exp(-(seam / 0.0008) ** 2)
    ropes = noise(16)
    worn += 0.30 * smooth(ropes * 0.6 + 0.2) * np.exp(-((np.abs(seam - 0.004) - 0.004) / 0.0022) ** 2)
    dark = 0.55 * np.exp(-(seam / 0.0011) ** 2) + 0.12 * ridge
    gold = np.zeros_like(h)
    inner = ~outer & (z < -0.74)
    for c in (0.0016, 0.0066):
        gold = np.maximum(gold, stitches(seam - c, v, 0.0031) * inner)
    middle = z > -0.752                                                                       # the seam between the legs, up front and behind
    h += (0.0009 * smooth((0.009 - np.abs(x - 0.004)) / 0.002) - 0.0008 * np.exp(-(x / 0.0008) ** 2)) * middle
    dark += 0.5 * np.exp(-(x / 0.0011) ** 2) * middle
    for c in (0.002, 0.007):
        gold = np.maximum(gold, stitches(x - c, v, 0.0031) * middle)
    # The hem: folded twice, stitched, its edge worn along the rope of the fold.
    h += 0.0011 * smooth((0.0125 - edge) / 0.0015)
    gold = np.maximum(gold, stitches(edge - 0.0105, u, 0.0033))
    rope = 0.5 + 0.5 * np.sin(2 * np.pi * (u + 0.7 * edge) / 0.0115 + ropes)
    h += 0.0004 * rope * smooth((0.012 - edge) / 0.004)
    worn += (0.45 * rope + 0.15) * smooth((0.012 - edge) / 0.003) + 0.5 * smooth((0.0022 - edge) / 0.002)
    dark += 0.35 * np.exp(-((edge - 0.0135) / 0.001) ** 2)
    # The pockets behind: a patch with a point below; and the curved ones in front.
    px, pz = ax - 0.088, z
    low_ = -0.742 + 0.018 * np.abs(px) / 0.066
    inside_ = np.minimum(np.minimum(0.066 - 0.05 * np.clip(-pz - 0.60, 0, 1) - np.abs(px), pz - low_), -0.585 - pz)
    inside_ = np.where(behind, inside_, -1)
    h += 0.0010 * smooth(inside_ / 0.0012 + 0.5)
    dark += 0.40 * np.exp(-((inside_ + 0.0008) / 0.0009) ** 2)
    worn += 0.35 * np.exp(-((inside_ - 0.001) / 0.0016) ** 2) * smooth(ropes * 0.5 + 0.6)
    for c in (0.0022, 0.0078):
        gold = np.maximum(gold, stitches(inside_ - c, u * 0.7 + v, 0.0031))
    curve = np.hypot(ax - 0.190, z + 0.565) - 0.098
    curve = np.where(~behind & (z > -0.675), curve, 9)
    h += 0.0009 * smooth((curve) / 0.001 + 0.5) * (curve < 0.02) * smooth((0.02 - curve) / 0.012)
    dark += 0.5 * np.exp(-((curve + 0.0006) / 0.0010) ** 2)
    for c in (0.0022, 0.0078):
        gold = np.maximum(gold, stitches(curve - c, u + v, 0.0031))
    h += gold * 0.0004
    slub = cv2.GaussianBlur(rng.standard_normal((SIDE, SIDE)).astype(np.float32), (0, 0), sigmaX=0.7, sigmaY=16)
    slub /= slub.std()
    worn = np.clip(worn * (1 + 0.10 * n6 + 0.07 * n30) + 0.045 * slub + 0.012 * n30 + 0.05, 0, 1)
    deep_, pale = np.array([0.150, 0.205, 0.315]), np.array([0.455, 0.545, 0.650])
    c = deep_ + (pale - deep_) * worn[..., None]
    c = c * (1 + 0.03 * n2 + 0.02 * slub)[..., None] * (1 - np.clip(dark, 0, 0.75))[..., None]
    c = c * (1 - gold[..., None]) + np.array([0.70, 0.47, 0.24]) * (0.9 + 0.1 * n2[..., None]) * gold[..., None]
    c = np.where(turned[..., None] > 0.5, np.array([0.50, 0.55, 0.60]), c)                  # the inside is the weft's pale side
    colour[m], height[m], rough[m] = c[m], h[m], (0.86 - 0.15 * gold)[m]

    # ---- the skin
    m = is_("skin")
    photo = cv2.cvtColor(cv2.imread(str(SKIN)), cv2.COLOR_BGR2RGB).astype(np.float32) / 255
    photo_soft = cv2.GaussianBlur(photo, (0, 0), 12)
    size = photo.shape[0]
    mx, my = (M[..., 10] * size - 0.5).astype(np.float32), ((1 - M[..., 11]) * size - 0.5).astype(np.float32)
    from_ = cv2.remap(photo, mx, my, cv2.INTER_CUBIC)
    base = cv2.remap(photo_soft, mx, my, cv2.INTER_LINEAR)
    fine = (from_ - base).mean(2)
    c = np.clip(from_ + 0.25 * (from_ - base), 0, 1) * (1 + 0.012 * n6 + 0.010 * n2 + 0.015 * n30)[..., None]
    c[..., 0] *= 1 + 0.012 * n30
    colour[m] = c[m]
    height[m] = (0.004 * fine + 0.000012 * n6 + 0.000010 * n2)[m]
    rough[m] = np.clip(0.50 + 0.03 * n6 - 0.4 * np.clip(fine, 0, 1), 0.36, 0.62)[m]
    usual = np.median(c[m & (z > -9)], 0)

    # ---- socks and shoes (x, y, z: in the shoe's own axes; u, v along and up its pieces)
    m = is_("sock")
    colour[m] = (np.array([0.80, 0.80, 0.79]) * (1 + 0.03 * n2)[..., None])[m]
    rough[m] = 0.92
    shoe = np.load(BLEND / "shoes.npz")
    m = is_("upper")
    leather = noise(5) * 0.6 + noise(11) * 0.4
    h = 0.00003 * leather + 0.00008 * noise(60)
    creases = np.exp(-((y - 0.205) / 0.022) ** 2) * smooth((z - 0.04) / 0.02)
    crease = np.sin(2 * np.pi * (y + 0.5 * ax * ax * 8 + 0.0012 * noise(80)) / 0.0085)
    h += 0.00035 * creases * np.minimum(crease, 0.3)
    cap = y - (0.232 - 12.8 * x * x)
    thread = np.maximum(stitches(cap + 0.0022, u + x, 0.0022, 0.0007, 0.0008), stitches(cap + 0.0052, u + x + 0.001, 0.0022, 0.0007, 0.0008)) * (z < 0.07)
    foot = z - 0.026 - 0.012 * np.clip((y - 0.215) / 0.075, 0, 1) ** 2
    thread = np.maximum(thread, stitches(foot - 0.0045, u, 0.0024, 0.0008, 0.0009))
    dirt = np.clip(0.10 * np.exp(-np.clip(foot, 0, 1) / 0.006) + 0.025 * noise(90) + 0.02 * n30, 0, 0.3)
    c = np.array([0.875, 0.87, 0.855]) * (1 - dirt)[..., None] * (1 - 0.10 * creases * np.clip(-crease, 0, 1))[..., None]
    c = c * (1 - 0.13 * (np.exp(-((cap) / 0.0009) ** 2) * (z < 0.07)))[..., None] * (1 + 0.04 * thread)[..., None]
    h += 0.0003 * thread - 0.0002 * np.exp(-((foot - 0.0045) / 0.0010) ** 2)
    for e in shoe["eyelets"]:
        r = np.sqrt((x - e[0]) ** 2 + (y - e[1]) ** 2 + (z - e[2]) ** 2)
        c = np.where((r < 0.0036)[..., None], np.where((r < 0.0021)[..., None], 0.05, 0.72), c)
        h += 0.0005 * np.exp(-((r - 0.0029) / 0.0007) ** 2)
    colour[m], height[m], rough[m] = c[m], h[m], (0.50 + 0.05 * leather)[m]
    m = is_("tongue")
    h = 0.00012 * (np.sin(2 * np.pi * u / 0.0022) * np.sin(2 * np.pi * v / 0.0022))
    colour[m] = (np.array([0.84, 0.84, 0.83]) * (1 + 0.015 * n6)[..., None])[m]
    height[m], rough[m] = h[m], 0.8
    m = is_("lace")
    braid = np.sin(2 * np.pi * (v + u) / 0.0024) * np.sin(2 * np.pi * (v - u) / 0.0024)
    colour[m] = (np.array([0.90, 0.90, 0.885]) * (0.95 + 0.06 * braid)[..., None])[m]
    height[m], rough[m] = (0.00022 * braid)[m], 0.85
    m = is_("sole")
    mark = np.clip(0.05 * noise(20) + 0.05 * noise(70) + 0.10 * smooth(v / 0.03 - 0.4), 0, 0.35)
    ribs = (np.sin(2 * np.pi * u / 0.0028) * 0.5 + 0.5) * smooth((0.012 - np.abs(v - 0.020)) / 0.002) * (y > 0.20)
    colour[m] = (np.array([0.855, 0.845, 0.80]) * (1 - mark - 0.10 * ribs)[..., None])[m]
    height[m], rough[m] = (0.0003 * ribs + 0.00002 * n6)[m], 0.62
    m = is_("lining")
    colour[m] = (np.array([0.62, 0.62, 0.62]) * (1 + 0.05 * n2)[..., None])[m]
    rough[m] = 0.95
    m = is_("tread")
    grid = np.maximum(np.cos(2 * np.pi * (u + v) / 0.012), np.cos(2 * np.pi * (u - v) / 0.012))
    colour[m] = (np.array([0.62, 0.52, 0.38]) * (0.85 + 0.12 * (grid > 0.6))[..., None])[m]
    rough[m] = 0.8

    # ---- the pictures
    scale_of = np.ones(len(kinds) + 1)
    for i, k in enumerate(kinds):
        scale_of[i] = scale * FINER.get(k, 1)
    per = scale_of[K]
    gx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) / 2 * per
    gy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) / 2 * per
    normal = unit(np.dstack([-gx, -gy, np.ones_like(gx)]))
    kind_mark = np.where(is_("jersey"), 0.5, np.where(is_("denim"), 1.0, 0.0))               # which weave the material adds
    kind_mark = np.where((kind_mark == 0.5) & (other < band) & (z > -0.3), 0.0, kind_mark)
    eight = lambda a: np.clip(np.round(a * 255), 0, 255).astype(np.uint8)
    OUT.mkdir(parents=True, exist_ok=True)
    pictures = {"body_color": (eight(np.dstack([colour, is_("skin")])), False),
                "body_normal": (eight(np.dstack([normal[..., :2] * 0.5 + 0.5, kind_mark, rough])), True), **weaves(eight)}
    ending = "rgba" if QUICK else "ktx2"
    for f in OUT.glob("body_*.rgba"):
        f.unlink()
    for name, (a, linear) in pictures.items():
        if QUICK:
            a.tofile(OUT / f"{name}.rgba")
            continue
        with tempfile.TemporaryDirectory() as tmp:
            cv2.imwrite(f"{tmp}/a.png", cv2.cvtColor(a, cv2.COLOR_RGBA2BGRA), [cv2.IMWRITE_PNG_COMPRESSION, 1])
            subprocess.run([str(ROOT / "assets/filament/filament/bin/mipgen"), "-q", "--format=ktx2", "--compression=uastc", "--kernel=box"] + (["--linear"] if linear else []) +
                           [f"{tmp}/a.png", str(OUT / f"{name}.ktx2")], check=True)
    cv2.imwrite(str(BLEND / "picture.jpg"), cv2.cvtColor(pictures["body_color"][0][..., :3], cv2.COLOR_RGB2BGR))
    cv2.imwrite(str(BLEND / "normals.jpg"), cv2.cvtColor(eight(normal * 0.5 + 0.5), cv2.COLOR_RGB2BGR))
    write(d, F, X / SIDE, piece, usual, scale, ending)


def weaves(eight):
    """The weave of the two cloths, a tile each: the normal, how bright, how rough. 24 stitches or lines across a tile."""
    y, x = np.mgrid[0:WEAVE, 0:WEAVE] / WEAVE
    n = 24
    # Jersey: columns of little Vs.
    a, b = np.mod(x * n, 1), y * n * 1.3333333333
    side = np.abs(a - 0.5) * 2
    v = np.mod(b + 0.55 * (1 - side), 1)
    jersey = np.sin(np.pi * np.clip(side, 0.02, 0.98)) ** 0.6 * (0.35 + 0.65 * np.sin(np.pi * v) ** 0.8)
    # Twill: lines rising to the right, cut by the threads across.
    t = np.mod((x + y) * n, 1)
    along = np.mod((x - y) * n, 1)
    twill = np.sin(np.pi * np.clip(t / 0.72, 0, 1)) ** 0.7 * (0.75 + 0.25 * np.sin(np.pi * along))
    out = {}
    fuzz = cv2.GaussianBlur(np.pad(rng.standard_normal((WEAVE, WEAVE)).astype(np.float32), 8, "wrap"), (0, 0), 1.5)[8:-8, 8:-8]
    for name, h, deep, bright in (("body_jersey", jersey, 0.10, 0.86 + 0.18 * jersey), ("body_twill", twill, 0.13, np.where(t < 0.72, 0.80 + 0.22 * twill, 1.55))):
        h = h + 0.10 * fuzz / fuzz.std()
        size = WEAVE / n * deep * 3
        gx, gy = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) / 2 * size, (np.roll(h, -1, 0) - np.roll(h, 1, 0)) / 2 * size
        q = unit(np.dstack([-gx, -gy, np.ones_like(gx)]))
        bright = cv2.GaussianBlur(np.pad(bright, 8, "wrap").astype(np.float32), (0, 0), 0.9)[8:-8, 8:-8]
        out[name] = (eight(np.dstack([q[..., :2] * 0.5 + 0.5, bright / bright.mean() * 0.5, np.full_like(gx, 1.0)])), True)
    return out


def write(d, F, uv, piece, usual, scale, ending):
    names, parent, J = [str(n) for n in d["names"]], d["parent"], to_avatar(d["J"])
    # A point for every place it has in the picture; the cloth's first, which alone has folds.
    corner = np.c_[F.ravel(), np.round(uv.reshape(-1, 2) * SIDE * 8)].astype(np.int64)
    split, index = np.unique(corner, axis=0, return_inverse=True)
    index = index.reshape(-1)
    where = np.zeros((len(split), 2)); where[index] = uv.reshape(-1, 2)
    src = split[:, 0]
    P, N, W = to_avatar(d["P"])[src], to_avatar(d["N"])[src], d["W"][src]
    folds = [k[2:] for k in d.files if k.startswith("D_")]
    cloth = int((np.abs(np.stack([d["D_" + k] for k in folds])).max((0, 2)) > 0)[src].nonzero()[0].max()) + 1
    tris = index.reshape(-1, 4)
    tris = np.concatenate([tris[:, [0, 1, 2]], tris[:, [0, 2, 3]]])
    best = np.argsort(-W, 1)[:, :4]
    four = np.take_along_axis(W, best, 1)
    four /= four.sum(1, keepdims=True)
    with open(OUT / "body.u8", "wb") as f:
        for a, kind in ((P, "<f4"), (N, "<f4"), (where, "<f4"), (best, "<u2"), (four, "<f4"), (tris, "<u4")):
            a.astype(kind).tofile(f)
    lines = [f"mesh body.u8 {len(P)} {tris.size}", f"picture body_color.{ending} body_normal.{ending} {SIDE}",
             f"weave body_jersey.{ending} body_twill.{ending} {WEAVE} {SIDE / scale / 0.0205:.3f} {SIDE / scale / 0.0150:.3f}",
             "skin %.4f %.4f %.4f" % tuple(usual), "fit 1 1 0 0 0"]
    # The jeans under the shirt's hem: their points, and between which heights they are held back from the eye (body.mat).
    kinds = [str(m) for m in d["materials"]]
    jeans = np.unique(index.reshape(-1, 4)[np.isin(d["material"], [i for i, m in enumerate(kinds) if "jean" in m or "denim" in m])])
    hem = P[np.unique(index.reshape(-1, 4)[np.isin(d["material"], [i for i, m in enumerate(kinds) if "shirt" in m or "jersey" in m])]), 1].min()
    assert len(jeans) == jeans[-1] - jeans[0] + 1
    lines.append("under %d %d %.4f %.4f" % (jeans[0], jeans[-1] + 1, hem - 0.09, hem - 0.26))
    for i, n in enumerate(names):
        lines.append("bone %s %s %.6f %.6f %.6f" % (n, names[parent[i]] if parent[i] >= 0 else "-", *J[i]))
    for (bone, whose, base), (share, *axis) in zip(d["twist_names"], d["twist_shares"]):
        lines.append("twist %s %s %s %g %.6f %.6f %.6f" % (bone, whose, base, share, *to_avatar(np.array(axis))))
    for name, bone, t in zip(d["control_names"], d["control_bones"], d["control_turns"]):
        lines.append("control %s %s %.6f %.6f %.6f %g %g" % (name, bone, *t))

    # The folds: what moves the points in each pose, left and right apart, and the surface's normals there.
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from folds import drivers
    whole, quads = d["P"], F
    tri_all = np.concatenate([quads[:, [0, 1, 2]], quads[:, [0, 2, 3]]])
    tri_all = tri_all[(tri_all < src[:cloth].max() + 1).all(1)]
    sign = np.where((normals_of(whole, tri_all) * d["N"]).sum(1) < 0, -1.0, 1.0)[:, None]
    split_x = lambda x, side: smooth((side * x + 0.05) / 0.10)
    data = []
    for name, kind, sides, line in drivers(names, parent, d["J"], d):
        D = d["D_" + name]
        mine = D * split_x(whole[:, 0], sides)[:, None] if sides else D
        n = normals_of(whole + mine, tri_all) * sign
        lines.append(line)
        data.append((to_avatar(mine)[src[:cloth]], to_avatar(n)[src[:cloth]]))
        if kind == "mirror":                                                   # the same to the other side
            lines.append(mirrored_line(line))
            twin = mirror_of(d["A"][:, :3], whole, d["material"], F)
            other = (D[twin] * [-1, 1, 1])
            n = normals_of(whole + other, tri_all) * sign
            data.append((to_avatar(other)[src[:cloth]], to_avatar(n)[src[:cloth]]))
    most = max(np.abs(a).max() for a, _ in data)
    with open(OUT / "body_folds.u8", "wb") as f:
        for a, n in data:
            np.c_[np.round(a / most * 32767), np.round(n * 32767)].astype("<i2").tofile(f)
    lines.append(f"folds body_folds.u8 {cloth} {len(data)} {most:.8f}")
    # Where a foot stands on the ground: under its heel and its toes.
    for s in "LR":
        for bone in (f"{s}Foot", f"{s}Toe0"):
            mine = np.nonzero(W[:, names.index(bone)] > 0.6)[0]
            low = mine[P[mine, 1] < P[mine, 1].min() + 0.004]
            for v in (low[P[low, 2].argmin()], low[P[low, 2].argmax()]):
                lines.append(f"sole {bone} {v}")
    lines.append("ground %.6f" % P[:, 1].min())
    index_ = np.fromfile(ROOT / "assets/core/render_ict/indices.u32", "<u4")
    head = np.load(ROOT / "out/body_template.npy")
    skin = np.unique(index_[9216:93420])
    eyes = (head[index_[0:4608]].mean(0) + head[index_[4608:9216]].mean(0)) / 2
    for v in skin[head[skin, 1] < eyes[1] - 0.175][::4]:
        lines.append("neck %d %.6f %.6f %.6f" % (v, *head[v]))
    (OUT / "body.txt").write_text("\n".join(lines) + "\n")
    print("DRESS: %d points (%d of cloth), %d triangles, %d folds up to %.0f mm, %d controls; %.0f MB" % (
        len(P), cloth, len(tris), len(data), most * 1000, len(set(d["control_names"])), sum(f.stat().st_size for f in OUT.iterdir()) / 1e6))


def normals_of(P, T):
    n = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]])
    out = np.zeros_like(P)
    for c in range(3):
        np.add.at(out, T[:, c], n)
    return unit(out)


def mirrored_line(line):
    k = line.split()                                                             # shape name turn bone over x y z
    return " ".join([k[0], k[1] + "Other", *k[2:5], k[5], "%.5f" % -float(k[6]), "%.5f" % -float(k[7])])


_twins = {}


def mirror_of(cut, whole, material, F):
    """For every point the one across the middle, in the cut, of the same cloth and side of it."""
    if "t" not in _twins:
        from scipy.spatial import cKDTree
        of = np.zeros(len(cut)); of[F.ravel()] = np.repeat(material, 4)
        deep = np.zeros(len(cut))
        q = np.c_[cut, of * 10, deep]
        _twins["t"] = cKDTree(q).query(q * [-1, 1, 1, 1, 1])[1]
    return _twins["t"]


if __name__ == "__main__":
    main()
