"""Renders an avatar with Filament (the cross-platform renderer chosen for the product).

The avatar comes from the plain-array folder written by export_scn. A scene
preset bundles everything that makes the picture: the HDRI that lights the
face AND forms the backdrop, one soft key light, exposure, tone mapping and
the skin settings. The C++ side (filament_renderer/) is the same engine code
that will run on iOS and Android; this module only prepares its inputs.
"""
from __future__ import annotations

import json
import subprocess
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
RENDERER = ROOT / "filament_renderer"
BINARY = RENDERER / "filament_render"
SDK = ROOT / "assets" / "filament" / "filament"
HDRI = ROOT / "assets" / "hdri"
ENV_CACHE = ROOT / "assets" / "env_cache"

# Light intensities are in Filament's physical units (lux), paired with a "sunny 16" exposure.
PRESETS = {
    "ev": {            # living room, warm window light
        "label": "Ev", "hdri": "reading_room", "rotation": 0, "blur": 0.08,
        "ibl": 30000, "sky": 26000,
        "lights": [{"dir": (0.45, -0.40, -0.80), "color": (1.00, 0.93, 0.84), "lux": 42000, "shadows": True}],
        "exposure": (16, 1 / 125, 100), "tone": "pbrNeutral", "contrast": 1.0, "saturation": 1.0,
    },
    "ofis": {          # neutral room, cooler and flatter light
        "label": "Ofis", "hdri": "small_empty_room_1", "rotation": 0, "blur": 0.08,
        "ibl": 34000, "sky": 26000,
        "lights": [{"dir": (-0.40, -0.45, -0.80), "color": (0.96, 0.98, 1.00), "lux": 30000, "shadows": True}],
        "exposure": (16, 1 / 125, 100), "tone": "pbrNeutral", "contrast": 1.0, "saturation": 1.0,
    },
    "dis": {           # outdoors under an overcast sky: soft light from above, no hard sun
        "label": "Dış mekân", "hdri": "urban_courtyard_02", "rotation": 0, "blur": 0.08,
        "ibl": 62000, "sky": 34000,
        "lights": [{"dir": (0.25, -0.60, -0.75), "color": (1.00, 0.99, 0.97), "lux": 30000, "shadows": True}],
        "exposure": (16, 1 / 125, 100), "tone": "pbrNeutral", "contrast": 1.0, "saturation": 1.0,
    },
    "studyo": {        # for looking at shadows: a dim room and one hard light from a high front corner (upper left),
                       # so the nose, brows, chin and hair throw clear shadows on the face and neck
        "label": "Stüdyo (köşe ışığı)", "hdri": "small_empty_room_1", "rotation": 0, "blur": 0.08,
        "ibl": 7000, "sky": 7000,
        "lights": [{"dir": (0.55, -0.75, -0.37), "color": (1.00, 0.97, 0.92), "lux": 75000, "shadows": True}],
        "exposure": (16, 1 / 125, 100), "tone": "pbrNeutral", "contrast": 1.0, "saturation": 1.0,
        "shadow_softness": 0.6,
    },
}
# thickness: 1 - how much light scatters under the skin (skin.mat): 0.4 since 11 December 2026, when the skin
# got its own scattering (light wrapping past the shadow's edge, red the furthest; the room's light smoothed).
SKIN = {"roughness": 0.52, "thickness": 0.4, "subsurface_color": (0.80, 0.36, 0.26), "subsurface_power": 12.0, "ao": 1.0}
CAMERA = {"focal_mm": 85.0, "distance": 1.05, "pitch_deg": 2.0}      # a portrait lens at conversation distance


def build() -> None:
    """Compiles the materials and the renderer if the binary is missing or older than its sources."""
    sources = [RENDERER / "main.cpp", RENDERER / "avatar_renderer.cpp", RENDERER / "avatar_renderer.h", *RENDERER.glob("materials/*.mat")]
    if BINARY.exists() and all(BINARY.stat().st_mtime >= s.stat().st_mtime for s in sources):
        return
    done = subprocess.run([str(RENDERER / "build.sh")], capture_output=True, text=True)
    if done.returncode != 0:
        raise RuntimeError("renderer build failed:\n" + (done.stdout + done.stderr)[-1500:])


