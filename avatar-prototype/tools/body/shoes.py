"""Step 2 of the body: a pair of low leather sneakers, modelled here (README, "Beden").

    Blender -b --factory-startup --disable-autoexec -P tools/body/shoes.py

Made as a shoe is: the upper goes from the sole's outline up to the edge of the collar and the throat, the tongue lies under
the throat, the laces go across it, and a rubber cup sole holds all of it. One shoe is made, in metres, the heel at y = 0
and the toe along +y, the ground at z = 0; the right one is its mirror. Writes out/body_blend/shoes.npz: points, faces, a
coordinate on the pattern (metres) and which piece each face is of."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import *  # noqa: E402,F403

LENGTH = 0.292
PIECES = ["upper", "tongue", "lace", "sole", "lining", "tread"]


def spline(keys, at, closed=False):
    """Catmull-Rom through keys (t, values...)."""
    k = np.asarray(keys, float)
    t, v = k[:, 0], k[:, 1:]
    if closed:
        span = t[-1] - t[0]
        t = np.concatenate([[t[-2] - span], t, [t[1] + span]])
        v = np.concatenate([[v[-2]], v, [v[1]]])
        at = t[1] + np.mod(np.asarray(at) - t[1], span)
    slope = np.zeros_like(v)
    slope[1:-1] = (v[2:] - v[:-2]) / (t[2:] - t[:-2])[:, None]
    slope[0], slope[-1] = (v[1] - v[0]) / (t[1] - t[0]), (v[-1] - v[-2]) / (t[-1] - t[-2])
    at = np.atleast_1d(at)
    i = np.clip(np.searchsorted(t, at, side="right") - 1, 0, len(t) - 2)
    d = (t[i + 1] - t[i])[:, None]
    u = (at - t[i])[:, None] / d
    return ((2 * u**3 - 3 * u**2 + 1) * v[i] + (u**3 - 2 * u**2 + u) * d * slope[i] + (-2 * u**3 + 3 * u**2) * v[i + 1] + (u**3 - u**2) * d * slope[i + 1])


# Round the shoe from the heel (0) along the outer side to the toe (0.5) and back along the inner side (1): the sole's outline
# (x, y; the left foot's outer side is +x), and beside it the edge of the collar and the throat (x, y, z).
ROUND = [(0.00, 0.000, 0.000), (0.05, 0.022, 0.006), (0.10, 0.033, 0.026), (0.17, 0.0355, 0.060), (0.24, 0.037, 0.100), (0.31, 0.045, 0.150),
         (0.37, 0.050, 0.195), (0.42, 0.0455, 0.235), (0.46, 0.032, 0.268), (0.50, 0.002, 0.290), (0.54, -0.028, 0.283), (0.58, -0.043, 0.258), (0.63, -0.049, 0.215),
         (0.69, -0.042, 0.165), (0.76, -0.031, 0.110), (0.83, -0.0315, 0.062), (0.90, -0.031, 0.026), (0.95, -0.021, 0.006), (1.00, 0.000, 0.000)]
EDGE = [(0.00, 0.000, 0.012, 0.092), (0.05, 0.016, 0.017, 0.088), (0.10, 0.027, 0.034, 0.078), (0.17, 0.032, 0.062, 0.070), (0.24, 0.030, 0.092, 0.079), (0.31, 0.024, 0.124, 0.090),
        (0.37, 0.0195, 0.152, 0.082), (0.42, 0.0165, 0.178, 0.0715), (0.46, 0.0130, 0.198, 0.0645), (0.50, 0.000, 0.208, 0.0615), (0.54, -0.0130, 0.198, 0.0645), (0.58, -0.0165, 0.178, 0.0715),
        (0.63, -0.0195, 0.152, 0.082), (0.69, -0.024, 0.124, 0.090), (0.76, -0.029, 0.092, 0.081), (0.83, -0.031, 0.062, 0.074), (0.90, -0.026, 0.034, 0.080), (0.95, -0.016, 0.017, 0.088), (1.00, 0.000, 0.012, 0.092)]
SOLE = 0.026                                                                          # the cup's height at the side


def spring(y):
    """How high the sole is off the ground: the toe and the heel turn up a little."""
    return 0.012 * np.clip((y - 0.215) / 0.075, 0, 1) ** 2 + 0.003 * np.clip((0.02 - y) / 0.02, 0, 1) ** 2


def main():
    P, F, K, U, C = [], [], [], [], []                       # C: the pattern's coordinate at each face's corners

    def grid(points, piece, pattern, closed=True, flip=False):
        """points (rows, columns, 3): quads between them; closed: the last column meets the first."""
        n, m = points.shape[:2]
        base = sum(len(p) for p in P)
        P.append(points.reshape(-1, 3)); U.append(pattern.reshape(-1, 2))
        wide = pattern[:, -1] + (pattern[:, -1] - pattern[:, -2]) if closed else None
        for i in range(n - 1):
            for j in range(m if closed else m - 1):
                k = (j + 1) % m
                far = lambda r: wide[r] if closed and k == 0 else pattern[r, k]
                c = [pattern[i, j], far(i), far(i + 1), pattern[i + 1, j]]
                C.append(c[::-1] if flip else c)
                q = [base + i * m + j, base + i * m + k, base + (i + 1) * m + k, base + (i + 1) * m + j]
                F.append(q[::-1] if flip else q); K.append(PIECES.index(piece))

    n = 120
    s = np.arange(n) / n
    outline, edge = spline(ROUND, s, True), spline(EDGE, s, True)
    d = np.roll(outline, -1, 0) - np.roll(outline, 1, 0)
    out = unit(np.stack([d[:, 1], -d[:, 0]], 1))                                      # away from the shoe
    run = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(outline, axis=0), axis=1))])
    z0 = spring(outline[:, 1])

    # The upper, from inside the cup to the edge: up the side first, then over the foot.
    foot = np.concatenate([outline - out * 0.0035, (z0 + SOLE - 0.007)[:, None]], 1)
    way = np.concatenate([out, np.zeros((n, 1))], 1)
    front = np.clip((outline[:, 1] - 0.17) / 0.1, 0, 1)[:, None]
    high = (edge[:, 2] - foot[:, 2])[:, None]
    one = foot + way * (0.004 + 0.001 * front) + np.array([0, 0, 1]) * high * (0.62 + 0.18 * front)
    inward = edge - foot
    two = edge + way * (0.016 + 0.034 * front) * [1, 1, 0] + np.array([0, 0, 1]) * (-0.012 + 0.0125 * front) * (high / 0.06)
    t = np.linspace(0, 1, 26)[:, None, None]
    upper = foot * (1 - t) ** 3 + 3 * one * t * (1 - t) ** 2 + 3 * two * t * t * (1 - t) + edge * t ** 3
    # The collar is padded; the eyelets' stay and the heel's counter lie on the upper as a second leather.
    T = t[:, :, 0]
    y = upper[:, :, 1]
    side = np.minimum(s, 1 - s)[None]
    pad = np.exp(-((T - 0.86) / 0.10) ** 2) * np.clip((0.115 - edge[:, 1]) / 0.03, 0, 1)[None]
    step = lambda x, w=0.012: np.clip(x / w + 0.5, 0, 1)
    stay = step((T - 0.70) * 0.07, 0.0012) * step(edge[None, :, 1] - 0.112, 0.002) * step(0.2045 - edge[None, :, 1], 0.002)
    counter = step(0.62 - T - 0.9 * np.clip(side - 0.055, 0, 1) / 0.1 * 0.35, 0.02) * step(0.115 - side, 0.004)
    cap = step(y - (0.232 - 1.6 * upper[:, :, 0] ** 2 * 8), 0.0015) * step(0.9 - T)
    across = np.gradient(upper, axis=1); along = np.gradient(upper, axis=0)
    normal = unit(np.cross(across, along))
    if (normal[10, 30] * [1, 0, 0]).sum() < 0:
        normal = -normal
    upper = upper + normal * (0.0035 * pad + 0.0011 * stay + 0.0011 * counter + 0.0007 * cap)[:, :, None]
    down = np.concatenate([np.zeros((1, n)), np.cumsum(np.linalg.norm(np.diff(upper, axis=0), axis=2), 0)])
    grid(upper, "upper", np.stack([np.broadcast_to(run, down.shape), down], 2))
    # Over the edge and down inside: the collar's roll and the lining.
    inside = [edge + normal[-1] * 0]
    for k, (dn, dz) in enumerate(((-0.0022, 0.0012), (-0.0046, -0.0008), (-0.0056, -0.006), (-0.0050, -0.016), (-0.0035, -0.030))):
        inside.append(upper[-1] + way * dn + np.array([0, 0, 1]) * dz)
    inside = np.array([upper[-1]] + inside[1:])
    ln = np.concatenate([np.zeros((1, n)), np.cumsum(np.linalg.norm(np.diff(inside, axis=0), axis=2), 0)])
    grid(inside, "lining", np.stack([np.broadcast_to(run, ln.shape), ln], 2))

    # The tongue: under the throat, out of the collar in front of the shin.
    v, u = np.linspace(0, 1, 30), np.linspace(-1, 1, 15)
    mid = spline([(0, 0, 0.214, 0.0555), (0.25, 0, 0.186, 0.0655), (0.5, 0, 0.155, 0.0775), (0.75, 0, 0.127, 0.0905), (0.9, 0, 0.113, 0.1035), (1, 0, 0.107, 0.1145)], v)
    wide = np.interp(v, [0, 0.3, 0.7, 1], [0.017, 0.024, 0.030, 0.028])
    round_ = np.interp(v, [0, 0.5, 1], [0.004, 0.010, 0.013])
    tongue = mid[:, None] + np.stack([u[None] * wide[:, None], np.zeros((30, 15)), -(u[None] ** 2) * round_[:, None]], 2)
    top = np.clip((v - 0.94) / 0.06, 0, 1)[:, None]
    tongue[:, :, 2] -= top * u[None] ** 4 * 0.008
    fat = 0.0045 * np.sqrt(np.clip(1 - u ** 2, 0, 1))[None] * np.clip(v * 6, 0, 1)[:, None]
    lift = np.array([0, 0.45, 0.89])
    tv, tu = np.meshgrid(v * 0.135, u * 0.027, indexing="ij")
    grid(tongue + fat[:, :, None] * lift, "tongue", np.stack([tu, tv], 2), closed=False)
    grid(tongue - lift * 0.0005, "lining", np.stack([tu, tv], 2), closed=False, flip=True)
    rim = np.stack([(tongue + fat[:, :, None] * lift)[-1], (tongue - lift * 0.0005)[-1]])
    grid(rim, "tongue", np.stack([np.stack([u * 0.027] * 2), np.array([[0.135] * 15, [0.139] * 15])], 2), closed=False)

    # The laces: six bars across, each coming out of its eyelets, and a bow.
    def tube(path, a, b, flat=None, piece="lace"):
        path = np.asarray(path, float)
        d = unit(np.gradient(path, axis=0))
        up = np.array([0, 0.45, 0.89]) if flat is None else flat
        side_ = unit(np.cross(d, up))
        top_ = np.cross(side_, d)
        ang = np.linspace(0, 2 * np.pi, 9)[:-1]
        ring = path[:, None] + side_[:, None] * (np.cos(ang) * a)[None, :, None] + top_[:, None] * (np.sin(ang) * b)[None, :, None]
        far = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
        grid(ring, piece, np.stack([np.broadcast_to(ang * a * 0.8, (len(path), 8)), np.broadcast_to(far[:, None], (len(path), 8))], 2), flip=True)

    def beside(yy, sign):
        """The eyelet's place on the stay at a height of the throat."""
        half = s < 0.5
        rows = half if sign > 0 else ~half
        j = np.nonzero(rows)[0][np.abs(edge[rows, 1] - yy).argmin()]
        i = 25 - 4
        return upper[i, j] + normal[i, j] * 0.0012, normal[i, j]

    ys = np.linspace(0.193, 0.122, 6)
    eyelets = []
    for k, yy in enumerate(ys):
        (a, na), (b, nb) = beside(yy, 1), beside(yy, -1)
        eyelets += [a, b]
        c = np.interp(yy, mid[::-1, 1], mid[::-1, 2])
        q = np.linspace(0, 1, 15)[:, None]
        centre = np.array([0, yy + 0.001, c + 0.0058])
        lifted = a * (1 - q) ** 2 + b * q ** 2 + 2 * q * (1 - q) * (2 * centre - (a + b) / 2)
        ends = np.clip(np.minimum(q, 1 - q) / 0.07, 0, 1)
        lifted -= (1 - ends) * np.array([0, 0, 0.0045])
        tube(lifted, 0.0031, 0.0009)
        if k + 1 < len(ys):                                                           # under the stays to the next bar
            a2 = beside(ys[k + 1], -1)[0]
            mids = np.array([0, (yy + ys[k + 1]) / 2, np.interp((yy + ys[k + 1]) / 2, mid[::-1, 1], mid[::-1, 2]) + 0.0052])
            low = a * (1 - q) ** 2 + a2 * q ** 2 + 2 * q * (1 - q) * (2 * mids - (a + a2) / 2)
            tube(low[2:-2] - [0, 0, 0.0022], 0.0034, 0.0010)
    knot = np.array([0, ys[-1] + 0.001, np.interp(ys[-1], mid[::-1, 1], mid[::-1, 2]) + 0.0085])
    for sign in (1, -1):
        loop = spline([(0, 0, 0, 0), (0.25, 0.016 * sign, 0.006, 0.006), (0.5, 0.036 * sign, 0.016, -0.002), (0.62, 0.039 * sign, 0.022, -0.0065), (0.75, 0.030 * sign, 0.020, -0.003), (1, 0.002 * sign, 0.003, 0.001)], np.linspace(0, 1, 30))
        tube(knot + loop, 0.0030, 0.0011)
        tail = spline([(0, 0, 0, 0), (0.3, 0.010 * sign, 0.012, 0.002), (0.6, 0.021 * sign, 0.030, -0.009), (1, 0.030 * sign, 0.050, -0.022)], np.linspace(0, 1, 22))
        tube(knot + tail, 0.0028, 0.0011)
    q = np.linspace(-1, 1, 9)[:, None]
    tube(knot + np.concatenate([q * 0.0055, np.zeros_like(q), 0.0012 * (1 - q ** 2)], 1), 0.0042, 0.0032)

    # The cup sole: a rounded wall, a groove under its upper edge, and the tread.
    wall = [(-0.0045, SOLE - 0.0008), (-0.0012, SOLE), (0.0008, SOLE - 0.0012), (0.0018, SOLE - 0.0040), (0.0012, SOLE - 0.0052), (0.0019, SOLE - 0.0064), (0.0030, 0.013), (0.0028, 0.006), (0.0014, 0.002), (-0.0010, 0.0)]
    rows = np.array([np.concatenate([outline + out * a, (z0 + h)[:, None]], 1) for a, h in wall])
    ln = np.concatenate([np.zeros((1, n)), np.cumsum(np.linalg.norm(np.diff(rows, axis=0), axis=2), 0)])
    grid(rows, "sole", np.stack([np.broadcast_to(run, ln.shape), ln], 2), flip=True)
    centre = np.stack([np.zeros(n) + 0.0, np.clip(outline[:, 1], 0.03, 0.255)], 1)
    rows = np.array([np.concatenate([rows[-1, :, :2] * (1 - w) + centre * w, spring(rows[-1, :, 1] * (1 - w) + centre[:, 1] * w)[:, None]], 1) for w in (0, 0.3, 0.65, 0.97)])
    grid(rows, "tread", rows[:, :, :2], flip=True)

    P_, U_ = np.concatenate(P), np.concatenate(U)
    F_, K_ = np.array(F), np.array(K)
    print("SHOE: %d vertices, %d quads" % (len(P_), len(F_)))
    np.savez(BLEND / "shoes.npz", P=P_, F=F_, K=K_, U=U_, C=np.array(C), pieces=np.array(PIECES), eyelets=np.array(eyelets), length=LENGTH)


main()
