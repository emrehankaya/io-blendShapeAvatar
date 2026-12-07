"""How many photographs does the skin texture need, and how far from the face may it be taken from them?

    eval_views.py <fsmview images folder> --shapes <fsmview shape folder> [--subjects 1 2] [--sheets 1 2]
    eval_views.py --summary

FaceScape's multi-view data has about 55 calibrated studio photographs of each person and a scan. That allows
what our own captures (three photos each) do not: making the avatar from 3, 4, 5, 6, 8 or 13 photographs of the
same person, and then looking at it from cameras that none of them used.

Two things are varied:

* THE PHOTOGRAPHS. "3" is the capture as it is meant: front, about 35 degrees left and right ("3n": the same with
  the side photographs at about 20 degrees, which is nearer to what people do). "4" adds one from below
  (the head raised, about 18 degrees). "5" adds 60 degrees left and right instead. "6" has both. "8" also has two
  from below at 45 degrees to the side. "13" stands for a slow turn of the head: the eight and five more between.
  Every photograph goes through the fit like a phone photo (landmarks and a depth map made from the scan), so a
  photograph the landmarks are poor in can spoil the shape, and the shape is scored as well.
* THE REACH. The bake takes a texel from the photographs only within 24 mm of a face landmark ("24"). The same
  bake is run with 50 mm, 70 mm and no limit ("all"); beyond 24 mm the mask is the model's face skin and body skin
  together (the neck is body skin), still without the hair of the head.

What is measured, per zone of the face texture (see `zones`):

* how much of the zone's texels the photographs give (cover over 0.5, as in the pipeline's own report);
* from six cameras kept apart: the avatar is drawn unlit where the calibration says that camera stands, and
  compared with the photograph on skin pixels. One gain per colour channel, taken from the middle of the face,
  removes the difference between cameras. The numbers are the mean difference of 255 and how much of the
  photograph's fine detail (what a blur of 2 % of the face's height leaves) the avatar repeats (correlation).
  Only pixels where the avatar's surface lies within 5 mm of the scan's are scored, so that a texel is compared
  with the skin it stands for; the count of such pixels is kept, and the same numbers over all skin pixels too.

Everything is written under out/views_study/ (FaceScape's pictures may not be published).
"""
from __future__ import annotations

import argparse
import json
import sys
import time
from pathlib import Path

import cv2
import numpy as np
from scipy.spatial import cKDTree

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.binding import load_or_build_binding  # noqa: E402
from avatarproto.fit import View, _similarity, _solve_pose, fit_identity, refine_surface_with_depth  # noqa: E402
from avatarproto.landmarks import class_masks, detect_face  # noqa: E402
from avatarproto.render import DrawItem, render  # noqa: E402
from avatarproto.scene import template_items  # noqa: E402
from avatarproto.templates import binding_cache, get_template  # noqa: E402
from avatarproto.texture import bake_texture, without_eyeballs  # noqa: E402
from tools.eval_facescape import Scan, scored_region, vertex_normals  # noqa: E402
from tools.eval_fsmview import PUPIL_DISTANCE, PUPILS, read_ply, scan_depth, triangulate  # noqa: E402
from tools.fsmview import EXPRESSION, _angle, _mean_rotation, head_in_rig, load_view, read_params  # noqa: E402

# Where a camera stands around the head: (yaw, pitch) in degrees; yaw + is the person's left, pitch + is above.
BELOW, SIDE60, LOW45 = [(0, -18)], [(60, 0), (-60, 0)], [(45, -20), (-45, -20)]
SETS = {"3": [], "4": BELOW, "5": SIDE60, "6": SIDE60 + BELOW, "8": SIDE60 + BELOW + LOW45,
        "13": SIDE60 + BELOW + LOW45 + [(70, 0), (-70, 0), (18, 0), (-18, 0), (0, 15)]}
