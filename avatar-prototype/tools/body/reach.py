"""An arm put where a hand should be: the weights of its controls that bring the palm to a place, turned as asked.

For the movements keyed in moves.py. Places and directions are the avatars' (x to his left, y up, z ahead, metres, the
middle between the eyes at 0), for a body that stands at rest."""
from common import *  # noqa: F403
from poses import controls
from rig import turn

ARM = ["armForward", "armOut", "armTurn", "elbowBend", "forearmTurn", "wristBend", "wristSide", "shoulderUp", "shoulderForward"]
# What a weight costs: an arm comes to a place the easy way, the elbow low, the wrist nearly straight.
COST = np.array([0.10, 0.45, 0.25, 0.05, 0.22, 0.45, 0.5, 0.7, 0.6]) * 0.05


class Arms:
    def __init__(self, stood):
        self.rig = stood
        table = controls(stood)
        self.chain = {}
        for s, side in (("L", "Left"), ("R", "Right")):
            bones = [f"{s}Clavicle", f"{s}UpperArm", f"{s}Forearm", f"{s}Hand"]
            rows = [[(ARM.index(n[:-len(side)]), to_blender(np.array(axis)), plus, minus) for n, bone, axis, plus, minus in table
                     if bone == b and n.endswith(side) and n[:-len(side)] in ARM] for b in bones]
            hand, first = stood.at[f"{s}Hand"], stood.at[f"{s}Finger2"]
            self.chain[side] = ([stood.at[b] for b in bones], rows, (hand + first) / 2, stood.palm(s), unit(first - hand), stood.at[f"{s}Forearm"])

    def hand(self, side, w):
        """(the middle of the palm, out of the palm, along the fingers, the elbow), Blender's axes."""
        joints, rows, middle, palm, fingers, elbow = self.chain[side]
        R, t = np.eye(3), np.zeros(3)
        for k, (j, mine) in enumerate(zip(joints, rows)):
            own = np.eye(3)
            for c, axis, plus, minus in mine:
                own = own @ turn(axis, w[c] * plus if w[c] > 0 else -w[c] * minus)
            where = R @ j + t
            R = R @ own
            t = where - R @ j
            if k == 1:
                e = R @ elbow + t
        return R @ middle + t, R @ palm, R @ fingers, e

    def to(self, side, place, palm, fingers, elbow=None, turned=0.06, start=None):
        """{control: weight}; `side` "Left" or "Right"; `turned`: metres that a radian of a wrong turn counts for."""
        place, palm, fingers = to_blender(np.array(place, float)), unit(to_blender(np.array(palm, float))), to_blender(np.array(fingers, float))
        fingers = unit(fingers - palm * (fingers @ palm))
        low = np.array([-0.6, -0.2, -1, 0.0, -1, -0.9, -0.9, 0, -1])

        def miss(w):
            p, n, f, e = self.hand(side, w)
            r = [p - place, (n - palm) * turned, (f - fingers) * turned, w * COST]
            if elbow is not None:
                r.append((e - to_blender(np.array(elbow, float))) * 0.25)
            return np.concatenate(r)

        best = None
        for seed in ([0.2, 0.05, 0, 0.6, 0, 0, 0, 0, 0], [0.35, 0.1, 0.5, 0.7, 0.4, 0, 0, 0, 0], [0.15, 0.2, -0.5, 0.8, -0.4, 0, 0, 0, 0], start):
            if seed is None:
                continue
            w = np.array(seed, float)
            r, damp = miss(w), 1e-3
            for _ in range(60):
                J = np.stack([(miss(w + d) - r) / 1e-3 for d in np.eye(9) * 1e-3], 1)
                step = np.linalg.solve(J.T @ J + damp * np.diag(np.diag(J.T @ J) + 1e-9), -J.T @ r)
                y = np.clip(w + step, low, 1)
                q = miss(y)
                if q @ q < r @ r:
                    done = r @ r - q @ q < 1e-10
                    w, r, damp = y, q, max(damp * 0.3, 1e-7)
                    if done:
                        break
                else:
                    damp *= 6
            if best is None or r @ r < best[0]:
                best = (r @ r, w)
        p, n, f, _ = self.hand(side, best[1])
        off = np.linalg.norm(p - place) * 1000, np.degrees(np.arccos(np.clip(n @ palm, -1, 1))), np.degrees(np.arccos(np.clip(f @ fingers, -1, 1)))
        if off[0] > 25 or max(off[1:]) > 25:
            print("REACH: %s to %s: %.0f mm, palm %.0f, fingers %.0f degrees off" % (side, np.round(to_avatar(place), 2), *off))
        return {k + side: float(v) for k, v in zip(ARM, best[1])}
