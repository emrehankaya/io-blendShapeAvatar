"""How people walk, from recordings of a person walking, made to fit the default body and written for the renderer.

    .venv/bin/python -I tools/body/recorded.py [--fetch]

The recordings: the 100STYLE Dataset by Ian Mason (https://ianxmason.github.io/100style, CC BY 4.0: free to use, also
commercially, with his name given; README, "Yürüyüş kaydı"). --fetch takes the few files needed out of the archive at Zenodo
into assets/mocap/100style/ (25 MB of its 1.5 GB). They are of a skeleton of nearly the body's own size, 60 pictures a second.
The walk is the one he walks when he is asked for nothing else ("Neutral"), 0.85 metres a second; what is faster comes from
others of the same man, of which only the walking is taken, not the manner: how he holds himself is always Neutral's.

-> assets/core/body/walk.txt, walk.u8 (read by filament_renderer/walk.h): every picture of the walking as weights of the body's
controls and as places of the pelvis and the feet beside the path he walks along; and every step in them: where it begins (a
heel touches down), how long it is, how long the other foot is still on the ground, how fast he goes and turns in it."""
import io
import sys
import urllib.request
import zipfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
FROM, OUT = ROOT / "assets/mocap/100style", ROOT / "assets/core/body"
ARCHIVE, SIZE = "https://zenodo.org/api/records/8127870/files/100STYLE.zip/content", 1468515354
PLAIN, STILL = "Neutral_FW", "Neutral_ID"
WALKS = (PLAIN, "CrowdAvoidance_FW", "Followed_FW", "Angry_FW")
ARMS = {"Angry_FW": ("Followed_FW", 1.2)}                           # his arms are held stiffly there: another's, swung so much further
RATE = 60


def fetch():
    """The archive's directory and the files wanted are read out of it where they are."""
    class Far(io.RawIOBase):
        at = 0
        def seekable(self): return True
        def readable(self): return True
        def tell(self): return self.at
        def seek(self, to, whence=0):
            self.at = to + (0, self.at, SIZE)[whence]
            return self.at
        def readinto(self, into):
            n = min(len(into), SIZE - self.at)
            if n <= 0:
                return 0
            with urllib.request.urlopen(urllib.request.Request(ARCHIVE, headers={"Range": f"bytes={self.at}-{self.at + n - 1}"}), timeout=120) as f:
                if f.status != 206:
                    raise SystemExit("the archive's server does not give parts of it")
                got = f.read()
            into[:len(got)] = got
            self.at += len(got)
            return len(got)
    FROM.mkdir(parents=True, exist_ok=True)
    z = zipfile.ZipFile(io.BufferedReader(Far(), 4 << 20))
    for name in [f"100STYLE/{w.split('_')[0]}/{w}.bvh" for w in (*WALKS, STILL)] + ["100STYLE/Frame_Cuts.csv"]:
        (FROM / Path(name).name).write_bytes(z.read(name))
        print("RECORDED:", name)


# ---- the recordings --------------------------------------------------------------------------------------------------------
def about(axis, degrees):
    """Turns about one of the axes (0 x, 1 y, 2 z), a matrix for every angle."""
    a = np.radians(np.asarray(degrees, float))
    R, i, j = np.zeros(a.shape + (3, 3)), (axis + 1) % 3, (axis + 2) % 3
    R[..., axis, axis] = 1
    R[..., i, i] = R[..., j, j] = np.cos(a)
    R[..., j, i] = np.sin(a)
    R[..., i, j] = -R[..., j, i]
    return R


def read(name):
    """Every joint's turn from the T-pose and its place (metres), a picture after the other, between the T-poses."""
    head, body = (FROM / f"{name}.bvh").read_text().split("MOTION")
    names, parent, offset, up, end = [], [], [], [], False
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
    rows = np.array([row.split() for row in body.strip().split("\n")[2:]], float)
    style, kind = name.split("_")
    table = [line.split(",") for line in (FROM / "Frame_Cuts.csv").read_text().strip().split("\n")]
    cut = next(r for r in table if r[0] == style)
    rows = rows[int(cut[table[0].index(kind + "_START")]):int(cut[table[0].index(kind + "_STOP")])]
    angles = rows[:, 3:].reshape(len(rows), -1, 3)
    own = about(1, angles[..., 0]) @ about(0, angles[..., 1]) @ about(2, angles[..., 2])
    turns, places = {}, {}
    for i, n in enumerate(names):
        p = names[parent[i]] if parent[i] >= 0 else None
        turns[n] = own[:, i] if p is None else turns[p] @ own[:, i]
        places[n] = rows[:, :3] / 100 if p is None else places[p] + turns[p] @ np.array(offset[i])
    return turns, places


