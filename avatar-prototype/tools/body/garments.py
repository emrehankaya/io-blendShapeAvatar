"""Step 3 of the body: jeans and a T-shirt, cut round the body and let fall on it by cloth.cpp (README, "Beden").

    Blender -b --factory-startup --disable-autoexec -P tools/body/garments.py -- jeans|shirt [pose ...]

A garment is cut from the suit round the body and loosened: the T-shirt falls straight from the chest and the shoulder blades,
the legs of the jeans are tubes. That is its pattern: the lengths the cloth keeps. It is then dressed on the person, who goes
from the pose at bind to standing at ease, and falls. Writes out/body_blend/<garment>.npz: the fallen cloth taken back to the
bind pose, its weights, the pattern. With names of poses (poses.py): <garment>_<pose>.npz, how it lies in those."""
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import *  # noqa: E402,F403
from rig import Rig, turn  # noqa: E402

GROUND_UNDER_FOOT = 0.021                       # the shoes' soles


def finer(points, faces, weights, levels):
    """Subdivided (Catmull-Clark), the bones' weights carried along."""
    ob = mesh_object("t", points, faces)
    keep = np.nonzero(weights.max(0) > 1e-6)[0]
    for b in keep:
        a = ob.data.attributes.new(f"w{b}", "FLOAT", "POINT")
        a.data.foreach_set("value", weights[:, b].astype(np.float32))
    m = ob.modifiers.new("s", "SUBSURF")
    m.levels = m.render_levels = levels
    m.boundary_smooth = "ALL"
    e = ob.evaluated_get(bpy.context.evaluated_depsgraph_get())
    me = bpy.data.meshes.new_from_object(e)
    P = np.empty(len(me.vertices) * 3)
    me.vertices.foreach_get("co", P)
    F = np.empty(len(me.loops), int)
    me.loops.foreach_get("vertex_index", F)
    W = np.zeros((len(me.vertices), weights.shape[1]))
    for b in keep:
        v = np.empty(len(me.vertices), np.float32)
        me.attributes[f"w{b}"].data.foreach_get("value", v)
        W[:, b] = v
    bpy.data.objects.remove(ob)
    return P.reshape(-1, 3), F.reshape(-1, 4), W / np.maximum(W.sum(1, keepdims=True), 1e-9)


def edges_of(faces):
    e = np.concatenate([faces[:, [i, (i + 1) % 4]] for i in range(4)])
    e.sort(1)
    e, times = np.unique(e, axis=0, return_counts=True)
    return e, times


def smooth(values, e, rounds, share=0.5, hold=None):
    v = np.array(values, float)
    n = np.zeros(len(v))
    np.add.at(n, e[:, 0], 1); np.add.at(n, e[:, 1], 1)
    for _ in range(rounds):
        s = np.zeros_like(v)
        np.add.at(s, e[:, 0], v[e[:, 1]]); np.add.at(s, e[:, 1], v[e[:, 0]])
        new = v * (1 - share) + share * s / n.reshape(-1, *[1] * (v.ndim - 1))
        if hold is not None:
            new[hold] = v[hold]
        v = new
    return v


def normals(P, F):
    a, b, c, d = (P[F[:, i]] for i in range(4))
    n = np.cross(c - a, d - b)
    out = np.zeros_like(P)
    for i in range(4):
        np.add.at(out, F[:, i], n)
    return unit(out)


def cut(P, F, W, keep_side):
    """Cuts a mesh along where a function of the points is 0, keeping where it is positive. The edge's ring is laid on the cut."""
    f = keep_side(P)
    F = F[(f[F] > 0).any(1)]
    e, _ = edges_of(F)
    P, W = P.copy(), W.copy()
    # Every vertex just outside goes along its edges to the cut.
    for v in np.unique(F[f[F] <= 0]):
        mates = np.concatenate([e[e[:, 0] == v, 1], e[e[:, 1] == v, 0]])
        inside = mates[f[mates] > 0]
        if len(inside):
            m = inside[np.argmax(f[inside])]
            t = f[m] / (f[m] - f[v])
            P[v], W[v] = P[m] + (P[v] - P[m]) * t, W[m] + (W[v] - W[m]) * t
    # (a face hanging on by a corner alone is left out)
    F = F[(f[F] > 0).sum(1) >= 1]
    used = np.unique(F)
    number = np.full(len(P), -1); number[used] = np.arange(len(used))
    return P[used], number[F], W[used]


