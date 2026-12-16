"""Painting the hero: pictures worked out per texel from where each texel lies on the clean head (metres, y up, z front)."""
from lab import *
import cv2
from scipy.interpolate import LinearNDInterpolator, NearestNDInterpolator, splprep, splev


def noise(p, f, seed=0):
    """Smooth value noise in space, 0 to 1."""
    q = p * f + seed * 17.17; i = np.floor(q).astype(np.int64); u = q - i; u = u * u * (3 - 2 * u); out = 0
    for c in np.ndindex(*(2,) * p.shape[1]):
        h = np.zeros(len(p), np.int64); w = np.ones(len(p))
        for k in range(p.shape[1]): h = h * 73856093 ^ (i[:, k] + c[k]) * (19349663 + 83492791 * k); w = w * (u[:, k] if c[k] else 1 - u[:, k])
        h = (h ^ (h >> 13)) * 1274126177; out = out + w * ((h & 0xffffff) / 0xffffff)
    return out


class Sheet:
    """A shape drawn on the face from in front: a closed outline through points (x, y), as a signed distance in metres (inside > 0)."""
    def __init__(self, pts, res=0.0002, box=0.13, s=0.0, curved=True):
        pts = np.asarray(pts, float)
        if curved:
            q = np.concatenate([pts, pts[:1]]); t, _ = splprep(q.T, s=s, per=1); pts = np.stack(splev(np.linspace(0, 1, 500), t), 1)
        n = int(2 * box / res); im = np.zeros((n, n), np.uint8); cv2.fillPoly(im, [np.round((pts + box) / res * 16).astype(np.int32)], 1, shift=4)
        self.d = (cv2.distanceTransform(im, cv2.DIST_L2, 5) - cv2.distanceTransform(1 - im, cv2.DIST_L2, 5)) * res; self.box, self.res, self.n = box, res, n

    def __call__(self, xy):
        q = np.clip((xy + self.box) / self.res, 0, self.n - 1.01).astype(np.float32); return cv2.remap(self.d.astype(np.float32), q[:, 0].reshape(1, -1) if len(q) < 32000 else None or q[:, 0].reshape(-1, 1), q[:, 1].reshape(1, -1) if len(q) < 32000 else q[:, 1].reshape(-1, 1), cv2.INTER_LINEAR).ravel() if len(q) < 32000 else self._big(q)

    def _big(self, q):
        i = q.astype(int); u = q - i; d = self.d; x, y = i[:, 0], i[:, 1]
        return (d[y, x] * (1 - u[:, 0]) + d[y, x + 1] * u[:, 0]) * (1 - u[:, 1]) + (d[y + 1, x] * (1 - u[:, 0]) + d[y + 1, x + 1] * u[:, 0]) * u[:, 1]


class Canvas:
    """A part's picture, size x size; `at` gives any per-vertex quantity at its texels."""
    def __init__(self, uv, size):
        self.size = size; g = (np.arange(size) + .5) / size; self.uv = np.stack(np.meshgrid(g, g), -1).reshape(-1, 2); self.src = uv
        self.li = LinearNDInterpolator(uv, np.arange(len(uv), dtype=float)); tri = self.li.tri; s = tri.find_simplex(self.uv)
        b = np.einsum("nij,nj->ni", tri.transform[s, :2], self.uv - tri.transform[s, 2]); self.w = np.concatenate([b, 1 - b.sum(1, keepdims=True)], 1); self.i = tri.simplices[s]
        out = s < 0
        if out.any(): _, k = cKDTree(uv).query(self.uv[out]); self.i[out] = k[:, None]; self.w[out] = [1, 0, 0]

    def at(self, v): return np.einsum("nk,nk...->n...", self.w, np.asarray(v)[self.i])
    def picture(self, rgb, a=None):
        im = np.clip(rgb, 0, 1).reshape(self.size, self.size, 3); im = np.round(im * 255).astype(np.uint8)
        return im if a is None else np.dstack([im, np.round(np.clip(a, 0, 1).reshape(self.size, self.size) * 255).astype(np.uint8)])


def mix(a, b, t): return a + (np.asarray(b) - a) * np.asarray(t)[..., None]
def soft(d, w): return ease(-w, w, d)
def blob(p, c, r): return np.exp(-(((p - np.asarray(c)) / np.asarray(r)) ** 2).sum(1))


