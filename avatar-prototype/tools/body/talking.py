"""How people stand and talk, fingers and all, from recordings of a man in a conversation, made to fit the default body.

    .venv/bin/python -I tools/body/talking.py [--fetch]

The recordings: BEAT, by Haiyang Liu and others (https://pantomatrix.github.io/BEAT, Apache License 2.0 since 18 November 2026; the
licence is kept beside the files; README, "Konuşma kaydı"). --fetch takes the three needed, all of speaker 3, into
assets/mocap/beat/ (110 MB; of the long one only its first four minutes).

-> assets/core/body/stand.txt, stand.u8 (read by filament_renderer/standing.h): stretches in which both his feet stay where they
are, thirty pictures a second, as weights of the body's controls and as the hips' place over the feet. `idle`: he listens, his
arms hanging; `talk`: he talks. A clip's marks are its calm moments, in which he can go over from one to another."""
import sys
import urllib.request
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).parent))
from recorded import BACK, OUT, ROOT, SHOULDERS, Arm, Body, about, angles, between, mean, smooth, spin, turned, unit  # noqa: E402

FROM = ROOT / "assets/mocap/beat"
PAGE = "https://huggingface.co/datasets/H-Liu1997/BEAT/resolve/main/beat_english_v0.2.1/beat_english_v0.2.1/3/"
# (recording, bytes to fetch, what he does, from, to in seconds): feet still throughout
TALK, LONG = "3_solomon_1_1_1", 62_000_000
WANTED = [(TALK, "idle", 2.2, 19.6), (TALK, "talk", 20.4, 172.0), (TALK, "talk", 174.6, 231.5), ("3_solomon_0_2_2", "talk", 87.4, 114.8)]
RATE = 30
FINGERS = {"Index": ("index", "1", (7, 19)), "Middle": ("middle", "2", (11, 25)), "Ring": ("ring", "3", (15, 27)), "Pinky": ("little", "4", (18, 27))}      # and how bent each is at rest (rig.py): its root, its middle


def fetch():
    FROM.mkdir(parents=True, exist_ok=True)
    for name, upto in ((TALK, LONG), ("3_solomon_0_2_2", None)):
        with urllib.request.urlopen(urllib.request.Request(PAGE + name + ".bvh", headers={"Range": f"bytes=0-{upto}"} if upto else {}), timeout=120) as f:
            data = f.read()
        (FROM / f"{name}.bvh").write_bytes(data[:data.rfind(b"\n") + 1] if upto else data)
        print("TALKING:", name)
    (FROM / "LICENSE").write_bytes(urllib.request.urlopen("https://raw.githubusercontent.com/PantoMatrix/BEAT/main/LICENSE", timeout=60).read())


def read(name):
    """Every joint's turn from the T-pose, its own turn and its place, metres, at RATE."""
    head, _, body = (FROM / f"{name}.bvh").read_text().replace("\r", "").partition("MOTION")
    names, parent, offset, channels, up, end = [], [], [], [], [], False
    for line in head.split("\n"):
        w = line.split()
        if not w:
            continue
        if w[0] in ("ROOT", "JOINT"):
            names.append(w[1]); parent.append(up[-1] if up else -1)
        elif w[0] == "End":
            end = True
        elif w[0] == "{":
            up.append(-2 if end else len(names) - 1)
        elif w[0] == "}":
            if up.pop() == -2:
                end = False
        elif w[0] == "OFFSET" and not end:
            offset.append([float(x) / 100 for x in w[1:]])
        elif w[0] == "CHANNELS":
            channels.append(w[2:])
    lines = body.strip().split("\n")
    skip = round(1 / RATE / float(lines[1].split()[-1]))
    rows = np.array([r.split() for r in lines[2::skip] if len(r.split()) == sum(map(len, channels))], float)
    turns, own, places, c = {}, {}, {}, 0
    for i, n in enumerate(names):
        R, p = np.broadcast_to(np.eye(3), (len(rows), 3, 3)), np.tile(offset[i], (len(rows), 1))
        for k in channels[i]:
            axis = "XYZ".index(k[0])
            if k.endswith("rotation"):
                R = R @ about(axis, rows[:, c])
            elif i == 0:
                p[:, axis] = rows[:, c] / 100
            c += 1
        over = names[parent[i]] if parent[i] >= 0 else None
        own[n] = R
        turns[n] = R if over is None else turns[over] @ R
        places[n] = p if over is None else places[over] + (turns[over] @ p[:, :, None])[:, :, 0]
    return turns, own, places


