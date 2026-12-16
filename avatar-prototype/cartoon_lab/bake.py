"""bake.py <avatar folder>: builds the hero from an avatar and writes him into <avatar folder>/hero for live drawing
(hero_renderer.cpp): meshes, pictures, and how every blendshape moves them. Prints STEP lines for the Mac app."""
import shutil
from character import *


def write(path, a, kind): np.ascontiguousarray(np.asarray(a, kind)).tofile(path)


def moves(path, deltas):
    """Per shape: how many points it moves, which, and by how much."""
    with open(path, "wb") as f:
        for d in deltas:
            i = np.nonzero(np.abs(d).max(1) > 2e-6)[0]; f.write(np.uint32(len(i)).tobytes()); f.write(i.astype(np.uint32).tobytes()); f.write(d[i].astype(np.float32).tobytes())


def main(folder):
    folder = Path(folder).resolve(); to = folder / "hero"; print("STEP Kafa yontuluyor", flush=True); h = Hero(folder); T, S, sub = h.T, h.S, h.sub
    print("STEP Saç, sakal ve giysi hazırlanıyor", flush=True); s = h.scene("bake"); tmp = folder / "hero_new"; shutil.rmtree(tmp, ignore_errors=True); tmp.mkdir()
    print("STEP İfadeler aktarılıyor", flush=True); q0, p0, _ = h.pose({}, lids=False); Q, P = [], []
    for k in T.names:
        w = {} if k.startswith("eyeLook") else {k: 1.0}
        q, p, _ = h.pose(w, lids=False); q, p = q - q0, p - p0
        if k.startswith("eyeLook"): q = h.delta[T.names.index(k)].copy(); p = sub.S @ q[:11248]     # the lids' part; the ball is turned live
        Q.append(q); P.append(p)
    write(tmp / "skin.pos", p0, np.float32); write(tmp / "skin.body", h.body, np.float32); write(tmp / "skin.tri", sub.tris, np.uint32); moves(tmp / "skin.mov", P)
    lines = [f"shapes {len(T.names)}", "names " + " ".join(T.names), f"skin {len(p0)} {len(sub.tris) * 3}"]
    for k in (0, 1):
        piv = S.eyec[k] + [0, 0, .0085]; c = (S.eyec[k] - piv) * S.eyescale + piv + S.eyeshift[k]; e = q0[np.unique(T.eyes[k])] - c; r = np.linalg.norm(e, axis=1); ax = unit(e[r > r.max() - 3e-4].sum(0)); a = np.degrees(np.arccos(np.clip(e @ ax / r, -1, 1)))
        table = [r[np.abs(a - g) < 3.0].max() if (np.abs(a - g) < 3.0).any() else 0 for g in np.arange(0, 102.5, 2.5)]
        for i in range(1, len(table)): table[i] = table[i] or table[i - 1]
        lines.append(f"eye {k} " + " ".join(f"{x:.7f}" for x in (*c, *ax, *table)))
    u, l = LM68[62], LM68[66]; up = h.up; mid = up[np.abs(q0[up, 0]) < .008]; edge = mid[np.argmin(q0[mid, 1])]; D = np.array(Q)
    lines += ["lips " + " ".join(f"{1000 * (d[u, 1] - d[l, 1]):.4f}" for d in D), f"teeth {1000 * (q0[u, 1] - q0[edge, 1]):.4f} " + " ".join(f"{1000 * (d[u, 1] - d[edge, 1]):.4f}" for d in D)]
    for line in s.lines:
        f = line.split(); nm, mat, nv, ni, tw, th, extra = f[1], f[2], int(f[3]), int(f[4]), f[6], f[7], f[8:]; src = s.dir / nm
        if nm == "backdrop": continue
        kind = {"face": "part", "back": "part", "caster": "caster", "brows": "tied", "lash": "tied", "in": "plate", "teeth": "plate", "gums": "plate", "e0": "eye0", "e1": "eye1", "hair": "rigid", "side": "rigid"}.get(nm, "still"); idx = np.fromfile(str(src) + ".idx", np.uint32)
        arr = lambda e, t, w: np.fromfile(str(src) + e, t).reshape(-1, w)[:nv]
        pos, nrm, uv, col = arr(".pos", np.float32, 3), arr(".nrm", np.float32, 3), arr(".uv", np.float32, 2), arr(".col", np.uint8, 4)
        if kind in ("plate", "eye0", "eye1"):                # of the template's vertices only those this mesh uses
            v, idx = np.unique(idx, return_inverse=True); pos, nrm, uv, col = q0[v], nrm[v], uv[v], col[v]; nv = len(v)
            if kind == "plate": moves(tmp / f"{nm}.mov", [d[v] for d in Q])
        if kind == "part": write(tmp / f"{nm}.src", h.sources[nm], np.uint32)
        if kind == "tied": t = h.ties[nm]; write(tmp / f"{nm}.tie", np.concatenate([sub.tris[t.t].astype(np.uint32).view(np.float32).reshape(-1, 3), t.w.astype(np.float32), t.off.astype(np.float32)], 1), np.float32)
        for e, a, t in ((".pos", pos, np.float32), (".nrm", nrm, np.float32), (".uv", uv, np.float32), (".col", col, np.uint8), (".idx", idx, np.uint32)): write(tmp / (nm + e), a, t)
        shutil.copy(str(src) + ".tex", tmp / f"{nm}.tex"); tan = Path(str(src) + ".tan")
        if tan.exists(): write(tmp / f"{nm}.tan", np.fromfile(tan, np.float32), np.float32)
        lines.append(f"mesh {nm} {mat} {kind} {nv} {len(idx)} {tw} {th} " + " ".join(extra))
    (tmp / "hero.txt").write_text("\n".join(lines) + "\n"); shutil.rmtree(to, ignore_errors=True); tmp.rename(to); print("DONE", to, flush=True)


if __name__ == "__main__": main(sys.argv[1])
