"""Step 5 of the body: everything put together at rest, cut into the pieces the picture is made of (README, "Beden").

    Blender -b --factory-startup --disable-autoexec -P tools/body/mesh.py

Writes out/body_blend/mesh.npz for dress.py: the points at rest with their bones, what moves them in the other poses, the faces
with a coordinate in metres on their own piece of cloth or skin, and what the picture is drawn from (where a point was in the
cut, how far it is from a hem, on which side of a seam)."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import *  # noqa: E402,F403
from garments import edges_of, normals, shoe_points, smooth, tidy  # noqa: E402
from poses import SHAPES, controls, posed  # noqa: E402
from rig import Rig  # noqa: E402

MATERIALS = ["skin", "jersey", "denim", "sock", "upper", "tongue", "lace", "sole", "lining", "tread"]


def flattened(P, F):
    """One piece laid flat by Blender's unwrap, in metres, its own up (z) kept up: a coordinate for each corner."""
    ob = mesh_object("flat", P, F)
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    ob.data.uv_layers.new(name="uv")
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.unwrap(method="ANGLE_BASED", margin=0.0)
    bpy.ops.object.mode_set(mode="OBJECT")
    uv = np.empty(len(ob.data.loops) * 2)
    ob.data.uv_layers["uv"].data.foreach_get("uv", uv)
    bpy.data.objects.remove(ob)
    return in_metres(P, F, uv.reshape(-1, F.shape[1], 2))


def in_metres(P, F, uv):
    def area(q):
        d1, d2 = q[:, 2] - q[:, 0], q[:, 3] - q[:, 1]
        c = np.cross(d1, d2)
        return np.linalg.norm(c, axis=1) / 2 if q.shape[2] == 3 else c / 2
    flat = area(uv)
    if flat.sum() < 0:                                                  # mirrored: the outside is to be up
        uv = uv * [-1, 1]
        flat = -flat
    uv = uv * np.sqrt(area(P[F]).sum() / flat.sum())
    # Turned so that up is up.
    q, z = uv.reshape(-1, 2), P[F].reshape(-1, 3)[:, 2]
    g = np.linalg.lstsq(np.c_[q, np.ones(len(q))], z, rcond=None)[0][:2]
    g = unit(g)
    return uv @ np.array([[g[1], g[0]], [-g[0], g[1]]])


def islands(F, uv):
    """The pieces of a mesh whose picture's coordinates hang together."""
    number, corner = {}, np.empty(F.shape, int)
    for i in range(len(F)):
        for c in range(4):
            corner[i, c] = number.setdefault((F[i, c], round(uv[i, c, 0], 5), round(uv[i, c, 1], 5)), len(number))
    up = np.arange(len(number))
    for _ in range(200):
        low = up[corner].min(1)
        new = up.copy()
        for c in range(4):
            np.minimum.at(new, corner[:, c], low)
        if (new == up).all():
            break
        up = new
    return np.unique(up[corner[:, 0]], return_inverse=True)[1]


def with_hems(P, F, rows, depth):
    """The cloth's edges turned in: the faces within some rows of an edge once more, inside. Gives faces, and for every new
    point the point it was made from and how deep it lies under it."""
    e, times = edges_of(F)
    rim = np.unique(e[times == 1])
    near = np.zeros(len(P), bool)
    near[rim] = True
    for _ in range(rows):
        near[F[near[F].any(1)].ravel()] = True
    inner = F[near[F].all(1)]
    used = np.unique(inner)
    number = np.full(len(P), -1)
    number[used] = len(P) + np.arange(len(used))
    faces = [F, number[inner][:, ::-1]]
    open_ = {tuple(x) for x in e[times == 1]}
    directed = np.concatenate([F[:, [i, (i + 1) % 4]] for i in range(4)])
    edge = np.array([d for d in directed if (min(d), max(d)) in open_ and d[0] != d[1]])
    faces.append(np.stack([edge[:, 1], edge[:, 0], number[edge[:, 0]], number[edge[:, 1]]], 1))
    return np.concatenate(faces), np.concatenate([np.arange(len(P)), used]), np.concatenate([np.zeros(len(P)), np.full(len(used), depth)]), len(F)