def smooth(x, s):
    """Smoothed over time, s pictures wide."""
    k = np.arange(-int(3 * s) - 1, int(3 * s) + 2)
    w = np.exp(-k ** 2 / 2 / s ** 2)
    p = len(k) // 2
    y = np.pad(x, ((p, p),) + ((0, 0),) * (x.ndim - 1), mode="edge")
    return sum(y[i:len(y) - 2 * p + i] * v for i, v in enumerate(w / w.sum()))


def angles(R):
    """Degrees about y, x and -z, in the order the body's hips and back are turned."""
    return np.degrees(np.stack([np.arctan2(R[:, 0, 2], R[:, 2, 2]), np.arcsin(np.clip(-R[:, 1, 2], -1, 1)), -np.arctan2(R[:, 1, 0], R[:, 1, 1])], 1))


def turned(a):
    return about(1, a[:, 0]) @ about(0, a[:, 1]) @ about(2, -a[:, 2])


# ---- the body --------------------------------------------------------------------------------------------------------------
class Body:
    """Its joints and what its controls do (body.txt)."""
    def __init__(self):
        self.joint, self.does = {}, {}
        for line in (OUT / "body.txt").read_text().split("\n"):
            w = line.split()
            if w and w[0] == "bone":
                self.joint[w[1]] = np.array(w[3:6], float)
            if w and w[0] == "control" and w[2] != "move":
                self.does.setdefault(w[1], []).append((w[2], np.array(w[3:6], float), float(w[6]), float(w[7])))

    def weight(self, control, degrees, bone=0):
        """The weight for so many degrees, shared by the control's bones in the back."""
        parts = self.does[control]
        plus, minus = (sum(p[k] for p in parts) if control.startswith("back") else parts[bone][k] for k in (2, 3))
        return np.where(degrees > 0, degrees / plus, -degrees / minus if minus else 0).clip(-1, 1)


def spin(axis, degrees):
    a = np.radians(degrees)[:, None, None]
    x, y, z = axis / np.linalg.norm(axis)
    k = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + np.sin(a) * k + (1 - np.cos(a)) * k @ k


unit = lambda v: v / np.linalg.norm(v, axis=-1, keepdims=True)


JOINTS = ("armForward", "armOut", "armTurn", "elbowBend", "forearmTurn", "wristBend", "wristSide")


