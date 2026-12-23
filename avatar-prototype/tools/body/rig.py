"""The skeleton's arithmetic, the same as the renderer's (filament_renderer/body.h), and its double in Blender.

Every bone's turn is given in the person's own axes, not the bone's: a bone turned by R about the x axis of the room at
rest turns by R whatever way it points. A pose is {bone: 3x3 matrix}; a bone's turn is its parent's times its own.
The "Low" halves of the arms and legs have no turn of their own: a limb twists along its length (body.h, `twists`)."""
from common import *  # noqa: F403


def turn(axis, degrees):
    a = np.radians(degrees)
    x, y, z = unit(axis)
    k = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + np.sin(a) * k + (1 - np.cos(a)) * k @ k


def frame(d, h):
    """An orthonormal frame with the first axis along d and the second as near h as it goes."""
    d = unit(d)
    h = unit(np.asarray(h, float) - d * np.dot(h, d))
    return np.stack([d, h, np.cross(d, h)], 1)


def about(R, axis):
    """How far R turns about an axis (degrees): its twist."""
    axis = unit(axis)
    w = np.sqrt(max(1 + np.trace(R), 1e-9)) / 2
    v = np.array([R[2, 1] - R[1, 2], R[0, 2] - R[2, 0], R[1, 0] - R[0, 1]]) / (4 * w)
    return np.degrees(2 * np.arctan2(v @ axis, w))


