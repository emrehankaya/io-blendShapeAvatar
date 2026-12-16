"""The hero's head: the template's clean head + the person's own proportions (smoothed, both sides alike) + designed forms."""
from lab import *
from scipy.sparse import eye as speye
from scipy.sparse.linalg import splu, spsolve


class Sculpt:
    def __init__(self, T: Template, person=None, likeness=1.0):
        self.T = T; self.ns = 11248; self.A = laplace(T.skin, self.ns); self.L = speye(self.ns) - self.A
        self.m = T.mean[:self.ns].copy()                           # the clean head, whose places the tools are aimed by
        d, self.mirror = cKDTree(self.m * [-1, 1, 1]).query(self.m)
        self.lm = np.array(LM68); self.q = self.m.copy(); self.eye = [T.mean[T.eyes[k]].reshape(-1, 3) for k in (0, 1)]
        self.eyec = [np.array([(e[:, 0].min() + e[:, 0].max()) / 2, (e[:, 1].min() + e[:, 1].max()) / 2, 0]) for e in self.eye]
        for k in (0, 1): self.eyec[k][2] = self.eye[k][:, 2].min() + 0.0128
        self.eyescale = 1.0; self.eyeshift = [np.zeros(3), np.zeros(3)]
        if person is not None:
            off = person[:self.ns] - self.m
            off = 0.5 * (off + off[self.mirror] * [-1, 1, 1])     # alike on both sides
            S = (speye(self.ns) + 260 * (self.L.T @ self.L)).tocsc()
            off = splu(S).solve(off)
            keep = ease(-0.125, -0.085, self.m[:, 1]) * ease(-0.10, -0.03, self.m[:, 2]) # the neck, the back: the clean head's
            # The lips' own form stays the clean head's, sharp and shut; they go along as a whole, a little fuller as the person's are.
            lips = 1 - ease(.75, 1.35, np.linalg.norm((self.m - self.p(62) - [0, 0, -.004]) / [.030, .0145, .022], axis=1)); mid = off[[self.lm[k] for k in (48, 51, 54, 57, 62, 66)]].mean(0) * [0, 1, 1]
            off = off * (1 - lips[:, None]) + mid * lips[:, None]; off = off * keep[:, None] * likeness
            # The nose tells one person from another: a little more of his own than there is.
            nose = ease(1.5, .7, np.linalg.norm((self.m - self.p(29) - [0, 0, -.010]) / [.019, .032, .030], axis=1)); off = off * (1 + .55 * nose[:, None])
            self.q += off; self.off = off
            for k in (0, 1):
                ring = np.argsort(np.linalg.norm(self.m - self.eyec[k] - [0, 0, .013], axis=1))[:300]; self.eyeshift[k] = self.off[ring].mean(0)

    def p(self, k): return self.m[self.lm[k]]                      # a landmark, on the clean head

    # -- tools; places are on the clean head in metres, both sides are done at once
    def grab(self, at, radius, by, flat=0.0):
        """Pulls the surface near `at` by `by`; flat: the share of the radius that moves whole."""
        for s in ((1,) if abs(at[0]) < 1e-4 else (1, -1)):
            r = np.linalg.norm((self.m - np.asarray(at) * [s, 1, 1]) / np.asarray(radius), axis=1)
            self.q += ((1 - ease(flat, 1, r))[:, None]) * np.asarray(by) * [s, 1, 1]

    def ridge(self, pts, width, height, side=0.0, under=0.0):
        """Raises (or cuts, height < 0) a line along the surface through pts; both sides."""
        n = unit(vertex_normals(self.q, self.T.skin, self.ns))
        pts = np.asarray(pts); s = np.linspace(0, len(pts) - 1, 60); line = np.stack([np.interp(s, np.arange(len(pts)), pts[:, c]) for c in range(3)], 1)
        ends = np.minimum(ease(0, .18, s / (len(pts) - 1)), ease(1, .82, s / (len(pts) - 1)))
        for sg in ((1,) if np.abs(pts[:, 0]).max() < 1e-4 else (1, -1)):
            d, i = cKDTree(line * [sg, 1, 1]).query(self.m)
            self.q += n * (np.exp(-(d / width) ** 2) * ends[i] * height)[:, None]

    def relax(self, at, radius, times, by=0.5):
        for s in ((1,) if abs(at[0]) < 1e-4 else (1, -1)):
            r = np.linalg.norm((self.m - np.asarray(at) * [s, 1, 1]) / np.asarray(radius), axis=1)
            self.q = smooth(self.q, self.A, times, 1 - ease(0.5, 1, r), by)

    def eyes(self, scale, tall=1.0, out=0.0, up=0.0, tilt=0.0):
        """The eyes and their lids larger; the face around gives way smoothly (the field of least bending)."""
        want = np.zeros((self.ns, 3)); w = np.full(self.ns, 2e-5); x = self.m
        for k, sg in ((0, 1), (1, -1)):
            c = self.eyec[k] + [0, 0, 0.0085]; d = x - c
            r = np.linalg.norm(d * [0.92, 1.45, 0.7], axis=1); near = (r < 0.0185) & (d[:, 2] > -0.016)
            by = d * (scale - 1); by[:, 1] = d[:, 1] * (scale * (1 + (tall - 1) * (1 - ease(.007, .016, np.abs(d[:, 1])))) - 1)
            by += [sg * out, up, 0]; by[:, 1] += tilt * d[:, 0] * sg
            want[near] = by[near]; w[near] = 1.0
        far = np.ones(self.ns, bool)
        for k in (0, 1): far &= np.linalg.norm((x - self.eyec[k] - [0, 0, .0085]) * [1, 1, .6], axis=1) > 0.050
        w[far] = 0.6
        nose = np.linalg.norm((x - self.p(30) - [0, -.002, -.006]) / [.020, .020, .022], axis=1) < 1; w[nose] = 0.6; want[nose] = 0
        M = (diags(w) + 0.6 * (self.L.T @ self.L)).tocsc(); d = splu(M).solve(want * w[:, None])
        # Sideways and up the skin slides; its depth is the face's there (not at the lids).
        before = self.q.copy(); self.q = self.q + d
        lid = np.zeros(self.ns)
        for k in (0, 1): lid = np.maximum(lid, 1 - ease(.0185, .030, np.linalg.norm((x - self.eyec[k] - [0, 0, .0085]) * [.92, 1.45, .7], axis=1)))
        front = (vertex_normals(before, self.T.skin, self.ns)[:, 2] > .15) & (x[:, 2] > 0)
        tree = cKDTree(before[front][:, :2]); dd, i = tree.query(self.q[:, :2], 6); ww = 1 / (dd + 4e-4); z = (before[front][i, 2] * ww).sum(1) / ww.sum(1)
        nosed = ease(.8, 1.5, np.linalg.norm((x - self.p(30) - [0, .006, -.010]) / [.017, .022, .024], axis=1)); can = front * nosed * (1 - lid) * ease(.15, .5, vertex_normals(before, self.T.skin, self.ns)[:, 2]); fix = can * np.clip(z - self.q[:, 2], -.01, .01)
        self.q[:, 2] += smooth(fix, self.A, 25)
        self.eyescale = scale
        for k, sg in ((0, 1), (1, -1)): self.eyeshift[k] = self.eyeshift[k] + [sg * out, up, 0]

    def finish(self):
        """All of the template's vertices: the skin as sculpted, the eyes, the mouth's inside and the rest carried along."""
        T = self.T; out = T.mean.copy(); out[:self.ns] = self.q; move = self.q - self.m
        tree = cKDTree(self.m)
        rest = np.arange(self.ns, T.n); d, i = tree.query(T.mean[rest], 24); w = np.exp(-(d / (d[:, :1] + .004)) ** 2); w /= w.sum(1, keepdims=True)
        out[rest] += (move[i] * w[..., None]).sum(1)
        # teeth and gums: whole, with the lips
        lips = [self.lm[k] for k in (48, 51, 54, 57, 62, 66)]; a = self.m[lips]; b = self.q[lips]
        sx = (b[2, 0] - b[0, 0]) / (a[2, 0] - a[0, 0]); by = b[[4, 5]].mean(0) - a[[4, 5]].mean(0); c = a[[4, 5]].mean(0)
        for r in (T.gums, T.teeth):
            v = np.unique(r); out[v] = (T.mean[v] - c) * [sx, 1.0, 1.0] + c + by
        for k in (0, 1):
            v = np.unique(T.eyes[k]); piv = self.eyec[k] + [0, 0, .0085]; out[v] = (T.mean[v] - piv) * self.eyescale + piv + self.eyeshift[k]
        return out


