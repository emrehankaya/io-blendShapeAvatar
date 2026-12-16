"""The hero's haircut: short faded sides (painted on the skin, then a low body of hair) and a top built of big tapered locks
that sweep up at the front and across to one side."""
from parts import *


def hairline(p):
    """Metres inside (+) or outside (-) the hair's outline on the clean head: front, temples, sideburns, round the ears, nape."""
    x, y, z = np.abs(p[:, 0]), p[:, 1], p[:, 2]; th = np.degrees(np.arctan2(x, z + .005))               # 0 front, 90 the ear, 180 the back
    ang = np.array([0, 14, 28, 38, 46, 54, 61, 67, 72, 76, 80, 86, 94, 102, 112, 125, 145, 180])
    low = np.array([.1010, .1010, .1025, .1040, .0990, .0850, .0725, .0620, .0380, .0120, .0100, .0350, .0370, .0330, .0020, -.0360, -.0560, -.0600])
    return y - np.interp(th, ang, low)


def paint_hair(p, c, ao):
    """Short hair on the skin: dense above, fading out towards the neck and the sideburns' foot."""
    d = hairline(p); th = np.degrees(np.arctan2(np.abs(p[:, 0]), p[:, 2] + .005)); q = np.stack([np.arctan2(p[:, 0], p[:, 2] + .005) * .09, p[:, 1] * .22, p[:, 2] * 0], 1)
    f = noise(q, 620, 11); g = noise(q * [1, .5, 1], 1250, 12); jag = (f - .5) * .0075 + (noise(p, 260, 13) - .5) * .003; front = ease(62, 46, th); m = ease(-.0012, .0016, d + jag)
    fade = np.where(th > 62, .26 + .68 * ease(.004, .050, d + jag * 2), .94); fade = np.maximum(fade, .93 * ease(.058, .082, p[:, 1])); col = mix(np.tile(HAIR * .92, (len(p), 1)), HAIR * 2.0, ease(.55, 1.0, g) * .55)
    return mix(c, col, m * fade)


class Head:
    """The skin to grow on: nearest place and normal, quickly."""
    def __init__(self, v, n): self.v, self.n, self.tree = v, n, cKDTree(v)

    def on(self, q, k=16):
        q = np.atleast_2d(q); d, i = self.tree.query(q, k); w = np.exp(-(d / (d[:, 3:4] + 1e-5)) ** 2); w /= w.sum(1, keepdims=True); n = unit((self.n[i] * w[..., None]).sum(1)); c = (self.v[i] * w[..., None]).sum(1)
        return q - n * ((q - c) * n).sum(1, keepdims=True), n


def lock(H, root, flow, length, height, width, thick, seed, rise=.5, tip=0.3, twist=0.0, bend=None, rings=16, around=12, start=-.15, aside=0.0, over=0.0, point=.02, sway=0.0):
    """One lock: a flat tapered leaf. It runs over the head from `root` along `flow` (bending to `bend`), standing `height` off it,
    highest at `rise` of the way and `tip` of that at its end. aside/over: moved sideways (shares of width) and outwards (metres)."""
    t = np.linspace(0, 1, rings); p, n = H.on(root); p, n = p[0], n[0]; f = unit(np.asarray(flow, float)); b = f if bend is None else unit(np.asarray(bend, float)); path, nor = [], []
    for k in range(rings):
        path.append(p); nor.append(n); d = unit(f * (1 - t[k]) + b * t[k]); d = unit(d - n * (d @ n)); q, m = H.on(p + d * length / (rings - 1)); p, n = q[0], unit(m[0] * .5 + n * .5)
    path, nor = np.array(path), np.array(nor); up = smooth_line(np.interp(t, [0, rise * .55, rise, (1 + rise) / 2, 1], [start, .72, 1, .5 + tip * .5 + .08, tip]), 2); c = path + nor * (height * up + over)[:, None]
    T = unit(np.gradient(c, axis=0)); N = unit(nor - T * (nor * T).sum(1, keepdims=True)); B = np.cross(T, N); a = twist * t; N, B = N * np.cos(a)[:, None] + B * np.sin(a)[:, None], B * np.cos(a)[:, None] - N * np.sin(a)[:, None]
    w = width * np.interp(t, [0, .10, .36, .66, .86, 1], [.55, .80, 1.0, .80, .42, point]); h = thick * np.interp(t, [0, .15, .45, .8, 1], [.7, .95, 1.0, .60, point]); c = c + B * ((aside * (1 - .75 * t ** 2) + sway * np.sin(np.pi * t)) * width)[:, None]
    phi = np.linspace(0, 2 * np.pi, around, endpoint=False); cs, sn = np.cos(phi), np.sin(phi)
    prof = np.stack([cs, np.where(sn > 0, np.abs(sn) ** .8, -.30 * np.abs(sn))], 1); arch = (cs ** 2) * .9        # the edges bow down to the head
    V = c[:, None] + B[:, None] * (prof[None, :, 0] * w[:, None] * .5)[..., None] + N[:, None] * (prof[None, :, 1] * h[:, None] - arch[None] * h[:, None] * .9)[..., None]
    ii = np.arange(rings - 1)[:, None] * around + np.arange(around)[None]; jj = np.arange(rings - 1)[:, None] * around + (np.arange(around)[None] + 1) % around; ii, jj = ii.ravel(), jj.ravel()
    tri = np.concatenate([np.stack([ii, jj, ii + around], 1), np.stack([jj, jj + around, ii + around], 1)]); v = V.reshape(-1, 3); r = np.random.default_rng(seed)
    uv = np.stack([np.tile(.5 + .5 * cs, rings), np.repeat(t, around)], 1); uv[:, 0] = (uv[:, 0] * .94 + .03) * .25 + .25 * (seed % 4)
    occ = np.tile(np.where(sn > -.1, 1.0, .35), rings) * np.repeat(.40 + .60 * ease(0, .40, t), around); col = np.stack([occ, np.full(len(v), .5 + r.uniform(-.22, .22)), np.repeat(t, around)], 1)
    if orient(v, tri, np.repeat(c, around, 0)) < 0: tri = tri[:, ::-1]
    return v, tri, uv, col, np.repeat(T, around, 0)