def tree(P, F):
    from mathutils.bvhtree import BVHTree
    return BVHTree.FromPolygons([tuple(p) for p in P], [tuple(int(i) for i in f) for f in F])


def keep_off(P, bvh, least):
    """Moves points out until they are `least` off the body (least: one or one a point)."""
    from mathutils import Vector
    least = np.broadcast_to(least, len(P))
    out = P.copy()
    for i, p in enumerate(P):
        q, n, _, _ = bvh.find_nearest(Vector(p))
        gap = (Vector(p) - q).dot(n)
        if gap < least[i]:
            out[i] = np.array(q) + np.array(n) * least[i]
    return out


def jeans(rig, S, FS, W, bvh):
    a = rig.at
    P, F, W = cut(S, FS, W, lambda p: -0.585 - 0.14 * np.clip(-p[:, 1] + 0.02, 0, 1) * 0.6 - p[:, 2])       # the waist, lower in front
    low = {}
    for s in "LR":
        axis = unit(a[f"{s}Foot"] - a[f"{s}Calf"])
        side = 1 if s == "L" else -1
        end = a[f"{s}Foot"] - axis * 0.022
        P, F, W = cut(P, F, W, lambda p: np.where(p[:, 0] * side > 0.02, -((p - end) @ axis), 1))
    e, _ = edges_of(F)
    N = normals(P, F)
    P = P + N * 0.006
    P = smooth(P, e, 12)
    P = keep_off(P, bvh, 0.006)
    P = smooth(P, e, 6)
    # The legs: tubes, a slim straight cut. Along each leg's own line from the crotch down.
    crotch = -0.735
    for s in "LR":
        side = 1 if s == "L" else -1
        mine = (P[:, 0] * side > 0) & (P[:, 2] < crotch + 0.02)
        line = np.array([a[f"{s}Thigh"], a[f"{s}Calf"], a[f"{s}Foot"]])
        z = P[mine, 2]
        c = np.stack([np.interp(-z, -line[:, 2], line[:, i]) for i in (0, 1)], 1)
        # (the flesh lies outside and behind the bones' line: the tube's middle is the body's)
        for _ in range(1):
            bins = np.linspace(z.min(), z.max(), 26)
            k = np.clip(np.digitize(z, bins) - 1, 0, 24)
            mid = np.array([(P[mine][k == i, :2].min(0) + P[mine][k == i, :2].max(0)) / 2 if (k == i).any() else [np.nan] * 2 for i in range(25)])
            ok = ~np.isnan(mid[:, 0])
            at = (bins[1:] + bins[:-1]) / 2
            mid = np.stack([np.interp(at, at[ok], mid[ok, i]) for i in (0, 1)], 1)
            mid = np.stack([np.convolve(np.pad(mid[:, i], 2, "edge"), np.ones(5) / 5, "valid") for i in (0, 1)], 1)
            c = np.stack([np.interp(z, at, mid[:, i]) for i in (0, 1)], 1)
        d = P[mine, :2] - c
        r = np.linalg.norm(d, axis=1)
        knee, hem = a[f"{s}Calf"][2], a[f"{s}Foot"][2]
        want = np.interp(-z, [-crotch, -(crotch + knee) / 2, -knee, -(knee - 0.16), -hem], [0.0, 0.076, 0.0735, 0.0725, 0.0665])
        blend = np.clip((crotch + 0.02 - z) / 0.12, 0, 1)
        grown = np.maximum(r + 0.007 * blend, want)
        P[mine, :2] = c + d / r[:, None] * (r + (grown - r) * blend)[:, None]
    P = smooth(P, e, 4)
    P = keep_off(P, bvh, 0.005)
    return P, F, W