# The capture as people actually do it: our eight people turned 21 to 40 degrees for the side photographs (28 on
# average), not 35. "3n" has the side photographs at about 20 degrees.
NARROW = {"3n": [(18, 0), (-18, 0)]}
HELD = [(-20, -20), (22, -16), (-72, -18), (68, -16), (-40, 15), (38, 15)]
REACH = {"24": 0.024, "50": 0.05, "70": 0.07, "all": None}
ZONES = ("core", "lower", "side", "top", "far")
NEAR_ENOUGH = 15.0          # degrees: a camera further than this from the place asked for is not used
SIZE = 1024                 # the texture's side here (the pipeline's is 2048): a texel is then about as large as a
                            # pixel of the photographs the avatar is compared with, and a person takes a quarter of the time


def cameras_around(folder: Path, tpl, binding) -> dict:
    """Every camera's yaw and pitch around the head, how its picture must be turned, and whether a face is found."""
    cams = read_params(folder)
    X = binding.positions(tpl)[binding.valid]
    guesses = {}
    for v, cam in cams.items():
        if not cam["valid"]:
            continue
        img, K, R_cam, _ = load_view(folder, v, cam, max_side=1100, undistort=False)
        obs = detect_face(img)
        if obs is None:
            continue
        guesses[v] = R_cam.T @ _solve_pose(X, obs.points[binding.valid], K)[0]
    keys = list(guesses)
    medoid = min(keys, key=lambda a: np.median([_angle(guesses[a], guesses[b]) for b in keys]))
    head_R = _mean_rotation([guesses[v] for v in keys if _angle(guesses[medoid], guesses[v]) < 10.0])
    centre = head_in_rig(cams)
    out = {}
    for v, cam in cams.items():
        d = head_R.T @ (-cam["R"].T @ cam["t"] - centre)
        d /= np.linalg.norm(d)
        up = cam["R"] @ head_R[:, 2]
        out[str(v)] = dict(yaw=float(np.degrees(np.arctan2(d[0], -d[1]))), pitch=float(np.degrees(np.arcsin(d[2]))),
                           turns=int(round(np.degrees(np.arctan2(up[0], -up[1])) / 90.0)) % 4,
                           valid=bool(cam["valid"]), face=v in guesses)
    return out


def nearest(around: dict, target, allowed, taken) -> int | None:
    def off(v):
        return float(np.hypot(around[v]["yaw"] - target[0], around[v]["pitch"] - target[1]))
    free = sorted((v for v in allowed if v not in taken), key=off)
    return int(free[0]) if free and off(free[0]) <= NEAR_ENOUGH else None


def zones(tpl, binding, size: int):
    """Which zone every texel of the face texture and every triangle of the face belongs to (index into ZONES, -1
    outside), by where it lies on the template: "core" within 24 mm of a face landmark (what the bake takes from the
    photographs today); around that, up to 70 mm: "lower" below the base of the nose (the jaw's outside, under the
    chin, the top of the neck), "side" from there to the brows (the back of the cheeks, sideburns, temples),
    "top" above the brows; "far" beyond 70 mm (the rest of the neck, ears, the edge of the scalp)."""
    lm = binding.positions(tpl)
    tree = cKDTree(lm[binding.valid])
    nose_base, brows = lm[2, 2], lm[9, 2] + 0.007

    def zone(p):
        d = tree.query(p)[0]
        z = np.full(len(p), 4)
        ring = (d >= 0.024) & (d < 0.07)
        z[ring & (p[:, 2] < nose_base)] = 1
        z[ring & (p[:, 2] >= nose_base) & (p[:, 2] < brows)] = 2
        z[ring & (p[:, 2] >= brows)] = 3
        z[d < 0.024] = 0
        return z

    uvr = render(template_items(tpl, tpl.points, only=(tpl.skin,)), None, size=(size, size), uv_space=True)
    texel = np.full((size, size), -1)
    texel[uvr.mask] = zone(uvr.position[uvr.mask].astype(np.float64))
    tri = np.full(len(tpl.tris), -1)
    skin = np.nonzero(tpl.tri_subset == tpl.subset_id(tpl.skin))[0]
    tri[skin] = zone(tpl.points[tpl.tris[skin]].mean(1))
    return texel, tri


