"""Writes the eyelashes and the lids' shadow for the renderer: assets/core/render_ict/lashes.txt and lashes.u8.

    export_lashes.py [--check picture.png]

Both come with the template (ICT-FaceKit, MIT) and were hidden until now:

  M_EyeLashes     twelve cards (three layers along each upper lid, three along each lower), 19 x 6 vertices
                  each; the row at the root lies on vertices of the lid's edge.
  M_EyeOcclusion  a shell stretched over each eye's opening, a little in front of the eyeball; its rim lies on
                  vertices of the lids' edges.

The template's blendshapes move them with the lids (a blink takes the upper lashes down by 17 mm), so the
deltas are the template's own. What differs from person to person is where the lids are, and an avatar's
files hold only the vertices that were drawn before. So every vertex here is tied to vertices the avatar
does have:

    place = sum over four anchors of weight * (the avatar's vertex) + scale * offset

  a lash       its root's vertex on the lid's edge (weight 1); the offset is the lash itself, scaled by how wide
               this person's eye is against the template's;
  the shell    the nearest vertices of the lids and of the eyeball, the nearer the heavier; the rim's vertices
               lie on lid vertices and stay there.

The renderer does this sum when it loads an avatar (avatar_renderer.cpp, Impl::lashes), so avatars made
before this, and avatars made on either phone, get their lashes without being made again.

lashes.txt
    mesh <vertices> <indices> <blendshapes> <anchors per vertex>
    texture <width> <height>
    part lash|lidshade <first index> <index count>
    scale <first vertex> <vertex count> <anchor a> <anchor b> <distance between them in the template, metres>
lashes.u8, one array after the other, little-endian:
    offsets   float32  vertices x 3      renderer axes, metres
    anchors   int32    vertices x K      vertices of the avatar as drawn (uvs.f32's order)
    weights   float32  vertices x K
    uvs       float32  vertices x 2      a lash: along the lid (inner corner 0, outer 1, plus a shift for each
                                         layer), root 0 to tip 1; the shell: millimetres from the upper lid's
                                         edge, millimetres from the lower lid's
    colours   uint8    vertices x 4      a lash: red is how strongly it shows (the lower ones less); the shell: red
                                         is how much of the shadow there is (none at the corners of the eye), green
                                         how far inside the rim a point is (0 on the rim, 1 a millimetre in: that
                                         much of it is drawn nearer the camera, clear of the eyeball)
    indices   uint32
    deltas    float32  blendshapes x vertices x 3
    strands   uint8    height x width    how much of each texel lashes cover; row 0 is the root
"""
from __future__ import annotations

import sys
from collections import Counter
from pathlib import Path

import cv2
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
LOWER_STRENGTH = 0.55           # the lower lashes are finer and fewer
CORNER_REACH = 4.0              # millimetres from a corner of the eye over which the lids' shadow sets in
TEX_W, TEX_H = 1024, 256
STRANDS = 40                    # per card; three cards lie over each other along a lid