def lengthened(P, F, W, at, to, step, middle):
    """The open edge at a height, all round the trunk, drawn down to another height."""
    directed = np.concatenate([F[:, [i, (i + 1) % 4]] for i in range(4)])
    e, times = edges_of(F)
    open_ = {tuple(x) for x in e[times == 1]}
    ring = {a: b for a, b in directed if (min(a, b), max(a, b)) in open_ and P[a, 2] < at + 0.05}
    start = next(iter(ring)); loop = [start]
    while ring[loop[-1]] != start:
        loop.append(ring[loop[-1]])
    loop = np.array(loop)
    # The edge itself laid level and evened out.
    q = P[loop].copy()
    q[:, 2] = at
    d = q[:, :2] - middle
    q[:, :2] = middle + d
    P = P.copy(); P[loop] = q
    rows = int(round((at - to) / step))
    news, faces, last = [], [], loop
    for r in range(1, rows + 1):
        now = len(P) + (r - 1) * len(loop) + np.arange(len(loop))
        news.append(np.concatenate([q[:, :2], np.full((len(q), 1), at + (to - at) * r / rows)], 1))
        faces.append(np.stack([np.roll(last, -1), last, now, np.roll(now, -1)], 1))
        last = now
    return np.concatenate([P] + news), np.concatenate([F] + faces), np.concatenate([W] + [W[loop]] * rows)


def shirt(rig, S, FS, W, bvh):
    a = rig.at
    P, F, W = cut(S, FS, W, lambda p: p[:, 2] + 0.56)
    P, F, W = cut(P, F, W, lambda p: -(p[:, 2] + 0.118 - 0.50 * (p[:, 1] - 0.03)) if True else 0)       # the neck: lower in front
    for s in "LR":
        side = 1 if s == "L" else -1
        axis = unit(a[f"{s}Forearm"] - a[f"{s}UpperArm"])
        end = a[f"{s}UpperArm"] + axis * 0.185
        on = W[:, [rig.names.index(f"{s}{b}") for b in ("UpperArm", "UpperArmLow", "Forearm", "ForearmLow", "Hand")]].sum(1) > 0.4
        P, F, W = cut(P, F, W, lambda p: np.where(on, -((p - end) @ axis), 1))
    e, _ = edges_of(F)
    P = P + normals(P, F) * 0.006
    P = smooth(P, e, 14)
    P = keep_off(P, bvh, 0.006)
    P = smooth(P, e, 6)
    # The trunk falls straight from its widest places: at every angle about the middle no narrower than what is over it.
    names = rig.names
    arm = W[:, [names.index(f"{s}{b}") for s in "LR" for b in ("UpperArm", "UpperArmLow")]].sum(1)
    trunk = np.clip(1 - arm * 1.6, 0, 1)
    pit = -0.315
    middle = np.array([0, 0.055])
    d = P[:, :2] - middle
    angle, r = np.arctan2(d[:, 1], d[:, 0]), np.linalg.norm(d, axis=1)
    cells = 72
    k = (np.floor((angle + np.pi) / (2 * np.pi) * cells).astype(int)) % cells
    top = np.zeros(cells)
    near = (P[:, 2] < pit + 0.02) & (P[:, 2] > pit - 0.07) & (trunk > 0.5)
    np.maximum.at(top, k[near], r[near])
    top = np.where(top == 0, np.nan, top)
    i = np.arange(cells); ok = ~np.isnan(top)
    top = np.interp(i, i[ok], top[ok])
    for _ in range(4):
        top = (np.roll(top, 1) + 2 * top + np.roll(top, -1)) / 4
    f = (angle + np.pi) / (2 * np.pi) * cells - 0.5
    i0 = np.floor(f).astype(int)
    want = top[i0 % cells] * (1 - (f - i0)) + top[(i0 + 1) % cells] * (f - i0)
    below = np.clip((pit - P[:, 2]) / 0.05, 0, 1) * trunk
    want = np.maximum(want * 1.025, r + 0.008)
    P[:, :2] = middle + d / r[:, None] * (r + (want - r) * below)[:, None]
    # From the hips down to the hem it hangs straight: rows added under the cut.
    P, F, W = lengthened(P, F, W, -0.56, -0.712, 0.0068, middle)
    e, _ = edges_of(F)
    # The sleeves: tubes round the upper arm, wider than it.
    for s in "LR":
        axis = unit(a[f"{s}Forearm"] - a[f"{s}UpperArm"])
        start = a[f"{s}UpperArm"]
        t = (P - start) @ axis
        w = W[:, [names.index(f"{s}UpperArm"), names.index(f"{s}UpperArmLow")]].sum(1)
        q = P - start - t[:, None] * axis
        rr = np.linalg.norm(q, axis=1)
        g = np.clip((t - 0.05) / 0.07, 0, 1) * (w > 0.5)
        P += q / np.maximum(rr, 1e-6)[:, None] * ((np.maximum(rr + 0.007, 0.0635) - rr) * g)[:, None]
    P = smooth(P, e, 5)
    P = keep_off(P, bvh, 0.005)
    return P, F, W


