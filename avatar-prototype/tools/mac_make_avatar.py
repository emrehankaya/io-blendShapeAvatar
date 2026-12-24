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
steps fails: then the whole video's model gives the hair, as for a video without such seconds. The face comes from the first model,
unless the whole video's shows it clearly better (tools/model_likeness.py holds both against the frames): Object Capture at times
lays the pictures of a face wrongly over each other, and says nothing of it. Where neither is good the seconds with the chin raised are
left out as well and a third model is made: of a face that smiles, or bares its nostrils, in one part of the video only, the nose or the
mouth's corner came out twice.
adopt: the finishing alone, for an avatar already made by the tools by hand (copies it into the item folder).

The item folder, as the app reads it: avatar/ (what the renderer draws), info.json (name, when, from what video),
thumbnail.png, hair.usdz, hair.glb, work/ (frames and the model; kept for making the avatar again).

For the app to follow, every line printed starts with a word: STEP <n> <of> <what> when a step begins, TASK <number> <step> <tool>|<what>
when a tool starts and TOOK <number> <seconds> ok|failed when it ends (several run at the same time), LOG <text> for what the tool itself prints,
OVER <n> when a
step has nothing more to run (a later TASK of it opens it again), DONE <item folder> at the end, FAIL <why> when it stops. Exit status 0 only after DONE.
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
import threading
import time
from concurrent.futures import FIRST_EXCEPTION, ThreadPoolExecutor, wait
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PY = ROOT / ".venv" / "bin" / "python"
STEPS = ["Kareler seçiliyor", "3B model kuruluyor (Object Capture)", "Yüz ve kafa oturtuluyor", "Saç işleniyor", "Son dokunuşlar"]


def say(*words) -> None:
    sys.stdout.write(" ".join(str(w) for w in words) + "\n")          # (one write: tools run side by side)
    sys.stdout.flush()


class Timings:
    """How long each step and each tool took, told to the app as it goes and kept in the item folder. Tools of different
    steps run at the same time: a step lasts from its first tool's start to its last one's end, and the steps and the
    tools together add up to more than the whole."""

    def __init__(self) -> None:
        self.file: Path | None = None
        self.lock = threading.Lock()
        self.began = time.monotonic()
        self.count = 0
        self.expected: dict = {}         # how many tools each step has, once that is known
        self.data = {"started": datetime.datetime.now().isoformat(timespec="seconds"), "video": None, "done": False, "seconds": 0.0, "steps": [], "tasks": []}

    def keep_in(self, folder: Path, video: str | None) -> None:
        self.file = folder / "timings.json"
        self.data["video"] = video

    @contextlib.contextmanager
    def task(self, step: int, tool: str, what: str):
        """Yields a dict whose "ok" the caller sets to False when the tool failed; an exception is a failure too."""
        began, result = time.monotonic(), {"ok": True}
        with self.lock:
            self.count += 1
            number = self.count
            if not any(s["step"] == step for s in self.data["steps"]):
                self.data["steps"].append({"step": step, "what": STEPS[step - 1], "began": round(began - self.began, 2), "seconds": None})
                self.data["steps"].sort(key=lambda s: s["step"])
                say("STEP", step, len(STEPS), STEPS[step - 1])
            say("TASK", number, step, f"{tool}|{what}")
        try:
            yield result
        except BaseException:
            result["ok"] = False
            raise
        finally:
            ended = time.monotonic()
            with self.lock:
                self.data["tasks"].append({"step": step, "tool": tool, "what": what, "began": round(began - self.began, 2),
                                           "seconds": round(ended - began, 2), "ok": result["ok"]})
                self.data["tasks"].sort(key=lambda k: (k["step"], k["began"]))
                mine = next(s for s in self.data["steps"] if s["step"] == step)
                mine["seconds"] = round(ended - self.began - mine["began"], 2)
                say("TOOK", number, "%.2f" % (ended - began), "ok" if result["ok"] else "failed")
                self.tell_over(step)
            self.write()

    def tell_over(self, step: int) -> None:
        if step in self.expected and sum(k["step"] == step for k in self.data["tasks"]) >= self.expected[step]:
            say("OVER", step)

    def expect(self, counts: dict) -> None:
        with self.lock:
            self.expected = counts

    def write(self, done: bool = False) -> None:
        with self.lock:
            self.data["seconds"], self.data["done"] = round(time.monotonic() - self.began, 2), done
            if self.file:
                self.file.write_text(json.dumps(self.data, indent=1, ensure_ascii=False))


