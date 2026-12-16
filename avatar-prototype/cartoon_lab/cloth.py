"""The hero's jacket: a fitted field jacket with a standing collar, open at the throat over a ribbed shirt."""
from parts import *

# height, half width, half depth, middle's depth, squareness
BODY = np.array([[-.126, .080, .078, -.016, 2.0], [-.134, .098, .084, -.018, 2.0], [-.142, .124, .089, -.019, 2.05], [-.151, .152, .094, -.018, 2.1], [-.163, .177, .099, -.016, 2.2], [-.180, .196, .104, -.012, 2.35], [-.205, .208, .110, -.008, 2.5],
                 [-.262, .206, .114, -.003, 2.6], [-.305, .200, .117, .000, 2.6], [-.36, .192, .118, .000, 2.6]])


def ring(y, a, table=BODY, grow=0.0):
    v = [np.interp(-y, -table[:, 0], table[:, k]) for k in range(1, 5)]; e = 2 / v[3]; c, s = np.sin(a), np.cos(a)       # a: 0 front, +x the avatar's left
    return np.stack([np.sign(c) * np.abs(c) ** e * (v[0] + grow), np.broadcast_to(y, np.shape(a)) * 1.0, v[2] + np.sign(s) * np.abs(s) ** e * (v[1] + grow)], -1)


NAVY = np.array([.105, .165, .235]); SLATE = np.array([.200, .270, .330]); RUST = np.array([.800, .330, .120]); DARK = np.array([.060, .075, .095]); STEEL = np.array([.62, .66, .70])


def cloth_noise(u, v, s): return noise(np.stack([u, v], 1), 1.0, s)