class Arm:
    """An arm of the body, for finding the weights that hold it as another is held."""
    def __init__(self, body, side):
        J, s = body.joint, side[0]
        self.names = [c + side for c in JOINTS]
        # (a bone's turns follow each other as in body.txt)
        self.order = [(c, *p) for c in [f"shoulderUp{side}", f"shoulderForward{side}", *self.names] for p in body.does[c]]
        self.upper, self.fore = unit(J[s + "Forearm"] - J[s + "UpperArm"]), unit(J[s + "Hand"] - J[s + "Forearm"])
        self.hand = unit(J[s + "Finger2"] - J[s + "Hand"])
        self.hinge = unit(np.cross(self.upper, self.fore))
        self.across = unit(np.cross(self.hand, J[s + "Finger1"] - J[s + "Finger4"]))

    def placed(self, chest, shoulder, x):
        w = shoulder | {c: x[:, i] for i, c in enumerate(self.names)}
        own = {b: np.broadcast_to(np.eye(3), (len(x), 3, 3)) for b in ("Clavicle", "UpperArm", "Forearm", "Hand")}
        for c, bone, axis, plus, minus in self.order:
            own[bone[1:]] = own[bone[1:]] @ spin(axis, np.where(w[c] > 0, w[c] * plus, -w[c] * minus))
        U = chest @ own["Clavicle"] @ own["UpperArm"]
        F = U @ own["Forearm"]
        return U, F, F @ own["Hand"]

    def fit(self, chest, shoulder, U, F, H, way=None):
        """Weights that turn the upper arm, the forearm and the hand as U, F and H; way: only the upper arm pointing there."""
        def off(x):
            u, f, h = self.placed(chest, shoulder, x)
            if way is not None:
                return np.concatenate([u @ self.upper - way, 0.02 * x], 1)
            return np.concatenate([2 * (u - U) @ self.upper, 0.7 * (u - U) @ self.hinge, 2 * (f - F) @ self.fore, 0.7 * (h - H) @ self.hand, 0.7 * (h - H) @ self.across, 0.04 * x], 1)
        x, one = np.zeros((len(chest), 7)), np.eye(7)
        low = np.array([-1, -1, -1, 0, -1, -1, -1.0])
        for _ in range(12):
            r = off(x)
            A = np.stack([(off(x + 1e-4 * one[k]) - r) / 1e-4 for k in range(7)], 2)
            A[:, :, [k for k in range(7) if way is not None and k > 1]] = 0
            x = np.clip(x + np.linalg.solve(np.swapaxes(A, 1, 2) @ A + 1e-5 * one, -np.swapaxes(A, 1, 2) @ r[:, :, None])[:, :, 0].clip(-0.25, 0.25), low, 1)
        return x, np.degrees(np.linalg.norm(((self.placed(chest, shoulder, x)[1] - F) @ self.fore), axis=1)) if way is None else None


    def collar(self, chest, shoulder):
        """The collar bone's turn (the shoulder's own controls; what raising the arm adds to it is left out)."""
        R = np.broadcast_to(np.eye(3), (len(chest), 3, 3))
        for c, bone, axis, plus, minus in self.order:
            if bone.endswith("Clavicle") and c in shoulder:
                R = R @ spin(axis, np.where(shoulder[c] > 0, shoulder[c] * plus, -shoulder[c] * minus))
        return chest @ R

    def points(self, chest, shoulder, upper, fore, hand, palm):
        """Weights that make the upper arm, the forearm, the hand and its palm point these ways (talking.py)."""
        rest = self.across if self.names[0].endswith("Left") else -self.across      # (out of the palm)
        def off(x):
            u, f, h = self.placed(chest, shoulder, x)
            return np.concatenate([2 * (u @ self.upper - upper), 2.5 * (f @ self.fore - fore), 0.8 * (h @ self.hand - hand), 0.8 * (h @ rest - palm), 0.06 * x], 1)
        x, one = np.zeros((len(chest), 7)), np.eye(7)
        x[:, 3] = 0.15
        low = np.array([-1, -1, -1, 0, -1, -1, -1.0])
        for _ in range(16):
            r = off(x)
            A = np.stack([(off(x + 1e-4 * one[k]) - r) / 1e-4 for k in range(7)], 2)
            x = np.clip(x + np.linalg.solve(np.swapaxes(A, 1, 2) @ A + 1e-4 * one, -np.swapaxes(A, 1, 2) @ r[:, :, None])[:, :, 0].clip(-0.25, 0.25), low, 1)
        return x, np.degrees(np.linalg.norm(off(x)[:, 3:6] / 2.5, axis=1))


# ---- one made into the other -----------------------------------------------------------------------------------------------
def mean(R):
    """The turn in the middle of many."""
    u, _, v = np.linalg.svd(R.mean(0))
    return u @ np.diag([1, 1, np.linalg.det(u @ v)]) @ v


class Standing:
    """How he holds himself just standing: what is measured of it is how he was measured, and is taken off everywhere."""
    def __init__(self, body):
        G, W = read(STILL)
        z = G["Hips"][:, :, 2].mean(0)
        G = {n: mean(about(1, -np.degrees(np.arctan2(z[0], z[2]))) @ R)[None] for n, R in G.items()}
        self.hips, self.chest, self.head = angles(G["Hips"])[0], angles(between(G, "Hips", "Chest4"))[0], angles(between(G, "Chest4", "Head"))[0]
        self.collar, self.arm = {}, {}
        chest = turned(np.array([[0, BACK, 0.0]]))
        for side, m in (("Left", 1), ("Right", -1)):
            self.collar[side] = (np.swapaxes(G["Chest4"], 1, 2) @ G[side + "Collar"])[0] @ [m, 0, 0]
            # The upper arm hangs as his does; the elbow a little bent, the palm to the thigh, as the body's own at rest.
            arm, shoulder = Arm(body, side), {f"shoulderUp{side}": np.array([SHOULDERS]), f"shoulderForward{side}": np.zeros(1)}
            x, _ = arm.fit(chest, shoulder, None, None, None, G[side + "Shoulder"] @ np.array([m, 0, 0.0]))
            x[:, 2:] = 0
            x[:, 3] = body.weight("elbowBend" + side, np.array([ELBOW]))
            self.arm[side] = [np.swapaxes(G[side + n], 1, 2)[0] @ R[0] for n, R in zip(("Shoulder", "Elbow", "Wrist"), arm.placed(chest, shoulder, x))]


