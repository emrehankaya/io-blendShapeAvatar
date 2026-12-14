"""The avatar from one video round the head, all steps in a row, for the Mac app (mac-app/; README, "Mac uygulaması").

    mac_make_avatar.py make <video> <item folder> [--name "Ad"]
    mac_make_avatar.py adopt <folder of tools/avatar_from_video.py> <object capture folder> <item folder> [--name "Ad"]

make: tools/video_frames.py (the sharpest frames, head masks), Object Capture (out/bin/object_capture, built from
tools/object_capture.swift when missing), tools/avatar_from_video.py (the avatar), tools/hair_from_capture.py (the
hair, --no-sheet), then the item is finished: the avatar's job draws the hair from the model (its `scan` line), a
the person's skin grain on the neck, shoulders and back of the head (tools/skin_detail.py), a
picture of the avatar for the library (thumbnail.png) and the hair alone as a 3D file (hair.usdz, hair.glb). Last,
tools/teeth_from_video.py reads from the same video how much of the person's teeth shows (a few seconds towards the
camera with the teeth together and bared, in a broad grin); without such frames the avatar keeps typical gums.
adopt: the finishing alone, for an avatar already made by the tools by hand (copies it into the item folder).

The item folder, as the app reads it: avatar/ (what the renderer draws), info.json (name, when, from what video),
thumbnail.png, hair.usdz, hair.glb, work/ (frames and the model; kept for making the avatar again).

For the app to follow, every line printed starts with a word: STEP <n> <of> <what> when a step begins, LOG <text> for
what the step's own tool prints, DONE <item folder> at the end, FAIL <why> when it stops. Exit status 0 only after DONE.
Pictures of people stay on this Mac.
"""
from __future__ import annotations

import argparse
import datetime
import json
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PY = ROOT / ".venv" / "bin" / "python"
STEPS = ["Kareler seçiliyor", "3B model kuruluyor (Object Capture)", "Yüz ve kafa oturtuluyor", "Saç işleniyor", "Son dokunuşlar"]


def say(*words) -> None:
    print(" ".join(str(w) for w in words), flush=True)


