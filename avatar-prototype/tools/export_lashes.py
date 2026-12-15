"""Writes the eyelashes and the lids' shadow for the renderer: assets/core/render_ict/lashes.txt and lashes.u8.

    export_lashes.py

The lashes are single hairs, made here (hairs): 120 along each lid. Each grows from the lid's edge and runs on one of the
template's own lash cards (ICT-FaceKit, MIT; M_EyeLashes, three along each lid, 19 places by 6), so it has their curve and
length. The cards also say how a lash moves: for every blendshape the card's nearest part is taken as a stiff piece that
moves and turns, and the hair goes with it (a blink takes the upper lashes down by 17 mm). Until 15 Dec 2026 the cards
themselves were drawn, with hairs painted on them: seen edge on they were a comb over the eye, and the lower ones seemed to
grow from the skin under the lid.

  M_EyeOcclusion  a shell stretched over each eye's opening, a little in front of the eyeball; its rim lies on
                  vertices of the lids' edges. The shadow the lids throw on the eye.

What differs from person to person is where the lids are, and an avatar's files hold only the vertices that were drawn
before. So every vertex here is tied to vertices the avatar does have:

    place = sum over four anchors of weight * (the avatar's vertex) + scale * offset

  a hair       the two vertices of the lid's edge its root lies between; the offset is the hair itself, scaled by how wide
               this person's eye is against the template's;
  the shell    the nearest vertices of the lids and of the eyeball, the nearer the heavier; the rim's vertices
               lie on lid vertices and stay there.

The renderer does this sum when it loads an avatar (avatar_renderer.cpp, Impl::lashes), so avatars made
before this, and avatars made on either phone, get their lashes without being made again.

lashes.txt
    mesh <vertices> <indices> <blendshapes> <anchors per vertex>
    part lash|lidshade <first index> <index count>
    hairs <first vertex> <hairs> <points per hair>     each point two vertices (the strip's two sides), root to tip
    scale <first vertex> <vertex count> <anchor a> <anchor b> <distance between them in the template, metres>
lashes.u8, one array after the other, little-endian:
    offsets   float32  vertices x 3      renderer axes, metres
    anchors   int32    vertices x K      vertices of the avatar as drawn (uvs.f32's order)
    weights   float32  vertices x K
    uvs       float32  vertices x 2      a hair: which side of the strip (-1, 1), root 0 to tip 1; the shell:
                                         millimetres from the upper lid's edge, millimetres from the lower lid's
    colours   uint8    vertices x 4      a hair: red is how strongly it shows, green half its width in tenths of a
                                         millimetre; the shell: red is how much of the shadow there is (none at the
                                         corners of the eye), green how far inside the rim a point is (0 on the rim, 1 a
                                         millimetre in: that much of it is drawn nearer the camera, clear of the eyeball)
    indices   uint32
    deltas    float32  blendshapes x vertices x 3
"""
from __future__ import annotations

import sys
from collections import Counter
from pathlib import Path

import numpy as np
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
from scipy.spatial import cKDTree

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.export_scn import TO_SCN  # noqa: E402
from avatarproto.pack import read_pack  # noqa: E402
from avatarproto.templates import get_template  # noqa: E402

K = 4
CORNER_REACH = 4.0              # millimetres from a corner of the eye over which the lids' shadow sets in
STRANDS = 40                    # hairs per card of the template; three cards lie over each other along a lid
POINTS = 8                      # along a hair


def lid_line(roots: np.ndarray, u: np.ndarray) -> np.ndarray:
    """Points along a lid's edge (19 roots, inner corner first) at u in 0..1 of its length, on a smooth curve."""
    from scipy.interpolate import CubicSpline
    s = np.r_[0.0, np.cumsum(np.linalg.norm(np.diff(roots, axis=0), axis=1))]
    return CubicSpline(s / s[-1], roots, axis=0)(u), s / s[-1]