timings = Timings()
running: set = set()                 # the tools' processes
stopping = threading.Event()


def stop_all() -> None:
    """Ends what still runs beside a tool that failed."""
    stopping.set()
    for process in list(running):
        with contextlib.suppress(ProcessLookupError):
            process.terminate()


def tool_name(command: list) -> str:
    """The tool a command runs: the script where Python runs one, else the program."""
    words = [Path(str(c)).name for c in command[:2]]
    return words[1] if words[0].startswith("python") and len(words) > 1 else words[0]


def listen(command: list) -> tuple[int, list]:
    """Runs a command, passing on what it prints as LOG lines: its exit status and the last lines."""
    if stopping.is_set():
        return -1, []
    process = subprocess.Popen([str(c) for c in command], cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
    running.add(process)
    tail = []
    for line in process.stdout:
        line = line.rstrip()
        if not line or line.startswith(("INFO:", "W0000", "WARNING:", "I0000", "UNSUPPORTED")):
            continue
        tail = (tail + [line])[-6:]
        say("LOG", line)
    status = process.wait()
    running.discard(process)
    return status, tail


class Failed(Exception):
    """A tool without which there is no avatar failed."""


def run(step: int, command: list, what: str) -> None:
    """Runs a tool of a step; when it fails there is no avatar (Failed)."""
    with timings.task(step, tool_name(command), what):
        status, tail = listen(command)
        if status != 0:
            raise Failed(f"{what}: " + (tail[-1] if tail else f"çıkış {status}"))


def attempt(step: int, command: list, what: str, not_for: tuple = ()) -> bool:
    """As run, but a failure is only told (False): there is another way. not_for: an exit status with which the tool says that
    its work does not apply to this person, and what to tell then: False as well, but nothing went wrong."""
    with timings.task(step, tool_name(command), what) as result:
        status, _ = listen(command)
        if not_for and status == not_for[0]:
            say("LOG", not_for[1])
            return False
        result["ok"] = status == 0
        if status != 0 and not stopping.is_set():
            say("LOG", f"{what}: olmadı (çıkış {status}), tek modelle devam ediliyor")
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
    run(5, [PY, ROOT / "tools/skin_detail.py", avatar], "Deri dokusu (boyun, omuz, ense)")
    sys.path.insert(0, str(ROOT))
    sys.path.insert(0, str(ROOT / "tools"))
    import numpy as np
    from PIL import Image
    import render_device_avatar
    job_text = (avatar / "avatar.job").read_text()
    try:
        (avatar / "avatar.job").write_text(job_text + "lens 85.0 1.25 4.0\n")
        with timings.task(5, "filament_render", "Küçük resim"):
            picture = render_device_avatar.render(avatar, "ofis", 512, [(18.0, {})])[0]
    finally:
        (avatar / "avatar.job").write_text(job_text)
    Image.fromarray(np.ascontiguousarray(picture)).save(item / "thumbnail.png")
    say("LOG", "küçük resim yazıldı")
    run(5, [PY, ROOT / "tools/export_hair.py", item, capture, "--out", item], "Saçın 3B dosyaları (USDZ, GLB)")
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

    try:
        if args.how == "adopt":
            adopt_avatar(args.made, args.capture.resolve(), item, args.name or args.made.name)
        else:
            make_avatar(args.video, item, args.name or args.video.stem)
    except Failed as why:
        stop_all()
        say("FAIL", why)
        sys.exit(1)
    timings.write(done=True)
    say("LOG", "toplam %.0f sn" % timings.data["seconds"])
    say("DONE", item)


def adopt_avatar(made: Path, capture: Path, item: Path, name: str) -> None:
    """The finishing alone, for an avatar made by the tools by hand."""
    for part in ("avatar", "result.pack"):
        source = made / part
        target = item / part
        if target.exists():
            shutil.rmtree(target) if target.is_dir() else target.unlink()
        (shutil.copytree if source.is_dir() else shutil.copy2)(source, target)
    # The avatar's skin pictures were named by absolute paths into the old folder; the app points them anew.
    finish(item, capture, name, None)


def make_avatar(video: Path, item: Path, name: str) -> None:
    """All of it. What does not wait for something else runs beside it: the two models (each as soon as its pictures are
    chosen), then the two held against the frames, then the two hairs."""
    work = item / "work"
    frames, capture = work / "frames", work / "oc"
    work.mkdir(parents=True, exist_ok=True)
    tool = ROOT / "out/bin/object_capture"
    teeth_file, bends_file = work / "teeth.json", work / "bends.json"
    for old in (teeth_file, bends_file):
        old.unlink(missing_ok=True)

    def look_for_teeth() -> None:
        # The seconds in which the person bares the teeth towards the camera (tools/teeth_from_video.py): measured now,
        # written into the avatar at the end, and kept out of the 3D model when they come at the video's end.
        with timings.task(1, "teeth_from_video.py", "Dişlerin göründüğü saniyeler") as result:       # none found is no failure
            listen([PY, ROOT / "tools/teeth_from_video.py", video, "--every", "2", "--save", teeth_file])
            result["ok"] = teeth_file.exists()

    with ThreadPoolExecutor(4) as beside:
        def both(*works) -> list:
            """Runs them side by side; one that raises stops the others."""
            waiting = [beside.submit(w) for w in works]
            for w in wait(waiting, return_when=FIRST_EXCEPTION).done:
                if w.exception():
                    stop_all()
                    raise w.exception()
            return [w.result() for w in waiting]

        if not tool.exists():
            tool.parent.mkdir(parents=True, exist_ok=True)
            run(1, ["swiftc", "-O", ROOT / "tools/object_capture.swift", "-o", tool], "Object Capture aracı derleniyor")
        both(look_for_teeth, lambda: attempt(1, [PY, ROOT / "tools/head_bends.py", video, "--save", bends_file], "Başın eğildiği yerler"))
        end = []
        if teeth_file.exists():
            bared = json.loads(teeth_file.read_text())
            # Only when they are the video's last part (as the app asks): bared teeth in the middle stay in.
            if bared.get("upper") is not None and bared["seconds"] and min(bared["seconds"]) > 0.6 * bared.get("video_seconds", 0):
                end = ["--end", min(bared["seconds"]) - 0.5]
        # Two models when the person bends the head down to show its top: see above.
        bends = json.loads(bends_file.read_text()) if bends_file.exists() else {"split": False, "bent": []}
        split = bool(bends["split"])
        timings.expect({1: 4, 2: 2, 3: 3, 4: 3, 5: 4} if split else {1: 3, 2: 1, 3: 1, 4: 1, 5: 4})
        bent = " ".join("%.2f-%.2f" % tuple(b) for b in bends["bent"])
        whole_frames, whole = (work / "frames_whole", work / "oc_whole") if split else (frames, capture)
        pick = [PY, ROOT / "tools/video_frames.py", video]

        # (--masks must be a folder of its own pictures; --sensitivity high finds the places of nearly all frames.)
        def model(folder: Path, into: Path) -> list:
            return [tool, folder, into, "--detail", "full", "--masks", folder / "masks"] + (["--sensitivity", "high"] if split else [])

        def fit(model_: Path, frames_: Path) -> list:
            return [PY, ROOT / "tools/avatar_from_video.py", model_, "--frames", frames_, "--out", item]

        def hair(model_: Path, frames_: Path, on: Path, called: str) -> list:
            return [PY, ROOT / "tools/hair_from_capture.py", model_, "--frames", frames_, "--avatar", on, "--name", called, "--texture", 2048, "--no-sheet"]

        def upright() -> bool:
            """The face and the head, on the model without the bent seconds."""
            return (attempt(1, pick + [frames, "--count", 200, "--masks", "head", "--skip", bent] + end, "Kareler: başın dik olduğu bölüm")
                    and attempt(2, model(frames, capture), "3B model: başın dik olduğu bölüm")
                    and attempt(3, fit(*face_from()), "Yüz, kafa, kulaklar ve doku"))

        def all_of_it() -> None:
            run(1, pick + [whole_frames, "--count", 300 if split else 150, "--masks", "head"] + (["--sparse", bent] if split else []) + end, "Kareler: bütün video")
            run(2, model(whole_frames, whole), "3B model: bütün video")

        if split:
            say("LOG", "baş eğik: " + ", ".join("%.0f-%.0f sn" % tuple(b) for b in bends["bent"]) + "; iki model kuruluyor")
        crown = work / "crown"
        for old in (item / "avatar").glob("*_own.rgba"):                     # join_hair.py's, from an earlier making
            old.unlink()

        copied, ready = threading.Event(), []            # the bald avatar's copy, for the whole video's hair
        modelled, made = threading.Event(), []           # the whole video's model

        def likeness(model_: Path, frames_: Path) -> float:
            said = model_ / "likeness.json"
            said.unlink(missing_ok=True)
            if not attempt(3, [PY, ROOT / "tools/model_likeness.py", model_, "--frames", frames_, "--save", said], "Yüz videoya ne kadar benziyor: "
                           + ("bütün video" if model_ == whole else "başın dik olduğu bölüm" if model_ == capture else "çene aşağıda")):
                return 0.0
            return float(json.loads(said.read_text())["likeness"])

        def face_from() -> tuple:
            """The model the face is taken from."""
            modelled.wait()
            if not made:
                return capture, frames
            own, other = both(lambda: likeness(capture, frames), lambda: likeness(whole, whole_frames))
            say("LOG", "yüzün videoya benzerliği: başın dik olduğu bölüm %.2f, bütün video %.2f" % (own, other))
            best, at = (other, (whole, whole_frames)) if other > own + 0.03 else (own, (capture, frames))
            raised = " ".join("%.2f-%.2f" % tuple(r) for r in bends.get("raised", []))
            if best < 0.78 and raised:
                say("LOG", "ikisi de iyi değil; çenenin yukarıda olduğu saniyeler çıkarılıp yüz için üçüncü model kuruluyor")
                face, face_frames = work / "oc_face", work / "frames_face"
                if (attempt(1, pick + [face_frames, "--count", 200, "--masks", "head", "--skip", bent + " " + raised] + end, "Kareler: çene aşağıda")
                        and attempt(2, model(face_frames, face), "3B model: çene aşağıda")):
                    third = likeness(face, face_frames)
                    say("LOG", "üçüncü modelin yüzü: %.2f" % third)
                    if third > best + 0.03:
                        at = (face, face_frames)
            return at

        def first() -> bool:
            """The avatar with the first model's hair; a copy of it without, for the whole video's."""
            try:
                if not upright():
                    return False
                shutil.rmtree(crown, ignore_errors=True)
                crown.mkdir()
                shutil.copytree(item / "avatar", crown / "avatar")
                shutil.copy2(item / "result.pack", crown / "result.pack")
                job = crown / "avatar" / "avatar.job"
                job.write_text(job.read_text().replace(str(item / "avatar"), str(crown / "avatar")))
                ready.append(True)
            finally:
                copied.set()
            return attempt(4, hair(capture, frames, item, "scan"), "Saç: başın dik olduğu bölüm")

        def second() -> bool:
            """The whole video's model, and its hair once there is an avatar to lay it on."""
            try:
                all_of_it()
                made.append(True)
            finally:
                modelled.set()
            copied.wait()
            return bool(ready) and attempt(4, hair(whole, whole_frames, crown, "crownscan"), "Saç: bütün video")

        two = False
        if split:
            two = (all(both(first, second))
                   and attempt(4, [PY, ROOT / "tools/join_hair.py", item / "avatar", capture, "--name", "scan", "--crown", crown / "avatar",
                                   "--crown-capture", whole, "--crown-name", "crownscan"], "İki saçın birleştirilmesi",
                                  (3, "saç uzun: birleştirme kısa saç için, saç bütün videonun modelinden alınıyor")))
            shutil.rmtree(crown, ignore_errors=True)
        else:
            all_of_it()
        if not two:
            ran = lambda n: sum(k["step"] == n for k in timings.data["tasks"])
            timings.expect({3: ran(3) + (not fitted()), 4: ran(4) + 1, 5: 4})
            if not fitted():
                run(3, fit(whole, whole_frames), "Yüz, kafa, kulaklar ve doku")
            run(4, hair(whole, whole_frames, item, "scan"), "Saç: bütün video")
            capture = whole
    finish(item, capture, name, str(video))
    # How much of the teeth the gums leave bare, from the frames in which the person bares them towards the camera
    # (tools/teeth_from_video.py). A video without such frames keeps the renderer's typical gums: nothing stops here.
    if teeth_file.exists():
        with timings.task(5, "teeth_from_video.py", "Diş etinin ayarı") as result:
            result["ok"] = listen([PY, ROOT / "tools/teeth_from_video.py", "--load", teeth_file, item / "avatar"])[0] == 0


def fitted() -> bool:
    """Whether the face was laid on the first model already (only its hair, or the joining, failed)."""
    return any(k["tool"] == "avatar_from_video.py" and k["ok"] for k in timings.data["tasks"])


if __name__ == "__main__":
    main()