# ---- the hands -------------------------------------------------------------------------------------------------------------
def fingers(body, side, own, W, G):
    """Weights for the four fingers and the thumb, joint for joint."""
    m, out = (1 if side == "Left" else -1), {}
    bent = lambda R: np.degrees(np.arctan2(-R[:, 1, 0] * m, R[:, 0, 0]))      # from straight, towards the palm
    apart = lambda R: np.degrees(np.arctan2(R[:, 2, 0] * m, np.hypot(R[:, 0, 0], R[:, 1, 0])))   # towards the thumb
    hand = f"{side}Hand"
    middle = apart(own[hand + "Middle1"])
    for theirs, (name, _, (root, joint)) in FINGERS.items():
        a, b = bent(own[f"{hand}{theirs}1"]) - root, bent(own[f"{hand}{theirs}2"]) - joint
        straight = np.clip((b + 10) / 8, -1, 0)                              # Curl straightens a middle joint by 10 degrees, Close by 8 more
        a = a - 14 * straight
        out[f"{name}Close{side}"] = straight
        out[f"{name}Curl{side}"] = np.where(b > 0, b / 88, b / 10).clip(-1, 1)
        out[f"{name}Bend{side}"] = np.where(a > 0, a / 82, a / 25).clip(-1, 1)
        if theirs != "Middle":
            s = (apart(own[f"{hand}{theirs}1"]) - middle) * (1 if theirs == "Index" else -1)
            out[f"{name}Side{side}"] = np.where(s > 0, s / 18, s / 10).clip(-1, 1)
    # The thumb: its two outer joints as they bend; its root so that it points beside the hand as his does.
    J, s = body.joint, side[0]
    along = unit(J[s + "Finger2"] - J[s + "Hand"])
    palm = np.cross(J[s + "Finger4"] - J[s + "Finger1"], along)
    palm = unit(palm - along * (palm @ along))
    palm = palm if palm @ (J[s + "Finger02"] - (J[s + "Finger1"] + J[s + "Finger4"]) / 2) > 0 else -palm
    frame = np.stack([along, palm, unit((J[s + "Finger1"] - J[s + "Finger4"]) - along * ((J[s + "Finger1"] - J[s + "Finger4"]) @ along))])
    ours = unit(frame @ (J[s + "Finger02"] - J[s + "Finger0"]))
    d = (np.swapaxes(G[hand], 1, 2) @ (W[hand + "Thumb3"] - W[hand + "Thumb1"])[:, :, None])[:, :, 0]
    theirs = unit(np.stack([m * d[:, 0], -d[:, 1], d[:, 2]], 1))
    quiet = unit(np.median(theirs, 0))
    want = unit(ours + 0.9 * (theirs - quiet))
    moves = [(n, axis, plus, minus) for n in ("thumbAcross", "thumbForward") for bone, axis, plus, minus in body.does[n + side] if bone.endswith("Finger0")]
    x = np.zeros((len(want), 2))
    def points(x):
        R = np.broadcast_to(np.eye(3), (len(x), 3, 3))
        for k, (_, axis, plus, minus) in enumerate(moves):
            R = R @ spin(axis, np.where(x[:, k] > 0, x[:, k] * plus, -x[:, k] * minus))
        return R @ (frame.T @ ours) @ frame.T
    for _ in range(8):
        r = np.concatenate([points(x) - want, 0.05 * x], 1)
        A = np.stack([(np.concatenate([points(x + 1e-3 * np.eye(2)[k]), 0.05 * (x + 1e-3 * np.eye(2)[k])], 1) - np.concatenate([points(x), 0.05 * x], 1)) / 1e-3 for k in range(2)], 2)
        x = np.clip(x - np.linalg.solve(np.swapaxes(A, 1, 2) @ A + 1e-6 * np.eye(2), np.swapaxes(A, 1, 2) @ r[:, :, None])[:, :, 0], -1, 1)
    out[f"thumbAcross{side}"], out[f"thumbForward{side}"] = x.T
    turn = lambda R: np.degrees(np.arccos(np.clip((np.trace(R, axis1=1, axis2=2) - 1) / 2, -1, 1)))
    c = (turn(own[hand + "Thumb2"]) + turn(own[hand + "Thumb3"])) / 2
    c = (c - np.percentile(c, 20)) / 60
    out[f"thumbCurl{side}"] = np.clip(c, -0.3, 1)
    return out


