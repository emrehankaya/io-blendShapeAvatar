"""Where does the fitting error come from? Compares the real pipeline with two oracles."""
import json, sys
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from avatarproto.binding import load_or_build_binding
from avatarproto.fit import View, SpaceWarp, fit, _similarity
from avatarproto.landmarks import FaceObservation, detect_face
from avatarproto.render import orbit_camera, render, load_image
from avatarproto.scene import SKIN_SUBSET, head_center, template_items
from avatarproto.template import load_template
from tools.eval_synthetic import face_region, shape_error_mm, load_views

ROOT = Path(__file__).resolve().parent.parent
tpl = load_template(ROOT / "assets/template/Male_Base.usdc")
bind = load_or_build_binding(tpl, ROOT / "assets/template/binding.npz")
region = face_region(tpl, bind)
P0 = bind.positions(tpl)
ANGLES = {3: [(0, 0), (34, 0), (-34, 0)],
          5: [(0, 0), (20, 0), (-20, 0), (40, 0), (-40, 0)],
          9: [(0, 0), (20, 0), (-20, 0), (40, 0), (-40, 0), (0, 12), (0, -12), (30, 10), (-30, 10)]}

def run(seeds, mode, n_views=3, **kw):
    out = []
    for s in seeds:
        folder = ROOT / f"out/synth{s}"
        truth = np.load(folder / "ground_truth.npz")["points"]
        meta = json.loads((folder / "meta.json").read_text())
        if mode == "oracle3d":            # perfect 3D landmarks -> only the warp model is tested
            tgt = bind.positions(tpl, truth)
            sc, R, t = _similarity(tgt[bind.valid], P0[bind.valid], np.ones(int(bind.valid.sum())))
            tgt = sc * tgt @ R.T + t
            pts = SpaceWarp(P0[bind.valid], tgt[bind.valid], kw.get("smoothing", 2e-4))(tpl.points)
        else:
            c = head_center(tpl, truth); views = []
            tex = load_image(folder / "ground_truth_texture.png")
            for yaw, pitch in ANGLES[n_views]:
                cam = orbit_camera(c, yaw, pitch, meta["distance_m"], meta["fov_y_deg"], 1280, 1280)
                if mode == "oracle2d":    # perfect detector -> tests pose + triangulation + warp
                    uv, _ = cam.project(bind.positions(tpl, truth))
                    obs = FaceObservation(uv, np.zeros(478), {}, 1280, 1280); img = np.zeros((1280, 1280, 3), np.uint8)
                else:                     # MediaPipe on renders
                    img = render(template_items(tpl, truth, textures={SKIN_SUBSET: tex}), cam, light_dir=(0.2, -1, 0.6)).color
                    obs = detect_face(img)
                views.append(View(img, obs, meta["fov_y_deg"]))
            pts = fit(tpl, bind, views, **kw).points
        out.append((shape_error_mm(tpl.points, truth, region).mean(), shape_error_mm(pts, truth, region).mean()))
    b, a = np.mean(out, 0)
    return b, a

seeds = [1, 2, 3, 4, 5, 6]
if __name__ == "__main__":
    for label, mode, nv, kw in [
        ("oracle 3D landmarks (limit of the warp model)", "oracle3d", 3, {}),
        ("oracle 2D landmarks, 3 views", "oracle2d", 3, {}),
        ("MediaPipe, 3 views", "mediapipe", 3, {}),
        ("MediaPipe, 5 views", "mediapipe", 5, {}),
        ("MediaPipe, 9 views", "mediapipe", 9, {}),
    ]:
        b, a = run(seeds, mode, nv, **kw)
        print(f"{label:50s} {b:.2f} -> {a:.2f} mm  ({100*(1-a/b):.0f}% recovered)")