CLOTH = {   # give of the weave, of its slant, of a fold (m/N, as in XPBD); friction; how much longer than the pattern as cut
    "jeans": dict(stretch=1e-9, shear=2e-7, bend=2e-5, rub=0.45, damp=2.0, thick=0.0045, gap=0.0035, longer=1.035, fall=50),
    "shirt": dict(stretch=1e-8, shear=3e-6, bend=1e-3, rub=0.35, damp=1.5, thick=0.0040, gap=0.0035, longer=1.015, fall=60),
}


def slerp(R, t):
    from mathutils import Matrix, Quaternion
    q = Matrix(R.tolist()).to_quaternion()
    return np.array(Quaternion().slerp(q, t).to_matrix())


def shoe_points(rig):
    """Both shoes on the feet, at bind: points and faces."""
    d = np.load(BLEND / "shoes.npz")
    b = np.load(BLEND / "base.npz")
    out = []
    for s, side in (("L", 1), ("R", -1)):
        foot = b["W"][:, [rig.names.index(f"{s}Foot"), rig.names.index(f"{s}Toe0")]].sum(1) > 0.6
        foot = np.intersect1d(np.nonzero(foot)[0], np.unique(b["skin"]))
        q = b["V"][foot]
        q = q[q[:, 2] < q[:, 2].min() + 0.05]
        # The foot's length lies along its own long direction.
        flat = q[:, :2] - q[:, :2].mean(0)
        way = np.linalg.svd(flat, full_matrices=False)[2][0]
        way = way if way[1] < 0 else -way
        t = flat @ way
        across = np.array([-way[1], way[0]])                                  # towards the person's left
        c = flat @ across
        heel = q[:, :2].mean(0) + way * t.min() + across * ((c.min() + c.max()) / 2)
        low = q[:, 2].min() - GROUND_UNDER_FOOT
        p = d["P"].copy()
        spare = d["length"] - (t.max() - t.min())
        p[:, 1] -= 0.45 * spare
        x = p[:, 0] * side
        P = np.concatenate([heel + p[:, 1:2] * way + x[:, None] * across, (p[:, 2] + low)[:, None]], 1)
        out.append((P, d["F"] if side > 0 else d["F"][:, ::-1], way, heel, low))
    return out


def library():
    """cloth.cpp, built when it has changed."""
    import ctypes
    import subprocess
    source, built = Path(__file__).with_name("cloth.cpp"), BLEND / "cloth.dylib"
    if not built.exists() or built.stat().st_mtime < source.stat().st_mtime:
        subprocess.run(["clang++", "-std=c++17", "-O3", "-shared", "-fPIC", "-o", str(built), str(source)], check=True)
    return ctypes.CDLL(str(built))