def strokes(p, n=5):
    """A painter's broad strokes: slow changes in steps with soft edges, -1 to 1."""
    v = 0.6 * noise(p * [1, .55, 1], 85, 1) + 0.4 * noise(p * [1, .6, 1], 190, 2); q = v * n; f = np.floor(q); return (f + ease(.30, .70, q - f)) / n * 2 - 1


SKIN = np.array([0.775, 0.530, 0.405]); HAIR = np.array([0.098, 0.076, 0.066]); LIPS = np.array([0.755, 0.450, 0.390])


def face_shapes(T):
    """The painted shapes' outlines, from the template's landmarks (the same for everyone; sizes to be set per person)."""
    L = T.mean[LM68]; xy = lambda k: L[k, :2]; mm = 1e-3
    lips = Sheet([xy(k) for k in (48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59)])
    return {"lips": lips}


def beard_amount(T, p, n):
    """Signed distance (metres, inside > 0) to the beard's outline: sideburns, the line down the cheek, jaw, chin, moustache."""
    L = T.mean[LM68]; mm = 1e-3; x = np.abs(p[:, 0]); y, z = p[:, 1], p[:, 2]
    # The cheek's line: the height below which there is beard, by how far back a point is (from the mouth's corner to the ear).
    zs = np.array([-.010, .010, .022, .040, .060, .076, .088, .098, .106, .118, .14]); top = np.array([.060, .058, .040, .006, -.018, -.029, -.034, -.034, -.0215, -.0165, -.016])
    cheek = np.interp(z, zs, top) - y
    low = y - (np.interp(z, [-.02, .02, .06, .10], [-.085, -.092, -.100, -.104]))          # the neck's line
    back = (z - np.interp(y, [-.10, -.05, 0, .06], [.030, .020, .014, .014]))
    d = np.minimum(np.minimum(cheek, low), back)
    # bare: round the lips, the dip under the lower lip's sides, the nose
    lips = face_shapes(T)["lips"](p[:, :2]); front = z > .085
    d = np.where(front, np.minimum(d, -lips - .7 * mm), d)
    nose = np.linalg.norm((p - (L[33] + [0, 1.5 * mm, 0])) / [18.5 * mm, 7.0 * mm, 22 * mm], axis=1); d = np.minimum(d, np.where(front, (nose - 1) * 7 * mm, 1))
    phil = np.hypot(x / 1, 0) ; d = np.where(front & (y > L[51][1] + 1 * mm) & (y < L[33][1]), np.minimum(d, x - .6 * mm), d)          # the philtrum
    patch = 9 + 0 * np.linalg.norm((np.stack([x, y], 1) - [12.5 * mm, L[57][1] - 4.0 * mm]) / [4.6 * mm, 1.7 * mm], axis=1); d = np.where(front, np.minimum(d, (patch - 1) * 4 * mm), d)
    return d


def ear_at(T, p):
    """1 on the ears, 0 on the head."""
    e = T.mean[:11248]; c = e[np.argsort(-e[:, 0])[:60] if False else np.argsort(-e[:, 0] * (e[:, 1] > -.02) * (e[:, 1] < .08))[:60]].mean(0); q = np.stack([np.abs(p[:, 0]), p[:, 1], p[:, 2]], 1)
    return ease(1.25, .85, np.linalg.norm((q - c * [1, 0, 1] - [0, .016, .004]) / [.0125, .026, .019], axis=1))