class Rig:
    def __init__(self, data=None):
        d = data if data is not None else np.load(BLEND / "base.npz")
        self.names = [str(n) for n in d["names"]]
        self.parent = d["parent"]
        self.J = d["J"]
        self.at = {n: self.J[i] for i, n in enumerate(self.names)}
        a = self.at
        # Which way each limb goes at bind, and the share of a twist that a part of it takes.
        self.along, self.twists = {}, []
        for s in "LR":
            self.along[f"{s}UpperArm"] = unit(a[f"{s}Forearm"] - a[f"{s}UpperArm"])
            self.along[f"{s}Hand"] = unit(a[f"{s}Hand"] - a[f"{s}Forearm"])
            self.along[f"{s}Thigh"] = unit(a[f"{s}Calf"] - a[f"{s}Thigh"])
            self.along[f"{s}Foot"] = unit(a[f"{s}Foot"] - a[f"{s}Calf"])
            # (bone, whose twist, the bone it is drawn from, the share)
            self.twists += [(f"{s}UpperArm", f"{s}UpperArm", f"{s}UpperArm", -0.65), (f"{s}UpperArmLow", f"{s}UpperArm", f"{s}UpperArm", -0.15),
                            (f"{s}Forearm", f"{s}Hand", f"{s}Forearm", 0.12), (f"{s}ForearmLow", f"{s}Hand", f"{s}Forearm", 0.62),
                            (f"{s}Thigh", f"{s}Thigh", f"{s}Thigh", -0.6), (f"{s}ThighLow", f"{s}Thigh", f"{s}Thigh", -0.1),
                            (f"{s}CalfLow", f"{s}Foot", f"{s}Calf", 0.4)]
        self.rest = self.standing()

    def stood(self):
        """The same skeleton with the pose at rest as its bind pose: what the renderer has."""
        other = object.__new__(Rig)
        other.names, other.parent = self.names, self.parent
        M = self.place(self.rest)
        other.J = np.einsum("bij,bj->bi", M[:, :3, :3], self.J) + M[:, :3, 3]
        for i, n in enumerate(self.names):                                  # a drawn (Low) bone's joint goes with its limb
            if n.endswith("Low"):
                b = self.parent[i]
                other.J[i] = M[b][:3, :3] @ self.J[i] + M[b][:3, 3]
        other.at = {n: other.J[i] for i, n in enumerate(other.names)}
        a = other.at
        other.along = {}
        for s in "LR":
            for whose, (x, y) in {"UpperArm": ("UpperArm", "Forearm"), "Hand": ("Forearm", "Hand"), "Thigh": ("Thigh", "Calf"), "Foot": ("Calf", "Foot")}.items():
                other.along[s + whose] = unit(a[s + y] - a[s + x])
        other.twists, other.rest = self.twists, {}
        return other

    def standing(self):
        """The pose at rest (every weight 0): at ease, the arms hanging, the palms towards the thighs."""
        a, own, whole = self.at, {}, {}
        for s, m in (("L", 1.0), ("R", -1.0)):
            mirror = np.array([m, 1, 1])
            up_was, fore_was = unit(a[f"{s}Forearm"] - a[f"{s}UpperArm"]), unit(a[f"{s}Hand"] - a[f"{s}Forearm"])
            hinge_was = np.cross(up_was, fore_was)
            up, fore = unit(mirror * [0.125, 0.045, -1]), unit(mirror * [0.035, -0.235, -1])
            hinge = np.cross(up, fore)
            whole[f"{s}Clavicle"] = turn([0, 1, 0], 4 * m)
            whole[f"{s}UpperArm"] = frame(up, hinge) @ frame(up_was, hinge_was).T
            whole[f"{s}Forearm"] = frame(fore, hinge) @ frame(fore_was, hinge_was).T
            row_was = a[f"{s}Finger4"] - a[f"{s}Finger1"]                    # from the index to the little finger
            hand_was = unit(a[f"{s}Finger2"] - a[f"{s}Hand"])
            hand = unit(mirror * [-0.02, -0.17, -1])
            whole[f"{s}Hand"] = frame(hand, mirror * [0.42, 0.9, 0]) @ frame(hand_was, row_was).T
            thigh_was, calf_was = unit(a[f"{s}Calf"] - a[f"{s}Thigh"]), unit(a[f"{s}Foot"] - a[f"{s}Calf"])
            ahead = lambda out: mirror * [np.sin(np.radians(out)), -np.cos(np.radians(out)), 0]
            foot_was = (a[f"{s}Toe0"] - a[f"{s}Foot"]) * [1, 1, 0]
            whole[f"{s}Thigh"] = frame(mirror * [0.012, -0.035, -1], ahead(6)) @ frame(thigh_was, foot_was).T
            whole[f"{s}Calf"] = frame(mirror * [0.010, 0.035, -1], ahead(7)) @ frame(calf_was, foot_was).T
            out = np.degrees(np.arctan2(foot_was[0] * m, -foot_was[1]))
            whole[f"{s}Foot"] = turn([0, 0, 1], (9 - out) * m)
        for i, n in enumerate(self.names):
            up = whole.get(self.names[self.parent[i]], np.eye(3)) if self.parent[i] >= 0 else np.eye(3)
            whole.setdefault(n, up)
            own[n] = up.T @ whole[n]
        # The fingers at ease: each a little more closed than the one before it.
        for s in "LR":
            for f, bends in {"1": (7, 19, 10), "2": (11, 25, 13), "3": (15, 27, 14), "4": (18, 27, 14)}.items():
                for k, b in enumerate(bends):
                    n = f"{s}Finger{f}" + ("", "1", "2")[k]
                    own[n] = turn(self.curl(s, f), b)
                    if k == 0:                                              # and nearer together than at bind
                        own[n] = turn(self.palm(s), -0.6 * self.splay(s, f)) @ own[n]
            own[f"{s}Finger0"] = turn(self.curl(s, "0"), 6)
            own[f"{s}Finger01"] = turn(self.curl(s, "0"), 10)
            own[f"{s}Finger02"] = turn(self.curl(s, "0"), 14)
        return {n: r for n, r in own.items() if not np.allclose(r, np.eye(3))}

    def palm(self, s):
        """Out of the palm, at bind."""
        a = self.at
        n = unit(np.cross(a[f"{s}Finger4"] - a[f"{s}Finger1"], a[f"{s}Finger2"] - a[f"{s}Hand"]))
        thumb = a[f"{s}Finger02"] - (a[f"{s}Finger1"] + a[f"{s}Finger4"]) / 2
        return n if n @ thumb > 0 else -n

    def splay(self, s, f):
        """How far a finger points away from the middle one in the plane of the palm, degrees about palm()."""
        a, n = self.at, self.palm(s)
        way = lambda g: unit((v := a[f"{s}Finger{g}2"] - a[f"{s}Finger{g}"]) - n * (v @ n))
        m, w = way("2"), way(f)
        return np.degrees(np.arctan2(np.cross(m, w) @ n, m @ w))

    def curl(self, s, f):
        """The axis a finger closes about, at bind."""
        a = self.at
        tip = a[f"{s}Finger{f}2"] - a[f"{s}Finger{f}"]
        if f != "0":
            return unit(np.cross(tip, self.palm(s)))
        # The thumb's own joints bend in the plane it is already bent in.
        one, two = a[f"{s}Finger01"] - a[f"{s}Finger0"], a[f"{s}Finger02"] - a[f"{s}Finger01"]
        across = unit(np.cross(self.at[f"{s}Finger1"] - self.at[f"{s}Finger4"], self.at[f"{s}Finger2"] - self.at[f"{s}Hand"]))
        want = unit(a[f"{s}Finger4"] + self.palm(s) * 0.03 - a[f"{s}Finger02"])
        return unit(np.cross(unit(one + two), want))

    def place(self, own, root=(0, 0, 0)):
        """Every bone's 4x4 from the bind pose, for turns from the bind pose; the low halves twisted along."""
        n = len(self.names)
        M = np.zeros((n, 4, 4))
        M[:, 3, 3] = 1
        for i, name in enumerate(self.names):
            up = M[self.parent[i]] if self.parent[i] >= 0 else None
            r = own.get(name, np.eye(3))
            R = up[:3, :3] @ r if up is not None else r
            where = up[:3, :3] @ self.J[i] + up[:3, 3] if up is not None else self.J[i] + np.asarray(root, float)
            M[i, :3, :3], M[i, :3, 3] = R, where - R @ self.J[i]
        out = M.copy()
        for bone, whose, base, share in self.twists:
            i, b = self.names.index(bone), self.names.index(base)
            t = about(own.get(whose, np.eye(3)), self.along[whose])
            pivot = self.at[base]
            R = M[b][:3, :3] @ turn(self.along[whose], t * share)
            out[i, :3, :3], out[i, :3, 3] = R, M[b][:3, :3] @ pivot + M[b][:3, 3] - R @ pivot
        return out

    def skin(self, points, weights, M):
        R = np.einsum("vb,bij->vij", weights, M[:, :3, :])
        return np.einsum("vij,vj->vi", R[:, :, :3], points) + R[:, :, 3]

    def unskin(self, points, weights, M):
        R = np.einsum("vb,bij->vij", weights, M[:, :3, :])
        return np.einsum("vij,vj->vi", np.linalg.inv(R[:, :, :3]), points - R[:, :, 3])

    # ---- in Blender ------------------------------------------------------------------------------------------------
    def armature(self):
        data = bpy.data.armatures.new("skeleton")
        ob = bpy.data.objects.new("skeleton", data)
        bpy.context.scene.collection.objects.link(ob)
        bpy.context.view_layer.objects.active = ob
        bpy.ops.object.mode_set(mode="EDIT")
        for i, n in enumerate(self.names):
            b = data.edit_bones.new(n)
            b.head = self.J[i]
            kids = [k for k in range(len(self.names)) if self.parent[k] == i and not self.names[k].endswith("Low")]
            b.tail = self.J[kids[0]] if kids and np.linalg.norm(self.J[kids[0]] - self.J[i]) > 0.005 else self.J[i] + [0, 0, -0.03]
        bpy.ops.object.mode_set(mode="OBJECT")
        return ob

    def bind(self, ob, armature, weights):
        for i, n in enumerate(self.names):
            g = ob.vertex_groups.new(name=n)
            for v in np.nonzero(weights[:, i] > 1e-4)[0]:
                g.add([int(v)], float(weights[v, i]), "REPLACE")
        m = ob.modifiers.new("skeleton", "ARMATURE")
        m.object = armature

    def key(self, armature, M, at):
        from mathutils import Matrix
        for i, n in enumerate(self.names):
            p = armature.pose.bones[n]
            rest = armature.data.bones[n].matrix_local
            p.rotation_mode = "QUATERNION"
            p.matrix_basis = rest.inverted() @ Matrix(M[i].tolist()) @ rest
            p.keyframe_insert("rotation_quaternion", frame=at)
            p.keyframe_insert("location", frame=at)