def orient(v, tri, axis):
    f = np.cross(v[tri[:, 1]] - v[tri[:, 0]], v[tri[:, 2]] - v[tri[:, 0]]); return ((v[tri].mean(1) - axis[tri].mean(1)) * f).sum()


def smooth_line(y, k=2):
    for _ in range(k): y = np.r_[y[0], (y[:-2] + 2 * y[1:-1] + y[2:]) / 4, y[-1]]
    return y


def crowd(v, n, others, reach=.010, least=.0012, at=.30):
    """How open a point is, 0 to 1: how much of what is near it stands in front of it."""
    tree = cKDTree(others); out = np.ones(len(v)); near = tree.query_ball_point(v + n * reach * .55, reach * .75)
    size = np.array([len(k) for k in near]); ref = max(np.percentile(size[size > 0], 70) if (size > 0).any() else 1, 8)
    for i, k in enumerate(near):
        if k: h = (others[k] - v[i]) @ n[i]; out[i] = 1 - min((h > least).sum() / ref, 1) * (1 - at)
    return out


def haircut(H, color=HAIR, seed=7):
    """A short textured crop: everything runs from the crown forwards and a little to the avatar's left; the front stands up and
    its points turn over the hairline; the back falls from the crown into the short sides."""
    r = np.random.default_rng(seed); mm = 1e-3; bag = Bag(); k = 0
    def put(root, flow, length, height, width, thick, fine=3, **q):
        nonlocal k; bag.add(*lock(H, root, flow, length, height, width, thick, seed=k * 7 + 3, **q)); sd = k * 7 + 3; k += 1
        for e in range(fine):                                # thinner locks riding on it, so that it reads as hair and not as a tube
            a = (-.30, .28, .02)[e] + r.uniform(-.07, .07); g = dict(q); g["twist"] = q.get("twist", 0) + r.uniform(-.12, .12); g["sway"] = r.uniform(-.10, .10); g["tip"] = q.get("tip", .3) + r.uniform(.0, .16)
            bag.add(*lock(H, root, flow, length * r.uniform(.80, 1.24), height, width * r.uniform(.26, .44), thick * r.uniform(.55, .75), seed=sd + e + 1, aside=a, over=thick * .42, around=8, **g))
    # the back of the crown: falls outwards and down
    whorl = np.array([4 * mm, 152 * mm, -50 * mm])
    for dist, many, length, high, wide in ((62, 13, 52, 5.5, 27), (42, 11, 54, 7.5, 28), (20, 8, 56, 9.5, 28)):
        for j in range(many):
            a = np.radians(np.interp(j, [0, many - 1], [-112, 112])) + r.uniform(-.06, .06); d = np.array([np.sin(a), 0, -np.cos(a)]); q, n = H.on(whorl + d * dist * mm + [0, -dist * dist * .006 * mm, 0])
            put(q[0], d + [0, -.55 - dist * .012, 0], length * mm * r.uniform(.92, 1.08), high * mm, wide * mm * r.uniform(.92, 1.1), 4.2 * mm, rise=.42, tip=.10, bend=d * .8 + [0, -1.0, -.1])
    for j in range(6):                                       # the whorl itself
        a = 2 * np.pi * j / 6 + .3; d = np.array([np.sin(a), 0, -np.cos(a)]); put(H.on(whorl + d * 3 * mm)[0][0], d, 44 * mm * r.uniform(.9, 1.1), 11.5 * mm, 25 * mm, 4.2 * mm, rise=.40, tip=.25, bend=d + [.5, 0, 0], start=.25)
    # the top, from the front row back, each row lying over the one in front of it
    rows = ((121, 78, 8, 27, 11.0, 19, .62), (131, 66, 7, 42, 17.0, 24, .52), (142, 46, 7, 58, 18.5, 26, .40), (150, 20, 6, 64, 18.0, 28, .34), (153, -8, 6, 66, 16.0, 29, .30), (150, -34, 5, 62, 13.0, 30, .26))
    for j, (y, z, many, length, high, wide, tip) in enumerate(rows):
        for i in range(many):
            x = np.interp(i, [0, many - 1], [-46, 46]) + r.uniform(-2.5, 2.5) + (3.2 if j % 2 else -3.2); side = x / 50; front = j <= 1
            root = np.array([x * mm, (y - 9 * side * side) * mm, (z - 15 * side * side + r.uniform(-2, 2)) * mm]); fl = np.array([.30 + .16 * side, 0, 1.0 - .18 * abs(side)]); be = np.array([.62 + .12 * side, -.25 if front else 0, .80])
            put(root, fl, length * mm * r.uniform(.84, 1.20), high * .80 * mm * (1 - .28 * side * side) * r.uniform(.90, 1.10), wide * mm * r.uniform(.80, 1.16), 4.6 * mm, rise=.58 if front else .55, tip=tip + r.uniform(-.06, .10), twist=-.10 + r.uniform(-.16, .16), sway=r.uniform(-.12, .12), bend=be + [r.uniform(-.16, .16), 0, 0], rings=18)
    # over the temples: the crop's edge, turned forwards and down
    for sg in (1, -1):
        for a, y, length in ((.0, 112, 34), (.0, 108, 32), (.0, 104, 30)):
            i = (112 - y) / 4; put(np.array([sg * (56 + i * 5) * mm, (y + 6) * mm, (50 - i * 20) * mm]), [sg * .1, -.35, .9], length * mm, 6.0 * mm, 21 * mm, 3.4 * mm, rise=.45, tip=.15, bend=[0, -.75, .65])
    v, tri, uv, col, tan = bag.all(); n = vertex_normals(v, tri); col[:, 0] *= crowd(v, n, v[::2], reach=.009, at=.36)
    tex = np.concatenate([strand_picture(color * m, seed=20 + i, streaks=.38, high=1.45) for i, m in enumerate((1.0, 1.10, .93, 1.04))], 1); return v, tri, uv, col, tan, tex


