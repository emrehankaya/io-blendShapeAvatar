"""Step 1 of the body (README, "Beden"): the person under the clothes.

    Blender -b --factory-startup --disable-autoexec -P tools/body/base.py

MakeHuman's base mesh (CC0, assets/makehuman/base/) given a young man's shape, put where the template head's neck and
shoulders are, with a skeleton of our own bones' names. Writes out/body_blend/base.npz: the skin, the suit round it that
the clothes are cut from (MakeHuman's "tights" helper), the joints and everybody's weights."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import *  # noqa: E402,F403

# Our bones: name, the one it hangs from, MakeHuman's joint it turns about, MakeHuman's bones whose skin it moves.
FINGERS = {"0": 1, "1": 2, "2": 3, "3": 4, "4": 5}


def skeleton():
    out = [("Pelvis", None, "root", ["root", "pelvis.L", "pelvis.R"]),
           ("Spine", "Pelvis", "spine05", ["spine05", "spine04"]),
           ("Spine1", "Spine", "spine03", ["spine03", "spine02", "breast.L", "breast.R"]),
           ("Spine2", "Spine1", "spine01", ["spine01"]),
           ("Neck", "Spine2", "neck01", ["neck01", "neck02", "neck03"]),
           ("Head", "Neck", "head", ["head"])]
    for s in "LR":
        out += [(f"{s}Clavicle", "Spine2", f"clavicle.{s}", [f"clavicle.{s}", f"shoulder01.{s}"]),
                (f"{s}UpperArm", f"{s}Clavicle", f"upperarm01.{s}", [f"upperarm01.{s}"]),
                (f"{s}UpperArmLow", f"{s}UpperArm", f"upperarm02.{s}", [f"upperarm02.{s}"]),
                (f"{s}Forearm", f"{s}UpperArm", f"lowerarm01.{s}", [f"lowerarm01.{s}"]),
                (f"{s}ForearmLow", f"{s}Forearm", f"lowerarm02.{s}", [f"lowerarm02.{s}"]),
                (f"{s}Hand", f"{s}Forearm", f"wrist.{s}", [f"wrist.{s}"])]
        for f, m in FINGERS.items():
            up = f"{s}Hand"
            if f != "0":
                out.append((f"{s}Palm{f}", up, f"metacarpal{m - 1}.{s}", [f"metacarpal{m - 1}.{s}"]))
                up = f"{s}Palm{f}"
            for k, tail in enumerate(("", "1", "2")):
                out.append((f"{s}Finger{f}{tail}", up, f"finger{m}-{k + 1}.{s}", [f"finger{m}-{k + 1}.{s}"]))
                up = f"{s}Finger{f}{tail}"
        out += [(f"{s}Thigh", "Pelvis", f"upperleg01.{s}", [f"upperleg01.{s}"]),
                (f"{s}ThighLow", f"{s}Thigh", f"upperleg02.{s}", [f"upperleg02.{s}"]),
                (f"{s}Calf", f"{s}Thigh", f"lowerleg01.{s}", [f"lowerleg01.{s}"]),
                (f"{s}CalfLow", f"{s}Calf", f"lowerleg02.{s}", [f"lowerleg02.{s}"]),
                (f"{s}Foot", f"{s}Calf", f"foot.{s}", [f"foot.{s}"]),
                (f"{s}Toe0", f"{s}Foot", f"toe1-1.{s}", [f"toe{a}-{b}.{s}" for a in range(1, 6) for b in range(1, 4)])]
    return out


SHAPE = [("caucasian-male-young", 1), ("universal-male-young-averagemuscle-averageweight", 0.6),
         ("universal-male-young-maxmuscle-averageweight", 0.4),
         ("male-young-averagemuscle-averageweight-idealproportions", 0.6)]


def main():
    V, UV, faces, group = [], [], {}, None
    for line in open(BASE / "base.obj"):
        k = line.split()
        if not k:
            continue
        if k[0] == "v":
            V.append([float(x) for x in k[1:4]])
        elif k[0] == "vt":
            UV.append([float(x) for x in k[1:3]])
        elif k[0] == "g":
            group = k[1]
            faces.setdefault(group, [])
        elif k[0] == "f":
            c = [t.split("/") for t in k[1:]]
            faces[group].append(([int(t[0]) - 1 for t in c], [int(t[1]) - 1 for t in c]))
    V, UV = np.array(V), np.array(UV)
    for name, share in SHAPE:
        for line in open(BASE / f"{name}.target"):
            k = line.split()
            if k and line[0] != "#":
                V[int(k[0])] += share * np.array([float(x) for x in k[1:4]])
    rig = json.load(open(BASE / "default.mhskel"))
    weights = json.load(open(BASE / "default_weights.mhw"))["weights"]
    joint = lambda n: V[rig["joints"][rig["bones"][n]["head"]]].mean(0)
    # Its size: from the ground to the eyes 1.60 m (a man of 1.71 m). Its place: the neck on the template's, below.
    eyes = V[np.unique([i for f in faces["helper-l-eye"] + faces["helper-r-eye"] for i in f[0]])].mean(0)
    ground = V[np.unique([i for f in faces["body"] for i in f[0]]), 1].min()
    size = 1.60 / (eyes[1] - ground)
    V = to_blender((V - eyes) * size)
    template = to_blender(np.load(ROOT / "out/body_template.npy"))
    skin = np.unique([i for f in faces["body"] for i in f[0]])
    ours = V[skin]
    # The neck's column at some heights: middles and half widths, ours beside the template's.
    index = np.fromfile(ROOT / "assets/core/render_ict/indices.u32", "<u4")
    head = template[np.unique(index[9216:93420])]
    for z in (-0.10, -0.12, -0.14, -0.16, -0.18):
        row = []
        for p in (ours, head):
            q = p[(abs(p[:, 2] - z) < 0.006) & (abs(p[:, 0]) < 0.11)]
            row.append("x ±%.3f  y %.3f..%.3f (%d)" % (abs(q[:, 0]).max(), q[:, 1].min(), q[:, 1].max(), len(q)) if len(q) else "-")
        print("NECK z=%.2f  ours %s | template %s" % (z, *row))
    bones = skeleton()
    names = [b[0] for b in bones]
    J = np.array([joint(b[2]) for b in bones])            # (V is already moved: joint() reads it)
    W = np.zeros((len(V), len(bones)))
    of = {m: i for i, b in enumerate(bones) for m in b[3]}
    parents = {n: b["parent"] for n, b in rig["bones"].items()}
    for m, pairs in weights.items():
        k = m
        while k not in of:
            k = parents[k]
        for v, w in pairs:
            W[int(v), of[k]] += w
    W /= np.maximum(W.sum(1, keepdims=True), 1e-9)
    # The template's neck leans further forward: the whole body goes to it (found by the heights printed above). And the
    # shoulders are brought in as the user approved them (22 Dec 2026): 0.355 m from joint to joint, the trunk narrowed
    # with them, less and less down to the hips.
    place = np.array([0, -0.079, 0.030])
    V += place
    J += place
    half = 0.1775
    out_was = J[names.index("LUpperArm"), 0]
    arm = {s: np.array([1.0 if n[0] == s and any(k in n for k in ("UpperArm", "Forearm", "Hand", "Palm", "Finger")) else 0.0 for n in names]) for s in "LR"}
    hips, chest = J[names.index("Pelvis"), 2], J[names.index("Spine1"), 2]

    def brought_in(p, w):
        up = np.clip((p[:, 2] - hips) / (chest - hips), 0, 1)
        trunk = -np.clip(p[:, 0], -out_was, out_was) * (1 - half / out_was) * up * up * (3 - 2 * up)
        l, r = w @ arm["L"], w @ arm["R"]
        q = p.copy()
        q[:, 0] += (r - l) * (out_was - half) + (1 - l - r) * trunk
        return q

    V, J = brought_in(V, W), brought_in(J, np.eye(len(names)))
    BLEND.mkdir(parents=True, exist_ok=True)
    out = {"V": V, "UV": UV, "J": J, "W": W, "names": np.array(names), "parent": np.array([names.index(b[1]) if b[1] else -1 for b in bones]), "template": template}
    for key, group in (("skin", "body"), ("suit", "helper-tights")):
        quads = [f for f in faces[group] if len(f[0]) == 4]
        out[key] = np.array([f[0] for f in quads])
        out[key + "_uv"] = np.array([f[1] for f in quads])
        print("BASE:", key, len(out[key]), "quads,", len(faces[group]) - len(quads), "other")
    np.savez(BLEND / "base.npz", **out)
    for n in ("Pelvis", "Spine2", "Neck", "Head", "LClavicle", "LUpperArm", "LForearm", "LHand", "LThigh", "LCalf", "LFoot"):
        print("JOINT %-10s %s" % (n, J[names.index(n)].round(3)))


main()