def load_shot(folder: Path, cams: dict, around: dict, v: int, need_face: bool):
    cam = dict(cams[v], turns=around[str(v)]["turns"])
    img, K, R, t = load_view(folder, v, cam, max_side=1600)
    obs = detect_face(img)
    if need_face and obs is None:
        return None
    face, body, hair = class_masks(img, (3, 2, 1))
    return dict(cam=v, image=img, K=K, R=R, t=t, obs=obs, face=face, body=body, hair=hair,
                fov=float(np.degrees(2 * np.arctan(img.shape[0] / 2 / K[1, 1]))))


def high_pass(img: np.ndarray, sigma: float) -> np.ndarray:
    lum = img.astype(np.float32).mean(2)
    return lum - cv2.GaussianBlur(lum, (0, 0), sigma)


def score_view(tpl, points, texture, shot, to_rig, scan_item, tri_zone, lm_fit) -> dict:
    """The avatar against one photograph none of its photographs came from."""
    s, Rr, tr = to_rig                                   # fitted head -> rig: X_rig = s * Rr @ X + tr
    h, w = shot["image"].shape[:2]
    view = View(shot["image"], None, shot["fov"], K=shot["K"], R=shot["R"] @ Rr, t=(shot["R"] @ tr + shot["t"]) / s)
    drawn = render(template_items(tpl, points, textures={tpl.skin: texture}), view.camera(), ambient=1.0)
    if "z_scan" not in shot:                             # the same for every avatar of this person
        there = View(shot["image"], None, shot["fov"], K=shot["K"], R=shot["R"], t=shot["t"]).camera(near=0.1, far=20.0)
        scan = render([scan_item], there)
        shot["z_scan"] = (scan.position.reshape(-1, 3).astype(np.float64) @ shot["R"].T + shot["t"])[:, 2].reshape(h, w)
        shot["on_scan"] = scan.mask
        skin = ((shot["face"] + shot["body"]) > 0.5) & (shot["hair"] < 0.3)
        shot["skin"] = cv2.erode(skin.astype(np.uint8), np.ones((5, 5), np.uint8)).astype(bool)
    z_scan = shot["z_scan"]
    X = drawn.position.reshape(-1, 3).astype(np.float64)
    z_mine = ((s * X @ Rr.T + tr) @ shot["R"].T + shot["t"])[:, 2].reshape(h, w)
    zone = np.where(drawn.mask, tri_zone[np.clip(drawn.tri_id, 0, None)], -1)
    skin = shot["skin"] & (zone >= 0)
    same_place = skin & shot["on_scan"] & (np.abs(z_mine - z_scan) < 0.005)
    core = same_place & (zone == 0)
    photo = shot["image"].astype(np.float32)
    mine = drawn.color.astype(np.float32)
    if core.sum() > 500:                                 # this camera's exposure and colour against the avatar's
        mine = mine * (np.median(photo[core], axis=0) / np.maximum(np.median(mine[core], axis=0), 1.0))
    mine = np.where(drawn.mask[..., None], mine, photo)  # so that the backdrop does not leak into the detail measure
    ends = (lm_fit[[10, 152]] @ view.R.T + view.t) @ view.K.T
    height = float(np.linalg.norm(ends[0, :2] / ends[0, 2] - ends[1, :2] / ends[1, 2]))
    sigma = max(2.0, 0.02 * height)
    hp_photo, hp_mine = high_pass(photo, sigma), high_pass(mine, sigma)
    diff = np.abs(mine - photo).mean(2)
    out = {}
    for k, name in enumerate(ZONES):
        row = {}
        for label, where in (("", same_place & (zone == k)), ("_all", skin & (zone == k))):
            n = int(where.sum())
            row["pixels" + label] = n
            if n >= 300:
                row["diff" + label] = float(diff[where].mean())
                a, b = hp_photo[where], hp_mine[where]
                row["detail" + label] = float(np.corrcoef(a, b)[0, 1]) if b.std() > 1e-6 else 0.0
        out[name] = row
    box = np.nonzero(drawn.mask & (zone >= 0))
    out["_picture"] = (mine, (box[0].min(), box[0].max(), box[1].min(), box[1].max())) if len(box[0]) else None
    return out