def hairs(cards: np.ndarray, upper: bool, seed: int):
    """The hairs of one lid, in the renderer's axes (x to the avatar's left, y up, z forward), metres. cards: the lid's three
    cards, 3 x 19 places along the lid (inner corner first) x 6 from root to tip x 3. Returns where the roots are along the
    lid, and for every hair and point: where along the lid it is tied, its place, its half width (mm), how strongly it shows
    and how far towards the tip it is.

    Each hair runs on a card's surface, so it has the template's curve and length: the upper ones out over the eye with their
    tips turned up, the lower ones down the cheek; thin, tapering, leaning a little, every third towards its neighbour;
    each layer shorter at its ends, at another place of the lid in each. This is how the hairs painted on the cards
    looked, which the user liked better than straighter, denser ones after the person's own (tried on 15 Dec 2026)."""
    from scipy.ndimage import map_coordinates
    rng = np.random.default_rng(seed)
    roots = cards[0, :, 0]
    _, at = lid_line(roots, np.array([0.0, 1.0]))
    t = np.linspace(0, 1, POINTS)
    ties, points, half = [], [], []
    for layer in range(len(cards)):
        for k in range(STRANDS):
            u = 0.015 + 0.97 * (k + rng.uniform(0.15, 0.85)) / STRANDS
            # The layers' short ends do not lie over each other: long hairs reach out at the corners too.
            length = np.interp((u + 0.37 * layer) % 1.0, [0.0, 0.12, 0.65, 0.9, 1.0], [0.35, 0.6, 1.0, 0.8, 0.5]) * rng.uniform(0.75, 1.0)
            lean = rng.normal(0.0, 0.012) + (0.01 if k % 3 == 0 else -0.004)
            bend = rng.normal(0.0, 0.01)
            over = np.clip(u + lean * t + bend * t * t, 0, 1)
            where = np.array([np.interp(over, at, np.arange(19)), t * length * 5])
            path = np.stack([map_coordinates(cards[layer, ..., d], where, order=2, mode="nearest") for d in range(3)], 1)
            if upper:
                # The cards hang down at the outer corner. There the hairs are turned up again, one layer more than the
                # others, so that the corner ends in a small open fan.
                turn = np.radians((62.0, 38.0, 22.0)[layer]) * np.interp(u, [0.62, 0.92], [0.0, 1.0])
                away = path - path[0]
                ahead = np.array([away[-1, 0], 0.0, away[-1, 2]])
                ahead /= max(np.linalg.norm(ahead), 1e-9)
                far, rise = away @ ahead, away[:, 1].copy()
                path += np.outer(far * (np.cos(turn) - 1) - rise * np.sin(turn), ahead)
                path[:, 1] += far * np.sin(turn) + rise * (np.cos(turn) - 1)
            path += lid_line(roots, np.array([u]))[0][0] - path[0]                       # its root on the lid's edge
            ties.append(np.full(POINTS, u)); points.append(path)
            half.append(rng.uniform(0.050, 0.068) * np.maximum((1 - t) ** 0.7, 0.2))
    ties, points, half = np.array(ties), np.array(points), np.array(half)
    n = len(points)
    strength = 1.0 if upper else 0.85                      # the lower lashes are finer
    strengths = np.repeat((strength * rng.uniform(0.8, 1.0, n))[:, None], POINTS, 1)
    tips = np.repeat(t[None], n, 0)
    # Where the hairs stand close together they darken the lid's edge: a soft line along it, in strips end to end, gone
    # towards the corners.
    strips = 5
    run = np.array([np.linspace(k / strips, (k + 1) / strips, POINTS) for k in range(strips)]) * (0.90 if upper else 0.74) + (0.07 if upper else 0.20)
    line = lid_line(roots, run.reshape(-1))[0].reshape(strips, POINTS, 3) + np.array([0, 0, 0.00005])
    fade = np.clip((run - run.min()) / 0.12, 0, 1) * np.clip((run.max() - run) / 0.08, 0, 1)
    return (at, np.r_[ties, run], np.r_[points, line], np.r_[half, np.full(run.shape, 0.095 if upper else 0.05)],
            np.r_[strengths, (0.85 if upper else 0.3) * fade], np.r_[tips, np.zeros_like(run)])


def stiff(card: np.ndarray, moved: np.ndarray):
    """The turn and shift that best carry the points of a piece of card to where a blendshape moves them."""
    a, b = card.mean(0), moved.mean(0)
    u, _, vt = np.linalg.svd((card - a).T @ (moved - b))
    flip = np.diag([1.0, 1.0, np.sign(np.linalg.det(vt.T @ u.T))])
    return vt.T @ flip @ u.T, a, b