def laid_out(Q, F, e):
    """A cloth in a pose without the folds that lie over themselves: as creases they would show their inside at the seams."""
    for _ in range(60):
        n = np.cross(Q[F[:, 2]] - Q[F[:, 0]], Q[F[:, 3]] - Q[F[:, 1]])
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
        broad = smooth(normals(Q, F), e, 14)
        broad = broad[F].mean(1)
        broad /= np.maximum(np.linalg.norm(broad, axis=1, keepdims=True), 1e-12)
        bad = np.zeros(len(Q))
        bad[np.unique(F[(n * broad).sum(1) < 0.30])] = 1
        if not bad.any():
            break
        much = np.clip(smooth(bad, e, 3) * 2.5, 0, 1)[:, None] * 0.7
        Q = Q + (smooth(Q, e, 1) - Q) * much
    return Q


def eased(rig, P, W, name, posed_, e, F):
    """How far a pose's cloth is from where the bones alone would take it, in the axes at rest. Where the bones' shares cancel
    out (the hollow of a knee) the way back is held short, or half of the pose would throw points about."""
    M = rig.place(posed(rig, SHAPES[name][1]))
    R = np.einsum("vb,bij->vij", W, M[:, :3, :3])
    d = laid_out(posed_, F, e) - rig.skin(P, W, M)
    A = np.einsum("vji,vjk->vik", R, R) + 0.04 * np.eye(3)
    D = np.linalg.solve(A, np.einsum("vji,vj->vi", R, d)[..., None])[..., 0]
    far = np.linalg.norm(D, axis=1, keepdims=True)
    return smooth(D * np.minimum(1, 0.07 / np.maximum(far, 1e-9)), e, 1)