between = lambda G, a, b: np.swapaxes(G[a], 1, 2) @ G[b]
HEEL, BALL, FLAT = np.array([0, -0.1135, -0.05]), np.array([0, -0.0969983, 0.1915]), 0.1185      # beside the recorded ankle, metres; its height
BACK, SHOULDERS, ELBOW, OUTWARDS = 1.3, -0.40, 3.0, 6.0                           # the body's own way of standing (moves.py): its back's bend, how far down its shoulders are,
                                                                     # the elbows; walking, the feet


def fitted(name, body, still):
    G, W = read(name)
    J, out = body.joint, {}
    legs = np.linalg.norm(J["LCalf"] - J["LThigh"]) + np.linalg.norm(J["LFoot"] - J["LCalf"])
    size = legs / 0.869581
    # The path: the hips' way without the sway of the steps, and which way it goes.
    path = smooth(W["Hips"][:, [0, 2]], 26)
    path += path - smooth(path, 26)                                  # (smoothing cuts the corners: what it cut is given back)
    v = np.gradient(path, 1 / RATE, axis=0)
    speed = np.hypot(*v.T)
    heading = smooth(np.unwrap(np.arctan2(v[:, 0], v[:, 1])), 6)
    turning = np.gradient(heading, 1 / RATE)
    level = about(1, -np.degrees(heading))
    beside = lambda p: (level @ np.stack([p[:, 0] - path[:, 0], p[:, 1], p[:, 2] - path[:, 1]], 1)[:, :, None])[:, :, 0]
    # The hips, the back, the head.
    hips = angles(level @ G["Hips"]) - still.hips * [0, 1, 1]
    chest = angles(between(G, "Hips", "Chest4")) - still.chest
    head = angles(between(G, "Chest4", "Head")) - still.head
    h = beside(W["Hips"])
    out["pelvisSide"], out["pelvisAhead"], out["pelvisUp"] = size * h[:, 0], size * h[:, 2], size * (h[:, 1] - FLAT) - (J["LThigh"][1] - J["LFoot"][1])
    out["pelvisTurn"], out["pelvisBend"], out["pelvisLean"] = hips.T
    out["headTurn"], out["headNod"], out["headTilt"] = head[:, 0], head[:, 1], -head[:, 2]
    chest[:, 1] += BACK
    for c, k in (("backTurn", 0), ("backBend", 1), ("backLean", 2)):
        out[c] = body.weight(c, chest[:, k])
    ours = turned(hips) @ turned(chest)
    worst = []
    for side, m in (("Left", 1), ("Right", -1)):
        c = between(G, "Chest4", side + "Collar") @ np.array([m, 0, 0.0])
        rises = lambda p: np.degrees(np.arctan2(p[..., 1], m * p[..., 0]))
        forward = lambda p: np.degrees(np.arctan2(p[..., 2], m * p[..., 0]))
        shoulder = {f"shoulderUp{side}": body.weight(f"shoulderUp{side}", rises(c) - rises(still.collar[side]) + 8 * SHOULDERS),
                    f"shoulderForward{side}": body.weight(f"shoulderForward{side}", forward(c) - forward(still.collar[side]))}
        x, far = Arm(body, side).fit(ours, shoulder, *(level @ G[side + n] @ C for n, C in zip(("Shoulder", "Elbow", "Wrist"), still.arm[side])))
        worst.append(np.percentile(far, 99))
        out |= {n: smooth(y, 1.5) for n, y in (shoulder | {n + side: y for n, y in zip(JOINTS, x.T)}).items()}
    # The feet: where each would be flat on the ground, turned back about what it stands on; how far its toes are up; how high it is.
    touches, on = {}, {}
    for side in ("Left", "Right"):
        A, R = W[side + "Ankle"], G[side + "Ankle"]
        heel, ball = A + R @ HEEL, A + R @ BALL
        z = R[:, :, 2]
        pitch, yaw = np.degrees(np.arcsin(z[:, 1])), np.arctan2(z[:, 0], z[:, 2])
        flat = about(1, np.degrees(yaw))
        pivot, rest = np.where(pitch[:, None] > 0, heel, ball), np.where(pitch[:, None] > 0, HEEL, BALL)
        at = beside(pivot - (flat @ rest[:, :, None])[:, :, 0])
        out["footSide" + side], out["footAhead" + side] = size * at[:, 0], size * at[:, 2] + (J["LThigh"] - J["Pelvis"])[2]
        toe = np.degrees(np.arctan2(*(J[side[0] + "Toe0"] - J[side[0] + "Foot"])[[0, 2]]))
        out["footTurn" + side] = np.degrees(np.remainder(yaw - heading + np.pi, 2 * np.pi) - np.pi) - toe
        out["footPitch" + side] = np.sign(pitch) * np.maximum(np.abs(pitch) - 1.5, 0)
        out["footLift" + side] = np.maximum(size * (pivot[:, 1] - np.where(pitch > 0, 0.004, 0.021)), 0)
        # On the ground: from the heel's coming to rest until the ball sets off.
        move = lambda p: smooth(np.linalg.norm(np.gradient(p, 1 / RATE, axis=0), axis=1), 0.7)
        rests = (np.minimum(move(heel), move(ball)) < 0.45) & (np.minimum(heel[:, 1], ball[:, 1] - 0.017) < 0.035)
        edges = np.flatnonzero(np.diff(np.r_[0, rests.astype(int), 0]))
        spans = [(a, b) for a, b in edges.reshape(-1, 2) if b - a > 8]
        touches[side], on[side] = [a for a, _ in spans], spans
    upright(out, turning / np.maximum(speed, 0.4))
    # Every step that is one: he walks (not runs, nor goes sideways), the feet after each other.
    steps, why = [], {}
    order = sorted([(t, 0) for t in touches["Left"]] + [(t, 1) for t in touches["Right"]])
    for (a, side), (b, other) in zip(order, order[1:]):
        lifts = [e for s, e in on[("Right", "Left")[side]] if s < a <= e]
        away = np.abs(hips[a:b, 0]).max() if b > a else 0
        fault = ("the same foot twice" if side == other else "too short or long" if not 0.28 < (b - a) / RATE < 0.85 else "no moment on both feet" if not lifts or not 0 < lifts[0] - a < 0.6 * (b - a) else
                 "too slow" if speed[a:b].min() < 0.40 else "aside" if away > 32 else "a turn on the spot" if np.abs(turning[a:b]).max() > 2.6 else "")
        why[fault] = why.get(fault, 0) + 1
        if not fault:
            steps.append((a, b - a, lifts[0] - a, side, speed[a:b].mean(), turning[a:b].mean()))
    print(f"RECORDED: {name}, {len(path) / RATE:.0f} s: {why.pop('', 0)} steps; left out: {why}; the forearms within {max(worst):.1f} degrees")
    return out, steps


