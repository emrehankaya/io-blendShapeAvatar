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
When the person bends the head down to show its top (tools/head_bends.py finds where), two models are made, one without those
seconds and one of the whole video, and their hair is joined (tools/join_hair.py): short hair that stands up falls forwards
meanwhile, and one model of both came out as a lump. Long hair is not joined, and neither is anything when one of those
steps fails: then the whole video's model gives everything, as for a video without such seconds.
adopt: the finishing alone, for an avatar already made by the tools by hand (copies it into the item folder).

The item folder, as the app reads it: avatar/ (what the renderer draws), info.json (name, when, from what video),
thumbnail.png, hair.usdz, hair.glb, work/ (frames and the model; kept for making the avatar again).

For the app to follow, every line printed starts with a word: STEP <n> <of> <what> when a step begins, TASK <tool>|<what>
when one of the step's tools starts and TOOK <seconds> ok|failed when it ends, LOG <text> for what the tool itself prints,
DONE <item folder> at the end, FAIL <why> when it stops. Exit status 0 only after DONE.
How long everything took is kept with the avatar (timings.json, written anew after every tool): the five steps, every tool
in them in the order they ran, and the whole.
Pictures of people stay on this Mac.
"""
from __future__ import annotations

import argparse
import contextlib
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


class Timings:
    """How long each step and each tool took, told to the app as it goes and kept in the item folder."""

    def __init__(self) -> None:
        self.file: Path | None = None
        self.began = time.monotonic()
        self.data = {"started": datetime.datetime.now().isoformat(timespec="seconds"), "video": None, "done": False, "seconds": 0.0, "steps": [], "tasks": []}
        self.step_began = self.began

    def keep_in(self, folder: Path, video: str | None) -> None:
        self.file = folder / "timings.json"
        self.data["video"] = video

    def step(self, n: int) -> None:
        self.close_step()
        self.step_began = time.monotonic()
        self.data["steps"].append({"step": n, "what": STEPS[n - 1], "seconds": None})
        say("STEP", n, len(STEPS), STEPS[n - 1])

    def close_step(self) -> None:
        if self.data["steps"]:
            self.data["steps"][-1]["seconds"] = round(time.monotonic() - self.step_began, 2)

    @contextlib.contextmanager
    def task(self, tool: str, what: str):
        """Yields a dict whose "ok" the caller sets to False when the tool failed; an exception is a failure too."""
        say("TASK", f"{tool}|{what}")
        began, result = time.monotonic(), {"ok": True}
        try:
            yield result
        except BaseException:
            result["ok"] = False
            raise
        finally:
            took = time.monotonic() - began
            step = self.data["steps"][-1]["step"] if self.data["steps"] else 0
            self.data["tasks"].append({"step": step, "tool": tool, "what": what, "seconds": round(took, 2), "ok": result["ok"]})
            say("TOOK", "%.2f" % took, "ok" if result["ok"] else "failed")
            self.write()

    def write(self, done: bool = False) -> None:
        self.close_step()
        self.data["seconds"], self.data["done"] = round(time.monotonic() - self.began, 2), done
        if self.file:
            self.file.write_text(json.dumps(self.data, indent=1, ensure_ascii=False))


timings = Timings()


def tool_name(command: list) -> str:
    """The tool a command runs: the script where Python runs one, else the program."""
    words = [Path(str(c)).name for c in command[:2]]
    return words[1] if words[0].startswith("python") and len(words) > 1 else words[0]


def run(command: list, what: str) -> None:
    """Runs a tool, passing on what it prints as LOG lines; stops everything when it fails."""
    with timings.task(tool_name(command), what):
        listen(command, what)


def listen(command: list, what: str) -> None:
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


def attempt(command: list, what: str) -> bool:
    """As run, but a failure is only told (False): there is another way."""
    with timings.task(tool_name(command), what) as result:
        process = subprocess.Popen([str(c) for c in command], cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
        for line in process.stdout:
            line = line.rstrip()
            if line and not line.startswith(("INFO:", "W0000", "WARNING:", "I0000", "UNSUPPORTED")):
                say("LOG", line)
        result["ok"] = process.wait() == 0
        if not result["ok"]:
            say("LOG", f"{what}: olmadı (çıkış {process.returncode}), tek modelle devam ediliyor")
    return result["ok"]


# The template's teeth are yellower than the library's avatars' (the same on the phones); theirs is used.
TEETH = ("0.88 0.78 0.61", "0.84 0.8 0.72")


def finish(item: Path, capture: Path, name: str, video: str | None) -> None:
    avatar = item / "avatar"
    lay = json.loads((capture / "lay.json").read_text())
    # The avatar's own job draws the hair the shared code made from the pictures; the model's hair takes its place.
    job = [l for l in (avatar / "avatar.job").read_text().splitlines() if not l.startswith(("hair ", "scan "))]
    job = [l.replace(*TEETH) if l.startswith("part M_Teeth ") else l for l in job]
    (avatar / "avatar.job").write_text("\n".join(job + [lay["hair_line"]]) + "\n")
    # The neck, the shoulders and the back of the head, which no picture reached, get the person's skin grain over
    # their flat tone (tools/skin_detail.py), before the library's picture is made.
    run([PY, ROOT / "tools/skin_detail.py", avatar], "Deri dokusu (boyun, omuz, ense)")
    sys.path.insert(0, str(ROOT))
    sys.path.insert(0, str(ROOT / "tools"))
    import numpy as np
    from PIL import Image
    import render_device_avatar
    job_text = (avatar / "avatar.job").read_text()
    try:
        (avatar / "avatar.job").write_text(job_text + "lens 85.0 1.25 4.0\n")
        with timings.task("filament_render", "Küçük resim"):
            picture = render_device_avatar.render(avatar, "ofis", 512, [(18.0, {})])[0]
    finally:
        (avatar / "avatar.job").write_text(job_text)
    Image.fromarray(np.ascontiguousarray(picture)).save(item / "thumbnail.png")
    say("LOG", "küçük resim yazıldı")
    run([PY, ROOT / "tools/export_hair.py", item, capture, "--out", item], "Saçın 3B dosyaları (USDZ, GLB)")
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
    timings.keep_in(item, str(args.video) if args.how == "make" else None)

    if args.how == "adopt":
        timings.step(5)
        for part in ("avatar", "result.pack"):
            source = args.made / part
            target = item / part
            if target.exists():
                shutil.rmtree(target) if target.is_dir() else target.unlink()
            (shutil.copytree if source.is_dir() else shutil.copy2)(source, target)
        # The avatar's skin pictures were named by absolute paths into the old folder; the app points them anew.
        finish(item, args.capture.resolve(), args.name or args.made.name, None)
        timings.write(done=True)
        say("DONE", item)
        return

    work = item / "work"
    frames, capture = work / "frames", work / "oc"
    work.mkdir(parents=True, exist_ok=True)
    timings.step(1)
    # First the seconds in which the person bares the teeth towards the camera (tools/teeth_from_video.py): measured
    # now, written into the avatar at the end, and kept out of the 3D model when they come at the video's end.
    teeth_file = work / "teeth.json"
    with timings.task("teeth_from_video.py", "Dişlerin göründüğü saniyeler") as result:       # none found is no failure
        subprocess.run([str(PY), str(ROOT / "tools/teeth_from_video.py"), str(args.video), "--every", "2", "--save", str(teeth_file)],
                       cwd=ROOT, capture_output=True, text=True)
        result["ok"] = teeth_file.exists()
    end = []
    if teeth_file.exists():
        bared = json.loads(teeth_file.read_text())
        say("LOG", f"teeth: {bared['frames']} frames with the teeth bared")
        # Only when they are the video's last part (as the app asks): bared teeth in the middle stay in.
        if bared.get("upper") is not None and bared["seconds"] and min(bared["seconds"]) > 0.6 * bared.get("video_seconds", 0):
            end = ["--end", min(bared["seconds"]) - 0.5]
    # Two models when the person bends the head down to show its top: see above.
    bends_file = work / "bends.json"
    bends_file.unlink(missing_ok=True)
    attempt([PY, ROOT / "tools/head_bends.py", args.video, "--save", bends_file], "Başın eğildiği yerler")
    bends = json.loads(bends_file.read_text()) if bends_file.exists() else {"split": False, "bent": []}
    tool = ROOT / "out/bin/object_capture"
    if not tool.exists():
        tool.parent.mkdir(parents=True, exist_ok=True)
        run(["swiftc", "-O", ROOT / "tools/object_capture.swift", "-o", tool], "Object Capture aracı derleniyor")
    # (--masks must be a folder of its own pictures; --sensitivity high finds the places of nearly all frames.)
    def model(folder: Path, into: Path) -> list:
        return [tool, folder, into, "--detail", "full", "--masks", folder / "masks"]
    two = bool(bends["split"])
    whole_frames, whole = (work / "frames_whole", work / "oc_whole") if two else (frames, capture)
    if two:
        say("LOG", "baş eğik: " + ", ".join("%.0f-%.0f sn" % tuple(b) for b in bends["bent"]) + "; iki model kuruluyor")
        two = attempt([PY, ROOT / "tools/video_frames.py", args.video, frames, "--count", 200, "--masks", "head",
                       "--skip", " ".join("%.2f-%.2f" % tuple(b) for b in bends["bent"])] + end, "Kareler: başın dik olduğu bölüm")
        run([PY, ROOT / "tools/video_frames.py", args.video, whole_frames, "--count", 300, "--masks", "head"] + end, "Kareler: bütün video")
    else:
        run([PY, ROOT / "tools/video_frames.py", args.video, whole_frames, "--count", 150, "--masks", "head"] + end, "Kareler: bütün video")
    timings.step(2)
    two = two and attempt(model(frames, capture) + ["--sensitivity", "high"], "3B model: başın dik olduğu bölüm")
    run(model(whole_frames, whole) + (["--sensitivity", "high"] if bends["split"] else []), "3B model: bütün video")
    timings.step(3)
    two = two and attempt([PY, ROOT / "tools/avatar_from_video.py", capture, "--frames", frames, "--out", item], "Yüz, kafa, kulaklar ve doku")
    if not two:
        run([PY, ROOT / "tools/avatar_from_video.py", whole, "--frames", whole_frames, "--out", item], "Yüz, kafa, kulaklar ve doku")
    timings.step(4)

    def hair(model_: Path, frames_: Path, on: Path, name: str) -> list:
        return [PY, ROOT / "tools/hair_from_capture.py", model_, "--frames", frames_, "--avatar", on, "--name", name, "--texture", 2048, "--no-sheet"]
    for old in (item / "avatar").glob("*_own.rgba"):                         # join_hair.py's, from an earlier making
        old.unlink()
    if two:
        # The whole video's hair on a copy of the avatar; then the two joined on the avatar itself.
        crown = work / "crown"
        shutil.rmtree(crown, ignore_errors=True)
        crown.mkdir()
        shutil.copytree(item / "avatar", crown / "avatar")
        shutil.copy2(item / "result.pack", crown / "result.pack")
        job = crown / "avatar" / "avatar.job"
        job.write_text(job.read_text().replace(str(item / "avatar"), str(crown / "avatar")))
        two = (attempt(hair(capture, frames, item, "scan"), "Saç: başın dik olduğu bölüm") and attempt(hair(whole, whole_frames, crown, "crownscan"), "Saç: bütün video")
               and attempt([PY, ROOT / "tools/join_hair.py", item / "avatar", capture, "--name", "scan", "--crown", crown / "avatar",
                            "--crown-capture", whole, "--crown-name", "crownscan"], "İki saçın birleştirilmesi"))
        shutil.rmtree(crown, ignore_errors=True)
    if not two:
        run(hair(whole, whole_frames, item, "scan"), "Saç: bütün video")
        capture = whole
    timings.step(5)
    finish(item, capture, args.name or args.video.stem, str(args.video))
    # How much of the teeth the gums leave bare, from the frames in which the person bares them towards the camera
    # (tools/teeth_from_video.py). A video without such frames keeps the renderer's typical gums: nothing stops here.
    with timings.task("teeth_from_video.py", "Diş etinin ayarı"):
        teeth = subprocess.run([str(PY), str(ROOT / "tools/teeth_from_video.py"), "--load", str(teeth_file), str(item / "avatar")],
                               cwd=ROOT, capture_output=True, text=True)
    for line in teeth.stdout.splitlines():
        if line.startswith("teeth:"):
            say("LOG", line)
    timings.write(done=True)
    say("LOG", "toplam %.0f sn" % timings.data["seconds"])
    say("DONE", item)


if __name__ == "__main__":
    main()