def paint_skin(T, can: Canvas, P, N, occ):
    """P: the texels on the clean head; N: the hero's normals there; occ: occlusion 0..1."""
    L = T.mean[LM68]; mm = 1e-3; p = can.at(P); n = unit(can.at(N)); ao = can.at(occ); x = np.abs(p[:, 0]); s = np.stack([x, p[:, 1], p[:, 2]], 1); f = face_shapes(T)
    c = np.tile(SKIN, (len(p), 1)); st = strokes(p)
    # warm and cool zones: forehead golden, cheeks, nose and ears red, jaw cool
    c = mix(c, SKIN * [1.04, 1.06, .98], .6 * ease(.045, .085, p[:, 1]))
    red = 0.95 * blob(s, [44 * mm, 0, 88 * mm], [17 * mm, 13 * mm, 30 * mm]) + .9 * blob(s, L[30], [13 * mm, 10 * mm, 16 * mm]) + .75 * ear_at(T, p) + .35 * blob(s, [0, -77 * mm, 100 * mm], [16 * mm, 9 * mm, 20 * mm])
    c = c * (1 + np.clip(red, 0, 1)[:, None] * [.04, -.22, -.24])
    cool = ease(-.030, -.085, p[:, 1]) * ease(.02, .05, p[:, 2]); c = c * (1 + cool[:, None] * [-.10, -.05, .03])
    # planes: the face's sides and what looks down deeper, what looks up and forward lighter
    side = ease(.45, .95, np.abs(n[:, 0])); c = c * (1 - side[:, None] * [.10, .16, .18]); down = ease(-.1, -.8, n[:, 1]); c = c * (1 - down[:, None] * [.14, .22, .20]); up = ease(.15, .75, n[:, 1]) * ease(0, .6, n[:, 2]); c = c * (1 + up[:, None] * [.06, .07, .06])
    # eye sockets: warm shade, a line in the fold
    for e in (1,):
        eye = np.array([31.5 * mm, 35 * mm, 92 * mm]); sock = blob(s, eye + [-2 * mm, 5 * mm, 0], [19 * mm, 11 * mm, 20 * mm]); c = c * (1 - sock[:, None] * [.20, .32, .30])
        bag = blob(s, eye + [-3 * mm, -11 * mm, 0], [13 * mm, 4 * mm, 18 * mm]); c = c * (1 - bag[:, None] * [.06, .12, .08])
    # painted lights: bridge, brow bone, cheekbone, chin, the lip's edge
    glow = .9 * blob(s * [1, 1, 1], [0, 18 * mm, 120 * mm], [3.6 * mm, 15 * mm, 30 * mm]) + .8 * blob(s, L[30] + [0, 2 * mm, 0], [5 * mm, 4.5 * mm, 12 * mm]) + .55 * blob(s, [45 * mm, 19 * mm, 85 * mm], [15 * mm, 5 * mm, 22 * mm]) + .35 * blob(s, [30 * mm, 60 * mm, 100 * mm], [20 * mm, 6 * mm, 22 * mm]) + .35 * blob(s, [0, -66 * mm, 110 * mm], [10 * mm, 6 * mm, 20 * mm])
    c = 1 - (1 - c) * (1 - np.clip(glow, 0, 1)[:, None] * [.22, .20, .17])
    c = c * (1 + st[:, None] * [.020, .030, .032]); c = c * (1 - (1 - ao)[:, None] * [.22, .42, .42])
    # lips
    d = f["lips"](p[:, :2]); front = ease(.080, .090, p[:, 2]); lip = soft(d - .1 * mm, .55 * mm) * front; mid = L[62][1] * .5 + L[66][1] * .5; low = p[:, 1] < mid
    lc = np.where(low[:, None], LIPS * [1.03, 1.03, 1.03], LIPS * [.90, .86, .87]); lc = lc * (1 + (blob(s, L[57] + [0, 4.5 * mm, 0], [9 * mm, 2.0 * mm, 10 * mm]) * .28)[:, None]); lc = lc * (1 + st[:, None] * .03)
    c = mix(c, lc, lip); rim = np.exp(-((d + .5 * mm) / (.8 * mm)) ** 2) * front * ~low; c = c * (1 + rim[:, None] * [.06, .07, .07])
    line = np.exp(-((p[:, 1] - np.interp(x, [0, 12 * mm, 25 * mm], [mid, mid + .6 * mm, L[54][1]])) / (1.0 * mm)) ** 2) * (d > -.5 * mm) * front; c = c * (1 - line[:, None] * [.50, .62, .60])
    corner = blob(s, L[54] + [1.5 * mm, 0, 0], [3.2 * mm, 2.4 * mm, 9 * mm]); c = c * (1 - corner[:, None] * [.32, .45, .42])
    # nostrils, the wings' crease
    nos = blob(s, [7.0 * mm, L[33][1] + 1.4 * mm, 117 * mm], [4.2 * mm, 2.6 * mm, 9 * mm]) * ease(.1, -.5, n[:, 1]); c = c * (1 - np.clip(nos * 1.1, 0, 1)[:, None] * [.70, .84, .84])
    # beard: painted under the modelled one, its edge in short strokes
    b = beard_amount(T, p, n); jag = (noise(np.stack([p[:, 0] * 1.0 + p[:, 2] * .8, p[:, 1] * .16], 1), 900, 3) - .5) * 5.5 * mm + (noise(p, 300, 4) - .5) * 2 * mm
    lipward = blob(s, [13 * mm, L[51][1] + 3 * mm, 108 * mm], [17 * mm, 9 * mm, 18 * mm]); jag = jag * (1 - .55 * lipward) + 1.3 * mm * lipward
    bd = ease(-1.8 * mm, 4.2 * mm * (1 - .6 * 0), b + jag); bd = np.maximum(bd, ease(-1.0 * mm, 1.4 * mm, b + jag) * np.clip(lipward * 1.3, 0, 1)); fine = noise(np.stack([p[:, 0] + p[:, 2] * .9, p[:, 1] * .10], 1), 1500, 5); jawed = np.clip(blob(s, L[8] + [0, -2 * mm, 0], [36 * mm, 15 * mm, 34 * mm]) * 1.1 + ease(-.052, -.078, p[:, 1]) * .75 + 1.9 * blob(s, [15 * mm, L[51][1] + 3.0 * mm, 108 * mm], [15 * mm, 7.5 * mm, 17 * mm]) + .55 * blob(s, [0, L[57][1] - 5 * mm, 110 * mm], [5 * mm, 5 * mm, 12 * mm]), 0, 1); dens = (.34 + .50 * jawed) * (.86 + .14 * ease(2 * mm, 10 * mm, b))   # short on the cheeks, full on the chin and the lip
    c = mix(c, mix(np.tile(HAIR * [1.15, 1.2, 1.3], (len(p), 1)), HAIR * [2.0, 2.0, 2.05], ease(.45, .95, fine) * .6), bd * dens)
    return c, b


