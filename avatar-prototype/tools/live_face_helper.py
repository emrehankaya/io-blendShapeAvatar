"""The person's face followed live for the Mac app (mac-app/, LiveCamera.swift): MediaPipe's face landmarker, the
same model the phones' capture uses (ios-capture/Resources/face_landmarker.task), with its 52 blendshape values.

    live_face_helper.py            (reads pictures on stdin, writes one line of JSON per picture on stdout)

A picture: 8 bytes (width and height, little-endian uint32), then width x height x 3 bytes of RGB, top row first, as
the app shows it (mirrored, like a reflection: the Android app measures the mirrored picture too, so the avatar is
given the values as they are). An answer: {"ok": true, "names": [...], "values": [...], "yaw": degrees, "head": [yaw,
pitch, roll]} or {"ok": false}. yaw, from the outer eye corners as the Android app measures it: positive when the face in
the picture turns to the picture's right. head: the head's pose in the picture, in the avatar's terms
(avatar::Renderer::setHeadPose), so that the avatar turns as the face in the picture does (as a reflection): yaw to the
picture's right, pitch down, roll towards the face's right shoulder (the picture's left). It is the frame of the face's
landmarks: across, from the outer corner of one eye to the other's; up, from the chin to the top of the forehead; the
landmarks' depth taken at the scale of their width, as MediaPipe gives it. The first line written is {"ready": true}
once the model is loaded.
"""
from __future__ import annotations

import json
import math
import struct
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
MODEL = ROOT / "ios-capture" / "Resources" / "face_landmarker.task"


def head_pose(face, width: int, height: int) -> tuple[float, float, float]:
    """yaw, pitch, roll in degrees (see the top of this file). In the picture's terms x goes right, y up and z towards
    the viewer; the head's frame is R = Ry(yaw) Rx(pitch) Rz(roll), as the renderer composes it."""
    at = lambda k: np.array([face[k].x * width, -face[k].y * height, -face[k].z * width])
    across = at(263) - at(33)
    up = at(10) - at(152)
    across /= np.linalg.norm(across)
    forward = np.cross(across, up)
    forward /= np.linalg.norm(forward)
    yaw = math.atan2(forward[0], forward[2])
    pitch = math.asin(max(-1.0, min(1.0, -forward[1])))
    # Undo yaw and pitch; what is left of `across` is the roll.
    cy, sy, cp, sp = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch)
    x = np.array([cy * across[0] - sy * across[2], across[1], sy * across[0] + cy * across[2]])   # Ry(-yaw)
    x = np.array([x[0], cp * x[1] + sp * x[2], -sp * x[1] + cp * x[2]])                           # Rx(-pitch)
    roll = math.atan2(x[1], x[0])
    return math.degrees(yaw), math.degrees(pitch), math.degrees(roll)


def main():
    import mediapipe as mp
    from mediapipe.tasks import python as tasks
    from mediapipe.tasks.python import vision
    options = vision.FaceLandmarkerOptions(base_options=tasks.BaseOptions(model_asset_path=str(MODEL)),
                                           running_mode=vision.RunningMode.VIDEO, num_faces=1, output_face_blendshapes=True)
    landmarker = vision.FaceLandmarker.create_from_options(options)
    out = sys.stdout
    out.write(json.dumps({"ready": True}) + "\n")
    out.flush()
    source = sys.stdin.buffer
    clock = 0
    while True:
        head = source.read(8)
        if len(head) < 8:
            return
        width, height = struct.unpack("<II", head)
        data = source.read(width * height * 3)
        if len(data) < width * height * 3:
            return
        picture = np.frombuffer(data, np.uint8).reshape(height, width, 3)
        clock += 33                                   # the landmarker only wants its pictures' times to go up
        result = landmarker.detect_for_video(mp.Image(image_format=mp.ImageFormat.SRGB, data=picture), clock)
        if not result.face_landmarks or not result.face_blendshapes:
            out.write('{"ok": false}\n')
            out.flush()
            continue
        face, shapes = result.face_landmarks[0], result.face_blendshapes[0]
        a, b = face[33], face[263]
        yaw = math.degrees(math.atan2(b.z - a.z, b.x - a.x))
        out.write(json.dumps({"ok": True, "names": [s.category_name for s in shapes], "values": [round(s.score, 4) for s in shapes],
                              "yaw": round(yaw, 2), "head": [round(x, 2) for x in head_pose(face, width, height)],
                              # the 478 points in pixels (z at the picture's width, as MediaPipe gives it): the app
                              # measures the brows' heights from them with the shared code (avc_brow_heights)
                              "points": [round(v, 2) for q in face for v in (q.x * width, q.y * height, q.z * width)]}) + "\n")
        out.flush()


if __name__ == "__main__":
    main()