def run(command: list, what: str) -> None:
    """Runs a tool, passing on what it prints as LOG lines; stops everything when it fails."""
    process = subprocess.Popen([str(c) for c in command], cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
    tail = []
    for line in process.stdout:
        line = line.rstrip()
        if not line or line.startswith(("INFO:", "W0000", "WARNING:", "I0000", "UNSUPPORTED")):
            continue
        tail = (tail + [line])[-6:]
        say("LOG", line)
    if process.wait() != 0:
        say("FAIL", f"{what}: " + (tail[-1] if tail else f"exit {process.returncode}"))
        sys.exit(1)


def finish(item: Path, capture: Path, name: str, video: str | None) -> None:
    avatar = item / "avatar"
    lay = json.loads((capture / "lay.json").read_text())
    # The avatar's own job draws the hair the shared code made from the pictures; the model's hair takes its place.
    job = [l for l in (avatar / "avatar.job").read_text().splitlines() if not l.startswith(("hair ", "scan "))]
    (avatar / "avatar.job").write_text("\n".join(job + [lay["hair_line"]]) + "\n")
    # The neck, the shoulders and the back of the head, which no picture reached, get the person's skin grain over
    # their flat tone (tools/skin_detail.py), before the library's picture is made.
    run([PY, ROOT / "tools/skin_detail.py", avatar], "deri dokusu")
    sys.path.insert(0, str(ROOT))
    sys.path.insert(0, str(ROOT / "tools"))
    import numpy as np
    from PIL import Image
    import render_device_avatar
    job_text = (avatar / "avatar.job").read_text()
    try:
        (avatar / "avatar.job").write_text(job_text + "lens 85.0 1.25 4.0\n")
        picture = render_device_avatar.render(avatar, "ofis", 512, [(18.0, {})])[0]
    finally:
        (avatar / "avatar.job").write_text(job_text)
    Image.fromarray(np.ascontiguousarray(picture)).save(item / "thumbnail.png")
    say("LOG", "küçük resim yazıldı")
    run([PY, ROOT / "tools/export_hair.py", item, capture, "--out", item], "saç dosyası")
    info = {"name": name, "created": datetime.datetime.now().isoformat(timespec="seconds"), "video": video,
            "hold": lay.get("hold")}
    (item / "info.json").write_text(json.dumps(info, indent=1, ensure_ascii=False))


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="how", required=True)
    make = sub.add_parser("make")
    make.add_argument("video", type=Path)
    make.add_argument("item", type=Path)
    make.add_argument("--name", default="")
    adopt = sub.add_parser("adopt")
    adopt.add_argument("made", type=Path)
    adopt.add_argument("capture", type=Path)
    adopt.add_argument("item", type=Path)
    adopt.add_argument("--name", default="")
    args = ap.parse_args()
    item = args.item.resolve()
    item.mkdir(parents=True, exist_ok=True)
    began = time.time()

    if args.how == "adopt":
        say("STEP", 5, 5, STEPS[4])
        for part in ("avatar", "result.pack"):
            source = args.made / part
            target = item / part
            if target.exists():
                shutil.rmtree(target) if target.is_dir() else target.unlink()
            (shutil.copytree if source.is_dir() else shutil.copy2)(source, target)
        # The avatar's skin pictures were named by absolute paths into the old folder; the app points them anew.
        finish(item, args.capture.resolve(), args.name or args.made.name, None)
        say("DONE", item)
        return

    work = item / "work"
    frames, capture = work / "frames", work / "oc"
    work.mkdir(parents=True, exist_ok=True)
    say("STEP", 1, 5, STEPS[0])
    # First the seconds in which the person bares the teeth towards the camera (tools/teeth_from_video.py): measured
    # now, written into the avatar at the end, and kept out of the 3D model when they come at the video's end.
    teeth_file = work / "teeth.json"
    teeth = subprocess.run([str(PY), str(ROOT / "tools/teeth_from_video.py"), str(args.video), "--every", "2", "--save", str(teeth_file)],
                           cwd=ROOT, capture_output=True, text=True)
    end = []
    if teeth_file.exists():
        bared = json.loads(teeth_file.read_text())
        say("LOG", f"teeth: {bared['frames']} frames with the teeth bared")
        # Only when they are the video's last part (as the app asks): bared teeth in the middle stay in.
        if bared.get("upper") is not None and bared["seconds"] and min(bared["seconds"]) > 0.6 * bared.get("video_seconds", 0):
            end = ["--end", min(bared["seconds"]) - 0.5]
    run([PY, ROOT / "tools/video_frames.py", args.video, frames, "--count", 150, "--masks", "head"] + end, STEPS[0])
    say("STEP", 2, 5, STEPS[1])
    tool = ROOT / "out/bin/object_capture"
    if not tool.exists():
        tool.parent.mkdir(parents=True, exist_ok=True)
        run(["swiftc", "-O", ROOT / "tools/object_capture.swift", "-o", tool], "Object Capture aracı derlenemedi")
    run([tool, frames, capture, "--detail", "full", "--masks", frames / "masks"], STEPS[1])
    say("STEP", 3, 5, STEPS[2])
    run([PY, ROOT / "tools/avatar_from_video.py", capture, "--frames", frames, "--out", item], STEPS[2])
    say("STEP", 4, 5, STEPS[3])
    run([PY, ROOT / "tools/hair_from_capture.py", capture, "--frames", frames, "--avatar", item, "--name", "scan", "--texture", 2048, "--no-sheet"], STEPS[3])
    say("STEP", 5, 5, STEPS[4])
    finish(item, capture, args.name or args.video.stem, str(args.video))
    # How much of the teeth the gums leave bare, from the frames in which the person bares them towards the camera
    # (tools/teeth_from_video.py). A video without such frames keeps the renderer's typical gums: nothing stops here.
    teeth = subprocess.run([str(PY), str(ROOT / "tools/teeth_from_video.py"), "--load", str(teeth_file), str(item / "avatar")],
                           cwd=ROOT, capture_output=True, text=True)
    for line in teeth.stdout.splitlines():
        if line.startswith("teeth:"):
            say("LOG", line)
    say("LOG", "toplam %.0f sn" % (time.time() - began))
    say("DONE", item)


if __name__ == "__main__":
    main()
