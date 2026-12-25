"""The body's movements, keyed by hand in Blender (no recording of anybody is in them), and written for the renderer.

    /Applications/Blender.app/Contents/MacOS/Blender -b --factory-startup --disable-autoexec -P tools/body/moves.py

-> assets/core/body/moves.txt, moves.u8 (read by filament_renderer/body_moves.h) and out/body_blend/moves.blend, where every
movement is an action of the object "movements": one curve a channel, with Blender's own handles.

A channel is a control of the body (poses.py), its value the weight; or one of the pelvis, head and feet below, metres and
degrees. The legs have no channels: at run time they are solved from the pelvis and from where the feet stand
(body_motion.h). Kinds: `loop` (goes round), `step` (0 to 1 is one stride of the left leg, its heel touching down at 0; the
right side is the left half a stride later), `jump` (its marks: down, off, land, caught), `once` (a gesture over the rest), `aside` (what he does by himself now and then
while he stands). The marks of `konus` part it into what the renderer strings together anew every time."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from common import *  # noqa: E402, F403
from poses import controls
from reach import Arms
from rig import Rig

RATE = 60
FREE = ["pelvisSide", "pelvisAhead", "pelvisUp", "pelvisTurn", "pelvisLean", "pelvisBend", "headTurn", "headNod", "headTilt",
        "footPitchLeft", "footPitchRight", "footLiftLeft", "footLiftRight"]
rig = Rig().stood()
arms = Arms(rig)
WHOLE = {}                                                       # degrees at 1 and at -1 of a control, over its bones
for name, bone, axis, plus, minus in controls(rig):
    if name.startswith("back"):
        WHOLE[name] = (WHOLE.get(name, (0, 0))[0] + plus, WHOLE.get(name, (0, 0))[1] + minus)
    elif not (name.startswith("arm") and bone.endswith("Clavicle")) and not (name.startswith("shoulderUp") and bone.endswith("UpperArm")):
        WHOLE.setdefault(name, (plus, minus))
# The parts of an arm do not set off together: the upper arm leads, the hand and the fingers are drawn after it (seconds).
LATE = {"shoulder": -0.05, "arm": 0.0, "elbow": 0.035, "forearm": 0.05, "wrist": 0.085, "finger": 0.10}
FINGERS = ("index", "middle", "ring", "little", "thumb")
clips = {}


def lateness(channel):
    for start, late in LATE.items():
        if channel.startswith(start):
            return late
    return LATE["finger"] if channel.startswith(FINGERS) else 0.0


def deg(**angles):
    """Weights for degrees: deg(armForwardLeft=20)."""
    return {n: (a / WHOLE[n][0] if a > 0 else -a / WHOLE[n][1] if a < 0 else 0.0) for n, a in angles.items()}


def both(**values):
    return {n + s: v for n, v in values.items() for s in ("Left", "Right")}


class Clip:
    def __init__(self, name, kind, length, marks=()):
        self.name, self.kind, self.length, self.marks, self.keys = name, kind, length, marks, {}
        clips[name] = self

    def key(self, t, late=1.0, **values):
        for c, v in values.items():
            self.keys.setdefault(c, {})[round(t + late * lateness(c), 4)] = float(v)

    def pose(self, t, *parts, late=1.0):
        for p in parts:
            self.key(t, late, **p)

    def hold(self, t0, t1, *parts, late=1.0):
        self.pose(t0, *parts, late=late)
        self.pose(t1, *parts, late=late)


# ---- hands ---------------------------------------------------------------------------------------------------------------
def fingers(side, index=0.0, middle=0.0, ring=0.0, little=0.0, thumb=None, spread=0.0, **more):
    """How each finger is held: 0 at ease, 1 closed, -1 straight."""
    out = {}
    for name, v in (("index", index), ("middle", middle), ("ring", ring), ("little", little)):
        out[f"{name}Close{side}"] = max(v, 0.0)
        out[f"{name}Curl{side}"] = min(v, 0.0)
        out[f"{name}Bend{side}"] = min(v, 0.0) * 0.45
    out |= {f"indexSide{side}": spread, f"middleSide{side}": 0.0, f"ringSide{side}": spread * 0.8, f"littleSide{side}": spread * 1.2}
    out |= {f"thumb{k}{side}": 0.0 for k in ("Close", "Across", "Forward", "Curl")}
    out |= {f"thumb{k}{side}": v for k, v in (thumb or {}).items()}
    return out | {k + side: v for k, v in more.items()}


AWAY, IN, UP = dict(Across=-0.8, Curl=-0.6), dict(Close=1.0), dict(Across=-1.0, Curl=-1.0)
open_ = lambda s: fingers(s, -0.6, -0.55, -0.5, -0.5, dict(Across=-0.5, Curl=-0.3), 0.35)
flat = lambda s: fingers(s, -1, -1, -1, -1, dict(Across=-0.2, Curl=-0.4), 0.0)
wide = lambda s: fingers(s, -1, -1, -1, -1, AWAY, 0.8)
fist = lambda s: fingers(s, 1, 1, 1, 1, IN)
ease = lambda s: fingers(s, 0.05, 0.1, 0.12, 0.14)
m = lambda side, v: [-v[0], v[1], v[2]] if side == "Right" else list(v)          # written for the left, mirrored for the right


def arm(side, place, palm, along, elbow=None, **k):
    return arms.to(side, m(side, place), m(side, palm), m(side, along), None if elbow is None else m(side, elbow), **k)


NONE = {f"{c}{s}": 0.0 for s in ("Left", "Right") for c in ("armForward", "armOut", "armTurn", "elbowBend", "forearmTurn", "wristBend", "wristSide", "shoulderUp", "shoulderForward")}
none = lambda side: {k: v for k, v in NONE.items() if k.endswith(side)}


LOW = -0.40                                                       # the shoulders let down, of the 8 degrees they can


# ---- standing: 28 seconds, seven breaths, the weight going from one leg to the other and back ------------------------------
def idle():
    c = Clip("idle", "loop", 28.0)
    # The weight: on the left leg, over to the right, a moment on both. The hip of the leg that carries goes up and out,
    # the shoulders tilt the other way, the free knee gives.
    for t, on in ((0.0, 0.15), (2.4, 0.85), (6.8, 1.0), (10.3, 0.80), (12.4, -0.70), (13.2, -0.95), (18.6, -1.0), (22.0, -0.72), (24.6, -0.10), (26.4, 0.06)):
        c.key(t, pelvisSide=0.062 * on, pelvisLean=-8.6 * on, pelvisTurn=-6.0 * on, pelvisUp=-0.004 - 0.013 * abs(on))
        c.pose(t + 0.18, deg(backLean=10.2 * on, backTurn=4.0 * on, armOutLeft=3.4 + 1.8 * on, armOutRight=3.4 - 1.8 * on))
        c.pose(t + 0.35, deg(armForwardLeft=0.5 - 3.6 * on, armForwardRight=2.5 + 3.6 * on, elbowBendLeft=9.0 - 5.0 * on, elbowBendRight=11.0 + 6.0 * on))
    for t, ahead in ((0, 0.0), (4.6, 0.007), (9.1, -0.003), (12.2, 0.010), (16.4, 0.002), (20.9, -0.004), (25.0, 0.004)):
        c.key(t, pelvisAhead=ahead, pelvisBend=-90 * ahead)
    # Breathing: in over 1.6 s, out over 2.4; no two as deep. The chest opens, the shoulders are lifted with it.
    for k, deep in enumerate((1.0, 0.86, 1.12, 0.9, 1.3, 0.8, 0.95)):
        c.pose(4 * k, deg(backBend=1.3), both(shoulderUp=LOW, shoulderForward=0.05))
        c.pose(4 * k + 1.6, deg(backBend=1.3 - 1.9 * deep), both(shoulderUp=LOW + 0.16 * deep, shoulderForward=0.05 - 0.09 * deep))
        c.pose(4 * k + 2.0, deg(backBend=1.3 - 1.8 * deep), both(shoulderUp=LOW + 0.15 * deep, shoulderForward=0.05 - 0.085 * deep))
    # The head: rests, goes to something, rests there.
    for t0, t1, turned, nod, tilt in ((0.0, 2.9, 0.0, 0.0, 0.6), (3.5, 7.7, 5.5, -1.2, 2.6), (8.2, 11.6, 1.0, 1.8, 0.4), (12.4, 16.0, -6.5, 0.4, -2.8), (16.5, 19.9, -1.2, -1.6, -1.4), (20.6, 24.2, 3.4, 2.4, -0.4), (25.0, 27.4, -0.6, 0.6, 0.8)):
        c.hold(t0, t1, dict(headTurn=turned, headNod=nod, headTilt=tilt))
    # The hands are never quite still: a finger at a time.
    for side, seed in (("Left", 3), ("Right", 8)):
        for n, name in enumerate(("index", "middle", "ring", "little")):
            for k in range(9):
                t = 28 * (k + 0.5) / 9 + 0.10 * n + 0.6 * np.sin(1.7 * k + seed)
                c.key(t, **{f"{name}Close{side}": 0.06 + 0.05 * np.sin(2.4 * k + 0.55 * n + seed) + 0.015 * n})
        for k in range(6):
            t = 28 * (k + 0.3) / 6 + 0.5 * np.sin(2.1 * k + seed)
            c.key(t, **{f"thumbClose{side}": 0.10 + 0.10 * np.sin(1.9 * k + seed), f"wristBend{side}": 0.03 * np.sin(2.7 * k + seed), f"forearmTurn{side}": 0.03 * np.sin(1.3 * k + 2 * seed)})
    # Once the right hand works its fingers, thumb over the tips.
    for k, name in enumerate(("index", "middle", "ring", "little")):
        c.key(17.0 + 0.16 * k, **{f"{name}CurlRight": 0.0}); c.key(17.35 + 0.16 * k, **{f"{name}CurlRight": 0.34}); c.key(17.95 + 0.14 * k, **{f"{name}CurlRight": 0.0})
    c.key(17.0, thumbAcrossRight=0.0); c.key(17.4, thumbAcrossRight=0.30); c.key(18.0, thumbAcrossRight=0.12); c.key(18.5, thumbAcrossRight=0.0)


# ---- walking: one stride at three speeds -----------------------------------------------------------------------------------
def walk(name, v, turn, drop, side, low, high_, ahead, lean, chest, fore, aft, bent, bend, roll, off, high, hand):
    """v metres a second; pelvis: degrees it turns and drops, metres it goes sideways, its height over standing
    at its lowest (both feet down) and highest, and ahead; lean of the trunk and turn
    of the chest, degrees; the arm: degrees ahead and behind, the elbow's least and most; the foot: toes up at touch-down, heel
    up at toe-off, how high it is carried; hand: how closed."""
    c = Clip(name, "step", 1.0, (v,))
    # (what repeats with each step is keyed for both steps, what changes side with its sign turned)
    for q, a, b in ((0.0, 1.0, 1), (0.13, 0.62, 1), (0.25, 0.04, 1), (0.38, -0.62, 1)):
        for half, sign in ((0, 1), (0.5, -1)):
            c.key(q + half, 0, pelvisTurn=-turn * a * sign)
            c.pose(q + half + 0.03, deg(backTurn=(turn + chest) * a * sign), late=0)
            c.key(q + half + 0.02, 0, headTurn=-chest * a * sign * 0.9)
    for q, a in ((0.02, 0.0), (0.10, -0.85), (0.16, -1.0), (0.30, -0.42), (0.44, -0.12)):
        for half, sign in ((0, 1), (0.5, -1)):
            c.key(q + half, 0, pelvisLean=drop * a * sign)
            c.pose(q + half + 0.03, deg(backLean=-0.8 * drop * a * sign + 1.0 * np.sin(2 * np.pi * (q - 0.02)) * sign), late=0)
    for q, a in ((0.06, 0.0), (0.18, 0.72), (0.31, 1.0), (0.44, 0.70)):
        for half, sign in ((0, 1), (0.5, -1)):
            c.key(q + half, 0, pelvisSide=side * a * sign)
    # (still up as the heel comes down on a nearly straight leg, lowest just after, as the knee takes the weight)
    for q, a in ((0.0, 0.34), (0.075, 0.0), (0.18, 0.50), (0.305, 1.0), (0.42, 0.74)):
        for half in (0, 0.5):
            c.key(q + half, 0, pelvisUp=low + (high_ - low) * a)
    for q, a in ((0.02, 0.0), (0.16, 1.0), (0.27, 0.0), (0.39, -1.0)):
        for half in (0, 0.5):
            c.key(q + half, 0, pelvisAhead=ahead * a, pelvisBend=0.35 * lean - 0.8 * a, headNod=0.5 * a - lean)
            c.pose(q + half, deg(backBend=0.65 * lean + 1.1 * a), late=0)
    for i, s in enumerate(("Left", "Right")):
        half = 0.5 * i
        size = 1.0 if i == 0 else 0.86                                              # nobody swings both arms alike
        # The arm with the other side's leg: furthest back a little after its own heel touches down.
        for q, a in ((0.02, -aft), (0.14, -aft * 0.66), (0.27, (fore - aft) * 0.46), (0.41, fore * 0.80), (0.53, fore), (0.65, fore * 0.70), (0.79, (fore - aft) * 0.42), (0.91, -aft * 0.76)):
            c.pose(q + half, deg(**{f"armForward{s}": a * size}), late=0)
        for q, a in ((0.06, 0.0), (0.18, 0.08), (0.34, 0.45), (0.50, 0.92), (0.59, 1.0), (0.72, 0.66), (0.88, 0.16)):
            c.pose(q + half, deg(**{f"elbowBend{s}": bent + (bend - bent) * a * size}), late=0)
        for q, a in ((0.05, 0.0), (0.30, 0.55), (0.56, 1.0), (0.80, 0.45)):
            c.pose(q + half, deg(**{f"armOut{s}": 4.4 - 1.6 * a, f"armTurn{s}": 4 * a * fore / 16, f"forearmTurn{s}": 5 * a - 2}), late=0)
            c.key(q + half, 0, **{f"shoulderForward{s}": (a - 0.5) * 0.024 * (fore + aft) / 2, f"shoulderUp{s}": LOW + 0.05 * a})
        # The hand is dragged: bent back as the arm goes ahead, forward as it goes back; the fingers open as it swings out.
        for q, a in ((0.10, -0.5), (0.28, 1.0), (0.44, 0.7), (0.60, -0.4), (0.78, -1.0), (0.93, -0.8)):
            c.pose(q + half, deg(**{f"wristBend{s}": -a * 0.2 * (fore + aft)}), late=0)
        for n, f in enumerate(("index", "middle", "ring", "little")):
            for q, a in ((0.10, 0.0), (0.36, 0.7), (0.62, 1.0), (0.86, 0.3)):
                c.key(q + half + 0.015 * n, 0, **{f"{f}Close{s}": hand * (0.75 + 0.12 * n) + 0.05 * a})
        c.key(0.1 + half, 0, **{f"thumbClose{s}": hand}); c.key(0.6 + half, 0, **{f"thumbClose{s}": hand + 0.08})
        # The foot: down on the heel, flat, the heel off, over the toes; the heel goes on up behind him while the knee bends,
        # then the foot is carried close over the ground and the toes come up again.
        for q, a in ((0.0, roll), (0.045, roll * 0.55), (0.10, 0), (0.22, 0), (0.33, -0.035 * off), (0.42, -0.13 * off), (0.50, -0.36 * off), (0.56, -0.64 * off), (0.62, -0.94 * off), (0.66, -off),
                     (0.72, -0.84 * off), (0.79, -0.45 * off), (0.85, -0.06 * off), (0.90, 0.5 * roll), (0.96, roll)):
            c.key(q + half, 0, **{f"footPitch{s}": a})
        for q, a in ((0.0, 0), (0.30, 0), (0.62, 0), (0.66, 0.4 * high), (0.72, high), (0.79, 0.8 * high), (0.85, 0.85 * high), (0.91, 0.90 * high), (0.96, 0.55 * high)):
            c.key(q + half, 0, **{f"footLift{s}": a})


# ---- the jump, a quarter of a metre high (body_motion.h stretches its parts for other heights) -----------------------------
def jump():
    DOWN, OFF, LAND, CAUGHT, END = 0.58, 0.83, 1.29, 1.50, 2.35
    c = Clip("jump", "jump", END, (DOWN, OFF, LAND, CAUGHT))
    up = (OFF + LAND) / 2
    # Down: first the hips go back and the chest forward; the arms are thrown back as it reaches the bottom; then from the
    # hips up through knees and ankles, the arms ahead of it all.
    for t, back, bend, ahead in ((0, 0, 0, 0), (0.14, 1, 2, -0.004), (0.40, 19, 24, -0.075), (DOWN, 24, 31, -0.100), (0.70, 15, 19, -0.062), (OFF, -4, 2, 0.0), (up - 0.08, -6, -1, 0.01),
                                 (up + 0.08, 0, 3, 0.0), (LAND, 9, 10, -0.018), (CAUGHT, 21, 26, -0.085), (1.62, 20, 23, -0.078), (1.92, 7, 7, -0.022), (2.16, -1.2, -0.8, 0.004), (END, 0, 0, 0)):
        c.pose(t, deg(backBend=back), dict(pelvisBend=bend, pelvisAhead=ahead), late=0)
    for t, nod in ((0, 0), (0.40, -28), (DOWN, -36), (OFF, -1), (up, 3), (LAND, -8), (CAUGHT, -27), (1.95, -8), (END, 0)):
        c.key(t, headNod=nod)
    for side, size, late in (("Left", 1.0, 0.0), ("Right", 0.94, 0.018)):
        for t, forward, elbow, out in ((0, 0, 0, 0), (0.12, 7, 9, 2), (0.36, -26, 16, 7), (0.53, -46, 20, 11), (0.62, -34, 26, 9), (0.73, 34, 50, 7), (OFF, 96, 66, 11), (up - 0.05, 122, 52, 17),
                                       (up + 0.10, 104, 44, 24), (LAND, 62, 42, 24), (CAUGHT, 17, 44, 15), (1.66, -7, 34, 10), (1.90, -11, 17, 5), (2.14, 3, 9, 2), (END, 0, 0, 0)):
            c.pose(t + (late if 0 < t < END else 0), deg(**{f"armForward{side}": forward * size, f"elbowBend{side}": elbow, f"armOut{side}": out}), late=0)
        for t, a in ((0, 0), (0.30, 6), (0.56, -9), (0.68, 26), (OFF, 14), (up, -16), (LAND, -10), (CAUGHT + 0.03, 24), (1.75, -4), (END, 0)):
            c.pose(t, deg(**{f"wristBend{side}": -a}), late=0)
        for t, a in ((0, 0), (0.5, 0.12), (OFF, 0.30), (LAND, 0.22), (CAUGHT, 0.0), (1.9, 0.06), (END, 0)):
            c.key(t, 0, **{f"shoulderUp{side}": a})
        for n, f in enumerate(("index", "middle", "ring", "little")):
            for t, a in ((0, 0), (0.45, 0.20), (0.72, 0.42), (OFF, 0.30), (up, -0.12), (LAND, -0.22), (CAUGHT, 0.16), (1.9, 0.10), (END, 0)):
                c.key(t + (0.012 * n if 0 < t < END else 0), 0, **{f"{f}Close{side}": max(a, 0) + 0.02 * n * (0 < t < END), f"{f}Curl{side}": min(a, 0) * 2})
        for t, a in ((0, 0), (up, -0.5), (LAND, -0.6), (CAUGHT, 0), (END, 0)):
            c.key(t, 0, **{f"thumbAcross{side}": a})
    # The heels leave the ground last; in the air the feet hang, and it is the toes that find the ground first.
    for t, a in ((0, 0), (0.70, 0), (0.76, -12), (OFF, -52), (OFF + 0.10, -46), (up, -32), (LAND - 0.05, -24), (LAND, -22), (LAND + 0.075, 0), (END, 0)):
        c.key(t, 0, footPitchLeft=a, footPitchRight=a)


# ---- gestures: one-shots, laid over standing or walking --------------------------------------------------------------------
def gesture(name, length):
    return Clip(name, "once", length)


def wave():
    c, s = gesture("salla", 3.3), "Right"
    out_ = arm(s, (0.42, -0.02, 0.17), (0.10, 0.05, 1), (0.42, 1, 0.02), (0.31, -0.42, 0.10))
    in_ = arm(s, (0.27, 0.01, 0.20), (0.05, 0.05, 1), (-0.30, 1, 0.02), (0.31, -0.42, 0.10))
    c.pose(0, none(s), ease(s))
    c.pose(0.28, deg(armForwardRight=14, elbowBendRight=62, armOutRight=8), dict(wristBendRight=0.25))
    c.pose(0.62, in_, open_(s))
    for t, p in ((0.86, out_), (1.12, in_), (1.38, out_), (1.65, in_), (1.93, out_), (2.22, {k: 0.55 * in_[k] + 0.45 * out_[k] for k in in_})):
        c.pose(t, p)
    c.pose(2.35, open_(s))
    c.pose(2.72, deg(armForwardRight=16, elbowBendRight=52, armOutRight=6), dict(wristBendRight=-0.12))
    c.pose(3.2, none(s), ease(s))
    for t, a in ((0, 0), (0.6, 1), (2.2, 0.9), (3.1, 0)):
        c.pose(t, deg(backLean=2.2 * a, backTurn=-3 * a), dict(headTilt=3.5 * a, headNod=-1.5 * a))


def point():
    c, s = gesture("goster", 2.9), "Right"
    p = arm(s, (0.12, -0.19, 0.50), (-0.55, -0.8, 0), (0.42, 0.05, 1), (0.25, -0.40, 0.22), turned=0.12)
    q = arm(s, (0.14, -0.21, 0.42), (-0.55, -0.8, 0), (0.42, 0.14, 1), (0.27, -0.44, 0.16), turned=0.12)
    hand = fingers(s, -1, 0.95, 1, 1, IN)
    c.pose(0, none(s), ease(s))
    c.pose(0.30, deg(armForwardRight=12, elbowBendRight=70, armTurnRight=10), fingers(s, 0.35, 0.5, 0.55, 0.6, dict(Close=0.4)))
    c.pose(0.62, p, hand); c.pose(0.78, q); c.pose(1.25, q); c.pose(1.42, p); c.pose(1.58, q); c.hold(1.6, 2.0, q, hand)
    c.pose(2.42, deg(armForwardRight=10, elbowBendRight=50), fingers(s, 0.1, 0.35, 0.4, 0.4, dict(Close=0.3)))
    c.pose(2.8, none(s), ease(s))
    for t, a in ((0, 0), (0.25, -0.3), (0.62, 1), (2.0, 0.8), (2.8, 0)):
        c.pose(t, deg(backTurn=6 * a, backBend=3 * a), dict(headNod=2 * a, headTurn=-4 * a))


def shrug():
    c = gesture("omuz", 2.5)
    c.pose(0, NONE, ease("Left"), ease("Right"))
    for s, late in (("Left", 0.0), ("Right", 0.03)):
        up = arm(s, (0.40, -0.40, 0.27), (0.10, 1, 0.15), (0.75, 0.05, 0.8), (0.27, -0.45, -0.02)) | {f"shoulderUp{s}": 0.48}
        c.pose(0.24 + late, {k: 0.35 * v for k, v in up.items()} | {f"shoulderUp{s}": -0.10})
        c.hold(0.58 + late, 1.05, up, wide(s)); c.pose(1.25, {k: 0.93 * v for k, v in up.items()} | {f"shoulderUp{s}": 0.38})
        c.pose(1.75, {k: 0.36 * v for k, v in up.items()} | {f"shoulderUp{s}": -0.10}, open_(s)); c.pose(2.35, none(s), ease(s))
    for t, a in ((0, 0), (0.58, 1), (1.2, 1), (2.2, 0)):
        c.pose(t, deg(backLean=-1.5 * a, backBend=-1.5 * a), dict(headTilt=-7 * a, headNod=-2 * a, headTurn=3 * a))


def count():
    c, s = gesture("say", 6.2), "Right"
    p = arm(s, (0.23, -0.10, 0.27), (0.12, 0.05, 1), (0.02, 1, 0.05), (0.27, -0.45, 0.10))
    c.pose(0, none(s), ease(s))
    c.pose(0.30, deg(armForwardRight=14, elbowBendRight=74, armOutRight=6), fist(s))
    tuck = dict(Close=1.0)
    shows = [fingers(s, -1, 1, 1, 1, tuck, 0.0), fingers(s, -1, -1, 1, 1, tuck, 0.55, middleSide=-0.3), fingers(s, -1, -1, -1, 1, tuck, 0.4), fingers(s, -1, -1, -1, -1, dict(Across=0.75, Curl=0.75), 0.4), wide(s)]
    c.pose(0.66, p, fist(s))
    for k, hand in enumerate(shows):
        t = 0.98 + 0.86 * k
        nudge = {**p, "elbowBendRight": p["elbowBendRight"] + 0.035, "wristBendRight": p["wristBendRight"] + 0.05}
        c.pose(t - 0.16, nudge); c.pose(t + 0.02, p)
        c.hold(t, t + 0.58, hand, late=0)
        c.key(t - 0.10, headNod=0.3); c.key(t + 0.06, headNod=2.2); c.key(t + 0.35, headNod=0.3)
    c.pose(5.15, p); c.pose(5.66, deg(armForwardRight=12, elbowBendRight=46), open_(s)); c.pose(6.08, none(s), ease(s))
    c.key(0, headNod=0, headTilt=0); c.key(0.8, headTilt=2.5); c.key(5.1, headTilt=2.0); c.key(6.1, headNod=0, headTilt=0)


def thumb():
    c, s = gesture("begen", 2.7), "Right"
    p = arm(s, (0.17, -0.27, 0.37), (-1, 0, 0.12), (-0.15, 0.02, 1), (0.26, -0.44, 0.13))
    q = arm(s, (0.17, -0.31, 0.33), (-1, 0, 0.12), (-0.15, 0.02, 1), (0.26, -0.45, 0.10))
    c.pose(0, none(s), ease(s)); c.pose(0.28, deg(armForwardRight=8, elbowBendRight=60), fingers(s, 0.6, 0.65, 0.7, 0.7, dict(Close=0.6)))
    c.hold(0.55, 1.95, fingers(s, 1, 1, 1, 1, UP), late=0)
    c.pose(0.44, q); c.pose(0.64, p); c.pose(0.85, {k: 0.5 * p[k] + 0.5 * q[k] for k in p}); c.pose(1.75, {k: 0.6 * p[k] + 0.4 * q[k] for k in p})
    c.pose(2.2, deg(armForwardRight=8, elbowBendRight=44), fingers(s, 0.3, 0.35, 0.4, 0.4, dict(Close=0.2))); c.pose(2.6, none(s), ease(s))
    for t, nod in ((0, 0), (0.45, -2), (0.68, 6), (0.95, -1), (1.2, 4), (1.5, 0), (2.6, 0)):
        c.key(t, headNod=nod)
    c.key(0, headTilt=0); c.key(0.7, headTilt=-3); c.key(1.9, headTilt=-3); c.key(2.6, headTilt=0)


def okay():
    c, s = gesture("tamam", 2.8), "Right"
    p = arm(s, (0.25, -0.12, 0.28), (0.15, 0.0, 1), (0.10, 1, 0.05), (0.28, -0.45, 0.10))
    hand = fingers(s, 0, -0.55, -0.7, -0.8, dict(Forward=0.12, Across=0.14, Curl=0.20), 0.0, ringSide=0.4, littleSide=0.8) | {"indexBendRight": 0.50, "indexCurlRight": 0.12}
    c.pose(0, none(s), ease(s)); c.pose(0.30, deg(armForwardRight=12, elbowBendRight=68, armOutRight=5), open_(s))
    c.pose(0.62, p); c.hold(0.60, 1.95, hand, late=0)
    c.pose(0.86, {**p, "elbowBendRight": p["elbowBendRight"] - 0.03}); c.pose(1.10, p); c.pose(1.9, p)
    c.pose(2.3, deg(armForwardRight=10, elbowBendRight=48), open_(s)); c.pose(2.7, none(s), ease(s))
    for t, nod in ((0, 0), (0.6, -1), (0.86, 5), (1.15, 0), (2.7, 0)):
        c.key(t, headNod=nod)


def think():
    c = gesture("dusun", 5.2)
    r = arm("Right", (0.018, -0.182, 0.108), (-0.25, 0.25, -1), (-0.55, 0.85, -0.10), (0.15, -0.44, 0.17))
    l = arm("Left", (0.04, -0.455, 0.185), (-0.1, 0.45, -1), (-1, -0.05, 0.05), (0.27, -0.46, 0.05))
    chin = fingers("Right", 0.22, 0.62, 0.72, 0.78, dict(Forward=0.35, Across=0.2, Curl=0.1))
    c.pose(0, NONE, ease("Left"), ease("Right"))
    c.pose(0.42, {k: 0.55 * v for k, v in l.items()}); c.hold(0.86, 4.25, l, fingers("Left", 0.1, 0.15, 0.18, 0.2, dict(Close=0.2)))
    c.pose(0.55, {k: 0.55 * v for k, v in r.items()}, fingers("Right", 0.1, 0.3, 0.4, 0.4)); c.hold(1.05, 4.05, r, chin)
    for k, t in enumerate((1.7, 2.0, 2.3, 2.6)):                                     # the index taps
        c.key(t, 0, indexCloseRight=(0.22, 0.10)[k % 2])
    c.pose(4.5, {k: 0.45 * v for k, v in r.items()}, open_("Right")); c.pose(4.62, {k: 0.5 * v for k, v in l.items()}, open_("Left"))
    c.pose(5.08, NONE, ease("Left"), ease("Right"), late=0.5)
    for t, a, tilt in ((0, 0, 0), (1.0, 1, 1), (2.7, 0.8, 0.7), (3.5, 1.05, 1.1), (4.2, 1, 0.8), (5.1, 0, 0)):
        c.pose(t, deg(backBend=3 * a, backTurn=4 * a), dict(headTurn=8 * a, headNod=-3 * a, headTilt=5 * tilt))


def clap():
    c = gesture("alkis", 3.2)
    def at(gap, side):
        return arm(side, (gap + 0.030, -0.29 + (0.012 if side == "Left" else -0.012), 0.33), (-1, 0.0, 0.1), (-0.02, 0.62, 0.8), (0.27, -0.45, 0.10))
    near, far = {s: at(0.0, s) for s in ("Left", "Right")}, {s: at(0.095, s) for s in ("Left", "Right")}
    for s in ("Left", "Right"):
        c.pose(0, none(s), ease(s)); c.pose(0.26, {k: 0.5 * v for k, v in far[s].items()}, open_(s)); c.pose(0.48, far[s], fingers(s, -1, -1, -1, -1, dict(Across=-0.7, Curl=-0.5), 0.0))
        for k in range(8):
            t = 0.64 + 0.245 * k
            c.pose(t, near[s], late=0); c.pose(t + 0.03, near[s], late=0); c.pose(t + 0.135, far[s], late=0)
        c.pose(2.72, {k: 0.45 * v for k, v in far[s].items()}, open_(s)); c.pose(3.1, none(s), ease(s))
    for t, a in ((0, 0), (0.6, 1), (2.4, 1), (3.1, 0)):
        c.pose(t, deg(backBend=2.5 * a), dict(headNod=-1.5 * a, headTilt=2 * a))


def ripple():
    """Every finger by itself: down one after the other, up again, then each tip to the thumb."""
    c = gesture("parmaklar", 7.4)
    for s, late in (("Left", 0.0), ("Right", 0.0)):
        p = arm(s, (0.20, -0.17, 0.30), (0.05, 0.05, 1), (0.02, 1, 0.08), (0.28, -0.45, 0.10))
        c.pose(0, none(s), ease(s)); c.pose(0.35, {k: 0.55 * v for k, v in p.items()}, open_(s)); c.pose(0.75, p, wide(s)); c.pose(6.55, p, wide(s))
        c.pose(6.95, {k: 0.45 * v for k, v in p.items()}, open_(s)); c.pose(7.3, none(s), ease(s))
        names = ("index", "middle", "ring", "little")
        straight = wide(s)
        def one(f, t, shut):
            a = dict(Close=0.92, Curl=0.0, Bend=0.0) if shut else {k: straight[f"{f}{k}{s}"] for k in ("Close", "Curl", "Bend")}
            c.key(t, 0, **{f"{f}{k}{s}": v for k, v in a.items()})
        for n, f in enumerate(names):                                               # twice down and up, little finger first
            order = 3 - n
            for turn_ in range(2):
                t = 1.0 + 1.25 * turn_
                one(f, t + 0.12 * order, False); one(f, t + 0.12 * order + 0.24, True); one(f, t + 0.62 + 0.12 * order, True); one(f, t + 0.62 + 0.12 * order + 0.24, False)
        for n, f in enumerate(names):                                               # each to the thumb and back
            t = 3.75 + 0.62 * n
            one(f, t, False); one(f, t + 0.52, False)
            c.key(t + 0.24, 0, **{f"{f}Close{s}": 0.10, f"{f}Bend{s}": 0.55, f"{f}Curl{s}": 0.18}); c.key(t + 0.32, 0, **{f"{f}Close{s}": 0.10, f"{f}Bend{s}": 0.55, f"{f}Curl{s}": 0.18})
            across = (0.14, 0.40, 0.62, 0.85)[n]
            c.key(t + 0.24, 0, **{f"thumbAcross{s}": across, f"thumbForward{s}": 0.14 + 0.05 * n, f"thumbCurl{s}": 0.20}); c.key(t + 0.32, 0, **{f"thumbAcross{s}": across, f"thumbForward{s}": 0.14 + 0.05 * n, f"thumbCurl{s}": 0.20})
            c.key(t + 0.50, 0, **{f"thumbAcross{s}": across * 0.5, f"thumbForward{s}": 0.05, f"thumbCurl{s}": -0.1})
    for t, nod, tilt in ((0, 0, 0), (0.9, 6, 2), (3.4, 5, -2), (6.3, 5, 2), (7.3, 0, 0)):
        c.key(t, headNod=nod, headTilt=tilt)


# ---- what somebody does who stands and waits: one now and then, never asked for (body_motion.h, `aside`) ---------------------
def aside(name, length):
    return Clip(name, "aside", length)


def loosen():
    """The shoulders rolled back, one a little after the other, and the neck stretched."""
    c = aside("gevset", 4.6)
    for side, late, size in (("Left", 0.0, 1.0), ("Right", 0.12, 0.92)):
        for t, up, fore in ((0, 0, 0), (0.45, 0.16, 0.42), (0.85, 0.62, 0.10), (1.25, 0.40, -0.72), (1.75, -0.12, -0.55), (2.5, -0.05, -0.12), (4.5, 0, 0)):
            c.pose(t + (late if 0 < t < 4.5 else 0), {f"shoulderUp{side}": up * size, f"shoulderForward{side}": fore * size}, deg(**{f"armOut{side}": 9 * max(up, 0), f"elbowBend{side}": 26 * max(up, 0), f"armForward{side}": 8 * fore}))
    for t, back in ((0, 0), (0.5, 3.5), (1.3, -7), (1.9, -4), (2.9, 0), (4.5, 0)):
        c.pose(t, deg(backBend=back))
    for t, tilt, turn_, nod in ((0, 0, 0, 0), (0.9, 0, 0, 3), (1.7, -2, 0, -5), (2.5, 13, 4, 2), (3.0, 14, 5, 3), (3.8, -3, -1, 0), (4.5, 0, 0, 0)):
        c.key(t, headTilt=tilt, headTurn=turn_, headNod=nod)


def clasp():
    """The hands laid into each other in front, for a while."""
    c = aside("kavustur", 9.0)
    r_ = arm("Right", (0.030, -0.590, 0.165), (-0.10, 0.25, -1), (-0.80, -0.60, 0.05), (0.27, -0.44, 0.02))
    l_ = arm("Left", (0.028, -0.572, 0.198), (-0.10, 0.10, -1), (-0.80, -0.60, 0.05), (0.27, -0.44, 0.02))
    half = lambda p, k: {n: k * v for n, v in p.items()}
    round_ = lambda s: fingers(s, 0.20, 0.26, 0.30, 0.34, dict(Across=0.25, Forward=0.10))
    c.pose(0, NONE, ease("Left"), ease("Right"))
    c.pose(0.50, half(r_, 0.55), deg(armOutRight=5)); c.pose(0.62, half(l_, 0.50), deg(armOutLeft=6))
    c.pose(1.05, r_, round_("Right")); c.pose(1.25, l_, round_("Left"))
    # (now and then the fingers of the upper hand take hold anew)
    for t, k in ((2.6, 0.0), (2.95, 0.16), (3.4, 0.0), (5.4, 0.0), (5.8, 0.12), (6.3, 0.0)):
        c.key(t, **{f"{f}CloseLeft": v + k * w for f, v, w in (("index", 0.20, 0.7), ("middle", 0.26, 1.0), ("ring", 0.30, 1.0), ("little", 0.34, 0.8))})
    c.pose(7.4, r_, round_("Right")); c.pose(7.3, l_, round_("Left"))
    c.pose(7.95, half(l_, 0.42), deg(armOutLeft=6), open_("Left")); c.pose(8.10, half(r_, 0.42), deg(armOutRight=5), open_("Right"))
    c.pose(8.8, NONE, ease("Left"), ease("Right"), late=0.5)
    for t, a in ((0, 0), (1.2, 1), (7.3, 0.9), (8.8, 0)):
        c.pose(t, deg(backBend=2.2 * a), both(shoulderForward=0.10 * a))
    for t, turn_, nod in ((0, 0, 0), (0.8, 0, 6), (1.5, 0, 1), (3.2, 7, -1), (4.8, 7, -1), (5.6, -5, 1), (7.0, -4, 0), (8.8, 0, 0)):
        c.key(t, headTurn=turn_, headNod=nod)


def watch():
    """A look at the watch he has not got."""
    c, s = aside("saat", 3.8), "Left"
    p = arm(s, (0.060, -0.345, 0.300), (-0.05, -0.70, -0.70), (-1, 0.12, 0.10), (0.29, -0.45, 0.14))
    p["wristBendLeft"] *= 0.15
    c.pose(0, none(s), ease(s)); c.pose(0.42, deg(armForwardLeft=14, elbowBendLeft=64, armOutLeft=9), fingers(s, 0.15, 0.2, 0.25, 0.3))
    c.pose(0.85, p, fingers(s, 0.18, 0.26, 0.32, 0.36, dict(Close=0.2)))
    c.pose(1.05, {**p, "forearmTurnLeft": p["forearmTurnLeft"] - 0.06}); c.pose(2.05, p); c.pose(2.55, deg(armForwardLeft=9, elbowBendLeft=44, armOutLeft=7), open_(s)); c.pose(3.35, none(s), ease(s))
    for t, a in ((0, 0), (0.7, 1), (2.0, 1), (2.8, 0.1), (3.7, 0)):
        c.key(t, headNod=17 * a, headTurn=9 * a, headTilt=3 * a)
        c.pose(t, deg(backBend=4 * a, backTurn=4 * a))


def breath():
    """One deep breath: the chest opened, let go with the shoulders."""
    c = aside("nefes", 5.0)
    for t, a in ((0, 0), (1.5, 1), (1.95, 1.02), (2.9, -0.30), (3.6, -0.12), (4.9, 0)):
        c.pose(t, deg(backBend=-7.5 * a), both(shoulderUp=0.30 * a, shoulderForward=-0.42 * a), deg(**both(armOut=5 * max(a, 0), armForward=-5 * a)))
        c.key(t, headNod=-5 * a, pelvisUp=0.0)


# ---- the hands of somebody who talks: 18 seconds, over and over ------------------------------------------------------------
def talk():
    c = Clip("konus", "loop", 18.0, (0.0, 1.95, 5.75, 7.60, 10.25, 12.85, 15.90))        # (at a mark both hands are at rest)
    rest = {s: arm(s, (0.15, -0.50, 0.25), (-0.75, 0.45, -0.3), (-0.45, 0.10, 1), (0.25, -0.46, 0.02)) for s in ("Left", "Right")}
    soft = lambda s: fingers(s, 0.02, 0.10, 0.16, 0.20, dict(Across=-0.15))
    P = lambda s, *a: arm(s, *a, start=np.array(list(rest[s].values())))
    offer = {s: P(s, (0.24, -0.40, 0.34), (-0.25, 1, 0.05), (0.15, 0.15, 1)) for s in ("Left", "Right")}
    chop = {s: P(s, (0.14, -0.35, 0.33), (-1, 0.15, 0.0), (-0.10, 0.40, 1)) for s in ("Left", "Right")}
    chopped = {s: P(s, (0.14, -0.43, 0.35), (-1, 0.15, 0.0), (-0.10, 0.02, 1)) for s in ("Left", "Right")}
    apart = {s: P(s, (0.32, -0.38, 0.30), (-0.7, 0.6, 0.3), (0.30, 0.30, 1)) for s in ("Left", "Right")}
    self_ = {"Right": P("Right", (0.02, -0.34, 0.145), (-0.15, 0.1, -1), (-0.9, 0.45, 0.0))}
    pinch = {s: P(s, (0.17, -0.27, 0.32), (-0.55, 0.0, 0.8), (-0.15, 1, 0.35)) for s in ("Left", "Right")}
    precise = lambda s: fingers(s, 0, 0.12, 0.20, 0.26, dict(Forward=0.12, Across=0.14, Curl=0.20)) | {f"indexBend{s}": 0.50, f"indexCurl{s}": 0.12}
    L, R = "Left", "Right"
    for s in (L, R):
        c.pose(0, rest[s], soft(s))
    c.pose(0.55, offer[R], open_(R)); c.pose(1.00, {k: 0.8 * offer[R][k] + 0.2 * rest[R][k] for k in offer[R]}); c.pose(1.30, offer[R]); c.pose(1.95, rest[R], soft(R)); c.pose(1.8, rest[L], soft(L))
    c.pose(2.60, apart[L], open_(L)); c.pose(2.68, apart[R], open_(R)); c.hold(3.1, 3.4, apart[L], late=0.5); c.hold(3.15, 3.45, apart[R], late=0.5)
    c.pose(4.15, chop[R], flat(R)); c.pose(4.20, rest[L], soft(L)); c.pose(4.40, chopped[R]); c.pose(4.78, chop[R]); c.pose(5.02, chopped[R], flat(R)); c.pose(5.75, rest[R], soft(R))
    c.pose(5.6, rest[L]); c.pose(6.25, offer[L], open_(L)); c.pose(6.85, {k: 0.85 * offer[L][k] + 0.15 * rest[L][k] for k in offer[L]}, open_(L)); c.pose(7.60, rest[L], soft(L))
    c.pose(7.3, rest[R]); c.pose(8.05, self_[R], fingers(R, -0.15, -0.1, -0.05, 0.0, dict(Across=-0.3), 0.15)); c.hold(8.2, 8.85, self_[R]); c.pose(9.55, offer[R], open_(R)); c.pose(10.3, rest[R], soft(R))
    c.pose(10.1, rest[L]); c.pose(10.9, pinch[R], precise(R)); c.pose(11.18, {**pinch[R], "elbowBendRight": pinch[R]["elbowBendRight"] - 0.09}); c.pose(11.5, pinch[R]); c.pose(11.78, {**pinch[R], "elbowBendRight": pinch[R]["elbowBendRight"] - 0.09})
    c.pose(12.1, pinch[R], precise(R)); c.pose(12.85, rest[R], soft(R))
    c.pose(12.7, rest[L]); c.pose(13.4, chop[L], open_(L)); c.pose(13.45, chop[R], open_(R)); c.pose(13.66, chopped[L]); c.pose(13.70, chopped[R]); c.pose(14.2, apart[L], wide(L)); c.pose(14.24, apart[R], wide(R)); c.hold(14.4, 14.9, apart[L], late=0.4); c.hold(14.45, 14.95, apart[R], late=0.4)
    c.pose(15.8, rest[L], soft(L)); c.pose(15.9, rest[R], soft(R)); c.pose(16.6, {k: 0.45 * offer[L][k] + 0.55 * rest[L][k] for k in rest[L]}); c.pose(17.2, rest[L]); c.pose(17.0, rest[R])
    # The trunk goes with the hands.
    for t, turn_, lean, bend in ((0, 0, 0, 1.0), (0.6, 3.5, 0.6, 2.6), (1.9, 0.5, 0, 1.0), (2.65, 0, 0, -1.2), (4.4, 3.0, 0.8, 3.0), (5.05, 3.6, 0.8, 3.4), (6.3, -4.0, -0.8, 2.0), (7.6, -0.5, 0, 1.0), (8.2, 2.0, 0.5, -0.8), (9.5, 3.8, 0.4, 2.6), (11.2, 3.0, 0.8, 2.6),
                                 (12.9, 0, 0, 1.2), (13.68, 0, 0, 3.6), (14.3, 0, 0, -1.5), (15.9, 0, 0, 0.8), (16.7, -1.5, -0.3, 1.4)):
        c.pose(t, deg(backTurn=turn_, backLean=lean, backBend=bend))
    for t, turn_, nod, tilt in ((0, 0, 0, 0), (0.7, 1.5, 2.0, 1.5), (1.6, 0, 0.0, 0.5), (2.8, 0, -2.0, 0), (4.4, 0, 2.6, -1), (4.75, 0, 0.6, -1), (5.05, 0, 3.0, -1), (6.3, -2.5, 1.0, -2.2), (7.6, 0, 0, 0), (8.4, 1, -1.5, 2.6), (9.6, 1, 1.5, 1.0),
                                (11.2, 0, 2.2, 1.0), (11.5, 0, 0.6, 1.0), (11.8, 0, 2.6, 1.0), (13.0, 0, 0, 0), (13.7, 0, 3.4, 0), (14.4, 0, -2.4, 0), (15.9, 0, 0.5, -0.8), (16.7, -1.5, 0.8, -1.2)):
        c.key(t, headTurn=turn_, headNod=nod, headTilt=tilt)


# ---- into Blender's curves, and out of them --------------------------------------------------------------------------------
def curves(clip, ob):
    """The clip as an action: its keys on Blender's curves. Returns {channel: values at RATE}."""
    action = bpy.data.actions.new(clip.name)
    action.use_fake_user = True
    round_ = clip.kind in ("loop", "step")
    per = 1000.0 if clip.kind == "step" else RATE                                   # frames of Blender's a unit of the clip's time
    frames = 240 if clip.kind == "step" else int(round(clip.length * RATE)) + (0 if round_ else 1)
    out = {}
    for channel, keys in sorted(clip.keys.items()):
        line = action.fcurves.new(f'["{channel}"]')
        at = {}
        for t, v in keys.items():
            at[round(t % clip.length, 4) if round_ else min(max(t, 0.0), clip.length)] = v
        times = sorted(at)
        if round_:                                                                  # once more before and after, so that it closes
            points = [(t + clip.length * k, at[t]) for k in (-1, 0, 1) for t in times]
        else:
            points = [(t, at[t]) for t in times]
        line.keyframe_points.add(len(points))
        for p, (t, v) in zip(line.keyframe_points, points):
            p.co = (t * per, v)
            p.interpolation = "BEZIER"
            p.handle_left_type = p.handle_right_type = "AUTO_CLAMPED"
        line.auto_smoothing = "CONT_ACCEL"
        line.update()
        if max(abs(v) for v in at.values()) < 1e-6:
            continue
        step = clip.length * per / frames if round_ else per / RATE
        out[channel] = np.array([line.evaluate(i * step) for i in range(frames)], np.float32)
        if channel not in FREE:
            out[channel] = out[channel].clip(-1, 1)
        if channel not in ob:
            ob[channel] = 0.0
    return out


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    ob = bpy.data.objects.new("movements", None)
    bpy.context.scene.collection.objects.link(ob)
    idle()
    #     name          v    turn drop  side   up     ahead  lean chest fore aft bent bend roll off  high   hand
    walk("walkSlow",  0.60, 3.4, 3.2, 0.026, -0.016, 0.003, 0.008, 1.0, 2.6,  9,  12, 12,  22, 14, 54, 0.024, 0.12)
    walk("walk",      1.15, 5.0, 4.8, 0.021, -0.032, 0.006, 0.011, 1.8, 4.4, 17,  22, 13,  32, 21, 62, 0.029, 0.16)
    walk("walkFast",  1.75, 7.0, 5.6, 0.016, -0.056, 0.004, 0.015, 4.0, 6.4, 25,  29, 22,  54, 27, 66, 0.034, 0.26)
    jump()
    for make in (wave, point, shrug, count, thumb, okay, think, clap, ripple, talk, loosen, clasp, watch, breath):
        make()
    OUT.mkdir(parents=True, exist_ok=True)
    lines, data, start = [], [], 0
    for clip in clips.values():
        made = curves(clip, ob)
        names = list(made)
        values = np.stack([made[n] for n in names], 1)
        lines.append(f"clip {clip.name} {clip.kind} {clip.length:g} {len(values)} {start} {len(clip.marks)} " + " ".join(f"{x:g}" for x in clip.marks) + (" " if clip.marks else "") + " ".join(names))
        data.append(values.reshape(-1)); start += values.size
        print(f"MOVES: {clip.name}, {clip.length:g} s, {len(clip.keys)} channels, {sum(len(k) for k in clip.keys.values())} keys")
    np.concatenate(data).astype(np.float32).tofile(OUT / "moves.u8")
    (OUT / "moves.txt").write_text("# The body's movements (tools/body/moves.py): clip <name> <kind> <seconds> <moments> <where in moves.u8, floats> <marks> ... <channels>\n" + "\n".join(lines) + "\n")
    rig.armature()
    bpy.ops.wm.save_as_mainfile(filepath=str(BLEND / "moves.blend"))
    print(f"MOVES: {start * 4 / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
