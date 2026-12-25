"""The body's controls (what a weight of 1 does to which joint), and the poses its clothes are let fall in (garments.py).

Turns are about the person's own axes, standing at ease, written in the avatars' axes: x to his left, y up, z ahead."""
from common import *  # noqa: F403
from rig import about, turn  # noqa: F401

FINGERS = {"1": "index", "2": "middle", "3": "ring", "4": "little"}


def controls(rig):
    """[(name, bone or move, axis (avatars' axes), degrees or metres at 1, at -1)], in the order they are applied."""
    out = []
    a = rig.at
    back = lambda v: to_avatar(unit(v))

    def add(name, bone, axis, plus, minus):
        axis = {"x": (1, 0, 0), "-x": (-1, 0, 0), "y": (0, 1, 0), "-y": (0, -1, 0), "z": (0, 0, 1), "-z": (0, 0, -1)}.get(axis, axis) if isinstance(axis, str) else back(axis)
        out.append((name, bone, tuple(float(x) for x in axis), plus, minus))

    for bone, share in (("Spine", 0.4), ("Spine1", 0.35), ("Spine2", 0.25)):
        add("backTurn", bone, "y", 45 * share, -45 * share)
        add("backBend", bone, "x", 70 * share, -30 * share)
        add("backLean", bone, "-z", 35 * share, -35 * share)
    add("hipsTurn", "Pelvis", "y", 180, -180)
    add("hipsBend", "Pelvis", "x", 45, -30)
    add("hipsLean", "Pelvis", "-z", 12, -12)
    for side, o in (("Left", "z"), ("Right", "-z")):
        s, m = side[0], 1 if side == "Left" else -1
        inward = "-y" if m > 0 else "y"
        upper, fore = a[f"{s}Forearm"] - a[f"{s}UpperArm"], a[f"{s}Hand"] - a[f"{s}Forearm"]
        hinge = np.cross(upper, fore)
        palm = rig.palm(s)
        hand = a[f"{s}Finger2"] - a[f"{s}Hand"]
        add(f"shoulderUp{side}", f"{s}Clavicle", o, 22, -8)
        add(f"shoulderUp{side}", f"{s}UpperArm", o, -22, 8)
        add(f"shoulderForward{side}", f"{s}Clavicle", inward, 18, -18)
        add(f"armForward{side}", f"{s}Clavicle", o, 10, 0)
        add(f"armOut{side}", f"{s}Clavicle", o, 22, 0)
        add(f"armForward{side}", f"{s}UpperArm", "-x", 165, -55)
        add(f"armOut{side}", f"{s}UpperArm", o, 128, -25)
        add(f"armTurn{side}", f"{s}UpperArm", -m * upper * -1, 80, -80)
        add(f"elbowBend{side}", f"{s}Forearm", hinge, 145, 0)
        add(f"forearmTurn{side}", f"{s}Hand", m * fore * -1, 85, -85)
        add(f"wristBend{side}", f"{s}Hand", np.cross(hand, palm), 75, -65)
        add(f"wristSide{side}", f"{s}Hand", palm * m, 25, -25)
        for f, name in FINGERS.items():
            curl = rig.curl(s, f)
            spread = palm * (1 if (np.cross(palm, hand) @ (a[f"{s}Finger1"] - a[f"{s}Finger4"])) > 0 else -1) * {"1": 1, "2": 1, "3": -1, "4": -1}[f]
            add(f"{name}Side{side}", f"{s}Finger{f}", spread, 18, -10)
            for joint, close, bend, tip in (("", (68, 62, 60, 58)[int(f) - 1], 82, 0), ("1", (68, 64, 62, 62)[int(f) - 1], 0, 88), ("2", 28, 0, 48)):
                n = f"{s}Finger{f}{joint}"
                add(f"{name}Close{side}", n, curl, close, -14 if joint == "" else -8)
                if bend:
                    add(f"{name}Bend{side}", n, curl, bend, -25)
                if tip:
                    add(f"{name}Curl{side}", n, curl, tip, -10)
        curl = rig.curl(s, "0")
        across = np.cross(a[f"{s}Finger02"] - a[f"{s}Finger0"], a[f"{s}Finger4"] - a[f"{s}Finger1"])
        across = across if np.cross(across, a[f"{s}Finger02"] - a[f"{s}Finger0"]) @ (a[f"{s}Finger4"] - a[f"{s}Finger1"]) > 0 else -across
        lift = np.cross(a[f"{s}Finger02"] - a[f"{s}Finger0"], palm)
        add(f"thumbClose{side}", f"{s}Finger0", across, 11, -10)
        add(f"thumbClose{side}", f"{s}Finger0", lift, -3, 0)
        add(f"thumbClose{side}", f"{s}Finger01", curl, 21, -10)
        add(f"thumbClose{side}", f"{s}Finger02", curl, 32, -10)
        add(f"thumbAcross{side}", f"{s}Finger0", across, 38, -28)
        add(f"thumbForward{side}", f"{s}Finger0", lift, 38, -22)
        add(f"thumbCurl{side}", f"{s}Finger01", curl, 50, -12)
        add(f"thumbCurl{side}", f"{s}Finger02", curl, 75, -22)
        add(f"legForward{side}", f"{s}Thigh", "-x", 115, -35)
        add(f"legOut{side}", f"{s}Thigh", o, 50, -35)
        add(f"legTurn{side}", f"{s}Thigh", m * (a[f"{s}Calf"] - a[f"{s}Thigh"]) * -1, 60, -60)
        add(f"kneeBend{side}", f"{s}Calf", "x", 140, 0)
        add(f"footUp{side}", f"{s}Foot", "-x", 35, -60)
        add(f"footRoll{side}", f"{s}Foot", o, 25, -25)
        add(f"toesUp{side}", f"{s}Toe0", "-x", 60, -30)
    add("moveLeft", "move", "x", 3, -3)
    add("moveUp", "move", "y", 1, -1)
    add("moveForward", "move", "z", 3, -3)
    return out