def strand_texture(seed: int = 7) -> np.ndarray:
    """Lashes as a card sees them: thin hairs from the root (row 0) to their tips, tapering, leaning a little,
    some of them meeting at the tip; shorter towards the corners of the eye, longest two thirds of the way out."""
    rng = np.random.default_rng(seed)
    s = 4                                                   # drawn four times as large, then averaged
    big = np.zeros((TEX_H * s, TEX_W * s), np.float32)
    for k in range(STRANDS):
        u = (k + rng.uniform(0.15, 0.85)) / STRANDS
        along = np.interp(u, [0.0, 0.12, 0.65, 0.9, 1.0], [0.35, 0.6, 1.0, 0.8, 0.5])
        length = along * rng.uniform(0.75, 1.0)
        lean = rng.normal(0.0, 0.012) + (0.01 if k % 3 == 0 else -0.004)       # every third leans to its neighbour
        bend = rng.normal(0.0, 0.01)
        root = rng.uniform(3.2, 4.4) * s / 2                # half width at the root, in big pixels
        t = np.linspace(0.0, 1.0, 40)
        x = (u + lean * t + bend * t * t) * TEX_W * s
        y = t * length * (TEX_H * s - 1)
        shade = float(rng.uniform(0.8, 1.0))
        for i in range(len(t) - 1):
            half = max(root * (1.0 - t[i]) ** 0.7, 0.35 * s)
            cv2.line(big, (int(round(x[i])) % (TEX_W * s), int(round(y[i]))), (int(round(x[i + 1])) % (TEX_W * s), int(round(y[i + 1]))),
                     shade, int(max(round(2 * half), 1)), cv2.LINE_AA)
    small = cv2.resize(big, (TEX_W, TEX_H), interpolation=cv2.INTER_AREA)
    # The roots stand close together: a soft dark line along the lid's edge.
    rows = np.arange(TEX_H)[:, None] / (TEX_H - 1)
    small = np.maximum(small, 0.55 * np.exp(-rows / 0.035) * np.ones((1, TEX_W), np.float32))
    return np.clip(small * 255.0 + 0.5, 0, 255).astype(np.uint8)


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
            for col in range(19):
                column = v[order[col]]
                run = np.r_[0.0, np.cumsum(np.linalg.norm(np.diff(P[column], axis=0), axis=1))]
                a = int(drawn_of[face[near[col]]])
                for row in range(6):
                    add(int(column[row]), np.array([a] * K), np.array([1.0] + [0.0] * (K - 1)),
                        (col / 18.0 + 0.37 * (layer % 3), run[row] / run[-1]), (255 if upper else int(255 * LOWER_STRENGTH), 0, 0, 255))
            lash_tris.append(np.array([[local[int(x)] for x in t] for t in lash_all if label[t[0]] == c]))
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
    offsets = place - np.einsum("vk,vkd->vd", weights_a.astype(np.float64), rest[anchors_a])
    uv_a = np.array(uvs, np.float32)
    lash_i, shell_i = np.concatenate(lash_tris), np.concatenate(shell_tris)
    deltas = (tpl.blend_offsets[:, vertices_a].astype(np.float64) @ TO_SCN.T).astype("<f4")
    return {"vertices": vertices_a, "offsets": offsets.astype("<f4"), "anchors": anchors_a.astype("<i4"), "weights": weights_a.astype("<f4"),
            "uvs": uv_a.astype("<f4"), "colours": np.array(colours, np.uint8), "lash": lash_i.astype("<u4"), "shell": shell_i.astype("<u4"),
            "deltas": deltas, "scales": scales, "strands": strand_texture(), "shapes": len(tpl.blend_names)}


def write(data: dict, out: Path) -> None:
    n = len(data["vertices"])
    lines = [f"mesh {n} {data['lash'].size + data['shell'].size} {data['shapes']} {K}", f"texture {TEX_W} {TEX_H}",
             f"part lash 0 {data['lash'].size}", f"part lidshade {data['lash'].size} {data['shell'].size}"]
    for first, count, a, b, apart in data["scales"]:
        lines.append(f"scale {first} {count} {a} {b} {apart:.6f}")
    (out / "lashes.txt").write_text("\n".join(lines) + "\n")
    with open(out / "lashes.u8", "wb") as f:
        for key in ("offsets", "anchors", "weights", "uvs", "colours"):
            f.write(data[key].tobytes())
        f.write(np.concatenate([data["lash"].reshape(-1), data["shell"].reshape(-1)]).astype("<u4").tobytes())
        f.write(data["deltas"].tobytes())
        f.write(data["strands"].tobytes())


def main() -> None:
    data = build()
    out = ROOT / "assets" / "core" / "render_ict"
    write(data, out)
    n = len(data["vertices"])
    print(f"wrote {out / 'lashes.txt'} and lashes.u8 ({(out / 'lashes.u8').stat().st_size / 1e6:.2f} MB): {n} vertices, "
          f"{data['lash'].shape[0]} lash triangles, {data['shell'].shape[0]} shell triangles; eye widths in the template "
          + ", ".join(f"{s[4] * 1000:.1f} mm" for s in data["scales"]))
    if "--check" in sys.argv:
        cv2.imwrite(sys.argv[sys.argv.index("--check") + 1], data["strands"])


if __name__ == "__main__":
    main()