def jacket(size=1024):
    """Meshes: [(name, v, tri, uv, colour, picture, roughness, metallic)]."""
    out = []; n = 160
    # the body and its sleeves' start, one surface; folds fall from the shoulders and gather at the zip
    down = np.r_[np.linspace(0, .36, 28), np.linspace(.39, 1, 22)]; ys = down; a = np.linspace(-np.pi, np.pi, n); top = lambda q: -.124 - .026 * np.maximum(np.cos(q), 0) ** 4; A, D = np.meshgrid(a, down); Y = top(A) + (-.345 - top(A)) * D
    P = np.stack([np.concatenate([ring(np.array([y]), np.array([q])) for y, q in zip(Y[i], a)]) for i in range(len(down))]); pu, pv = (A / (2 * np.pi) + .5), D; fold = noise(np.stack([np.abs(A.ravel()) * 2.6 + Y.ravel() * 8, Y.ravel() * 26 + np.abs(A.ravel()) * 2.2], 1), 1.0, 61).reshape(A.shape) - .5
    push = fold * .0075 * ease(-.150, -.21, Y) + .0030 * np.exp(-((np.abs(A) - .06) / .035) ** 2); R = unit(P - np.array([0, 0, -.01]) * 1.0 - np.stack([0 * A, Y, 0 * A], -1)); P = P + R * push[..., None]
    # seams pressed in: yoke, side, the zip's placket
    yoke = -.183 - .020 * np.cos(A) ** 2 * (np.abs(A) < np.pi / 2) ; seam = np.exp(-((Y - yoke) / .0016) ** 2) + np.exp(-((np.abs(A) - .165) / .012) ** 2) * (Y < -.130); P = P - R * (np.clip(seam, 0, 1) * .0016)[..., None]
    g = grid(len(ys), n)[:, ::-1]; v = P.reshape(-1, 3); g = g if outward(v, g) else g[:, ::-1]
    W = np.linspace(-np.pi, np.pi, size); AA, DD = np.meshgrid(W, np.linspace(0, 1, size)); YY = top(AA) + (-.345 - top(AA)) * DD; aa = np.abs(AA); yk = -.183 - .020 * np.cos(AA) ** 2 * (aa < np.pi / 2); weave = .96 + .08 * (noise(np.stack([AA.ravel() * 160, YY.ravel() * 1500], 1), 1.0, 62).reshape(AA.shape)); broad = .92 + .16 * noise(np.stack([AA.ravel() * 3, YY.ravel() * 30], 1), 1.0, 63).reshape(AA.shape)
    c = np.tile(NAVY, (size, size, 1)); c = np.where((YY > yk)[..., None], SLATE, c); stripe = (np.abs(YY - yk + .0052) < .0022); c = np.where(stripe[..., None], RUST, c); c = np.where(((aa < .165) & (YY < -.130))[..., None], DARK * 1.5, c)
    sh = (np.abs(aa - 1.50) < .10) & (YY > -.215); c = np.where(sh[..., None], DARK * 1.9, c); c = np.where(((np.abs(np.abs(aa - 1.50) - .085) < .010) & (YY > -.215))[..., None], RUST * .9, c)
    stitch = (np.abs(YY - yk - .0040) < .00045) & (np.sin(AA * 260) > -.2); c = np.where(stitch[..., None], c * 1.7 + .03, c); c = c * (weave * broad)[..., None] * (1 - .55 * np.exp(-((YY - yk) / .0020) ** 2) * ~stripe)[..., None] * (1 - .5 * np.exp(-((aa - .165) / .016) ** 2))[..., None]
    light = np.clip((YY + .30) / .16, 0, 1); c = c * (.72 + .34 * light)[..., None]
    out.append(("jacket", v, g, np.stack([pu.ravel(), pv.ravel()], 1), np.repeat(np.clip(1 - .6 * np.clip(seam, 0, 1), 0, 1).reshape(-1, 1), 3, 1) * [1, 0, 0], np.round(np.clip(c, 0, 1) * 255).astype(np.uint8), .78, 0.0))
    # the collar: stands round the neck, opens in front, its edge turned out; a thick sheet with a rust lining
    m, hgt = 120, 12; t = np.linspace(0, 1, hgt); op = .46; ang = np.linspace(op, 2 * np.pi - op, m); ang = np.where(ang > np.pi, ang - 2 * np.pi, ang); e = np.linspace(0, 1, m); tall = np.interp(np.abs(ang), [op, 1.1, 2.2, np.pi], [.024, .038, .044, .047]); flare = np.interp(np.abs(ang), [op, 1.1, np.pi], [.017, .007, .004]); drop = np.interp(np.abs(ang), [op, 1.0, np.pi], [-.020, -.003, .004]); fr = np.interp(np.abs(ang), [op, .95], [.012, 0])
    def sheet(off):
        S = np.zeros((m, hgt, 3))
        for i in range(m):
            b = ring(np.full(hgt, -.1335), np.full(hgt, ang[i])); r = unit(b[0] * [1, 0, 1] - [0, 0, -.012]); S[i] = b + np.outer(t * tall[i], [0, 1, 0]) + [0, drop[i], 0] + r * ((flare[i] * t ** 2.2 - .006 * t * (1 - t) + off * (1 - .25 * t) - .004 + fr[i] * .5) )[:, None]
        return S
    so, si = sheet(.0036), sheet(0.0); rim = np.concatenate([so, si[:, ::-1]], 1); nv = 2 * hgt; vv = rim.reshape(-1, 3); gg = grid(m, nv); mid = (rim.mean(1)); gg = gg if orient2(vv, gg, np.repeat(mid, nv, 0)) else gg[:, ::-1]
    caps = []
    for i in (0, m - 1):
        for k in range(hgt - 1): q = [i * nv + k, i * nv + k + 1, i * nv + nv - 1 - k, i * nv + nv - 2 - k]; caps += [[q[0], q[1], q[2]], [q[1], q[3], q[2]], [q[0], q[2], q[1]], [q[1], q[2], q[3]]]
    gg = np.concatenate([gg, caps]); tx = np.zeros((256, 512, 3)); yy = np.linspace(0, 1, 256)[:, None]; xx = np.linspace(0, 1, 512)[None]; tx[:] = SLATE * 1.02; tx[128:] = RUST * .78; tx = np.where((np.abs(yy - .455) < .018)[..., None] * np.ones((1, 512, 1), bool), RUST, tx); tx = np.where(((np.abs(yy - .40) < .006) & (np.sin(xx * 420) > -.2))[..., None], SLATE * 1.7, tx)
    tx = tx * (.95 + .10 * noise(np.stack([np.repeat(xx, 256, 0).ravel() * 260, np.repeat(yy, 512, 1).ravel() * 90], 1), 1.0, 64).reshape(256, 512))[..., None] * np.where(yy < .5, .70 + .38 * np.clip(yy / .4, 0, 1), .55 + .5 * np.clip(1 - (yy - .5) / .5, 0, 1))[..., None]
    out.append(("collar", vv, gg, np.stack([np.repeat(e, nv), np.tile(np.linspace(0, 1, nv), m)], 1), np.repeat(np.tile(np.r_[.55 + .45 * t, (.40 + .45 * t)[::-1]], m)[:, None], 3, 1) * [1, 0, 0], np.round(np.clip(tx, 0, 1) * 255).astype(np.uint8), .74, 0.0))
    # the zip: a toothed tape and its pull
    ty = np.linspace(-.158, -.34, 90); z = np.stack([ring(y, np.array([0.0]))[0] for y in ty]); w = .0042; V = np.stack([z + [s * w, 0, .0026 + (.0022 if abs(s) < .5 else 0)] for s in (-1, -.35, .35, 1)], 1).reshape(-1, 3); gz = grid(90, 4); gz = gz if np.cross(V[gz[:, 1]] - V[gz[:, 0]], V[gz[:, 2]] - V[gz[:, 0]])[:, 2].sum() > 0 else gz[:, ::-1]
    tz = np.tile(DARK, (256, 32, 1)); rr, cc = np.mgrid[0:256, 0:32]; tz = np.where((((cc > 9) & (cc < 23)) & ((rr // 3 + (cc > 15)) % 2 == 0))[..., None], STEEL, tz); out.append(("zip", V, gz, np.stack([np.tile([0, .33, .66, 1], 90), np.repeat(np.linspace(0, 1, 90), 4)], 1), np.tile([1., 0, 0], (len(V), 1)), np.round(tz * 255).astype(np.uint8), .38, .7))
    return out


def outward(v, g): f = np.cross(v[g[:, 1]] - v[g[:, 0]], v[g[:, 2]] - v[g[:, 0]]); return (f * (v[g].mean(1) * [1, 0, 1])).sum() > 0
def orient2(v, g, mid): f = np.cross(v[g[:, 1]] - v[g[:, 0]], v[g[:, 2]] - v[g[:, 0]]); return (f * (v[g].mean(1) - mid[g].mean(1))).sum() > 0


def shirt(sp, N, sm):
    """The ribbed shirt's neck: a band fitted round the neck, from the skin outwards."""
    n, k = 140, 12; a = np.linspace(-np.pi, np.pi, n); sel = (sp[:, 1] < -.095) & (sp[:, 1] > -.185); tree = cKDTree(np.stack([np.arctan2(sp[sel, 0], sp[sel, 2] + .014) * .07, sp[sel, 1]], 1)); rad = np.hypot(sp[sel, 0], sp[sel, 2] + .014); V = np.zeros((n, k, 3))
    for i, aa in enumerate(a):
        top = -.106 - .024 * max(np.cos(aa), 0) ** 1.5 + .004 * max(-np.cos(aa), 0); ys = np.linspace(top, top - .058, k); _, j = tree.query(np.stack([np.full(k, aa * .07), ys], 1), 8); r = np.minimum(rad[j].max(1), .083 - .010 * np.cos(aa) ** 2); r = np.maximum.accumulate(np.convolve(np.pad(r, 2, mode="edge"), np.ones(5) / 5, "valid")); lift = np.interp(np.arange(k), [0, 1, 2, k - 1], [-.0005, .0026, .0036, .0046]); V[i] = np.stack([np.sin(aa) * (r + lift), ys, np.cos(aa) * (r + lift) - .014], 1)
    V = (V + np.roll(V, 1, 0) + np.roll(V, -1, 0)) / 3; V[0] = V[-1] = (V[0] + V[-1]) / 2; v = V.reshape(-1, 3); g = grid(n, k); g = g if outward(v, g) else g[:, ::-1]; xx = np.arange(1024); rib = .72 + .38 * (np.sin(xx / 1024 * 2 * np.pi * 110) * .5 + .5); t = np.linspace(0, 1, 128)[:, None]; tx = (np.array([.150, .155, .165]) * (rib[None] * (1.0 - .35 * t) * np.where(np.abs(t - .13) < .02, .55, 1))[..., None])
    return v, g, np.stack([np.repeat(np.linspace(0, 1, n), k), np.tile(np.linspace(0, 1, k), n)], 1), np.repeat(np.tile(np.interp(np.arange(k), [0, 3, k - 1], [.9, .8, .35]), n)[:, None], 3, 1) * [1, 0, 0], np.round(np.clip(tx, 0, 1) * 255).astype(np.uint8)