# He swings his arms little, and in front of him: they are swung further, about the middle of an arm that hangs (degrees ahead).
SWUNG, ABOUT = {"armForward": 1.7, "elbow": 1.15}, -3.0
LEANS = 0.15                                                         # the share of his leaning into turns that is kept
NOD = 1.5                                                            # walking he looks a little ahead of him on the ground
HELD = ("back", "shoulder", "wrist", "forearm", "armOut", "armTurn", "pelvisBend")


def upright(out, bends):
    """Without his leaning into the turns: he was led round a small room, and lay into its bends by up to 15 degrees. Taken off is what
    lasts longer than a stride: of the hips' and the back's lean, and of the feet's going further out than the hips. bends: how
    much the way turns, radians a metre."""
    for c in ("pelvisLean", "backLean"):
        out[c] = out[c] - (1 - LEANS) * (smooth(out[c], 30) - out[c].mean())
    feet = (out["footSideLeft"] + out["footSideRight"]) / 2
    # (his feet are before and behind him on a way that bends: that much they are further in)
    ahead = (out["footAheadLeft"] ** 2 + out["footAheadRight"] ** 2) / 2
    off = smooth(feet - bends * ahead / 2, 30)
    for side in ("Left", "Right"):
        out["footSide" + side] = out["footSide" + side] - (1 - LEANS) * off
    out["pelvisSide"] = out["pelvisSide"] - smooth(out["pelvisSide"], 30)