def components(tris: np.ndarray, count: int) -> np.ndarray:
    g = coo_matrix((np.ones(len(tris) * 3), (np.r_[tris[:, 0], tris[:, 1], tris[:, 2]], np.r_[tris[:, 1], tris[:, 2], tris[:, 0]])),
                   shape=(count, count))
    return connected_components(g, directed=False)[1]


def point_to_polyline(p: np.ndarray, line: np.ndarray) -> np.ndarray:
    """Distance from each point to an open polyline."""
    best = np.full(len(p), np.inf)
    for a, b in zip(line[:-1], line[1:]):
        ab = b - a
        t = np.clip(((p - a) @ ab) / max(float(ab @ ab), 1e-18), 0.0, 1.0)
        best = np.minimum(best, np.linalg.norm(p - (a + t[:, None] * ab), axis=1))
    return best


def build(name: str = "ict") -> dict:
    tpl = get_template(name)
    P = tpl.points                                          # template axes, metres
    pack = read_pack(ROOT / "assets" / "core" / f"template_{name}.pack")
    src_v = pack["render_src_v"].astype(np.int64)           # the template vertex of every drawn vertex
    drawn_of = np.full(len(P), -1, np.int64)
    drawn_of[src_v[::-1]] = np.arange(len(src_v))[::-1]     # the first drawn vertex of a template vertex
    face = tpl.subset_vertices(tpl.skin)
    assert (drawn_of[face] >= 0).all()
    face_tree = cKDTree(P[face])

    vertices: list[int] = []            # template vertex of every vertex written here
    anchors, weights, uvs, colours, scales = [], [], [], [], []
    lash_tris, shell_tris = [], []
    own_place: dict[int, np.ndarray] = {}                  # the hairs' vertices, which the template does not have
    own_by: dict[int, np.ndarray] = {}
    hair_runs: list[tuple[int, int, int]] = []
    local: dict[int, int] = {}

    def add(v: int, anchor: np.ndarray, weight: np.ndarray, uv, colour) -> int:
        local[v] = len(vertices)
        vertices.append(v)
        anchors.append(anchor); weights.append(weight); uvs.append(uv); colours.append(colour)
        return local[v]

    lash_id, shell_id = tpl.subset_id("M_EyeLashes"), tpl.subset_id("M_EyeOcclusion")
    lash_all, shell_all = tpl.tris[tpl.tri_subset == lash_id], tpl.tris[tpl.tri_subset == shell_id]
    uv_of = {}
    for t, c in zip(tpl.tris[tpl.tri_subset == lash_id].reshape(-1), tpl.tri_corners[tpl.tri_subset == lash_id].reshape(-1)):
        uv_of[int(t)] = tpl.uv[c]
    label = components(np.concatenate([lash_all, shell_all]), len(P))

    for side, group in ((1.0, tpl.eyes[0]), (-1.0, tpl.eyes[1])):          # the eye at +x, then the one at -x
        eye = np.concatenate([tpl.subset_vertices(s) for s in group])
        assert np.sign(P[eye][:, 0].mean()) == side
        eye = eye[drawn_of[eye] >= 0]
        centre = P[eye].mean(0)
        first = len(vertices)
        corner_pair = None

        # ---- the lashes: one card after the other --------------------------------------------------------
        cards = [c for c in np.unique(label[np.unique(lash_all)]) if P[np.unique(lash_all)[label[np.unique(lash_all)] == c]][:, 0].mean() * side > 0]
        cards.sort(key=lambda c: -P[np.nonzero(label == c)[0]][:, 2].mean())      # upper cards first
        lid_cards: list[np.ndarray] = []
        for layer, c in enumerate(cards):
            v = np.array([x for x in np.unique(lash_all) if label[x] == c])
            U = np.array([uv_of[int(x)] for x in v])
            assert len(v) == 19 * 6, len(v)
            order = np.argsort(U[:, 0], kind="stable").reshape(19, 6)                       # columns along the lid
            assert (np.ptp(U[order, 0], axis=1) < 0.4 * np.ptp(U[:, 0]) / 18).all(), "the card is not a 19 x 6 grid"
            order = np.take_along_axis(order, np.argsort(-U[order, 1], axis=1), axis=1)     # root (largest v) first
            roots = v[order[:, 0]]
            dist, near = face_tree.query(P[roots])
            assert dist.max() < 1e-4, f"a lash root is {dist.max() * 1000:.2f} mm from the lid"
            if abs(P[roots[0], 0]) > abs(P[roots[-1], 0]):                                   # inner corner first
                order, roots, near = order[::-1], roots[::-1], near[::-1]
            upper = P[v][:, 2].mean() > centre[2] - 0.003
            if upper and corner_pair is None:
                corner_pair = (int(drawn_of[face[near[0]]]), int(drawn_of[face[near[-1]]]), float(np.linalg.norm(P[roots[0]] - P[roots[-1]])))
            lid_cards.append(v[order])                                                       # 19 x 6 template vertices
            if layer % 3 == 0:
                edge = [int(drawn_of[face[k]]) for k in near]
            if len(lid_cards) < 3:
                continue
            grids, lid_cards = lid_cards, []
            grid = grids[0]                                                                  # the first says how all move
            card = P[grid] @ TO_SCN.T
            at, ties, points, half, strength, tips = hairs(np.stack([P[g] @ TO_SCN.T for g in grids]), upper, 11 + layer + (50 if side < 0 else 0))
            # Per blendshape and place along the lid: how the card moves there, as a stiff piece (the column and its neighbours).
            by = tpl.blend_offsets[:, grid].astype(np.float64) @ TO_SCN.T                   # shapes x 19 x 6 x 3
            pieces = [[None if not np.abs(by[s, max(c - 1, 0):c + 2]).max() > 1e-7 else
                       stiff(card[max(c - 1, 0):c + 2, :4].reshape(-1, 3), (card + by[s])[max(c - 1, 0):c + 2, :4].reshape(-1, 3))
                       for c in range(19)] for s in range(len(by))]
            first_hair = len(vertices)
            for i in range(len(points)):
                for q in range(POINTS):
                    c = int(np.clip(np.searchsorted(at, ties[i, q]) - 1, 0, 17))
                    f = float(np.clip((ties[i, q] - at[c]) / (at[c + 1] - at[c]), 0, 1))
                    anchor, weight = np.array([edge[c], edge[c + 1], edge[c], edge[c]]), np.array([1 - f, f, 0.0, 0.0])
                    shape_by = by[:, c, 0] * (1 - f) + by[:, c + 1, 0] * f                  # the root stays on the lid
                    away = points[i, q] - (points[i, 0] if ties[i, 0] == ties[i, -1] else points[i, q])
                    for s in range(len(by)):
                        for k, part in ((c, 1 - f), (c + 1, f)):
                            if pieces[s][k] is not None:
                                shape_by[s] = shape_by[s] + part * ((pieces[s][k][0] - np.eye(3)) @ away)
                    for sign in (-1.0, 1.0):
                        local_count = len(vertices)
                        vertices.append(-1)
                        anchors.append(anchor); weights.append(weight); uvs.append((sign, tips[i, q]))
                        colours.append((int(round(255 * strength[i, q])), int(np.clip(round(half[i, q] * 10 * 255), 1, 255)), 0, 255))
                        own_place[local_count] = points[i, q]
                        own_by[local_count] = shape_by
                base = first_hair + i * POINTS * 2
                for q in range(POINTS - 1):
                    a = base + 2 * q
                    lash_tris.append(np.array([[a, a + 1, a + 2], [a + 2, a + 1, a + 3]]))
            hair_runs.append((first_hair, len(points), POINTS))
        assert corner_pair is not None
        scales.append((first, len(vertices) - first, *corner_pair))

        # ---- the shell over the eye's opening ------------------------------------------------------------
        st = np.array([t for t in shell_all if P[t[0], 0] * side > 0])
        sv = np.unique(st)
        edges = Counter()
        for t in st:
            for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
                edges[(min(a, b), max(a, b))] += 1
        rim_edges = [e for e, n in edges.items() if n == 1]
        rim = np.unique(rim_edges)
        # The rim as a loop, cut at the two corners of the eye into the upper lid's edge and the lower lid's.
        nxt: dict[int, list[int]] = {}
        for a, b in rim_edges:
            nxt.setdefault(a, []).append(b); nxt.setdefault(b, []).append(a)
        loop = [int(rim[0])]
        while True:
            step = [x for x in nxt[loop[-1]] if len(loop) < 2 or x != loop[-2]]
            if step[0] == loop[0]:
                break
            loop.append(int(step[0]))
        assert len(loop) == len(rim)
        ax = np.abs(P[loop][:, 0])
        i0, i1 = int(np.argmin(ax)), int(np.argmax(ax))
        lo, hi = min(i0, i1), max(i0, i1)
        half_a, half_b = loop[lo:hi + 1], loop[hi:] + loop[:lo + 1]
        upper_rim, lower_rim = (half_a, half_b) if P[half_a][:, 2].mean() > P[half_b][:, 2].mean() else (half_b, half_a)
        d_up = point_to_polyline(P[sv], P[upper_rim]) * 1000.0
        d_lo = point_to_polyline(P[sv], P[lower_rim]) * 1000.0
        d_rim = np.minimum(d_up, d_lo)
        d_corner = np.minimum(np.linalg.norm(P[sv] - P[loop[i0]], axis=1), np.linalg.norm(P[sv] - P[loop[i1]], axis=1)) * 1000.0
        t = np.clip(d_corner / CORNER_REACH, 0.0, 1.0)
        shadow = t * t * (3 - 2 * t)

        pool = np.concatenate([face, eye])                              # what the shell is tied to
        tree = cKDTree(P[pool])
        dist, near = tree.query(P[sv], k=K)
        for i, v in enumerate(sv):
            w = 1.0 / (dist[i] ** 2 + (5e-5) ** 2) ** 2
            add(int(v), drawn_of[pool[near[i]]], w / w.sum(), (d_up[i], d_lo[i]),
                (int(round(255 * shadow[i])), int(round(255 * min(d_rim[i] / 1.0, 1.0))), 0, 255))
        shell_tris.append(np.array([[local[int(x)] for x in t] for t in st]))

    vertices_a = np.array(vertices)
    anchors_a = np.array(anchors, np.int32)
    weights_a = np.array(weights, np.float32)
    rest = P[src_v] @ TO_SCN.T                                           # the template as drawn
    place = P[vertices_a] @ TO_SCN.T
    for i, at in own_place.items():
        place[i] = at
    offsets = place - np.einsum("vk,vkd->vd", weights_a.astype(np.float64), rest[anchors_a])
    uv_a = np.array(uvs, np.float32)
    lash_i, shell_i = np.concatenate(lash_tris), np.concatenate(shell_tris)
    deltas = (tpl.blend_offsets[:, vertices_a].astype(np.float64) @ TO_SCN.T).astype("<f4")
    for i, by in own_by.items():
        deltas[:, i] = by
    deltas[np.abs(deltas) < 1e-7] = 0
    return {"vertices": vertices_a, "offsets": offsets.astype("<f4"), "anchors": anchors_a.astype("<i4"), "weights": weights_a.astype("<f4"),
            "uvs": uv_a.astype("<f4"), "colours": np.array(colours, np.uint8), "lash": lash_i.astype("<u4"), "shell": shell_i.astype("<u4"),
            "deltas": deltas, "scales": scales, "hairs": hair_runs, "shapes": len(tpl.blend_names)}


