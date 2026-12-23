"""What brings each of the clothes' folds on (body.txt, `shape`): the direction of an arm or a thigh, how far a knee is bent, how
the back is turned. Plain numpy: read by dress.py, which does not run in Blender."""
import re

import numpy as np

to_avatar = lambda p: np.stack([p[..., 0], p[..., 2], -p[..., 1]], -1)


def turn(axis, degrees):
    a = np.radians(degrees)
    x, y, z = np.asarray(axis, float) / np.linalg.norm(axis)
    k = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + np.sin(a) * k + (1 - np.cos(a)) * k @ k


def shapes():
    """SHAPES of poses.py, which can only be imported in Blender."""
    from pathlib import Path
    text = Path(__file__).with_name("poses.py").read_text()
    return eval(text[text.index("SHAPES = {") + 9:], {"dict": dict})


def drivers(names, parent, J, d):
    """[(shape, kind, side or 0, line)]. dir: a bone's direction, seen from another; bend: a joint's angle; turn: how a bone is
    turned beside another, as axis times degrees. All in the avatars' axes."""
    J = to_avatar(J)
    out = []

    def own(weights, side):
        R = {}
        for name, bone, t in zip(d["control_names"], d["control_bones"], d["control_turns"]):
            w = weights.get(re.sub("(Left|Right)$", "", str(name)), 0)
            if w and str(bone) != "move" and (str(bone)[0] == side or not str(name).endswith(("Left", "Right"))):
                R[str(bone)] = R.get(str(bone), np.eye(3)) @ turn(t[:3], w * t[3] if w > 0 else -w * t[4])
        return R

    at = lambda n: J[names.index(n)]
    for shape, (what, weights, _) in shapes().items():
        for side, s in ((1, "L"), (-1, "R")):
            R = own(weights, s)
            get = lambda n: R.get(n, np.eye(3))
            tail = "Left" if side > 0 else "Right"
            if what in ("arm", "leg"):
                bone, end, over = (f"{s}UpperArm", f"{s}Forearm", "Spine2") if what == "arm" else (f"{s}Thigh", f"{s}Calf", "Pelvis")
                rest = at(end) - at(bone); rest /= np.linalg.norm(rest)
                now = (get(f"{s}Clavicle") if what == "arm" else np.eye(3)) @ get(bone) @ rest
                out.append((shape, "side", side, "shape %s%s dir %s %s %.5f %.5f %.5f %.5f %.5f %.5f" % (shape, tail, bone, over, *now, *rest)))
            elif what == "knee":
                out.append((shape, "side", side, "shape %s%s bend %sCalf %sThigh %.3f 0 0" % (shape, tail, s, s, weights["kneeBend"] * 140)))
        if what == "back":
            R = own(weights, "-")
            T = R.get("Spine", np.eye(3)) @ R.get("Spine1", np.eye(3)) @ R.get("Spine2", np.eye(3))
            angle = np.arccos(np.clip((np.trace(T) - 1) / 2, -1, 1))
            axis = np.array([T[2, 1] - T[1, 2], T[0, 2] - T[2, 0], T[1, 0] - T[0, 1]]) / (2 * np.sin(angle))
            out.append((shape, "mirror" if shape in ("backTurn", "backLean") else "both", 0, "shape %s turn Spine2 Pelvis %.4f %.4f %.4f" % (shape, *(axis * np.degrees(angle)))))
    return out