def fall(kind, rig, start, pattern, F, W, poses, colliders, held, folds=None):
    """start: the cloth at the first pose; pattern: its own lengths; poses: turns from bind, one after the other, the last one
    kept while it falls; colliders: [(points at bind, faces, weights)]; folds: what the last collider is moved by at the last
    pose, from nothing at the first. Gives the cloth's places at the end."""
    import ctypes
    c = CLOTH[kind]
    t = time.time()
    Ms = [rig.place(own) for own in poses]
    body, T, count = [], [], 0
    for k, (p, f, w) in enumerate(colliders):
        extra = folds if folds is not None and k == len(colliders) - 1 else np.zeros_like(p)
        body.append(np.stack([rig.skin(p + extra * i / max(len(Ms) - 1, 1), w, M) for i, M in enumerate(Ms)]))
        T += [f[:, [0, 1, 2]] + count, f[:, [0, 2, 3]] + count]
        count += len(p)
    body = np.ascontiguousarray(np.concatenate(body, 1), np.float64)
    T = np.concatenate(T)
    T = np.ascontiguousarray(T[(T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 0] != T[:, 2])], np.int32)
    pins = np.ascontiguousarray(np.stack([rig.skin(start, W, M) for M in Ms]), np.float64)
    X, R, Q, H = pins[0].copy(), np.ascontiguousarray(pattern, np.float64), np.ascontiguousarray(F, np.int32), np.ascontiguousarray(held, np.float64)
    keep = np.array([c["stretch"], c["shear"], c["bend"], c["gap"], c["thick"], c["rub"], c["damp"], 20.0, 6.0])
    d = lambda a: a.ctypes.data_as(ctypes.POINTER(ctypes.c_double))
    i = lambda a: a.ctypes.data_as(ctypes.POINTER(ctypes.c_int))
    moving = 40
    library().fall(len(X), d(X), d(R), len(Q), i(Q), d(H), len(Ms), d(pins), count, d(body), len(T), i(T), moving, moving + int(c["fall"]), d(keep))
    e, _ = edges_of(F)
    long = np.linalg.norm(X[e[:, 0]] - X[e[:, 1]], axis=1) / np.linalg.norm(R[e[:, 0]] - R[e[:, 1]], axis=1)
    print("CLOTH: %s, %d vertices in %.0f s; edges at %.3f of the pattern (%.2f to %.2f)" % (kind, len(X), time.time() - t, np.median(long), np.percentile(long, 1), np.percentile(long, 99)))
    return X


def under(rig, with_jeans):
    """What the cloth lies on: the body, the shoes, for the shirt also the jeans."""
    d = np.load(BLEND / "base.npz")
    S, FS, WS = finer(*tidy(d["V"], d["suit"], d["W"]), 1)
    # The forearms and hands are left out: a sleeve or a hem does not lie on them.
    fore = WS[:, [i for i, n in enumerate(rig.names) if n[1:].startswith(("Forearm", "Hand", "Palm", "Finger"))]].sum(1)
    FS = FS[(fore[FS] < 0.5).any(1)]
    out = [(S, FS, WS)]
    if with_jeans:
        j = np.load(BLEND / "jeans.npz")
        out.append((j["P"], j["F"], j["W"]))
    else:
        for (P, F, *_), s in zip(shoe_points(rig), "LR"):
            w = np.zeros((len(P), len(rig.names))); w[:, rig.names.index(f"{s}Foot")] = 1
            soft = np.isin(np.load(BLEND / "shoes.npz")["K"], [0, 1, 3])            # (the hem would catch on the laces)
            out.append((P, F[soft], w))
    return out


def tidy(V, F, W):
    used = np.unique(F)
    number = np.full(len(V), -1); number[used] = np.arange(len(used))
    return V[used], number[F], W[used]