def far_from(P, rim):
    out = np.full(len(P), 9.0)
    for i in range(0, len(P), 2000):
        out[i:i + 2000] = np.linalg.norm(P[i:i + 2000, None] - rim[None], axis=2).min(1)
    return out


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    rig = Rig()
    M, stood = rig.place(rig.rest), rig.stood()
    d = np.load(BLEND / "base.npz")
    n = len(rig.names)
    out = {k: [] for k in ("P", "N", "W", "A", "F", "C", "piece", "material", "old")}
    folds = {k: [] for k in SHAPES}
    count = pieces = 0

    def add(P, N, W, A, F, C, piece, material, D=None, old=None):
        """A: what the picture is drawn from, 8 a point; D: {pose: moved by}."""
        nonlocal count, pieces
        out["P"].append(P); out["N"].append(N); out["W"].append(W); out["A"].append(A)
        out["F"].append(F + count); out["C"].append(C); out["piece"].append(np.asarray(piece) + pieces)
        out["material"].append(np.broadcast_to(np.asarray(material), len(F)))
        out["old"].append(old if old is not None else np.zeros((len(F), 4, 2)))
        for k in SHAPES:
            folds[k].append(D[k] if D and k in D else np.zeros_like(P))
        count += len(P); pieces += int(np.max(piece)) + 1

    # ---- the clothes
    for kind in ("shirt", "jeans"):
        g = np.load(BLEND / f"{kind}.npz")
        cut, P, F, W = g["cut"], g["standing"], g["F"], g["W"]
        F = F[[len(set(f)) == 4 for f in F]]
        e, times = edges_of(F)
        N0 = smooth(normals(cut, F), e, 12)
        front = -N0[:, 1] / np.maximum(np.linalg.norm(N0, axis=1), 1e-6)                          # 1 ahead, -1 behind, 0 along a side seam
        rim = np.unique(e[times == 1])
        if kind == "shirt":
            sleeve = [i for i, b in enumerate(rig.names) if b[1:].startswith(("UpperArm", "Forearm"))]
            reach = smooth(W[:, sleeve].sum(1), e, 10) - 0.45                                      # past the armhole: positive
            hem = rim[cut[rim, 2] < -0.6]
            neck = rim[(np.abs(cut[rim, 0]) < 0.12) & (cut[rim, 2] > -0.25)]
            cuff = np.setdiff1d(rim, np.concatenate([hem, neck]))
            edge_ = np.minimum(far_from(cut, cut[hem]), far_from(cut, cut[cuff]))
            other = far_from(cut, cut[neck])
            part = (reach[F].mean(1) > 0) * (1 + (cut[F][:, :, 0].mean(1) < 0)) * 2 + (front[F].mean(1) < 0)
            print("MESH: neck", len(neck), "cuffs", len(cuff), "hem", len(hem))
        else:
            reach = np.abs(cut[:, 0])
            hem = rim[cut[rim, 2] < -1]
            edge_ = far_from(cut, cut[hem])
            other = far_from(cut, cut[rim[cut[rim, 2] > -1]])
            part = (cut[F][:, :, 0].mean(1) < 0) * 2 + (front[F].mean(1) < 0)
        # Lone faces go with their neighbours, so that every piece hangs together.
        beside = {}
        for i, f in enumerate(F):
            for c in range(4):
                beside.setdefault((min(f[c], f[(c + 1) % 4]), max(f[c], f[(c + 1) % 4])), []).append(i)
        pairs = np.array([p for p in beside.values() if len(p) == 2])
        for _ in range(12):
            votes = np.zeros((len(F), part.max() + 1))
            np.add.at(votes, (pairs[:, 0], part[pairs[:, 1]]), 1); np.add.at(votes, (pairs[:, 1], part[pairs[:, 0]]), 1)
            votes[np.arange(len(F)), part] += 1.5
            part = votes.argmax(1)
        if kind == "jeans":                                              # under the shirt a little inside, not to come out through it
            t = np.clip((P[:, 2] + 0.690) / 0.03, 0, 1)
            P = P - normals(P, F) * (0.007 * t * t * (3 - 2 * t))[:, None]
        full, src, deep, outer = with_hems(P, F, 2 if kind == "shirt" else 2, 0.0016)
        # (a face turned in belongs to its own piece: laid flat by the piece it lies under)
        C = np.zeros((len(full), 4, 2)); piece = np.zeros(len(full), int)
        where = {}
        for k in range(part.max() + 1):
            mine = np.nonzero(part == k)[0]
            if not len(mine):
                continue
            q, f, _ = tidy(cut, F[mine], W)
            C[mine] = flattened(q, f)
            piece[mine] = k
            for i in mine:
                for c in range(4):
                    where.setdefault(F[i, c], (C[i, c], k))
        for i in range(outer, len(full)):
            own = [where[src[v]] for v in full[i]]
            k = own[0][1]
            if any(o[1] != k for o in own):                              # across two pieces: from one of them
                same = [o[0] for o in own if o[1] == k]
                C[i] = [o[0] if o[1] == k else same[-1] for o in own]
            else:
                C[i] = [o[0] for o in own]
            piece[i] = k
        piece = np.unique(piece, return_inverse=True)[1]
        N = normals(P, F)
        sign = np.where(deep > 0, -1.0, 1.0)[:, None]
        A = np.c_[cut, front, reach, edge_, other, np.zeros(len(cut))][src]
        A[:, 7] = deep > 0
        near = np.clip((other - 0.01) / 0.07, 0, 1) if kind == "shirt" else np.ones(len(P))   # the collar lies on the head's own shoulders
        D = {k: (eased(stood, g["standing"], W, k, np.load(BLEND / f"{kind}_{k}.npz")["posed"], e, F) * (near * near * (3 - 2 * near))[:, None])[src] for k, v in SHAPES.items() if kind in v[2]}
        add(P[src] - N[src] * deep[:, None], N[src] * sign, W[src], A, full, C, piece, MATERIALS.index("jersey" if kind == "shirt" else "denim"), D)
        print("MESH: %s, %d points, %d faces, pieces %s" % (kind, len(src), len(full), np.bincount(piece)))

    # ---- arms and hands, and the socks
    V, F, UV, UF = d["V"], d["skin"], d["UV"], d["skin_uv"]
    arm = [i for i, b in enumerate(rig.names) if b[1:].startswith(("UpperArm", "Forearm", "Hand", "Palm", "Finger"))]
    W = d["W"]
    along = np.zeros(len(V)) - 1
    for s, side in (("L", 1), ("R", -1)):
        way = unit(rig.at[f"{s}Forearm"] - rig.at[f"{s}UpperArm"])
        along = np.maximum(along, np.where(V[:, 0] * side > 0.1, (V - rig.at[f"{s}UpperArm"]) @ way, -1))
    armed = W[:, arm].sum(1)
    hands = ((armed[F] > 0.5).all(1)) & ((along[F] > 0.06).all(1))
    leg = [i for i, b in enumerate(rig.names) if b[1:].startswith(("Calf", "Foot"))]
    rest = rig.skin(V, W, M)
    socks = (W[:, leg].sum(1)[F] > 0.5).all(1) & (rest[F][:, :, 2].max(1) < -1.36) & (rest[F][:, :, 2].min(1) > -1.565)
    for name, chosen in (("skin", hands), ("sock", socks)):
        ob = mesh_object(name, V, F[chosen])
        layer = ob.data.uv_layers.new(name="uv")
        layer.data.foreach_set("uv", UV[UF[chosen]].astype(np.float32).ravel())
        used = np.nonzero(W[np.unique(F[chosen])].max(0) > 1e-6)[0]
        for b in used:
            ob.data.attributes.new(f"w{b}", "FLOAT", "POINT").data.foreach_set("value", W[:, b].astype(np.float32))
        ob.data.attributes.new("along", "FLOAT", "POINT").data.foreach_set("value", along.astype(np.float32))
        m = ob.modifiers.new("s", "SUBSURF")
        m.levels, m.boundary_smooth = 1, "ALL"
        me = bpy.data.meshes.new_from_object(ob.evaluated_get(bpy.context.evaluated_depsgraph_get()))
        get = lambda col, key, size, kind=np.float32: (lambda a: (col.foreach_get(key, a), a)[1])(np.empty(len(col) * size, kind))
        q = get(me.vertices, "co", 3).reshape(-1, 3).astype(float)
        f = get(me.loops, "vertex_index", 1, np.int32).reshape(-1, 4)
        c = get(me.uv_layers["uv"].data, "uv", 2).reshape(-1, 4, 2).astype(float)
        w = np.zeros((len(q), n))
        for b in used:
            w[:, b] = get(me.attributes[f"w{b}"].data, "value", 1)
        t = get(me.attributes["along"].data, "value", 1).astype(float)
        keep = np.unique(f)
        number = np.full(len(q), -1); number[keep] = np.arange(len(keep))
        q, w, t, f = q[keep], w[keep], t[keep], number[f]
        w /= w.sum(1, keepdims=True)
        now = rig.skin(q, w, M)
        N = normals(now, f)
        if name == "skin":
            now = now - N * (0.004 * np.clip((0.165 - t) / 0.03, 0, 1))[:, None]             # under the sleeve
        else:
            now = now + N * 0.0008
        old, piece = c.copy(), islands(f, c)
        for k in range(piece.max() + 1):
            mine = piece == k
            c[mine] = in_metres(now, f[mine], c[mine])
        A = np.c_[q, np.zeros((len(q), 5))]
        A[:, 3] = t
        # How far a point of a finger is along it, and its bone, for the knuckles' creases.
        add(now, N, w, A, f, c, piece, MATERIALS.index(name), old=old)
        print("MESH: %s, %d points, pieces %s" % (name, len(q), np.bincount(piece)))
        bpy.data.objects.remove(ob)

    # ---- the shoes
    s_ = np.load(BLEND / "shoes.npz")
    kinds = [str(k) for k in s_["pieces"]]
    first = pieces
    for (P, F, way, heel, low), s in zip(shoe_points(rig), "LR"):
        w = np.zeros((len(P), n))
        ball = rig.at[f"{s}Toe0"]
        t = np.clip(((P - ball) * [1, 1, 0]) @ np.append(way, 0) / 0.05 + 0.35, 0, 1)
        t = t * t * (3 - 2 * t)
        w[:, rig.names.index(f"{s}Foot")], w[:, rig.names.index(f"{s}Toe0")] = 1 - t, t
        now = rig.skin(P, w, M)
        C = s_["C"] if s == "L" else s_["C"][:, ::-1]
        N = normals(now, F)
        pieces = first                                                  # (both shoes have the one picture)
        add(now, N, w, np.c_[s_["P"], np.zeros((len(P), 5))], F, C.copy(), s_["K"], [MATERIALS.index(kinds[k]) for k in s_["K"]])
    ground = min(p[:, 2].min() for p in out["P"])
    res = {k: np.concatenate(v) for k, v in out.items()}
    for k, v in folds.items():
        res["D_" + k] = np.concatenate(v)
    print("MESH: %d points, %d quads, %d pieces; the ground at %.3f, the eyes %.3f m over it" % (len(res["P"]), len(res["F"]), pieces, ground, -ground))
    c = controls(stood)
    np.savez(BLEND / "mesh.npz", **res, names=d["names"], parent=d["parent"], J=stood.J, materials=np.array(MATERIALS), template=d["template"],
             control_names=np.array([x[0] for x in c]), control_bones=np.array([x[1] for x in c]), control_turns=np.array([[*x[2], x[3], x[4]] for x in c]),
             twist_names=np.array([t[:3] for t in stood.twists]), twist_shares=np.array([[t[3], *stood.along[t[1]]] for t in stood.twists]))


main()