def run_person(sid: str, src: Path, shapes: Path, out: Path, tpl, binding, region, texel_zone, tri_zone, sheet: bool,
               sets: list[str], reaches: list[str]) -> dict:
    began = time.time()
    folder = src / sid / EXPRESSION
    cams = read_params(folder)
    cache = out / "cameras" / f"{sid}.json"
    cache.parent.mkdir(parents=True, exist_ok=True)
    if cache.exists():
        around = json.loads(cache.read_text())
    else:
        around = cameras_around(folder, tpl, binding)
        cache.write_text(json.dumps(around, indent=1))
    base = json.loads((ROOT / "out/fsmview/views.json").read_text())[sid]["views"]
    base = [base["front"], base["left"], base["right"]]
    with_face = [v for v, a in around.items() if a["valid"] and a["face"]]
    extra = {}                                           # place asked for -> camera
    for target in SETS["13"]:
        extra[target] = nearest(around, target, with_face, [str(v) for v in base] + [str(v) for v in extra.values() if v is not None])
    used = set(base) | {v for v in extra.values() if v is not None}
    held = []
    for target in HELD:
        v = nearest(around, target, [v for v, a in around.items() if a["valid"]], [str(u) for u in used] + [str(u) for u in held])
        if v is not None:
            held.append(v)
    shots = {}
    for v in sorted(used):
        shots[v] = load_shot(folder, cams, around, v, need_face=True)
    if any(shots[v] is None for v in base):
        return {"skipped": "no face in one of the three photographs"}
    for v in held:
        shots[v] = load_shot(folder, cams, around, v, need_face=False)

    rng = np.random.default_rng(int(sid))
    V, F = read_ply(shapes / sid / f"{EXPRESSION}.ply")
    three = [shots[v] for v in base]
    pupils = [triangulate(three, i) for i in PUPILS]
    unit = PUPIL_DISTANCE / np.linalg.norm(pupils[0] - pupils[1])
    nose = triangulate(three, 1) * unit
    V = V * unit
    for s in shots.values():
        if s is not None:
            s["t"] = s["t"] * unit
    n = vertex_normals(V, F)
    scan_item = DrawItem(V[F], n[F], np.zeros((len(F), 3, 2)), np.arange(len(F)))
    for v in used:
        if shots[v] is not None:
            shots[v]["depth"], shots[v]["depth_K"] = scan_depth(scan_item, shots[v], 3, 0.7, rng)
    scan = Scan(V, F, rng, keep=np.linalg.norm(V[F].mean(1) - nose, axis=1) < 0.14)
    front = shots[base[0]]
    px = (front["obs"].points[binding.valid] / 3).astype(int)
    d0 = front["depth"]
    inside = (px[:, 0] >= 0) & (px[:, 0] < d0.shape[1]) & (px[:, 1] >= 0) & (px[:, 1] < d0.shape[0])
    z_true = float(np.nanmedian(d0[px[inside, 1], px[inside, 0]]))

    result = {"cameras": {"base": base, "extra": {f"{t[0]},{t[1]}": v for t, v in extra.items()}, "held": held,
                          "angles": {str(v): [round(around[str(v)]["yaw"], 1), round(around[str(v)]["pitch"], 1)] for v in list(used) + held}},
              "sets": {}}
    pictures = {}
    for name in sets:
        if name in NARROW:
            members = base[:1] + [extra[t] for t in NARROW[name] if extra[t] is not None and shots[extra[t]] is not None]
        else:
            members = base + [extra[t] for t in SETS[name] if extra[t] is not None and shots[extra[t]] is not None]
        chosen = [shots[v] for v in members]
        views = [View(s["image"], s["obs"], s["fov"], intr=s["K"], depth=s["depth"], depth_K=s["depth_K"]) for s in chosen]
        t0 = time.time()
        fit = refine_surface_with_depth(tpl, binding, fit_identity(tpl, binding, views, depth_weight=1.0), smoothness=8.0)
        fit_seconds = time.time() - t0
        lm_fit = binding.positions(tpl, fit.points)
        z_fit = np.median((lm_fit[binding.valid] @ views[0].R.T + views[0].t)[:, 2])
        cam_pts = (fit.points[region] @ views[0].R.T + views[0].t) * (z_true / z_fit)
        moved, _ = scan.align((cam_pts - front["t"]) @ front["R"])
        to_rig = _similarity(fit.points[region], moved, np.ones(len(moved)))
        row = {"photos": len(members), "cameras": members, "shape_mm": float(np.abs(scan.gap(moved)[0]).mean() * 1000),
               "fit_seconds": fit_seconds, "reach": {}}
        clean = [without_eyeballs(v) for v in views]
        for reach in reaches:
            t0 = time.time()
            wide = reach != "24"
            texture, cover, coverage = bake_texture(
                tpl, fit.points, clean, size=SIZE,
                skin_masks=[np.clip(s["face"] + s["body"], 0, 1) if wide else s["face"] for s in chosen],
                hair_masks=[s["hair"] for s in chosen],
                face_points=None if REACH[reach] is None else lm_fit[binding.valid],
                face_radius=REACH[reach] or 0.024)
            cell = {"bake_seconds": time.time() - t0, "coverage": coverage,
                    "zone_cover": {z: float((cover[texel_zone == k] > 0.5).mean()) for k, z in enumerate(ZONES)}, "held": {}}
            for v in held:
                scored = score_view(tpl, fit.points, texture, shots[v], to_rig, scan_item, tri_zone, lm_fit)
                picture = scored.pop("_picture")
                cell["held"][str(v)] = scored
                if sheet and picture is not None:
                    pictures.setdefault(v, {})[(name, reach)] = picture
            row["reach"][reach] = cell
            if sheet:
                cv2.imwrite(str(out / "sheets" / f"{sid}_texture_{name}_{reach}.jpg"), cv2.resize(texture, (768, 768))[:, :, ::-1])
        result["sets"][name] = row
        print(f"  {sid} set {name}: {len(members)} photos, shape {row['shape_mm']:.2f} mm, " +
              "  ".join(f"{r} cover {row['reach'][r]['coverage']:.2f}" for r in reaches) + f"   ({time.time() - began:.0f} s)", flush=True)
    if sheet:
        for v, shown in pictures.items():
            y0, y1, x0, x1 = next(iter(shown.values()))[1]
            pad = 20
            y0, x0 = max(y0 - pad, 0), max(x0 - pad, 0)
            tiles = [shots[v]["image"][y0:y1 + pad, x0:x1 + pad]] + [np.clip(p[0], 0, 255).astype(np.uint8)[y0:y1 + pad, x0:x1 + pad] for p in shown.values()]
            labels = ["photo"] + [f"{a} photos, reach {b}" for a, b in shown]
            for tile, label in zip(tiles, labels):
                cv2.putText(tile, label, (8, 28), cv2.FONT_HERSHEY_SIMPLEX, 0.8, (255, 255, 255), 2)
            rows, body = [], tiles[1:]               # one row per set: the photograph, then the avatar at each reach
            for i in range(0, len(body), len(reaches)):
                rows.append(np.concatenate([tiles[0]] + body[i:i + len(reaches)], axis=1))
            sheet_img = np.concatenate(rows, axis=0)
            scale = min(1.0, 2600 / sheet_img.shape[1])
            sheet_img = cv2.resize(sheet_img, None, fx=scale, fy=scale, interpolation=cv2.INTER_AREA)
            cv2.imwrite(str(out / "sheets" / f"{sid}_cam{v}.jpg"), sheet_img[:, :, ::-1], [cv2.IMWRITE_JPEG_QUALITY, 88])
    result["seconds"] = time.time() - began
    return result