# ---- the whole of him ------------------------------------------------------------------------------------------------------
def fitted(name, body, usual=None):
    G, own, W = read(name)
    out, J = {}, body.joint
    legs = (np.linalg.norm(J["LCalf"] - J["LThigh"]) + np.linalg.norm(J["LFoot"] - J["LCalf"])) / 0.881
    # Beside his feet: their middle, and the way they both point.
    feet = (W["LeftFoot"] + W["RightFoot"]) / 2
    ways = [np.arctan2(G[s + "Foot"][:, 0, 2], G[s + "Foot"][:, 2, 2]) for s in ("Left", "Right")]
    middle = np.arctan2(np.sin(ways[0]) + np.sin(ways[1]), np.cos(ways[0]) + np.cos(ways[1]))
    level = about(1, -np.degrees(np.full(len(middle), np.median(middle))))
    hips = angles(level @ G["Hips"])
    chest, head = angles(between(G, "Hips", "Spine3")), angles(between(G, "Spine3", "Head"))
    h = (level @ (W["Hips"] - feet)[:, :, None])[:, :, 0]
    # How he holds himself is taken off: the body has its own way of standing.
    if usual is None:
        usual = {"hips": np.median(hips, 0), "chest": np.median(chest, 0), "head": np.median(head, 0), "at": np.median(h, 0), "high": np.percentile(h[:, 1], 97)}
    own_hips, own_chest = hips - usual["hips"], chest - usual["chest"]
    out["pelvisSide"], out["pelvisAhead"], out["pelvisUp"] = 0.8 * legs * (h[:, 0] - usual["at"][0]), 0.6 * legs * (h[:, 2] - usual["at"][2]), legs * np.minimum(h[:, 1] - usual["high"], 0) - 0.003
    out["pelvisTurn"], out["pelvisBend"], out["pelvisLean"] = own_hips.T
    own_chest = own_chest + [0, BACK, 0]
    for c, k in (("backTurn", 0), ("backBend", 1), ("backLean", 2)):
        out[c] = body.weight(c, own_chest[:, k])
    own_head = 0.6 * (head - usual["head"])                                  # (while a sound plays his head is moved by the speech, too)
    out["headTurn"], out["headNod"], out["headTilt"] = own_head[:, 0], own_head[:, 1], -own_head[:, 2]
    ours = turned(own_hips) @ turned(own_chest)
    # The hands stay where he held them beside his chest, so that what touched still does; the elbows go as far to the side as his.
    to = ours @ np.swapaxes(level @ G["Spine3"] @ usual.setdefault("straight", mean(np.swapaxes(level @ G["Spine3"], 1, 2) @ ours)), 1, 2) @ level
    worst = []
    for side, m in (("Left", 1), ("Right", -1)):
        c = between(G, "Spine3", side + "Shoulder") @ np.array([m, 0, 0.0])
        rises, forward = np.degrees(np.arctan2(c[:, 1], m * c[:, 0])), np.degrees(np.arctan2(c[:, 2], m * c[:, 0]))
        low = usual.setdefault("shoulder" + side, (np.percentile(rises, 10), np.median(forward)))
        shoulder = {f"shoulderUp{side}": body.weight(f"shoulderUp{side}", rises - low[0] + 8 * SHOULDERS), f"shoulderForward{side}": body.weight(f"shoulderForward{side}", forward - low[1])}
        s, arm = side[0], Arm(body, side)
        long = np.linalg.norm(J[s + "Forearm"] - J[s + "UpperArm"]), np.linalg.norm(J[s + "Hand"] - J[s + "Forearm"])
        size = sum(long) / (np.linalg.norm(W[side + "ForeArm"] - W[side + "Arm"], axis=1) + np.linalg.norm(W[side + "Hand"] - W[side + "ForeArm"], axis=1)).mean()
        between_ = (W["LeftArm"] + W["RightArm"]) / 2
        his = size * (to @ (W[side + "Hand"] - between_)[:, :, None])[:, :, 0]
        # (our shoulder beside the middle of the two, its collar bone turned)
        root = J[s + "Clavicle"] - (J["LUpperArm"] + J["RUpperArm"]) / 2
        collar = ours @ root + arm.collar(ours, shoulder) @ (J[s + "UpperArm"] - J[s + "Clavicle"])
        reach = his - collar
        far_ = np.linalg.norm(reach, axis=1, keepdims=True).clip(0.08, sum(long) * 0.998)
        reach = unit(reach)
        elbow = ((to @ G[side + "Arm"]) @ np.array([m, 0, 0.0]))
        aside = unit(elbow - reach * (elbow * reach).sum(1, keepdims=True))
        near = (far_ ** 2 + long[0] ** 2 - long[1] ** 2) / (2 * far_)
        elbow = reach * near + aside * np.sqrt(np.maximum(long[0] ** 2 - near ** 2, 1e-6))
        x, far = arm.points(ours, shoulder, unit(elbow), unit(reach * far_ - elbow), *((to @ G[side + "Hand"]) @ np.array(d, float) for d in ([m, 0, 0], [0, -1, 0])))
        worst.append(np.percentile(far, 95))
        out |= shoulder | {n: smooth(y, 0.6) for n, y in zip(arm.names, x.T)}
        out |= {n: smooth(y, 1.5) for n, y in fingers(body, side, own, W, G).items()}
    speed = sum(smooth(np.linalg.norm(np.gradient(W[s + "Hand"] - W["Spine3"], 1 / RATE, axis=0), axis=1), 2) for s in ("Left", "Right"))
    print(f"TALKING: {name}, {len(h) / RATE:.0f} s; the forearms within {max(worst):.1f} degrees")
    return out, speed, usual