def posed(rig, weights):
    """{bone: turn} for weights of the controls (names without a side: both sides)."""
    own = {}
    for name, bone, axis, plus, minus in controls(rig):
        w = weights.get(name, weights.get(re.sub("(Left|Right)$", "", name), 0))
        if w and bone != "move":
            own[bone] = own.get(bone, np.eye(3)) @ turn(to_blender(np.array(axis)), w * plus if w > 0 else -w * minus)
    return own


# The poses the clothes are let fall in: what moves them, the weights, which garments, and whether it is made for one side and
# mirrored. The renderer blends their folds by how near the joint is to each (body.h, `shapes`).
SHAPES = {
    "armOut45": ("arm", dict(armOut=0.30), "shirt"),
    "armOut90": ("arm", dict(armOut=0.60), "shirt"),
    "armOut140": ("arm", dict(armOut=0.93), "shirt"),
    "armForward45": ("arm", dict(armForward=0.27), "shirt"),
    "armForward90": ("arm", dict(armForward=0.55), "shirt"),
    "armForward150": ("arm", dict(armForward=0.92), "shirt"),
    "armBack30": ("arm", dict(armForward=-0.55), "shirt"),
    "legForward35": ("leg", dict(legForward=0.31), "shirt jeans"),
    "legForward90": ("leg", dict(legForward=0.80), "shirt jeans"),
    "legBack20": ("leg", dict(legForward=-0.60), "shirt jeans"),
    "legOut30": ("leg", dict(legOut=0.60), "shirt jeans"),
    "knee60": ("knee", dict(kneeBend=0.43), "jeans"),
    "knee120": ("knee", dict(kneeBend=0.86), "jeans"),
    "backTurn": ("back", dict(backTurn=0.8), "shirt"),
    "backLean": ("back", dict(backLean=0.8), "shirt"),
    "backBend": ("back", dict(backBend=0.65), "shirt jeans"),
    "backArch": ("back", dict(backBend=-0.7), "shirt"),
}