def beard_body(T, sub, sm, sp, N, color=HAIR):
    """The beard's body: the skin under it raised by up to 4 mm in combed tufts, sinking into the skin before its outline."""
    d = beard_amount(T, sm, N); up = ease(.0008, .0105, d); keep = up[sub.tris].min(1) > .003; src = np.unique(sub.tris[keep]); back = np.full(sub.n, -1); back[src] = np.arange(len(src)); tri = back[sub.tris[keep]]; p = sm[src]; n = N[src]
    side = np.clip(np.abs(p[:, 0]) / .055, 0, 1); along = np.stack([p[:, 0] * 1.0 + np.sign(p[:, 0]) * (.09 - p[:, 2]) * .9, p[:, 1] * .22], 1); tuft = noise(along, 190, 31) * .65 + noise(along, 430, 32) * .35 - .5
    chin = blob(p, T.mean[LM68[8]] + [0, .002, 0], [.026, .020, .030]); h = up[src] * (2.1e-3 + 2.6e-3 * chin) * (1 + .95 * tuft) - .28e-3
    flow = np.stack([np.sign(p[:, 0]) * -.10 * side, -np.ones(len(p)), .42 * side], 1); flow[p[:, 1] > T.mean[LM68[54], 1] + .002] += np.stack([np.sign(p[:, 0]) * 1.1, 0 * side, 0 * side], 1)[p[:, 1] > T.mean[LM68[54], 1] + .002] * (p[p[:, 1] > T.mean[LM68[54], 1] + .002][:, 2:3] > .09)
    t = unit(flow - n * (flow * n).sum(1, keepdims=True)); uv = np.stack([along[:, 0] / .045, p[:, 1] / -.070], 1)
    return src, h, tri, uv, np.stack([.50 + .50 * up[src] * np.clip(1 + tuft, .5, 1), .5 + tuft * .5, up[src]], 1), t, strand_picture(color * 1.22, seed=50, root=1, tip=1, high=1.9, streaks=1.1)