def main():
    kind, *others = arguments()
    import os
    TRY = os.environ.get("TRY", "")                                             # (e.g. _bending10_longer1.02: a trial, kept beside)
    levels = 1 if "coarse" in others else 2                                     # (a quick try)
    dry = "dry" in others                                                       # (the cut alone)
    others = [o for o in others if o not in ("coarse", "dry")]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    rig = Rig()
    d = np.load(BLEND / "base.npz")
    body = under(rig, kind == "shirt")
    import re
    for key, value in re.findall(r"([a-z]+)([0-9.]+(?:e-?[0-9]+)?)", TRY): CLOTH[kind][key] = float(value)
    if not others:
        S, FS, WS = tidy(d["V"], d["suit"], d["W"])
        fine = finer(S, FS, WS, levels)
        bvh = tree(*body[0][:2])
        P, F, W = (jeans if kind == "jeans" else shirt)(rig, *fine, bvh)
        e, _ = edges_of(F)
        W = smooth(W, e, 10 if kind == "jeans" else 14)
        W /= W.sum(1, keepdims=True)
        if kind == "shirt":                                                     # round the neck it goes with the chest, as the head's own shoulders do
            e_, times = edges_of(F)
            rim = np.unique(e_[times == 1])
            rim = rim[(np.abs(P[rim, 0]) < 0.12) & (P[rim, 2] > -0.25)]
            far = np.min(np.linalg.norm(P[:, None] - P[rim][None], axis=2), 1)
            t = np.clip((far - 0.015) / 0.075, 0, 1)
            t = (t * t * (3 - 2 * t))[:, None]
            chest = np.zeros_like(W); chest[:, rig.names.index("Spine2")] = 1
            W = W * t + chest * (1 - t)
        if kind == "shirt":                                                     # over the jeans, not through them
            P = keep_off(P, tree(*body[1][:2]), np.where(P[:, 2] < -0.56, 0.006, -1))
        # The pattern is longer than it was cut: what is too much folds.
        longer = CLOTH[kind]["longer"]
        pattern = P.copy()
        if kind == "jeans":
            pattern[:, 2] = np.where(P[:, 2] < -0.8, -0.8 + (P[:, 2] + 0.8) * longer, P[:, 2])
            held = np.clip((P[:, 2] + 0.640) / 0.012, 0, 1)
        else:
            pattern[:, 2] = np.where(P[:, 2] < -0.32, -0.32 + (P[:, 2] + 0.32) * longer, P[:, 2])
            e, times = edges_of(F)
            rim = np.unique(e[times == 1])
            rim = rim[(np.abs(P[rim, 0]) < 0.12) & (P[rim, 2] > -0.25)]
            far = np.min(np.linalg.norm(P[:, None] - P[rim][None], axis=2), 1)
            held = np.clip((0.022 - far) / 0.010, 0, 1)
        if dry:
            np.savez(BLEND / f"{kind}.npz", P=P, F=F, W=W, pattern=pattern, cut=P, held=held, standing=P)
            a, b, c, d_ = (P[F[:, i]] for i in range(4))
            print("CLOTH: %d vertices, volume %.4f (its faces look %s), edges %.1f mm (%.1f to %.1f)" % (len(P), (np.cross(b - a, c - a) * a).sum() / 6, "out" if (np.cross(b - a, c - a) * a).sum() > 0 else "in",
                  *[f(np.linalg.norm(P[e[:, 0]] - P[e[:, 1]], axis=1)) * 1e3 for f in (np.median, lambda x: np.percentile(x, 2), lambda x: np.percentile(x, 98))]))
            return
        steps = [{n: slerp(r, i / 12) for n, r in rig.rest.items()} for i in range(13)]
        now = fall(kind, rig, P, pattern, F, W, steps, body, held)
        np.savez(BLEND / f"{kind}{TRY}.npz", P=rig.unskin(now, W, rig.place(rig.rest)), F=F, W=W, pattern=pattern, cut=P, held=held, standing=now)
        return
    # The folds of other poses, from the garment as it lies at rest: what the renderer adds to it there.
    from poses import SHAPES, posed
    M, stood = rig.place(rig.rest), rig.stood()                        # (jeans first: the shirt lies over their folds)
    g = np.load(BLEND / f"{kind}.npz")
    body = [(rig.skin(p, w, M), f, w) for p, f, w in body]
    for name in others:
        own = posed(stood, SHAPES[name][1])
        steps = [{n: slerp(r, i / 15) for n, r in own.items()} for i in range(16)]
        now = fall(kind, stood, g["standing"], g["pattern"], g["F"], g["W"], steps, body, g["held"],
                   np.load(BLEND / f"jeans_{name}.npz")["D"] if kind == "shirt" and "jeans" in SHAPES[name][2] else None)
        np.savez(BLEND / f"{kind}_{name}.npz", D=stood.unskin(now, g["W"], stood.place(own)) - g["standing"], posed=now)


if __name__ == "__main__":
    main()