def paint_eye(size=1024, iris=(0.27, 0.150, 0.070)):
    g = (np.arange(size) + .5) / size * 2 - 1; x, y = np.meshgrid(g, -g); r = np.hypot(x, y); a = np.arctan2(y, x); R = .47; t = r / R; iris = np.array(iris)
    white = np.array([.93, .90, .88]) * (1 - .10 * ease(.5, 1, r))[..., None]; white = white * (1 - (ease(.45, .95, np.abs(x)) * .20)[..., None] * [.1, .7, .7])
    fib = .5 + .5 * np.sin(a * 26 + 3 * np.sin(a * 5)) ; fib2 = .5 + .5 * np.sin(a * 61 + 2 * np.sin(a * 9)); val = .62 + .50 * ease(.42, .80, t) * (0.65 + .35 * fib) + .10 * fib2 * ease(.45, .7, t)
    low = ease(.5, -.9, y / R); val = val * (.62 + .85 * low); c = iris * val[..., None] * [1.3, 1.3, 1.2]; c = c + (ease(.40, .52, t) * ease(.72, .56, t) * (.5 + .5 * low))[..., None] * [.16, .085, .02]
    c = c * (1 - .80 * ease(.80, .97, t))[..., None]; c = c * (1 - .96 * ease(.44, .37, t))[..., None]; edge = ease(.965, 1.06, t)[..., None]; c = c * (1 - edge) + white * edge
    halo = np.exp(-((t - 1.06) / .07) ** 2); c = c * (1 - halo[..., None] * .16)
    # the catch light, and a small one across
    s = ease(.145, .115, np.hypot((x + .165) * 1.0, (y - .20) * 1.15)); s2 = ease(.062, .045, np.hypot(x - .19, y + .19)) * .55; s = np.maximum(s, s2); c = c * (1 - s[..., None]) + s[..., None]
    glow = np.clip(1 - .92 * s - .12 * low * ease(.45, .6, t) * ease(.95, .8, t), 0, 1)
    return np.dstack([np.round(np.clip(c, 0, 1) * 255), np.round(glow * 255)]).astype(np.uint8)