def write(data: dict, out: Path) -> None:
    n = len(data["vertices"])
    lines = [f"mesh {n} {data['lash'].size + data['shell'].size} {data['shapes']} {K}",
             f"part lash 0 {data['lash'].size}", f"part lidshade {data['lash'].size} {data['shell'].size}"]
    lines += [f"hairs {first} {count} {points}" for first, count, points in data["hairs"]]
    for first, count, a, b, apart in data["scales"]:
        lines.append(f"scale {first} {count} {a} {b} {apart:.6f}")
    (out / "lashes.txt").write_text("\n".join(lines) + "\n")
    with open(out / "lashes.u8", "wb") as f:
        for key in ("offsets", "anchors", "weights", "uvs", "colours"):
            f.write(data[key].tobytes())
        f.write(np.concatenate([data["lash"].reshape(-1), data["shell"].reshape(-1)]).astype("<u4").tobytes())
        f.write(data["deltas"].tobytes())


def main() -> None:
    data = build()
    out = ROOT / "assets" / "core" / "render_ict"
    write(data, out)
    n = len(data["vertices"])
    print(f"wrote {out / 'lashes.txt'} and lashes.u8 ({(out / 'lashes.u8').stat().st_size / 1e6:.2f} MB): {n} vertices, "
          f"{sum(h[1] for h in data['hairs'])} lashes, {data['shell'].shape[0]} shell triangles; eye widths in the template "
          + ", ".join(f"{s[4] * 1000:.1f} mm" for s in data["scales"]))


if __name__ == "__main__":
    main()