def calm(speed, apart):
    """Moments in which the hands rest, no two nearer than so many seconds."""
    found = []
    for i in np.argsort(speed):
        if speed[i] > max(0.16, np.percentile(speed, 30)):
            break
        if all(abs(i - j) >= apart * RATE for j in found):
            found.append(int(i))
    return sorted(found)


def main():
    if "--fetch" in sys.argv:
        fetch()
    body, made, usual = Body(), {}, None
    for name in dict.fromkeys(w[0] for w in WANTED):
        out, speed, one = fitted(name, body, usual if usual is None else {k: v for k, v in usual.items() if k in ("straight", "shoulderLeft", "shoulderRight")} | {
            k: v for k, v in fitted(name, body)[2].items() if k in ("hips", "chest", "head", "at", "high")})
        usual = usual or one
        made[name] = out, speed
    text, data, start = [], [], 0
    for name, kind, a, b in WANTED:
        out, speed = made[name]
        a, b = round(a * RATE), round(b * RATE)
        names = list(out)
        # (listening his arms hang against his thighs: ours a little beside them)
        away = {"armOut" + s: 3 / body.does["armOut" + s][-1][2] for s in ("Left", "Right")} if kind == "idle" else {}
        whole = np.stack([out[n][a:b] + away.get(n, 0) for n in names], 1).astype(np.float32)
        marks = [i / RATE for i in calm(speed[a:b], 0.8 if kind == "idle" else 1.2) if i > 3]
        text.append(f"clip {kind}{len(text)} {kind} {(b - a - 1) / RATE:.6g} {b - a} {start} {len(marks)} " + " ".join(f"{x:.4g}" for x in marks) + " " + " ".join(names))
        data.append(whole.reshape(-1)); start += whole.size
        print(f"TALKING: {kind}, {(b - a) / RATE:.0f} s, {len(marks)} calm moments")
    np.concatenate(data).tofile(OUT / "stand.u8")
    (OUT / "stand_license.txt").write_text((FROM / "LICENSE").read_text())      # (it goes with the recording, into the apps too)
    (OUT / "stand.txt").write_text("# How he stands and talks (tools/body/talking.py), from BEAT by Haiyang Liu and others, Apache License 2.0, https://pantomatrix.github.io/BEAT\n"
                                   "# clip <name> <idle|talk> <seconds> <moments> <where in stand.u8, floats> <marks: calm moments, seconds> ... <channels>\n" + "\n".join(text) + "\n")
    print(f"TALKING: {start * 4 / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