def environment(name: str, rotation_deg: float, blur: float) -> tuple[Path, Path]:
    """(image-based light, blurred backdrop) for an HDRI, rotated about the vertical axis.

    The HDRI is rotated before conversion so that lighting and backdrop turn together.
    """
    key = f"{name}_r{int(rotation_deg) % 360}_b{int(blur * 1000)}"
    out = ENV_CACHE / key
    ibl, sky = out / "light" / "light_ibl.ktx", out / "backdrop" / "backdrop_skybox.ktx"
    if ibl.exists() and sky.exists():
        return ibl, sky
    out.mkdir(parents=True, exist_ok=True)
    hdr = cv2.imread(str(HDRI / f"{name}_2k.hdr"), cv2.IMREAD_UNCHANGED)
    if hdr is None:
        raise FileNotFoundError(HDRI / f"{name}_2k.hdr")
    hdr = np.roll(hdr, int(round(rotation_deg / 360.0 * hdr.shape[1])), axis=1)
    src = out / "env.hdr"
    cv2.imwrite(str(src), hdr)
    cmgen = str(SDK / "bin" / "cmgen")
    for folder, extra in (("light", ["--size=256"]), ("backdrop", ["--size=1024", f"--extract-blur={blur}"])):
        done = subprocess.run([cmgen, "-q", "-x", str(out / folder), "--format=ktx", *extra, str(src)],
                              capture_output=True, text=True)
        if done.returncode != 0:
            raise RuntimeError("cmgen failed: " + (done.stdout + done.stderr)[-500:])
    return ibl, sky


def _material_for(part: str) -> str:
    if "Sclera" in part or "Eyeball" in part:
        return "eye"
    if "Teeth" in part or "Gums" in part or "Tongue" in part:
        return "mouth"
    return "skin"


def render(avatar_data: str | Path, preset: str | dict, frames: list[dict], size: tuple[int, int] = (1024, 1024),
           skin: dict | None = None, camera: dict | None = None, msaa: int = 4) -> np.ndarray:
    """frames: [{"yaw": degrees, "weights": {blendshape name: weight}}]. Returns (K,H,W,3) uint8."""
    build()
    data = Path(avatar_data).resolve()
    meta = json.loads((data / "avatar.json").read_text())
    p = PRESETS[preset] if isinstance(preset, str) else preset
    skin = {**SKIN, **(skin or {})}
    cam = {**CAMERA, **(camera or {})}
    ibl, sky = environment(p["hdri"], p.get("rotation", 0), p.get("blur", 0.08))
    names = meta["blendshapes"]
    target = meta["faceCenter"]
    w, h = size
    lines = [f"dir {data}", f"materials {RENDERER / 'materials'}", f"size {w} {h}", f"msaa {msaa}",
             f"mesh {meta['vertexCount']} {len(names)} {names.index('jawOpen') if 'jawOpen' in names else -1}",
             f"ibl {ibl} {p['ibl']} 0", f"skybox {sky} {p['sky']}",
             f"camera {cam['focal_mm']} {cam['distance']} {cam['pitch_deg']} {target[0]} {target[1] - 0.012} {target[2]}",
             "exposure {} {} {}".format(*p["exposure"]),
             f"look {p['tone']} {p.get('contrast', 1.0)} {p.get('saturation', 1.0)} {p.get('bloom', 0.0)} {p.get('vignette', 0.0)} {p.get('shadow_softness', 1.5)}",
             "skin {} {} {} {} {} {} {}".format(skin["roughness"], skin["thickness"], *skin["subsurface_color"],
                                                 skin["subsurface_power"], skin["ao"])]
    for light in p["lights"]:
        lines.append("light {} {} {} {} {} {} {} {}".format(*light["dir"], *light["color"], light["lux"], int(light["shadows"])))
    for part in meta["parts"]:
        tex, tw, th = "-", 0, 0
        if part["texture"]:
            raw = data / (part["texture"] + ".rgba")
            img = Image.open(data / part["texture"]).convert("RGBA")
            tw, th = img.size
            if not raw.exists() or raw.stat().st_mtime < (data / part["texture"]).stat().st_mtime:
                raw.write_bytes(img.tobytes())
            tex = str(raw)
        lines.append("part {} {} {} {} {} {} {} {} {} {} {}".format(
            part["name"].replace(" ", "_"), _material_for(part["name"]), part["indexOffset"], part["indexCount"],
            *part["color"], part["roughness"], tex, tw, th))
    for f in frames:
        weights = f.get("weights", {})
        vec = [weights.get(n, 0.0) for n in names] if isinstance(weights, dict) else list(weights)
        lines.append("frame {} {}".format(f.get("yaw", 0.0), " ".join(f"{v:.5f}" for v in vec)))
    job, out = data / "_render.job", data / "_render.rgba"
    job.write_text("\n".join(lines) + "\n")
    done = subprocess.run([str(BINARY), str(job), str(out)], capture_output=True, text=True)
    if done.returncode != 0:
        raise RuntimeError("Filament render failed: " + (done.stdout + done.stderr)[-800:])
    pixels = np.fromfile(out, dtype=np.uint8).reshape(len(frames), h, w, 4)[..., :3].copy()
    out.unlink()
    return pixels
