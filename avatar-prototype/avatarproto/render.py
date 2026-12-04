"""Small offscreen renderer (OpenGL via moderngl).

Used for three things: drawing the template so MediaPipe can find its
landmarks, producing depth maps for visibility tests, and rasterising the
mesh in UV space for texture baking. The same passes map directly onto
Metal / OpenGL ES on a phone.
"""
from __future__ import annotations

from dataclasses import dataclass

import moderngl
import numpy as np
from PIL import Image

_ctx: moderngl.Context | None = None


def ctx() -> moderngl.Context:
    global _ctx
    if _ctx is None:
        _ctx = moderngl.create_standalone_context()
    return _ctx


@dataclass
class Camera:
    """view: 4x4 model->camera (camera looks down -Z, Y up); proj: 4x4 clip."""
    view: np.ndarray
    proj: np.ndarray
    width: int
    height: int

    def project(self, pts: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """Model points -> pixel coordinates (u right, v down) and NDC depth."""
        h = np.c_[pts, np.ones(len(pts))] @ (self.proj @ self.view).T
        ndc = h[:, :3] / h[:, 3:4]
        u = (ndc[:, 0] * 0.5 + 0.5) * self.width
        v = (1.0 - (ndc[:, 1] * 0.5 + 0.5)) * self.height
        return np.stack([u, v], axis=1), ndc[:, 2]

    def view_dirs(self, pts: np.ndarray) -> np.ndarray:
        """Unit vectors from each model point toward the camera."""
        rot = self.view[:3, :3]
        if abs(self.proj[3, 3] - 1.0) < 1e-9:           # orthographic
            return np.broadcast_to(rot.T @ np.array([0.0, 0.0, 1.0]), pts.shape).copy()
        eye = -rot.T @ self.view[:3, 3]
        d = eye - pts
        return d / np.linalg.norm(d, axis=1, keepdims=True)


def look_at(eye, target, up=(0.0, 0.0, 1.0)) -> np.ndarray:
    eye, target, up = (np.asarray(v, dtype=np.float64) for v in (eye, target, up))
    f = target - eye
    f /= np.linalg.norm(f)
    r = np.cross(f, up)
    r /= np.linalg.norm(r)
    u = np.cross(r, f)
    view = np.eye(4)
    view[0, :3], view[1, :3], view[2, :3] = r, u, -f
    view[:3, 3] = -view[:3, :3] @ eye
    return view


def perspective(fov_y_deg: float, aspect: float, near: float, far: float) -> np.ndarray:
    f = 1.0 / np.tan(np.radians(fov_y_deg) / 2)
    p = np.zeros((4, 4))
    p[0, 0], p[1, 1] = f / aspect, f
    p[2, 2], p[2, 3] = (far + near) / (near - far), 2 * far * near / (near - far)
    p[3, 2] = -1.0
    return p


def orbit_camera(center, yaw_deg=0.0, pitch_deg=0.0, distance=0.6, fov_y_deg=18.0,
                 width=1024, height=1024) -> Camera:
    """Perspective camera circling a head that faces -Y with Z up."""
    yaw, pitch = np.radians(yaw_deg), np.radians(pitch_deg)
    offset = distance * np.array([np.sin(yaw) * np.cos(pitch), -np.cos(yaw) * np.cos(pitch), np.sin(pitch)])
    center = np.asarray(center, dtype=np.float64)
    return Camera(look_at(center + offset, center), perspective(fov_y_deg, width / height, 0.05, 5.0), width, height)


def weak_perspective_camera(scale: float, rot: np.ndarray, t: np.ndarray, width: int, height: int,
                            depth_center: float = 0.0, depth_range: float = 1.0) -> Camera:
    """Camera for the fitted model  pixel(u, -v) = scale * rot[:2] @ X + t."""
    view = np.eye(4)
    view[:3, :3] = rot
    proj = np.eye(4)
    proj[0, 0], proj[0, 3] = 2 * scale / width, 2 * t[0] / width - 1
    proj[1, 1], proj[1, 3] = 2 * scale / height, 2 * t[1] / height + 1
    proj[2, 2], proj[2, 3] = -1.0 / depth_range, depth_center / depth_range
    return Camera(view, proj, width, height)


_VS = """
#version 330
uniform mat4 mvp;
uniform bool uv_space;
in vec3 in_pos; in vec3 in_nrm; in vec2 in_uv; in float in_id;
out vec3 v_pos; out vec3 v_nrm; out vec2 v_uv; flat out float v_id;
void main() {
    v_pos = in_pos; v_nrm = in_nrm; v_uv = in_uv; v_id = in_id;
    gl_Position = uv_space ? vec4(in_uv * 2.0 - 1.0, 0.0, 1.0) : mvp * vec4(in_pos, 1.0);
}
"""

_FS = """
#version 330
uniform sampler2D tex;
uniform bool use_tex;
uniform vec3 flat_color;
uniform vec3 light_dir;
uniform float ambient;
uniform float alpha_cut;
in vec3 v_pos; in vec3 v_nrm; in vec2 v_uv; flat in float v_id;
layout(location = 0) out vec4 o_color;
layout(location = 1) out vec4 o_pos;
layout(location = 2) out vec4 o_nrm;
void main() {
    vec4 base = use_tex ? texture(tex, v_uv) : vec4(flat_color, 1.0);
    if (base.a < alpha_cut) discard;
    vec3 n = normalize(v_nrm);
    float diff = max(dot(n, normalize(light_dir)), 0.0);
    o_color = vec4(base.rgb * (ambient + (1.0 - ambient) * diff), 1.0);
    o_pos = vec4(v_pos, 1.0);
    o_nrm = vec4(n, v_id);
}
"""

_prog = None


def _program():
    global _prog
    if _prog is None:
        _prog = ctx().program(vertex_shader=_VS, fragment_shader=_FS)
    return _prog


@dataclass
class DrawItem:
    """One material group: triangles sharing a texture or flat colour."""
    positions: np.ndarray     # (T,3,3)
    normals: np.ndarray       # (T,3,3)
    uvs: np.ndarray           # (T,3,2)
    tri_ids: np.ndarray       # (T,) global triangle ids, written to the id buffer
    texture: np.ndarray | None = None      # (H,W,3|4) uint8
    color: tuple[float, float, float] = (0.8, 0.8, 0.8)
    alpha_cut: float = 0.0


@dataclass
class RenderResult:
    color: np.ndarray    # (H,W,3) uint8
    position: np.ndarray  # (H,W,3) float32 model-space position per pixel
    normal: np.ndarray   # (H,W,3) float32
    tri_id: np.ndarray   # (H,W) int32, -1 where empty
    depth: np.ndarray    # (H,W) float32 NDC depth in [-1,1], 1 where empty

    @property
    def mask(self) -> np.ndarray:
        return self.tri_id >= 0


def render(items: list[DrawItem], camera: Camera | None, size: tuple[int, int] | None = None,
           uv_space: bool = False, light_dir=(0.3, -1.0, 0.5), ambient: float = 0.45,
           background=(0.55, 0.57, 0.6)) -> RenderResult:
    c = ctx()
    width, height = size if size else (camera.width, camera.height)
    color_t = c.texture((width, height), 4, dtype="f1")
    pos_t = c.texture((width, height), 4, dtype="f4")
    nrm_t = c.texture((width, height), 4, dtype="f4")
    depth_t = c.depth_texture((width, height))
    fbo = c.framebuffer([color_t, pos_t, nrm_t], depth_t)
    fbo.use()
    fbo.clear(*background, 1.0, depth=1.0)
    # Buffers 1 and 2 must start empty (id = -1 marks "no geometry").
    pos_t.write(np.zeros((height, width, 4), dtype="f4").tobytes())
    nrm_t.write(np.full((height, width, 4), -1.0, dtype="f4").tobytes())
    if uv_space:
        c.disable(moderngl.DEPTH_TEST)
    else:
        c.enable(moderngl.DEPTH_TEST)
    c.disable(moderngl.CULL_FACE)

    prog = _program()
    prog["uv_space"].value = uv_space
    mvp = np.eye(4) if camera is None else camera.proj @ camera.view
    prog["mvp"].write(mvp.T.astype("f4").tobytes())
    prog["light_dir"].value = tuple(float(x) for x in light_dir)
    prog["ambient"].value = float(ambient)

    keep = []
    for item in items:
        n = len(item.positions)
        if n == 0:
            continue
        data = np.concatenate([
            item.positions.reshape(n * 3, 3), item.normals.reshape(n * 3, 3),
            item.uvs.reshape(n * 3, 2), np.repeat(item.tri_ids, 3).reshape(n * 3, 1),
        ], axis=1).astype("f4")
        vbo = c.buffer(data.tobytes())
        vao = c.vertex_array(prog, [(vbo, "3f 3f 2f 1f", "in_pos", "in_nrm", "in_uv", "in_id")])
        prog["alpha_cut"].value = float(item.alpha_cut)
        prog["flat_color"].value = tuple(float(x) for x in item.color)
        if item.texture is not None:
            img = np.ascontiguousarray(item.texture[::-1])
            tex = c.texture((img.shape[1], img.shape[0]), img.shape[2], img.tobytes())
            tex.build_mipmaps()
            tex.filter = (moderngl.LINEAR_MIPMAP_LINEAR, moderngl.LINEAR)
            tex.use(0)
            prog["tex"].value = 0
            prog["use_tex"].value = True
            keep.append(tex)
        else:
            prog["use_tex"].value = False
        vao.render(moderngl.TRIANGLES)
        keep += [vbo, vao]

    def read(att, comps, dtype):
        raw = fbo.read(components=comps, attachment=att, dtype=dtype)
        arr = np.frombuffer(raw, dtype=np.uint8 if dtype == "f1" else np.float32)
        return arr.reshape(height, width, comps)[::-1].copy()

    col = read(0, 4, "f1")[..., :3]
    pos = read(1, 4, "f4")[..., :3]
    nrm4 = read(2, 4, "f4")
    depth = np.frombuffer(fbo.read(attachment=-1, components=1, dtype="f4"), dtype=np.float32)
    depth = depth.reshape(height, width)[::-1].copy() * 2.0 - 1.0
    for obj in keep + [fbo, color_t, pos_t, nrm_t, depth_t]:
        obj.release()
    return RenderResult(col, pos, nrm4[..., :3], np.round(nrm4[..., 3]).astype(np.int32), depth)


def load_image(path) -> np.ndarray:
    return np.asarray(Image.open(path).convert("RGB"))


def save_image(path, arr: np.ndarray) -> None:
    Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8)).save(path)