def plain(name, all_, body):
    """One of the other walks without its manner: how he holds himself, and where he looks, as in the plain one."""
    out, steps = all_[name]
    like = all_[PLAIN][0]
    if name in ARMS:                                                 # the arms of steps that follow each other in another walk, step for step
        other, more = ARMS[name]
        theirs, them = all_[other]
        runs = [[them[0]]]
        for s in them[1:]:
            if s[0] != runs[-1][-1][0] + runs[-1][-1][1]:
                runs.append([])
            runs[-1].append(s)
        run = max(runs, key=len)
        arms = [c for c in out if c.startswith(("arm", "elbow", "forearm", "wrist", "shoulder"))]
        at = np.full(len(out["pelvisUp"]), np.nan)
        k = 0
        for a, n, _, side, *_ in steps:                              # (there and back again through the run)
            while run[k % len(run)][3] != side:
                k += 1
            t = run[k % len(run)]
            at[a:a + n] = t[0] + t[1] * np.arange(n) / n
            k += 1
        known = np.flatnonzero(~np.isnan(at))
        for i in np.flatnonzero(np.isnan(at)):                       # between the steps that are ones: on from the last
            before = known[known < i]
            at[i] = min(at[before[-1]] + i - before[-1], len(theirs["pelvisUp"]) - 1) if len(before) else at[known[0]]
        for c in arms:
            y = np.interp(at, np.arange(len(theirs[c])), theirs[c])
            swings = c.startswith(("armForward", "elbow"))
            out[c] = smooth(theirs[c].mean() + (y - theirs[c].mean()) * (more if swings else 1), 2.5)
    for c in out:
        if c.startswith("head"):                                     # (its nodding with the steps; where he looks is up to body_motion.h)
            out[c] = 5 * np.tanh(smooth(out[c] - smooth(out[c], 40), 4) / 5) + (NOD if c == "headNod" else 0)
        elif name != PLAIN and c.startswith(HELD):
            out[c] = out[c] - smooth(out[c], 40) + like[c].mean()
        if c.startswith("armOut"):                                   # (a little further from the thighs than his hung)
            out[c] = out[c] + 2 / body.does[c][-1][2]
        for part, more in SWUNG.items():
            if c.startswith(part):
                plus, minus = body.does[c][-1][2:]                       # (a weight is worth less one way than the other)
                angle = np.where(out[c] > 0, out[c] * plus, -out[c] * minus)
                angle = (ABOUT if part == "armForward" else angle.mean()) + (angle - angle.mean()) * more
                out[c] = body.weight(c, np.maximum(angle, 0) if minus == 0 else angle, -1)
    return out, steps


def main():
    if "--fetch" in sys.argv:
        fetch()
    body = Body()
    still = Standing(body)
    text, data, steps, start = [], [], [], 0
    all_ = {name: fitted(name, body, still) for name in WALKS}
    # Which way a foot points was measured from however he stood that time: walking straight on, they point a little outwards.
    for name in WALKS:
        out, found = all_[name]
        for side, m in (("Left", 1), ("Right", -1)):
            usual = np.mean([out["footTurn" + side][a:a + n].mean() for a, n, _, s, _, w in found if (s == 0) == (m == 1) and abs(w) < 0.4])
            rest = np.degrees(np.arctan2(*(body.joint[side[0] + "Toe0"] - body.joint[side[0] + "Foot"])[[0, 2]]))
            out["footTurn" + side] += m * OUTWARDS - rest - usual
    for name in WALKS:
        out, found = plain(name, all_, body)
        # Only the pictures of the steps, and a little after each for going over into another.
        wanted = np.zeros(len(out["pelvisUp"]), bool)
        for a, n, *_ in found:
            wanted[max(a - 2, 0):a + n + 24] = True
        names = list(out)
        whole = np.stack([out[n] for n in names], 1).astype(np.float32)
        for a, b in np.flatnonzero(np.diff(np.r_[0, wanted.astype(int), 0])).reshape(-1, 2):
            text.append(f"clip {name}_{a} walk {(b - a - 1) / RATE:.6g} {b - a} {start} 0 " + " ".join(names))
            data.append(whole[a:b].reshape(-1)); start += (b - a) * len(names)
            steps += [f"step {len(text) - 1} {t - a} {n} {off} {side} {v:.4f} {w:.4f}" for t, n, off, side, v, w in found if a <= t < b]
    np.concatenate(data).tofile(OUT / "walk.u8")
    (OUT / "walk.txt").write_text("# How he walks (tools/body/recorded.py), from the 100STYLE Dataset by Ian Mason, CC BY 4.0, https://ianxmason.github.io/100style\n"
                                  "# clip <name> <kind> <seconds> <moments> <where in walk.u8, floats> <marks> <channels>\n"
                                  "# step <clip> <moment its heel touches down> <moments until the other's does> <until the other foot is off the ground> <0 left, 1 right> <m/s> <radians/s, to the left>\n"
                                  + "\n".join(text + steps) + "\n")
    print(f"RECORDED: {len(steps)} steps, {start * 4 / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