def hero(T, person, likeness=0.9):
    S = Sculpt(T, person, likeness); p = S.p; mm = 1e-3
    S.eyes(1.30, tall=1.10, out=.6 * mm, up=-.3 * mm, tilt=.05)
    # Brow bone: a strong shelf over the eyes, the forehead leaning back above it.
    brow = [p(22) + [2 * mm, -1 * mm, 0], p(23), p(24), p(25), p(26) + [2 * mm, -2 * mm, 0]]
    S.ridge(brow, 8.5 * mm, 2.2 * mm)
    S.ridge([p(22) * [0, 1, 1] + [0, 2 * mm, 0], p(22) * [0, 1, 1] + [0, -3 * mm, 0]], 9 * mm, 1.2 * mm)
    # Nose: a straight bridge with clear sides, a firm tip, simple wings.
    S.ridge([p(27) + [0, 2 * mm, 0], p(28), p(29), p(30) + [0, 4 * mm, 0]], 5.5 * mm, 1.0 * mm)
    S.ridge([p(27) + [8.5 * mm, 0, -5 * mm], p(28) + [9.5 * mm, 0, -8 * mm], p(29) + [11 * mm, 0, -11 * mm]], 5 * mm, -1.0 * mm)
    S.grab(p(30) + [0, 0, -3 * mm], 14 * mm, [0, -1.6 * mm, 1.0 * mm], .3)
    S.grab(p(30) + [5 * mm, 0, -3 * mm], 10 * mm, [1.4 * mm, 0, 0], .3)
    S.relax(p(30) + [11 * mm, -6 * mm, -12 * mm], 9 * mm, 4, .4)
    # Cheekbones out and up, the cheek below them flat.
    S.ridge([p(45) + [2 * mm, -17 * mm, 4 * mm], p(45) + [13 * mm, -16 * mm, -8 * mm], p(45) + [23 * mm, -12 * mm, -30 * mm]], 11 * mm, 3.0 * mm)
    S.ridge([p(54) + [14 * mm, 14 * mm, -6 * mm], p(54) + [24 * mm, 4 * mm, -22 * mm], p(54) + [32 * mm, -2 * mm, -38 * mm]], 15 * mm, -1.5 * mm)
    # Jaw: a corner and an edge; the chin broad and forward.
    jaw = [p(8) + [12 * mm, 2 * mm, -4 * mm], p(10), p(11), p(12), p(13)]
    S.grab(p(12) + [0, 4 * mm, 0], 30 * mm, [.6 * mm, -1.2 * mm, 0], .2)
    S.ridge(jaw, 7 * mm, 1.5 * mm)
    S.grab(p(8) + [0, 3 * mm, 0], [27 * mm, 20 * mm, 24 * mm], [0, -1.5 * mm, 2.6 * mm], .25)
    S.grab(p(8) + [13 * mm, 4 * mm, -2 * mm], 14 * mm, [1.8 * mm, 0, 1.2 * mm], .2)
    # Mouth: lips with an edge, a shade under the lower one.
    S.grab(p(54), 13 * mm, [1.2 * mm, 0, 0], .2)
    S.ridge([p(48), p(49), p(50), p(51), p(52), p(53), p(54)], 2.4 * mm, .5 * mm)
    S.grab((p(51) + p(62)) / 2, [19 * mm, 5 * mm, 12 * mm], [0, .5 * mm, .9 * mm], .2)
    S.ridge([p(57) + [-11 * mm, -6 * mm, 0], p(57) + [0, -7 * mm, 0], p(57) + [11 * mm, -6 * mm, 0]], 4 * mm, -1.0 * mm)
    S.grab((p(57) + p(66)) / 2, [20 * mm, 7 * mm, 14 * mm], [0, -.9 * mm, 1.5 * mm], .2)
    # Neck: a fighter's.
    nk = ease(-.085, -.125, S.m[:, 1]) * ease(-.215, -.165, S.m[:, 1]); ax = np.array([0, 0, -.018]); S.q += (S.m - ax) * [1, 0, 1] * (nk * .12)[:, None]
    for c, r in (([54 * mm, 50 * mm, 72 * mm], [17 * mm, 19 * mm, 26 * mm]), ([14 * mm, 22 * mm, 100 * mm], [9 * mm, 14 * mm, 14 * mm]), ([48 * mm, 62 * mm, 85 * mm], [26 * mm, 14 * mm, 26 * mm])): S.relax(np.array(c), r, 10)
    # The upper lid: a clear fold over the eye. (After the eyes: on the surface as it is now.)
    S.q = smooth(S.q, S.A, 2, ease(.5, 1, np.abs(S.q - S.m).sum(1) / .004) * .5)
    return S


def skin_mesh(T):
    sel = ((T.tris >= 0) & (T.tris <= 11247)).all(1); tr = T.tris[sel]; uv = T.corners[sel]
    sub = Subdivided(tr, 11248, uv, T.uv); face = (tr <= 9408).all(1); sub.face = np.tile(face, 4); return sub


if __name__ == "__main__":
    T = Template(); P = T.person(ROOT / "out/mac_app/avatars/IMG_1183_own_teeth/avatar"); px = []
    sub = skin_mesh(T)
    for q in (hero(T, P).finish(),):
        s = Scene("t"); s.add("skin", "hero_skin", sub.S @ q[:11248], sub.tris, tex=(.72, .70, .68), roughness=.5, rim=.4)
        s.add("in", "hero_skin", q, T.mouth, tex=(.4, .2, .2), roughness=.5, rim=.0)
        for e in (0, 1): s.add(f"e{e}", "hero_eye", q, T.eyes[e], tex=(.95, .95, .95), spot=(1, 1, 1))
        px += list(s.draw([(0, 1.2, .005), (35, 1.2, .005), (90, 1.2, .005), (-20, .75, .0, -12), (0, .55, .02), (45, .55, .02)], (760, 760), "clay"))
    save(px, "head.jpg", 3)