def summary(out: Path) -> None:
    people = {p.stem: json.loads(p.read_text()) for p in sorted((out / "results").glob("*.json"), key=lambda p: int(p.stem))}
    people = {k: v for k, v in people.items() if "sets" in v}
    if not people:
        sys.exit("no results yet")
    sets = [s for s in list(NARROW) + list(SETS) if all(s in p["sets"] for p in people.values())]
    reaches = [r for r in REACH if all(r in p["sets"][sets[0]]["reach"] for p in people.values())]
    print(f"{len(people)} people; photographs per set: " +
          ", ".join(f"{s}: {np.mean([p['sets'][s]['photos'] for p in people.values()]):.1f}" for s in sets))
    print("\nshape: distance between the fitted face and the scan, mm (mean over people)")
    for s in sets:
        e = [p["sets"][s]["shape_mm"] for p in people.values()]
        print(f"  {s:>3} photos   {np.mean(e):.3f}   (worst {np.max(e):.2f})   fit {np.mean([p['sets'][s]['fit_seconds'] for p in people.values()]):.1f} s")

    def table(title, value, fmt):
        print(f"\n{title}")
        for z in ("whole",) + ZONES:
            print(f"  {z}")
            print("      photos  " + "  ".join(f"reach {r:>3}" for r in reaches))
            for s in sets:
                cells = []
                for r in reaches:
                    vals = [x for p in people.values() for x in value(p["sets"][s]["reach"][r], z)]
                    cells.append(format(np.mean(vals), fmt) if vals else "   -  ")
                print(f"      {s:>4}    " + "     ".join(cells))

    table("share of the texture's texels taken from the photographs",
          lambda c, z: [c["coverage"] if z == "whole" else c["zone_cover"][z]], "6.3f")

    def held(key):
        def get(c, z):
            if z == "whole":
                vals = []
                for h in c["held"].values():
                    n = sum(h[k].get("pixels", 0) for k in ZONES if key in h[k])
                    if n:
                        vals.append(sum(h[k][key] * h[k]["pixels"] for k in ZONES if key in h[k]) / n)
                return vals
            return [h[z][key] for h in c["held"].values() if key in h[z]]
        return get

    table("from the cameras kept apart: mean difference to the photograph, of 255 (skin where the avatar's surface is within 5 mm of the scan)", held("diff"), "6.2f")
    table("from the cameras kept apart: how much of the photograph's fine detail the avatar repeats (correlation)", held("detail"), "6.3f")
    print("\npixels scored per camera kept apart (mean): " + ", ".join(
        f"{z} {np.mean([h[z]['pixels'] for p in people.values() for h in p['sets'][sets[0]]['reach'][reaches[0]]['held'].values()]):.0f}" for z in ZONES))
    print("bake seconds (Python, this Mac), mean: " + ", ".join(
        f"{s} photos/{r}: {np.mean([p['sets'][s]['reach'][r]['bake_seconds'] for p in people.values()]):.0f}" for s in sets for r in (reaches[0], reaches[-1])))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder", nargs="?")
    ap.add_argument("--shapes")
    ap.add_argument("--subjects", nargs="*")
    ap.add_argument("--sheets", nargs="*", default=[], help="people whose pictures are saved to out/views_study/sheets/")
    ap.add_argument("--sets", nargs="*", default=list(NARROW) + list(SETS))
    ap.add_argument("--reach", nargs="*", default=["24", "70", "all"])
    ap.add_argument("--summary", action="store_true")
    ap.add_argument("--out", default="out/views_study")
    args = ap.parse_args()
    cv2.setNumThreads(2)
    out = ROOT / args.out
    (out / "results").mkdir(parents=True, exist_ok=True)
    (out / "sheets").mkdir(parents=True, exist_ok=True)
    if args.summary:
        return summary(out)
    if not args.folder or not args.shapes:
        sys.exit("give the images folder and --shapes")
    src, shapes = Path(args.folder), Path(args.shapes)
    tpl = get_template("ict")
    binding = load_or_build_binding(tpl, binding_cache("ict"))
    region = scored_region(tpl, binding)
    texel_zone, tri_zone = zones(tpl, binding, SIZE)
    subjects = args.subjects or sorted((p.name for p in src.iterdir() if (p / EXPRESSION / "params.json").exists()), key=int)
    for sid in subjects:
        res = run_person(sid, src, shapes, out, tpl, binding, region, texel_zone, tri_zone, sid in args.sheets, args.sets, args.reach)
        saved = out / "results" / f"{sid}.json"
        if saved.exists() and "sets" in res:             # sets measured in an earlier run are kept
            before = json.loads(saved.read_text())
            res["sets"] = {**before.get("sets", {}), **res["sets"]}
        saved.write_text(json.dumps(res, indent=1))
        print(f"{sid}: done in {res.get('seconds', 0):.0f} s" if "sets" in res else f"{sid}: {res}", flush=True)


if __name__ == "__main__":
    main()