def lashes(T, hero, rest, normals):
    """A dark line along the upper lid, heavier towards the outer corner where it turns up; a light one under the eye."""
    mm = 1e-3; bag = Bag()
    for k, sg in ((0, 1), (1, -1)):
        l = lid_edge(T, k); p = hero[l]; a, b = np.argmin(p[:, 0] * sg), np.argmax(p[:, 0] * sg); i, j = sorted((a, b)); one, two = p[i:j + 1], np.concatenate([p[j:], p[:i + 1]])
        upper, lower = (one, two) if one[:, 1].mean() > two[:, 1].mean() else (two, one)
        for line, wide, inner, n in ((upper, (.5, 1.1, 1.7, 2.3, 2.6), .45, 48), (lower, (.0, .25, .45, .75, .6), .1, 40)):
            line = line if line[0, 0] * sg < line[-1, 0] * sg else line[::-1]; c = curve(line, n); c = np.stack([smooth_line(c[:, q], 6) for q in range(3)], 1); t = np.linspace(0, 1, n); w = np.interp(t, [0, .25, .5, .8, 1], wide) * mm; isup = line[0] is not None and wide[2] > 1; out = np.array([0, 1 if isup else -1, 0])
            if isup: c = np.concatenate([c, c[-1:] + (unit(c[-1] - c[-4]) * .7 + [sg * .35, .55, 0]) * (np.linspace(.6, 3.4, 5) * mm)[:, None]]); w = np.r_[w, np.linspace(2.2, .05, 5) * mm]; n += 5
            T3 = unit(np.gradient(c, axis=0)); nv = 7; s = np.linspace(0, 1, nv); _, nn = surface(c, rest, normals); o = unit(out - T3 * (out * T3).sum(1, keepdims=True)); P = c[:, None] + o[:, None] * ((s[None] * (w[:, None] + inner * mm) - inner * mm))[..., None]
            h = (.16 + .50 * np.sin(np.pi * np.clip(s, 0, 1)) ** .7)[None] * np.minimum(w / (1.2 * mm), 1)[:, None] * mm; P = P + (np.array([0, 0, .85]) + .3 * nn)[:, None] * h[..., None]; g = grid(n, nv); v = P.reshape(-1, 3)
            if np.cross(v[g[:, 1]] - v[g[:, 0]], v[g[:, 2]] - v[g[:, 0]])[:, 2].sum() < 0: g = g[:, ::-1]
            bag.add(v, g, np.stack([np.tile(s, n), np.repeat(np.linspace(0, 1, n), nv)], 1), np.tile([.8, .5, .5], (len(v), 1)), np.repeat(T3, nv, 0))
    return bag.all()


def side_body(T, sub, sm, sp, N, color=HAIR):
    """The low body of hair on the sides and the back: the scalp itself raised a few millimetres, from a little inside the outline."""
    d = hairline(sm); up = ease(.030, .062, d); keep = up[sub.tris].min(1) > .004; src = np.unique(sub.tris[keep]); back = np.full(sub.n, -1); back[src] = np.arange(len(src)); tri = back[sub.tris[keep]]; p = sm[src]
    a = np.arctan2(p[:, 0], p[:, 2] + .005); rag = noise(np.stack([a * .09, p[:, 1] * .22], 1), 330, 21) - .5; v = sp[src] + N[src] * (up[src] * 5.2e-3 * (1 + .45 * rag) - .25e-3)[:, None]
    flow = np.stack([0 * a, -np.ones(len(a)), -.55 * np.sign(np.cos(a)) * 0 - .5 * (np.abs(np.sin(a)))], 1); t = unit(flow - N[src] * (flow * N[src]).sum(1, keepdims=True)); uv = np.stack([a * .09 / .05 + (p[:, 1]) * 4, p[:, 1] / -.09], 1)
    return v, tri, uv, np.stack([.45 + .55 * up[src], .5 + rag * .5, up[src]], 1), t, np.concatenate([strand_picture(color * m, seed=40 + i, root=1, tip=1, high=1.35, streaks=.35) for i, m in enumerate((.95, 1.02))], 1)
