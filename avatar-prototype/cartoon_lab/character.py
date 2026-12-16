"""Builds the hero from a person's avatar and draws him. character.py [out name] [--shots front,three,side,close]"""
from head import *; from hair import *; from cloth import jacket, shirt


def occl(p, n, A):
    o = 0
    for k, w, d in ((14, .45, .0012), (70, .5, .0036)): o = o + np.clip(((smooth(p, A, k) - p) * n).sum(1) / d, 0, 1) * w
    return 1 - np.clip(o, 0, .9)


class Hero:
    def __init__(self, folder, look=None):
        T = self.T = Template(); P = T.person(folder); self.S = hero(T, P); q = self.q = self.S.finish(); sub = self.sub = skin_mesh(T)
        self.sp = sub.S @ q[:11248]; self.sm = sub.S @ T.mean[:11248]; self.N = vertex_normals(self.sp, sub.tris); self.A = laplace(sub.tris, sub.n)
        self.shapes()
        # He rests with his lips shut and his lids a little down: a calm, sure look.
        r = self.posed({"mouthClose": self.seal(), "eyeBlinkLeft": .13, "eyeBlinkRight": .13}); self.q = q = r; self.sp = sub.S @ q[:11248]; self.N = vertex_normals(self.sp, sub.tris)
        # The beard has a body: the skin under it stands out a little, in tufts; it is painted, not a mesh of its own.
        d = beard_amount(T, self.sm, self.N); tuft = noise(np.stack([self.sm[:, 0] + np.sign(self.sm[:, 0]) * (.09 - self.sm[:, 2]) * .9, self.sm[:, 1] * .22], 1), 260, 31) - .5; chin = blob(self.sm, T.mean[LM68[8]] + [0, .002, 0], [.026, .020, .030])
        self.body = ease(0, .007, d) * (.35e-3 + .65e-3 * chin) * (1 + 1.1 * tuft); self.sp = self.sp + self.N * self.body[:, None]; self.N = vertex_normals(self.sp, sub.tris)
        self.occ = occl(self.sp, self.N, self.A); self.tile = sub.cuv[:, :, 0].mean(1) > 1

    def shapes(self):
        """The template's blendshapes on this head: each move turned and stretched as the skin round it was (a best fit of the
        neighbourhood, clean head to hero)."""
        T = self.T; n = 11248; m, q = T.mean, self.q; _, nb = cKDTree(m[:n]).query(m[:n], 14); a = m[nb] - m[:n, None]; b = q[nb] - q[:n, None]; w = np.exp(-(np.linalg.norm(a, axis=2) / .006) ** 2)[..., None]
        ata = np.einsum("nki,nkj->nij", a * w, a) + np.eye(3) * 2e-7; atb = np.einsum("nki,nkj->nij", a * w, b) + np.eye(3) * 2e-7; J = np.linalg.solve(ata, atb)
        # The stretch varies slowly over the face: the sculpted edges are in the head's form, not in how it moves.
        J = smooth(J.reshape(n, 9), self.S.A, 60).reshape(n, 3, 3); self.delta = T.deltas.copy(); self.delta[:, :n] = np.einsum("bni,nij->bnj", T.deltas[:, :n], J); self.rest = q.copy()
        # The blink shuts these larger eyes: as much more of it as it takes for the lids' edges to meet.
        for k, side in ((0, "Left"), (1, "Right")):
            j = T.names.index("eyeBlink" + side); e = lid_edge(T, k); d = self.delta[j]; up = e[q[e, 1] > self.S.eyec[k][1]]; lo = e[q[e, 1] <= self.S.eyec[k][1]]; g = []
            for u in up:
                l = lo[np.argmin(np.abs(q[lo, 0] - q[u, 0]))]; gap = q[u, 1] - q[l, 1]; close = d[l, 1] - d[u, 1]
                if gap > .004 and close > 1e-5: g.append(gap / close)
            self.delta[j] = d * float(np.clip(np.percentile(g, 80) * 1.03 if g else 1, 1, 1.8))
        jaw = T.deltas[T.names.index("jawOpen")]; v = np.unique(T.teeth); low = np.linalg.norm(jaw[v], axis=1) > .004; self.up, self.low = v[~low], v[low]
        g = np.unique(T.gums); gl = np.linalg.norm(jaw[g], axis=1) > .004; self.gup, self.glow = g[~gl], g[gl]

    def posed(self, w):
        out = self.rest.copy()
        for k, v in w.items(): out += self.delta[self.T.names.index(k)] * v
        return out

    def seal(self):
        u, l = LM68[62], LM68[66]; gap = self.rest[u, 1] - self.rest[l, 1]; c = self.delta[self.T.names.index("mouthClose")]; per = c[u, 1] - c[l, 1]; return float(np.clip((gap + .0004) / -per, 0, .5)) if per < -1e-6 else 0.0

    GAZE = {"Out": (0, 30), "In": (0, -30), "Up": (1, 25), "Down": (1, -30)}

    def pose(self, w, lids=True):
        """The face in a pose: all the template's vertices, the refined skin and its normals, the eyeballs turned. lids=False:
        without what is worked out live from the pose (lids kept off the ball, the beard's body): the part that adds up."""
        T, S, sub = self.T, self.S, self.sub; full = dict(w); full["mouthClose"] = full.get("mouthClose", 0) + self.seal()
        for k in ("eyeBlinkLeft", "eyeBlinkRight"): full[k] = .13 + .87 * full.get(k, 0)
        q = self.posed(full); ball = []
        for k, side in ((0, "Left"), (1, "Right")):
            v = np.unique(T.eyes[k]); piv = S.eyec[k] + [0, 0, .0085]; c = (S.eyec[k] - piv) * S.eyescale + piv + S.eyeshift[k]; turn = [0.0, 0.0]; open_ = 1 - ease(.35, .85, full["eyeBlink" + side])
            for nm, (ax, deg) in self.GAZE.items(): turn[ax] += deg * w.get("eyeLook" + nm + side, 0) * open_
            y, x = np.radians(turn[0] * (1 if k == 0 else -1)), np.radians(-turn[1]); R = np.array([[np.cos(y), 0, np.sin(y)], [0, 1, 0], [-np.sin(y), 0, np.cos(y)]]) @ np.array([[1, 0, 0], [0, np.cos(x), -np.sin(x)], [0, np.sin(x), np.cos(x)]])
            q[v] = (self.rest[v] - c) @ R.T + c; ball.append((c, q[v]))
        j = w.get("jawOpen", 0); q[self.up, 1] -= .0042 * j; q[self.gup, 1] -= .0042 * j; q[self.low, 1] += .0040 * j; q[self.glow, 1] += .0015 * j       # with the mouth open the front teeth show past the lips
        p = sub.S @ q[:11248]
        if not lids: return q, p, None
        for c, e in ball:                                     # the lids lie on the ball, never in it
            d = p - c; r = np.linalg.norm(d, axis=1); near = np.nonzero((r < .030) & (d[:, 2] > 0))[0]; er = np.linalg.norm(e - c, axis=1); _, i = cKDTree((e - c) / er[:, None]).query(d[near] / r[near, None], 4); need = er[i].mean(1) + .00045
            push = np.maximum(need - r[near], 0) * ease(.1, .3, d[near, 2] / r[near]); p[near] += d[near] / r[near, None] * push[:, None]
        n = vertex_normals(p, sub.tris)
        if hasattr(self, "body"): p = p + n * self.body[:, None]; n = vertex_normals(p, sub.tris)
        return q, p, n

    @staticmethod
    def turned(p, n, yaw, pitch, roll):
        """Points and normals with the head turned on the neck (degrees); the neck twists along its height, the body stays."""
        s = ease(-.125, -.070, p[:, 1]) * .65 + ease(-.150, -.115, p[:, 1]) * .35; c = np.array([0, -.085, -.012]); o = np.array(p, float); m = np.array(n, float)
        from scipy.spatial.transform import Rotation as R
        r = R.from_rotvec(R.from_euler("yxz", [yaw, pitch, -roll], degrees=True).as_rotvec()[None] * s[:, None]); return r.apply(o - c) + c, r.apply(m)

    def scene(self, name="hero", parts=("hair", "brows", "lash", "cloth"), poses=({},), heads=None):
        """The character in each of the poses (dicts of blendshape weights); one pose: a still."""
        T, S, sub, sm = self.T, self.S, self.sub, self.sm; F = [self.pose(w) for w in poses]; q, sp, N = self.pose({}); s = Scene(name); occ = self.occ.copy(); H = Head(sp, N)
        Q = np.stack([f[0] for f in F]); P = np.stack([f[1] for f in F]); NN = np.stack([f[2] for f in F]); made = {}; self.sources = {}; self.ties = {}
        if "hair" in parts: made["hair"] = haircut(H); made["side"] = side_body(T, sub, sm, sp, N); occ *= crowd(sp, N, made["hair"][0][::2], reach=.014, at=.55)
        for nm, sel, size in (("face", ~self.tile, 2048), ("back", self.tile, 1024)):
            mid = sp[sub.tris].mean(1); r = np.hypot(mid[:, 0], mid[:, 2] + .016); sel = sel & ~(("cloth" in parts) & ((mid[:, 1] < -.150) | ((r > .083) & (mid[:, 1] < -.120))))    # under the jacket
            src, tr, uv = unweld(sub.tris[sel], sub.cuv[sel] - [1 if nm == "back" else 0, 0]); self.sources[nm] = src; can = Canvas(uv, size); c, b = paint_skin(T, can, sm[src], N[src], occ[src]); p = can.at(sm[src]); shine = 1 - .85 * ease(-.001, .003, b)
            if "hair" in parts: c = paint_hair(p, c, None); shine = np.minimum(shine, 1 - ease(-.001, .003, hairline(p)))
            im = can.picture(c, shine); m = sm[src]
            s.add(nm, "hero_skin", P[:, src], tr, uv, im, normals=NN[:, src], color=np.stack([occ[src], ear_at(T, m) * .7, np.clip(.8 * blob(m, T.mean[LM68[57]] + [0, .003, 0], [.016, .004, .02]) + .25 * blob(m, T.mean[LM68[30]], [.008, .007, .02]), 0, 1)], 1), roughness=.48, rim=.45, cast=0)
        # What throws the skin's shadow lies a little under it: no jagged edge where the light just grazes the skin.
        mid = sp[sub.tris].mean(1); hid = mid[:, 1] > -.095
        s.add("caster", "hero_cloth", P - NN * .0022, sub.tris[hid], tex=(.3, .12, .1), normals=NN, roughness=1.0, metallic=0.0, receive=0, unseen=1)
        s.add("in", "hero_skin", Q, T.mouth, tex=(.30, .10, .09), roughness=.6, rim=.0); deep = ease(.030, .006, T.mean[LM68[62]][2] - T.mean[:, 2])[:, None] * [1, 0, 0]
        s.add("teeth", "hero_mouth", Q, T.teeth, tex=(.90, .85, .76), color=.12 + .88 * deep); s.add("gums", "hero_mouth", Q, T.gums, tex=(.58, .22, .21), color=.08 + .70 * deep)
        eye = paint_eye()
        for k in (0, 1):
            v = T.mean - S.eyec[k]; th = np.arccos(np.clip(v[:, 2] / np.linalg.norm(v, axis=1), -1, 1)); rho = np.clip(th / np.radians(62), 0, 1); a = np.arctan2(v[:, 1], v[:, 0]); uv = np.stack([.5 + .5 * rho * np.cos(a), .5 - .5 * rho * np.sin(a)], 1)
            top = ease(.0085, .0015, v[:, 1]); s.add(f"e{k}", "hero_eye", Q, T.eyes[k], uv, eye, color=np.stack([.18 + .82 * top, top * 0, top * 0], 1), spot=(1, 1, 1))
        def tied(v, nm): t = self.ties[nm] = Tied(v, sp, sub.tris, N); return np.stack([t.at(f[1], f[2]) for f in F])
        if "brows" in parts: v, i, uv, c, t = brows(T, q, sp, N, sub.tris); s.add("brows", "hero_hair", tied(v, "brows"), i, uv, strand_picture(HAIR * 1.1, seed=3, root=.95, tip=1.05, high=1.5, streaks=.7), color=c, tangent=t, sheen=.7, sheenTint=(.9, .75, .6))
        if "lash" in parts: v, i, uv, c, t = lashes(T, q, sp, N); s.add("lash", "hero_hair", tied(v, "lash"), i, uv, (.030, .018, .014), color=c, tangent=t, sheen=.25, sheenTint=(.8, .7, .6))
        for k in made: v, i, uv, c, t, tex = made[k]; s.add(k, "hero_hair", v, i, uv, tex, color=c, tangent=t, sheen=1.0 if k == "hair" else .55, sheenTint=(.95, .80, .66))
        if "cloth" in parts:
            v, i, uv, c, tex = shirt(sp, N, sm); s.add("shirt", "hero_cloth", v, i, uv, tex, color=c, roughness=.85, metallic=0.0)
            for nm, v, i, uv, c, tex, ro, me in jacket(): s.add(nm, "hero_cloth", v, i, uv, tex, color=c, roughness=ro, metallic=me)
        if heads is not None:                                 # every mesh but the jacket turns with the head
            for j, l in enumerate(s.lines):
                f = l.split(); nm, nv, k = f[1], int(f[3]), int(f[5])
                if nm in ("jacket", "collar", "zip", "shirt"): continue
                rd = lambda e: np.fromfile(s.dir / (nm + e), np.float32).reshape(k, nv, 3); p, n = rd(".pos"), rd(".nrm"); tan = s.dir / (nm + ".tan"); t = np.fromfile(tan, np.float32).reshape(nv, 3) if tan.exists() else None
                o = [self.turned(p[min(i, k - 1)], n[min(i, k - 1)], *heads[i]) for i in range(len(heads))]
                np.stack([a for a, _ in o]).astype(np.float32).tofile(s.dir / (nm + ".pos")); np.stack([b for _, b in o]).astype(np.float32).tofile(s.dir / (nm + ".nrm"))
                if t is not None: np.stack([self.turned(p[min(i, k - 1)], t, *heads[i])[1] for i in range(len(heads))]).astype(np.float32).tofile(tan)
                f[5] = str(len(heads)); s.lines[j] = " ".join(f)
        return s


VIEWS = {"front": (0, 1.45, .010), "three": (35, 1.45, .010), "side": (90, 1.45, .010), "left": (-38, 1.45, .010), "close": (14, .66, .035), "back": (160, 1.32, .030), "top": (25, 1.2, .05, 35)}
if __name__ == "__main__":
    a = sys.argv[1:]; name = a[0] if a else "hero.jpg"; v = a[1].split(",") if len(a) > 1 else ["front", "three", "side", "left", "close", "top"]
    h = Hero(ROOT / "out/mac_app/avatars/IMG_1183_own_teeth/avatar"); save(h.scene().draw([VIEWS[k] for k in v], (800, 900), "hero"), name, 3)
