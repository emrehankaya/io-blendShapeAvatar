"""Every check of the shared code in one command. Exits with 0 when nothing failed.

    .venv/bin/python tests/run.py                      # what this Mac can check
    .venv/bin/python tests/run.py --iphone <UDID>      # also what a connected, unlocked iPhone can
    .venv/bin/python tests/run.py --only stream        # only the checks whose name contains "stream" (and the build)
    .venv/bin/python tests/run.py --list

Three kinds of checks:
  [repo]    need nothing but this repository: the C++ code is built and compared with a second
            implementation in NumPy (tests/reference.py) on a made-up model and made-up clips.
  [files]   need files that are not in the repository (the template, the real lip-sync model, the
            bundled clips, fixtures in out/). Where one is missing the check is skipped and says why.
  [iphone]  run the app on a phone and check what it produces, here.

Each line gives what was measured and the limit it was held to. Files the checks make go to out/tests/.
"""
from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
# AVC_CLI_DIR: a folder holding fit_cli, texture_cli, avatar_cli, capture_cli and speech_cli of another writing of the
# shared code (the Swift or the Kotlin one), to hold it to the same checks. The C++ programs in core/build otherwise.
# (A check whose program that folder lacks, such as quality_cli, is skipped.)
CLI_DIR = Path(__import__("os").environ.get("AVC_CLI_DIR") or ROOT / "core/build").resolve()
OTHER = bool(__import__("os").environ.get("AVC_CLI_DIR"))      # another writing is under test: keep its files apart
TAG = CLI_DIR.name if OTHER else "core"
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tests"))

import reference  # noqa: E402
from avatarproto.pack import read_pack, write_pack  # noqa: E402

WORK = ROOT / "out/tests" / TAG if OTHER else ROOT / "out/tests"
SPEECH_CLI = CLI_DIR / "speech_cli"
RESOURCES = ROOT / "ios-capture/Resources"
BUNDLE = "com.emrehan.TrueDepthCapture"


class Skip(Exception):
    pass


class Failure(Exception):
    pass


CHECKS: list[tuple[str, str, object]] = []


def check(kind: str, name: str):
    def register(function):
        CHECKS.append((kind, name, function))
        return function
    return register


class Report:
    """What one check measured: each line a number and the limit it was held to."""

    def __init__(self):
        self.lines: list[tuple[bool, str]] = []

    def at_most(self, what: str, value: float, limit: float, unit: str = ""):
        self.lines.append((bool(value <= limit), f"{what} {value:.3g}{unit} (limit {limit:g}{unit})"))

    def at_least(self, what: str, value: float, limit: float, unit: str = ""):
        self.lines.append((bool(value >= limit), f"{what} {value:.3g}{unit} (at least {limit:g}{unit})"))

    def equal(self, what: str, value, wanted):
        self.lines.append((value == wanted, f"{what} {value}" + ("" if value == wanted else f" (wanted {wanted})")))

    def true(self, what: str, ok: bool):
        self.lines.append((bool(ok), what))

    def note(self, what: str):
        self.lines.append((True, what))


def need(path: Path) -> Path:
    if not path.exists():
        raise Skip(f"{path.relative_to(ROOT) if path.is_relative_to(ROOT) else path} is missing")
    return path


def run(command: list, **options) -> subprocess.CompletedProcess:
    return subprocess.run([str(c) for c in command], capture_output=True, text=True, **options)


# --------------------------------------------------------------------------------------- [repo]

@check("repo", "build: the shared C++ code compiles without warnings")
def build(report: Report):
    if OTHER:
        raise Skip("another writing is under test (AVC_CLI_DIR); the C++ programs are left as they are")
    done = run(["sh", ROOT / "core/build.sh"])
    if done.returncode != 0:
        raise Failure(f"core/build.sh failed:\n{done.stderr[-2000:]}")
    warnings = [line for line in (done.stdout + done.stderr).splitlines() if "warning:" in line]
    report.equal("compiler warnings:", len(warnings), 0)
    for line in warnings[:5]:
        report.note("  " + line.strip())


def made_up(rate: int, kind: str = "pcm16", channels: int = 1, closures=((0.52, 0.56), (1.48, 1.55), (2.9, 2.96)), config: str = reference.CONFIG,
            seconds: float = 3.0):
    """Writes the made-up model, a made-up clip and what goes with them; returns their paths and the clip as a reader gets it."""
    folder = WORK / "speech"
    folder.mkdir(parents=True, exist_ok=True)
    model = reference.make_model()
    write_pack(folder / "model.pack", reference.model_pack(model))
    (folder / "names.txt").write_text("\n".join(reference.AVATAR_NAMES) + "\n")
    (folder / "rig.txt").write_text(f"{reference.RIG[0]} {reference.RIG[1]}\n")
    stem = f"clip_{rate}_{kind}_{channels}_{seconds:g}s"
    (folder / f"{stem}.config.txt").write_text(config)
    samples = reference.write_wav(folder / f"{stem}.wav", reference.make_clip(rate, seconds), rate, kind, channels)
    reference.write_closures(folder / f"{stem}.closures.json", list(closures))
    return folder, stem, model, samples


def speech_cli(folder: Path, stem: str, closures: bool = True, config: Path | None = None) -> tuple[subprocess.CompletedProcess, Path]:
    need(SPEECH_CLI)
    out = folder / f"{stem}.out.pack"
    out.unlink(missing_ok=True)
    done = run([SPEECH_CLI, folder / "model.pack", folder / f"{stem}.wav", folder / "names.txt", out,
                folder / f"{stem}.closures.json" if closures else "-", folder / "rig.txt", config or folder / f"{stem}.config.txt"])
    return done, out


def against_reference(report: Report, rate: int, closures):
    folder, stem, model, samples = made_up(rate, closures=closures)
    done, out = speech_cli(folder, stem, closures=bool(closures))
    if done.returncode != 0:
        raise Failure(f"speech_cli exited with {done.returncode}: {done.stderr.strip()[-600:]}")
    got = read_pack(out)
    want = reference.speech(model, samples, rate, closures=list(closures))
    report.equal("frames:", len(got["avatar_frames"]), len(want["avatar_frames"]))
    report.equal("mel frames:", got["mel"].shape[1], want["mel"].shape[1])
    if got["mel"].shape == want["mel"].shape:
        report.at_most("mel spectrogram differs by at most", float(np.abs(got["mel"] - want["mel"]).max()), 5e-4)
    if got["model_scores"].shape == want["model_scores"].shape:
        report.at_most("the network's outputs by", float(np.abs(got["model_scores"] - want["model_scores"]).max()), 1e-5)
        report.at_most("the avatar's weights by", float(np.abs(got["avatar_frames"] - want["avatar_frames"]).max()), 1e-5)
        moving = float(np.ptp(want["avatar_frames"], axis=0).max())
        report.at_least("the weights themselves move over a range of", moving, 0.2)
        if closures:        # the closures must matter in this clip, or the check would not notice them going wrong
            plain = reference.speech(model, samples, rate)
            report.at_least("the closures change the weights by", float(np.abs(plain["avatar_frames"] - want["avatar_frames"]).max()), 0.05)


@check("repo", "speech: C++ against the NumPy reference, 16 kHz clip with M/B/P closures")
def speech_16k(report: Report):
    against_reference(report, 16000, ((0.52, 0.56), (1.48, 1.55), (2.9, 2.96)))


@check("repo", "speech: C++ against the NumPy reference, 16 kHz clip without closures")
def speech_16k_plain(report: Report):
    against_reference(report, 16000, ())


@check("repo", "speech: C++ against the NumPy reference, 48 kHz clip (conversion to 16 kHz)")
def speech_48k(report: Report):
    against_reference(report, 48000, ((0.52, 0.56), (1.48, 1.55)))


@check("repo", "speech: C++ against the NumPy reference, 22.05 kHz clip (conversion to 16 kHz)")
def speech_22k(report: Report):
    against_reference(report, 22050, ((0.52, 0.56), (1.48, 1.55)))


@check("repo", "stream: a clip handed over in pieces gives exactly the frames of the whole clip")
def stream_equals_whole(report: Report):
    # Clips long enough (8.5 s) for the stream to drop sound and mel frames it no longer needs, and of
    # eight lengths a mel frame apart: where the clip ends relative to the video frames decides which
    # mel frames the last window needs, and a stream that dropped them too early shows only for some.
    cases = [(16000, 8.5 + k * 0.0125) for k in range(8)] + [(22050, 8.5), (22050, 8.5375), (48000, 8.5), (48000, 8.5375)]
    differing, late, verdicts, cut, frames = [], 0, [], 0, 0
    for rate, seconds in cases:
        folder, stem, _, _ = made_up(rate, seconds=seconds, closures=((0.52, 0.56), (4.1, 4.16), (8.3, 8.4)))
        done, out = speech_cli(folder, stem)
        ways = re.findall(r"stream (in [a-z ]+): (\d+) frames \(take: (\d+)\), largest difference from the take ([0-9.e+-]+)", done.stdout)
        cut += len(ways)
        late += sum(int(n) for n in re.findall(r"(\d+) of them left a frame waiting longer", done.stdout))
        verdicts.append(done.returncode)
        wrong = [f"{rate} Hz, {seconds:g} s, {way}: {made} frames against {whole}, difference {worst}" for way, made, whole, worst in ways
                 if made != whole or float(worst) != 0]
        if done.returncode == 0:
            pack = read_pack(out)
            frames += len(pack["avatar_frames"])
            if not np.array_equal(pack["stream_frames"], pack["avatar_frames"]):
                wrong.append(f"{rate} Hz, {seconds:g} s: the streamed frames in the pack are not the take's")
        elif not wrong:
            wrong.append(f"{rate} Hz, {seconds:g} s: speech_cli exited with {done.returncode}: {done.stderr.strip()[-120:]}")
        differing += wrong
    report.equal(f"clips ({len(cases)}) times ways of cutting them (3):", cut, 3 * len(cases))
    report.equal(f"cases in which the stream's frames differ from the whole clip's ({frames} frames):", len(differing), 0)
    for line in differing[:6]:
        report.note("  " + line)
    report.equal("pieces that left a frame waiting longer than the stated look-ahead:", late, 0)
    report.equal("speech_cli's own verdicts (exit codes other than 0):", sum(1 for v in verdicts if v != 0), 0)


@check("repo", "wav: every kind of WAV file is read as the samples that were written")
def wav_kinds(report: Report):
    for kind, channels in (("pcm8", 1), ("pcm16", 1), ("pcm24", 1), ("pcm32", 1), ("float32", 1), ("pcm16", 2), ("float32", 2)):
        folder, stem, _, samples = made_up(16000, kind, channels)
        done, out = speech_cli(folder, stem)
        if done.returncode != 0:
            report.true(f"{kind}, {channels} channel(s): speech_cli failed: {done.stderr.strip()[-200:]}", False)
            continue
        pack = read_pack(out)
        same_length = len(pack["wav_samples"]) == len(samples)
        report.equal(f"{kind}, {channels} channel(s): samples:", len(pack["wav_samples"]), len(samples))
        if same_length:
            report.equal(f"{kind}, {channels} channel(s): largest difference:", float(np.abs(pack["wav_samples"] - samples).max()), 0.0)
        report.equal(f"{kind}, {channels} channel(s): rate:", float(pack["wav_rate"][0]), 16000.0)


@check("repo", "controller: clip layer, blinks, live layer and appended frames")
def controller(report: Report):
    import compare_speech
    folder, stem, _, _ = made_up(16000)
    done, out = speech_cli(folder, stem)
    if done.returncode != 0:
        raise Failure(f"speech_cli exited with {done.returncode}: {done.stderr.strip()[-600:]}")
    pack = read_pack(out)
    import contextlib
    import io
    with contextlib.redirect_stdout(io.StringIO()):
        worst = compare_speech.check_controller(pack, reference.AVATAR_NAMES)
        live = compare_speech.check_live(pack, reference.AVATAR_NAMES)
    # The pack keeps times and weights in single precision, hence not exactly zero.
    report.at_most("clip + blinks: largest difference from the expected weights", worst, 2e-5)
    report.at_most("live layer: counts before it is fed", live["activity_before"], 0.0)
    report.at_least("live layer: counts while it is fed", live["activity_while_fed"], 0.99)
    report.at_most("live layer: counts a second after it stops", live["activity_after"], 0.0)
    report.at_most("live layer: the jaw trails the tracker by", live["jaw_lag"], 0.25)
    report.at_least("mirror: the person's left wink on the avatar's right eye", live["wink_on_right_eye"], 0.95)
    report.at_most("mirror: and on its left eye", live["wink_on_left_eye"], 0.05)
    report.at_least("mirror: the person's right smile on the avatar's left", live["smile_on_left"], 0.35)
    report.at_most("shapes the tracker did not give", live["other_shapes"], 1e-6)
    report.at_least("timed blinks while the tracker is silent", live["blinks_before"], 0.9)
    appended = re.search(r"controller with appended frames: largest difference from the whole clip ([0-9.e+-]+)", done.stdout)
    report.equal("frames appended a few at a time, difference from the whole clip:", float(appended.group(1)) if appended else -1.0, 0.0)
    rest = re.search(r"live layer with a measured rest: largest difference from the expected weights ([0-9.e+-]+)", done.stdout)
    report.at_most("live layer counting from a measured rest: difference from the expected weights", float(rest.group(1)) if rest else 1.0, 1e-4)
    lids = re.search(r"live layer's lids with a gain .*: largest difference from the expected weights ([0-9.e+-]+)", done.stdout)
    report.at_most("live layer's lids with a gain (counted from rest, never past shut; a jaw may pass 1): difference from the expected weights",
                   float(lids.group(1)) if lids else 1.0, 1e-4)
    brows = re.search(r"live layer's brows \(.*: largest difference from the expected weights ([0-9.e+-]+)", done.stdout)
    report.at_most("live layer's brows (one inner value shared by the outer brows, gains): difference from the expected weights",
                   float(brows.group(1)) if brows else 1.0, 1e-4)
    seen = re.search(r"live layer's brows from a picture: largest difference from the expected weights ([0-9.e+-]+), "
                     r"from the brows' heights on a turned face ([0-9.e+-]+)", done.stdout)
    report.at_most("live layer's brows from a picture (which brow is up, and a raise the tracker missed): difference from the expected weights",
                   float(seen.group(1)) if seen else 1.0, 1e-4)
    report.at_most("the brows' heights on a made-up face, turned, tilted and flipped, and where a brow rests: difference from the truth",
                   float(seen.group(2)) if seen else 1.0, 1e-4)
    sealed = re.search(r"live layer's lips shut where .*: largest difference from the expected weights ([0-9.e+-]+)", done.stdout)
    report.at_most("live layer's lips shut where the avatar parts them further than the tracker means: difference from the expected weights",
                   float(sealed.group(1)) if sealed else 1.0, 1e-4)
    rounded = re.search(r"the lips' rounding from a picture \(.*: largest difference from the truth ([0-9.e+-]+)", done.stdout)
    report.at_most("the lips' rounding from a picture (the mouth's width on a made-up face, turned and flipped; what it says of pucker and funnel): "
                   "difference from the truth", float(rounded.group(1)) if rounded else 1.0, 1e-4)


def quality_cli(folder: Path, stem: str, photos: list[tuple[np.ndarray, np.ndarray]]) -> dict:
    """What the photo-quality program gives for these (image, landmarks) pairs."""
    program = CLI_DIR / "quality_cli"
    if not program.exists():
        raise Skip(f"{program.name} is not among the programs under test")
    folder.mkdir(parents=True, exist_ok=True)
    pack = {"count": np.array([len(photos)], dtype=np.int32)}
    for i, (image, landmarks) in enumerate(photos):
        pack[f"p{i}_image"] = np.ascontiguousarray(image, dtype=np.uint8)
        pack[f"p{i}_landmarks"] = np.ascontiguousarray(landmarks, dtype=np.float32)
    write_pack(folder / f"{stem}.pack", pack)
    done = run([program, folder / f"{stem}.pack", folder / f"{stem}_out.pack"])
    if done.returncode != 0:
        raise Failure(f"quality_cli failed: {done.stderr.strip()}")
    return read_pack(folder / f"{stem}_out.pack")


def quality_against_reference(report: Report, got: dict, photos: list[tuple[np.ndarray, np.ndarray]], names: list[str]) -> list[dict]:
    wanted = [reference.photo_quality(image, landmarks) for image, landmarks in photos]
    for key, limit in (("sharpness", 1e-4), ("eyes_open", 1e-5), ("mouth_open", 1e-5), ("score", 1e-4)):
        worst = max(abs(float(got[key][i]) - w[key]) / max(abs(w[key]), 1e-6) for i, w in enumerate(wanted))
        report.at_most(f"{key}: C++ differs from the reference by a share of at most", worst, limit)
    for name, w in zip(names, wanted):
        report.note(f"{name}: sharpness {w['sharpness']:.3f}, eyes {w['eyes_open']:.3f}, mouth {w['mouth_open']:.3f}, score {w['score']:.3f}")
    return wanted


def film_cli(name: str, seconds: np.ndarray, face: np.ndarray, found: np.ndarray, quality: np.ndarray | None = None) -> str:
    """What the filming guide says of made-up readings (yaw, pitch, roll, height, centre x and y, lips), ten a second."""
    program = CLI_DIR / "film_cli"
    if not program.exists():
        raise Skip(f"{program.name} is not among the programs under test")
    folder = WORK / "film"
    folder.mkdir(parents=True, exist_ok=True)
    pack = {"seconds": seconds.astype(np.float32), "found": found.astype(np.int32), "face": face.astype(np.float32)}
    if quality is not None:
        pack["quality"] = quality.astype(np.float32)
    write_pack(folder / f"{name}.pack", pack)
    done = run([program, folder / f"{name}.pack"])
    if done.returncode != 0:
        raise Failure(f"film_cli failed: {done.stderr.strip()}")
    return done.stdout


def filmed(steps: list[tuple[float, float, float, float]]) -> tuple[np.ndarray, np.ndarray]:
    """Readings that go from one (seconds, yaw, pitch, lips) to the next in straight lines; the head at rest reads a pitch of -8."""
    keys = np.array(steps, float)
    t = np.arange(0, keys[-1, 0], 0.1)
    face = np.zeros((len(t), 7))
    face[:, 0], face[:, 1], face[:, 6] = (np.interp(t, keys[:, 0], keys[:, k]) for k in (1, 2, 3))
    face[:, 3:6] = 0.42, 0.5, 0.5
    return t, face


@check("repo", "moods: a feeling chosen to come quicker than the last one does not make the face jump")
def quick_moods(report: Report):
    # The strip over the phones' avatar halves the pace as it changes the feeling. Until 25 Dec 2026 the pace was read anew in every picture,
    # and the feeling shown jumped by up to 0.32 of a shape in that one.
    cli = need(CLI_DIR / "mood_cli")
    folder = WORK / "moods"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "names.txt").write_text("\n".join(reference.AVATAR_NAMES) + "\n")
    still = [i for i, n in enumerate(reference.AVATAR_NAMES) if not n.startswith(("eyeLook", "eyeBlink"))]      # a glance and a blink are quick
    worst, moved = 0.0, 0.0
    for before in ("happy", "sad", "angry", "surprised"):
        for after in ("neutral", "happy", "sad", "angry", "surprised"):
            for at in (0.4, 1.3, 6.2, 9.7, 13.1, 17.0):
                if after == before:
                    continue
                out = folder / "take.f32"
                done = run([cli, folder / "names.txt", out, 60, f"{before}:{at},{after}~0.5:3"])
                if done.returncode != 0:
                    raise Failure(done.stderr.strip()[-300:])
                rows = np.fromfile(out, np.float32).reshape(-1, len(reference.AVATAR_NAMES))[:, still]
                change = int(np.ceil(at * 60))
                worst = max(worst, float(np.abs(np.diff(rows[change - 1:change + 3], axis=0)).max()))
                moved = max(moved, float(np.abs(rows[-1] - rows[change - 1]).max()))
    report.at_most("most a shape moves from one picture to the next as the feeling is changed:", worst, 0.08)
    report.at_least("the feelings do change the face, by up to", moved, 0.3)


@check("repo", "filming guide: a whole filming goes through its six parts; what was turned too fast or not at all is asked for again")
def filming_guide(report: Report):
    whole = [(0, 1, -8, 0), (2, 1, -8, 0), (5, 48, -4, 0), (8, 0, -8, 0), (11, -48, -4, 0), (14, 0, -8, 0), (16, 0, 18, 0), (18, 0, 18, 0),
             (20, 0, -8, 0), (22, 0, -50, 0), (26, 0, -50, 0), (28, 0, -8, 0), (28.5, 0, -8, 0.3), (32, 0, -8, 0.3)]
    t, face = filmed(whole)
    bent = face[:, 1] < -36                                      # where the landmarks lose the face
    text = film_cli("whole", t, face, ~bent)
    report.equal("a whole filming: parts filmed", len(re.findall(r"^part \d filmed", text, re.M)), 6)
    report.at_most("a whole filming: seconds", float(re.search(r"part 6 reached, turns \S+, ([\d.]+) s", text)[1]), 32)
    report.at_least("a whole filming: turns seen", re.search(r"turns (\S+),", text)[1].count("#"), 33)

    # The face is lost to the landmarks at 40 degrees on each side: that is the end of the side.
    top = [float(x) for x in re.search(r"^top \d+:(.*)$", text, re.M)[1].split()]
    report.at_least("frames of the bent head", len(top), 12)
    report.at_least("... the first of them, at", top[0], 20, " s")
    report.at_most("... the last of them, at", top[-1], 28.5, " s")
    lost = (np.abs(face[:, 0]) > 40) | bent
    text = film_cli("lost", t, face, ~lost)
    report.equal("a face lost at 40 degrees: parts filmed", len(re.findall(r"^part \d filmed", text, re.M)), 6)

    # The first side in half a second (96 degrees a second) and back as fast: nothing of it counts, the guide asks for it slower.
    quick = [(0, 1, -8, 0), (2, 1, -8, 0), (2.5, 48, -4, 0), (3, 48, -4, 0), (3.5, 0, -8, 0), (9, 0, -8, 0)]
    t, face = filmed(quick)
    text = film_cli("quick", t, face, np.ones(len(t)))
    report.equal("a side turned to too fast: parts filmed", len(re.findall(r"^part \d filmed", text, re.M)), 1)
    report.equal("... and the guide says so", "Daha yava" in text, True)

    # One who looks ahead with the head low (15 degrees) turns aside, bends it, and is filmed from behind; at the back of the head a face is
    # seen for a moment. The turn is no bend; the back has its frames, and between them the links by which the camera is followed.
    low = [(0, 0, -15, 0), (3, 0, -15, 0), (6, 48, -19, 0), (9, 48, -19, 0), (12, 0, -16, 0), (14, 0, -50, 0), (20, 0, -50, 0), (22, 0, -15, 0), (25, -60, -10, 0), (27, -100, -10, 0), (45, -100, -10, 0)]
    t, face = filmed(low)
    found = (np.abs(face[:, 0]) < 62) & (face[:, 1] > -36)
    found[(t > 36) & (t < 36.35)] = True
    text = film_cli("behind", t, face, found)
    top, links = (np.array([float(x) for x in re.search(rf"^{n} \d+:(.*)$", text, re.M)[1].split()]) for n in ("top", "links"))
    report.equal("filmed from behind: frames of the turn aside taken for a bend", int((top < 11).sum()), 0)
    report.at_least("... frames of the bent head", int(((top > 12) & (top < 22)).sum()), 10)
    report.at_least("... frames of the back", int((top > 25).sum()), 18)
    behind = np.sort(np.concatenate([top, links]))
    behind = behind[behind > 25.5]
    report.at_most("... the longest gap between those the camera is followed by", float(np.diff(behind).max()), 0.35, " s")
    report.at_least("... to the end of the video", behind[-1], 44, " s")

    # Only one side, the teeth never shown: neither may count as filmed.
    half = [(0, 1, -8, 0), (2, 1, -8, 0), (5, 48, -4, 0), (8, 0, -8, 0), (20, 20, -8, 0)]
    t, face = filmed(half)
    text = film_cli("half", t, face, np.ones(len(t)))
    report.equal("a head never bent: frames of its top", int(re.search(r"^top (\d+):", text, re.M)[1]), 0)
    report.equal("one side only: parts filmed", len(re.findall(r"^part \d filmed", text, re.M)), 2)

    # The frames: of each view's the sharp one with open eyes and a shut mouth, not the nearest in angle.
    t, face = filmed(whole)
    quality = np.tile([1.0, 0.25, 0.01], (len(t), 1))
    front, side = 10, int(np.argmin(np.abs(face[:80, 0] - 33)))
    quality[front, 0] = quality[side, 0] = 2.0
    quality[front + 3] = 3.0, 0.05, 0.01                         # sharper still, but the eyes are shut
    text = film_cli("frames", t, face, np.ones(len(t)), quality)
    chosen = {k: float(re.search(rf"^view {re.escape(k)}:  ([\d.]+) s", text, re.M)[1]) for k in ("+0", "+35", "-35")}
    report.at_most("the front's frame is off the sharp one by", abs(chosen["+0"] - t[front]), 0.06, " s")
    report.at_most("the side's frame is off the sharp one by", abs(chosen["+35"] - t[side]), 0.06, " s")
    report.at_least("the other side's frame lies in its own part, from", chosen["-35"], 8, " s")
    # A face that comes and goes is a guess of the landmarks, however sharp the picture.
    flicker = np.ones(len(t))
    flicker[front - 2] = flicker[front + 2] = 0
    text = film_cli("flicker", t, face, flicker, quality)
    report.at_least("a front frame between two without a face is not taken: seconds away from it",
                    abs(float(re.search(r"^view \+0:  ([\d.]+) s", text, re.M)[1]) - t[front]), 0.3)
    # Frames spread over the directions: as many as asked for, whichever of them is the most frontal (the last one here).
    way = np.linspace(-50, 0, 60)
    face = np.column_stack([way, np.full(60, -8), np.zeros(60), np.full(60, 0.42), np.full((60, 2), 0.5), np.zeros(60)])
    text = film_cli("spread", np.arange(60) / 10, face, np.ones(60))
    report.equal("frames spread over the head's turns", int(re.search(r"^spread (\d+):", text, re.M)[1]), 24)

    # The frames an avatar is made from: all round, the mouth shut in every one, the sharper of two alike.
    t, face = filmed(whole)
    quality = np.tile([1.0, 0.25, 0.01], (len(t), 1))
    quality[::2, 0] = 2.0
    quality[face[:, 6] > 0.1, 2] = 0.3
    picked = re.search(r"^round (\d+):(.*)$", film_cli("round", t, face, np.ones(len(t)), quality), re.M)
    at = np.array([int(np.argmin(np.abs(t - float(x)))) for x in picked[2].split()[::2]])
    report.at_least("frames all round: how many", len(at), 24)
    report.at_least("... to one side", face[at, 0].max(), 42, " degrees")
    report.at_least("... to the other", -face[at, 0].min(), 42, " degrees")
    report.at_least("... from below", face[at, 1].max(), 14, " degrees")
    report.equal("... with the mouth open", int((quality[at, 2] > 0.2).sum()), 0)
    report.at_least("... the sharper ones among them", float((quality[at, 0] > 1.5).mean()), 0.75)


@check("repo", "bent head on the Mac: told from how the person holds the head, not from a profile or the back of the head")
def bent_head(report: Report):
    import head_bends

    def seen(steps: list, lost) -> tuple[list, float]:
        keys = np.array(steps, float)
        t = np.arange(0, keys[-1, 0], 0.1)
        yaw, pitch = (np.interp(t, keys[:, 0], keys[:, k]) for k in (1, 2))
        return [(float(s), None, None) if lost(y, p) else (float(s), float(y), float(p)) for s, y, p in zip(t, yaw, pitch)], float(t[-1])
    # Looks ahead at 15 degrees down, turns to both sides (lost from 48 on), bends the head, raises the chin, and is filmed from behind.
    film = [(0, 0, 15), (3, 0, 15), (6, 70, 5), (9, 70, 5), (12, 0, 19), (16, -70, 3), (19, -70, 3), (23, 0, 17), (25, 0, 45), (31, 0, 45), (33, 0, 15), (35, 0, -18),
            (39, 0, -18), (43, -45, -5), (45, -90, 0), (60, -90, 0)]
    found = head_bends.bends(*seen(film, lambda y, p: abs(y) > 48 or p > 38))
    report.at_most("how the head is held, off by", abs(found["rest"] - 15), 0.5, " degrees")
    report.equal("stretches bent", len(found["bent"]), 1)
    report.at_least("... from", found["bent"][0][0], 22.5, " s")
    report.at_most("... to", found["bent"][0][1], 33.5, " s")
    report.equal("stretches with the chin raised", len(found["raised"]), 1)
    report.at_least("... from", found["raised"][0][0], 33.5, " s")
    report.at_most("... to", found["raised"][0][1], 42, " s")
    report.equal("two models are worth making", found["split"], True)
    # One who looks ahead level, filmed without a bend.
    found = head_bends.bends(*seen([(0, 0, 5), (3, 0, 5), (6, 70, 5), (9, 0, 8), (12, -70, 5), (30, -70, 5)], lambda y, p: abs(y) > 48))
    report.equal("never bent: stretches", len(found["bent"]), 0)


@check("repo", "joined hair on the Mac: glossy hair keeps its strands' light beside a nape black in its shade; a wall shining through is still taken out")
def joined_hair(report: Report):
    import cv2
    import join_hair
    # Made-up hair: strands from black to bright, as brown as measured on people (chroma 10 in the brightest fifth), a quarter of the texture nearly black (the nape); then the same with a wall's light over it.
    side, rng = 512, np.random.default_rng(3)
    strands = cv2.GaussianBlur(rng.standard_normal((side, side)).astype(np.float32), (0, 0), sigmaX=1.2, sigmaY=9.0)
    bright = 3 + 105 * np.clip(0.33 + 0.28 * strands / strands.std(), 0, 1)
    bright[-side // 4:] = 2
    glossy = np.dstack([bright * 1.22, bright * 0.97, bright * 0.81, np.full((side, side), 255.0)]).clip(0, 255).astype(np.uint8)
    walled = glossy.copy()
    walled[..., :3] = np.clip(glossy[..., :3] * 0.45 + 40, 0, 255)
    walled[: side // 8, :, :3] = 205                                            # and a strip of the wall itself
    light = lambda picture: picture[..., :3].astype(float).mean(-1)
    front = np.s_[side // 8: -side // 4]
    wall = join_hair.wall_light(light(glossy)[front].ravel(), glossy)
    report.at_most("glossy brown hair: the wall's light in it", wall, 0.05)
    kept = light(join_hair.clean_edge(glossy, wall)[0])[front]
    shine = light(glossy)[front] > np.percentile(light(glossy)[front], 80)
    report.at_least("its brightest strands keep of their light", float(kept[shine].mean() / light(glossy)[front][shine].mean()), 0.97)
    wall = join_hair.wall_light(light(walled)[front].ravel(), walled)
    report.at_least("with a wall's light over it: the wall's light in it", wall, 0.9)
    cleaned = join_hair.clean_edge(walled, wall)[0]
    report.at_most("the wall itself: left of it in the texture", float((cleaned[: side // 8 - 8, :, 3] > 127).mean()), 0.01)


@check("repo", "photo quality: C++ against the NumPy reference; blur, shut eyes and an open mouth lower the score")
def photo_quality(report: Report):
    image, resting = reference.make_face()
    shut_eyes = reference.set_face(resting, eyes=0.06, mouth=0.02)
    open_mouth = reference.set_face(resting, eyes=0.30, mouth=0.30)
    photos = [(reference.blurred(image, 2), resting), (image, shut_eyes), (image, resting), (image, open_mouth),
              (reference.blurred(image, 1), resting), (image[..., 1:2], resting), (np.dstack([image, image[..., :1]]), resting)]
    names = ["blurred twice", "eyes shut", "as it is", "mouth open", "blurred once", "grey only", "with a fourth channel"]
    got = quality_cli(WORK / "quality", "made_up", photos)
    wanted = quality_against_reference(report, got, photos, names)
    score = [w["score"] for w in wanted]
    report.true("blurring lowers the sharpness, more blur lowers it more", wanted[2]["sharpness"] > wanted[4]["sharpness"] > wanted[0]["sharpness"])
    report.at_most("eyes shut: the score over the resting photo's", score[1] / score[2], 0.21)
    report.at_most("mouth open: the score over the resting photo's", score[3] / score[2], 0.51)
    report.equal("of the first four photos the one kept is number", int(np.argmax(got["score"][:4])), 2)
    report.equal("the program's own choice among all seven is number", int(got["best"][0]), int(np.argmax(got["score"])))
    report.at_most("a fourth channel changes the sharpness by a share of", abs(float(got["sharpness"][6]) - float(got["sharpness"][2])) / float(got["sharpness"][2]), 1e-6)


@check("repo", "config: a mapping changes the weights as the reference says; a wrong one is refused")
def config_rules(report: Report):
    changed = "fps 25\njaw_opening_mm 6\nclamp 1\nsmooth_ms 0\nmap _neutral -\nmap cheekPuff noseSneerLeft 0.7\nmap mouthSmileLeft mouthSmileRight\nmap mouthSmileRight mouthSmileLeft 0.5\n"
    folder, stem, model, samples = made_up(16000, config=changed, closures=())
    done, out = speech_cli(folder, stem, closures=False)
    if done.returncode != 0:
        raise Failure(f"speech_cli exited with {done.returncode}: {done.stderr.strip()[-600:]}")
    got = read_pack(out)
    want = reference.speech(model, samples, 16000, config=changed)
    report.equal("frames at 25 per second:", len(got["avatar_frames"]), len(want["avatar_frames"]))
    if got["avatar_frames"].shape == want["avatar_frames"].shape:
        report.at_most("weights differ from the reference by", float(np.abs(got["avatar_frames"] - want["avatar_frames"]).max()), 1e-5)
    for label, text in (("a shape the avatar does not have", "map jawOpen noSuchShape\n"), ("an output the model does not have", "map noSuchOutput jawOpen\n"),
                        ("a setting that does not exist", "loudness 3\n"), ("a line that cannot be read", "fps\n")):
        bad = folder / "bad.config.txt"
        bad.write_text(text)
        done, _ = speech_cli(folder, stem, closures=False, config=bad)
        report.true(f"{label}: refused" + ("" if done.returncode else " (it was accepted)") + (f" with \"{done.stderr.strip()[:70]}\"" if done.returncode else ""),
                    done.returncode != 0 and "error" in done.stderr)


# -------------------------------------------------------------------------------------- [files]

@check("files", "fit: the C++ core against the Python reference on the fixtures in out/core_fixture")
def fit(report: Report):
    import compare_core
    need(CLI_DIR / "fit_cli")
    need(ROOT / "assets/core/template_ict.pack")
    fixtures = sorted(p.parent for p in (ROOT / "out/core_fixture").glob("*/expected.pack") if (p.parent / "input.pack").exists())
    from avatarproto.templates import get_template
    template = get_template("ict")
    if not fixtures:
        raise Skip("no fixture in out/core_fixture (make one with tools/export_core.py fixture <capture> <folder>)")
    import contextlib
    import io
    for fixture in fixtures:
        with contextlib.redirect_stdout(io.StringIO()):
            worst = compare_core.compare(fixture)
        report.at_most(f"{fixture.name}: vertices differ by at most", worst, 0.1, " mm")
        # The C++ head's eyes look straight ahead sideways (the identity basis would turn them towards the nose).
        head = read_pack(fixture / f"{TAG}_depth.pack")["points"].astype(np.float64)
        turns = []
        for group in template.eyes:
            verts = np.concatenate([template.subset_vertices(name) for name in group])
            a, b = template.points[verts] - template.points[verts].mean(0), head[verts] - head[verts].mean(0)
            u, _, vt = np.linalg.svd((b.T @ a) @ np.linalg.inv(a.T @ a))
            gaze = (u @ vt) @ np.array([0.0, -1.0, 0.0])
            turns.append(abs(float(np.degrees(np.arctan2(gaze[0], -gaze[1])))))
        report.at_most(f"{fixture.name}: an eyeball's sideways turn is at most", max(turns), 0.05, " deg")


@check("files", "texture: the C++ baking against the Python reference on the fixtures in out/core_fixture")
def texture(report: Report):
    import compare_texture
    need(CLI_DIR / "texture_cli")
    need(ROOT / "assets/core/template_ict.pack")
    fixtures = sorted(p.parent for p in (ROOT / "out/core_fixture").glob("*/texture_expected.pack") if (p.parent / "texture_input.pack").exists())
    if not fixtures:
        raise Skip("no texture fixture in out/core_fixture (make one with tools/export_core.py texture <capture> <folder>)")
    import contextlib
    import io
    for fixture in fixtures:
        with contextlib.redirect_stdout(io.StringIO()):
            mean = compare_texture.run(fixture)
        report.at_most(f"{fixture.name}: photo part differs on average by", mean, 0.05, " of 255")


@check("files", "skin grain: the phones' grain on the neck and shoulders against tools/skin_detail.py's, statistically")
def skin_grain(report: Report):
    """The same avatar three times (core/build/avatar_cli on the kisi2 texture fixture): without grain, with the shared
    code's, with the Python's (run on a copy of the first). Their random numbers differ, so they are held to what the
    grain is on the skin no photo reached (tools/compare_skin_grain.py): its strength, fine and coarse, its spectrum,
    its distribution and its colour; and to leaving alone what the photos reached, and to giving the same grain twice."""
    import shutil
    import compare_skin_grain
    if OTHER:
        raise Skip("another writing is under test (AVC_CLI_DIR); the skin grain is the C++ core's")
    need(CLI_DIR / "avatar_cli")
    need(ROOT / "assets/core/template_ict.pack")
    fixture = need(ROOT / "out/core_fixture/kisi2/texture_input.pack")
    folder = WORK / "skin_grain"
    shutil.rmtree(folder, ignore_errors=True)
    made = {}
    for name, strength in (("plain", []), ("cpp", ["1.5"]), ("again", ["1.5"])):
        (folder / name).mkdir(parents=True)
        done = run([CLI_DIR / "avatar_cli", ROOT / "assets/core/template_ict.pack", fixture, ROOT / "assets/core/render_ict", folder / name] + strength)
        if done.returncode != 0:
            raise Failure(f"avatar_cli exited with {done.returncode}: {done.stderr.strip()[-600:]}")
        made[name] = done.stdout
    report.note("  " + next((l for l in made["cpp"].splitlines() if l.startswith("skin grain")), "no grain line").strip())
    shutil.copytree(folder / "plain", folder / "python")
    job = folder / "python/avatar.job"
    job.write_text(job.read_text().replace(str(folder / "plain"), str(folder / "python")))
    done = run([sys.executable, ROOT / "tools/skin_detail.py", folder / "python"])
    if done.returncode != 0 or not (folder / "python/M_Face_skin.rgba").exists():
        raise Failure(f"skin_detail.py failed: {(done.stderr or done.stdout).strip()[-600:]}")
    r = compare_skin_grain.compare(folder / "plain", folder / "cpp", folder / "python")
    report.at_least("skin no photo reached, texels compared", r["texels"], 500000)
    report.at_least("its windows of 128 texels for the spectrum", r["windows"], 50)
    report.at_most("strength against the Python's, off by", abs(r["std_ratio"] - 1), 0.15)
    report.at_most("fine grain (under 3 mm) off by", abs(r["fine_ratio"] - 1), 0.15)
    report.at_most("blotches (3 to 14 mm) off by", abs(r["coarse_ratio"] - 1), 0.25)
    report.at_least("spectra's correlation (log)", r["spectrum_correlation"], 0.99)
    report.at_most("spectra's shapes apart by at most (natural log)", r["spectrum_log_difference"], 0.35)
    report.at_most("distributions' percentiles apart by at most", r["percentile_difference"], 0.35, " sd")
    report.at_most("colour shares apart by at most", r["colour_share_difference"], 0.05)
    report.at_most("the tone's colour moved by at most (log)", r["mean_shift"], 0.01)
    report.equal("texels the photos reached in full that changed:", r["unreached_changed"], 0)
    report.true("the same grain twice (same seed)", all((folder / "cpp" / f).read_bytes() == (folder / "again" / f).read_bytes()
                                                       for f in ("M_Face.rgba", "M_BackHead.rgba")))
    back = [l.split() for l in (folder / "cpp/avatar.job").read_text().splitlines() if l.startswith("part M_BackHead ")]
    report.true("the back of the head drawn from its own picture with the grain",
                bool(back) and back[0][9].endswith("M_BackHead.rgba") and (folder / "cpp/M_BackHead.rgba").stat().st_size == int(back[0][10]) * int(back[0][11]) * 4)


@check("files", "eyes: the iris picture and the white's colour read from the photos, C++ against the Python reference")
def eyes(report: Report):
    import compare_eyes
    need(CLI_DIR / "avatar_cli")
    need(ROOT / "assets/core/template_ict.pack")
    fixtures = sorted(p.parent for p in (ROOT / "out/core_fixture").glob("*/texture_input.pack"))
    if not fixtures:
        raise Skip("no texture fixture in out/core_fixture (make one with tools/export_core.py texture <capture> <folder>)")
    import contextlib
    import io
    for fixture in fixtures:
        with contextlib.redirect_stdout(io.StringIO()):
            r = compare_eyes.run(fixture)
        report.equal(f"{fixture.name}: a picture was made (C++, Python):", r["made"], (True, True))
        report.at_most(f"{fixture.name}: the iris picture differs by", r["picture"], 1, " of 255")
        report.at_most(f"{fixture.name}: the white's colour differs by", r["sclera"], 0.01, " of 255")
        report.at_most(f"{fixture.name}: the iris' radius differs by a share of", r["radius"], 1e-4)
        # What a person's eye is like, whoever it is: an iris about 12 mm across, a dark pupil, and a white
        # that is duller than paper (the avatars' eyes used to be drawn at 237 of 255).
        report.at_least(f"{fixture.name}: iris radius", r["radius_mm"], 4.8, " mm")
        report.at_most(f"{fixture.name}: iris radius", r["radius_mm"], 7.2, " mm")
        report.at_most(f"{fixture.name}: brightness of the white", float(np.mean(r["white"])), 215, " of 255")
        got = r["got"].astype(np.float64)
        side = got.shape[0]
        report.true(f"{fixture.name}: the picture is opaque", bool((got[..., 3] == 255).all()))
        report.at_most(f"{fixture.name}: the pupil is darker than the iris around it by a factor of",
                       float(got[side // 2, side // 2, :3].mean() / max(got[side // 2, side // 2 + side // 5, :3].mean(), 1.0)), 0.6)
        report.at_most(f"{fixture.name}: the picture's corner is the white's colour, to", float(np.abs(got[0, 0, :3] - r["white"]).max()), 0.51, " of 255")


@check("files", "hair: the C++ core's hair against the Python reference on the captures in out/ that hold a phone's fit")
def hair(report: Report):
    import compare_hair
    need(CLI_DIR / "hair_cli")
    need(ROOT / "assets/core/template_ict.pack")
    # The latest capture copied from an iPhone, and of the eight people the one whose hair hangs down (a curtain).
    sessions = sorted((p.parent for p in (ROOT / "out/captures_iphone").glob("*/device_fit.pack") if (p.parent / "01_on.jpg").exists()), key=lambda p: p.name)[-1:]
    sessions += [p for p in [ROOT / "out/people8/sessions/K6"] if (p / "device_fit.pack").exists()]
    if not sessions:
        raise Skip("no capture with device_fit.pack in out/captures_iphone or out/people8/sessions")
    import contextlib
    import io
    for session in sessions:
        with contextlib.redirect_stdout(io.StringIO()):
            r = compare_hair.run(session, ROOT / "out/hair_compare" / ("test_" + session.name))
        name = session.name
        report.true(f"{name}: hair was made", r["made"])
        if not r["made"]:
            continue
        shell = r["shell"]
        report.at_most(f"{name}: vertices that only one of the two puts hair on, as a share", shell["vertices_only_one_has"] / max(shell["vertices_reference"], 1), 0.01)
        report.at_most(f"{name}: the shell's thickness differs on 95 % of its vertices by at most", shell["thickness_apart_mm_p95"], 0.2, " mm")
        report.at_most(f"{name}: the shell's thickness differs by at most", shell["thickness_apart_mm_most"], 2.0, " mm")
        report.true(f"{name}: the shell's normals have length one and its texture coordinates lie in the picture", shell["normals_unit"] and shell["uv_inside"])
        report.at_most(f"{name}: texels where only one of the two has hair, as a share of the hair's", r["shell_texture"]["alpha_disagrees"], 0.01)
        report.at_most(f"{name}: the hair's colour differs on average by", r["shell_texture"]["colour_mean"], 15, " of 255")
        report.equal(f"{name}: a curtain for hair that hangs down (C++, Python):", (r["curtain_core"], r["curtain_reference"]), (r["curtain_reference"],) * 2)
        if r["curtain_core"] and r["curtain_reference"]:
            curtain = r["curtain"]
            report.true(f"{name}: the curtain has the same cells and is tied to no vertex of the avatar", curtain["same_cells"] and curtain["not_tied"])
            report.at_most(f"{name}: the curtain's surface differs on 95 % of its vertices by at most", curtain["apart_mm_p95"], 0.2, " mm")
            report.at_most(f"{name}: the curtain's surface differs by at most", curtain["apart_mm_most"], 2.0, " mm")
            report.at_most(f"{name}: curtain texels where only one of the two has hair, as a share", r["curtain_texture"]["alpha_disagrees"], 0.01)
            report.at_most(f"{name}: the curtain's colour differs on average by", r["curtain_texture"]["colour_mean"], 20, " of 255")


@check("files", "whole video: an avatar from the frames the phones choose, without the Mac's 3D model, against the Mac's of the same video")
def whole_video(report: Report):
    frames, program = ROOT / "out/film/IMG_1217.pack", CLI_DIR / "make_cli"
    template, drawing = ROOT / "assets/core/template_ict.pack", ROOT / "assets/core/render_ict"
    mac = ROOT / "out/mac_app/avatars/IMG_1217/avatar/positions.f32"
    for needed, how in ((program, "core/build.sh"), (template, "tools/export_template.py"), (frames, "tools/film_frames.py <IMG_1217.MOV> out/film/IMG_1217.pack")):
        if not needed.exists():
            raise Skip(f"{needed.name} is missing ({how})")
    out = WORK / "whole_video"
    out.mkdir(parents=True, exist_ok=True)
    done = run([program, template, frames, drawing, out])
    if done.returncode != 0:
        raise Failure(f"make_cli failed: {done.stderr.strip()}")
    said = re.search(r"(\d+) of (\d+) frames placed, ([\d.]+) px.*face ([\d.]+) mm from it, ears ([-\d.]+) and ([-\d.]+)", done.stdout)
    report.at_least(f"frames whose camera was found, of {said[2]}", int(said[1]), 44)
    report.at_most("the skin's detail found again, off by", float(said[3]), 0.8, " px")
    report.at_most("the face from the measured surface", float(said[4]), 0.4, " mm")
    report.at_most("the worse ear from it", max(float(said[5]), float(said[6])), 1.0, " mm")
    report.equal("the hair has a cap, though the head was never seen bent", "with a cap" in done.stdout, True)
    report.at_least("the ears were both fitted", min(float(said[5]), float(said[6])), 0.0)
    # The Mac draws the avatar and has MediaPipe measure it: this person's eyes 0.245 open, 0.29 of the blink held at rest.
    eyes = re.search(r"eyes ([\d.]+) open in (\d+) frames .*: ([\d.]+) of the blink", done.stdout)
    report.at_least("frames the eyes were measured in", int(eyes[2]), 5)
    report.at_most("how far open they are, from the Mac's measure", abs(float(eyes[1]) - 0.245), 0.02)
    report.at_most("the lids at rest, from the Mac's", abs(float(eyes[3]) - 0.287), 0.1)
    held = re.findall(r"^rest eyeBlink(?:Left|Right) ([\d.]+)$", (out / "avatar.job").read_text(), re.M)
    report.equal("both lids are held in the avatar's job", [round(float(h), 2) for h in held], [round(float(eyes[3]), 2)] * 2)

    index, uv = np.fromfile(drawing / "indices.u32", "<u4"), np.fromfile(drawing / "uvs.f32", "<f4").reshape(-1, 2)
    parts = {line.split()[0]: slice(int(line.split()[2]), int(line.split()[2]) + int(line.split()[3])) for line in (drawing / "parts.txt").read_text().splitlines() if line.strip()}
    points = np.fromfile(out / "positions.f32", "<f4").reshape(-1, 3).astype(float)
    if mac.exists():
        other = np.fromfile(mac, "<f4").reshape(-1, 3).astype(float)
        face = np.unique(index[parts["M_Face"]])
        front = face[np.argsort(-points[face, 2])[:3500]]
        a, b = points[front] - points[front].mean(0), other[front] - other[front].mean(0)
        u, _, v = np.linalg.svd(a.T @ b)
        turn = (u @ np.diag([1, 1, np.linalg.det(u @ v)]) @ v).T
        report.at_most("the front of the face from the Mac's avatar", float(np.median(np.linalg.norm(a @ turn.T - b, axis=1))) * 1000, 0.8, " mm")

    # What lies round the eyeballs stays close about them (moved with the skin it showed through them as dark patches).
    base, eyes = read_pack(template), []
    rest = base["points"][base["render_src_v"]].astype(float)
    back = np.unique(index[parts["M_BackHead"]])
    for ball in (np.unique(index[0:4608]), np.unique(index[4608:9216])):
        middle = (rest[ball].min(0) + rest[ball].max(0)) / 2
        about_it = back[np.linalg.norm(rest[back] - middle, axis=1) < 0.019]
        here = (points[ball].min(0) + points[ball].max(0)) / 2
        out_to, out_of = points[about_it] - here, points[ball] - here
        far_to, far_of = np.linalg.norm(out_to, axis=1), np.linalg.norm(out_of, axis=1)
        eyes.append(np.abs(far_to - far_of[((out_to / far_to[:, None]) @ (out_of / far_of[:, None]).T).argmax(1)]).max() * 1000)
    report.at_most("the sockets' farthest point from the eyeballs", float(max(eyes)), 4, " mm")

    # Where the face's skin meets the back of the head and the shoulders the two pictures have one colour: at the points
    # both parts have, the mean of eleven texels each way.
    # (Where it is skin that is seen: under the hair the colour is painted for no one's eyes. Only the parts' own texels count, not
    # what fills the picture round them. The ears' rims are told apart: there the ear's colour meets the skin behind it.)
    def within(name: str, side: int) -> np.ndarray:
        import cv2
        mask = np.zeros((side, side), np.uint8)
        for corners in index[parts[name]].reshape(-1, 3):
            cv2.fillConvexPoly(mask, (uv[corners] * side).astype(np.int32), 1)
        return cv2.erode(mask, np.ones((3, 3), np.uint8)) > 0

    def about(name: str, vertices: np.ndarray) -> np.ndarray:
        raw = np.fromfile(out / f"{name}.rgba", np.uint8)
        side = round((raw.size / 4) ** 0.5)
        picture, share, own = raw.reshape(side, side, 4)[..., :3].astype(float), raw.reshape(side, side, 4)[..., 3], within(name, side)
        colours = np.full((len(vertices), 3), np.nan)
        for i, (x, y) in enumerate(np.clip((uv[vertices] * side).astype(int), 8, side - 9)):
            here = np.s_[y - 5:y + 6, x - 5:x + 6]
            if own[here].any() and share[here].min() > 200:
                colours[i] = picture[here][own[here]].mean(0)
        return colours
    mine, theirs = (np.unique(index[parts[name]]) for name in ("M_Face", "M_BackHead"))
    places = {tuple(points[v]): v for v in theirs}
    both = np.array([(v, places[tuple(points[v])]) for v in mine if tuple(points[v]) in places])
    report.at_least("points on the border", len(both), 200)
    apart = np.abs(about("M_Face", both[:, 0]) - about("M_BackHead", both[:, 1])).mean(1)
    bare, ear = np.isfinite(apart), np.abs(points[both[:, 0], 0]) > 0.066
    report.at_least("... of them on bare skin", int(bare.sum()), 100)
    report.at_most("the ears' rims, colours apart in the worst tenth", float(np.percentile(apart[bare & ear], 90)), 45)
    apart = apart[bare & ~ear]
    report.at_most("the two sides' colours apart, of 255: median", float(np.median(apart)), 4)
    report.at_most("... in the worst tenth", float(np.percentile(apart, 90)), 10)


@check("files", "whole video: the hair of a head that was also filmed bent down, its top from those frames, closed at the back")
def whole_hair(report: Report):
    frames, program = ROOT / "out/film/IMG_1221.pack", CLI_DIR / "make_cli"
    template, drawing = ROOT / "assets/core/template_ict.pack", ROOT / "assets/core/render_ict"
    for needed, how in ((program, "core/build.sh"), (template, "tools/export_template.py"), (frames, "tools/film_frames.py <IMG_1221.MOV> out/film/IMG_1221.pack")):
        if not needed.exists():
            raise Skip(f"{needed.name} is missing ({how})")
    out = WORK / "whole_hair"
    out.mkdir(parents=True, exist_ok=True)
    done = run([program, template, frames, drawing, out])
    if done.returncode != 0:
        raise Failure(f"make_cli failed: {done.stderr.strip()}")
    said = re.search(r"(\d+) of (\d+) frames of the bent head placed, ([\d.]+) px", done.stdout)
    report.at_least(f"frames of the bent head placed, of {said[2]}", int(said[1]), 12)
    report.at_most("... off by", float(said[3]), 0.9, " px")
    report.equal("the hair has a cap", "with a cap" in done.stdout, True)

    meshes, points = [], np.fromfile(out / "positions.f32", "<f4").reshape(-1, 3).astype(float)
    for line in (out / "avatar.job").read_text().splitlines():
        if not line.startswith("scan "):
            continue
        _, name, n, m, picture, w, h = line.split()
        n, m, raw = int(n), int(m), (out / name).read_bytes()
        at, uv = np.frombuffer(raw, "<f4", 3 * n).reshape(-1, 3), np.frombuffer(raw, "<f4", 2 * n, 24 * n).reshape(-1, 2)
        tie, corners = np.frombuffer(raw, "<i4", n, 32 * n), np.frombuffer(raw, "<u4", m, 36 * n).reshape(-1, 3)
        report.equal(f"{name}: the file is as long as its job line says", len(raw), 36 * n + 4 * m)
        report.equal(f"{name}: corners within the mesh, anchors within the head", bool(corners.max() < n and 0 <= tie.min() and tie.max() < len(points)), True)
        rgba = np.fromfile(out / picture, np.uint8).reshape(int(h), int(w), 4)
        solid = rgba[np.clip((uv[:, 1] * int(h)).astype(int), 0, int(h) - 1), np.clip((uv[:, 0] * int(w)).astype(int), 0, int(w) - 1), 3] > 127
        meshes.append(at[solid].astype(float))
    report.equal("hair meshes", len(meshes), 2)
    hair = np.concatenate(meshes)
    middle = np.array([0, 0.02, -0.06])

    # From above, from behind and from the sides some hair lies over the head in every direction: nowhere is it bald.
    bald = []
    ways = hair - middle
    ways /= np.linalg.norm(ways, axis=1, keepdims=True)
    for up in (20, 40, 60, 80):
        for around in range(0, 360, 20):
            a, b = np.radians(up), np.radians(around)
            way = np.array([np.sin(b) * np.cos(a), np.sin(a), np.cos(b) * np.cos(a)])
            if way[2] > 0.35:                                                            # (the forehead)
                continue
            bald.append(float(np.degrees(np.arccos(np.clip((ways @ way).max(), -1, 1)))))
    report.at_most("the farthest from any hair on top, at the sides and behind", max(bald), 4, " degrees")
    report.at_most("hair low on the nape, under the mouth's height", float((hair[:, 1] < -0.05).mean()), 0.01)


@check("files", "whole video: long hair filmed all round, with a bow in it: as long as it is, closed behind, the bow in its place")
def long_hair(report: Report):
    frames, program = ROOT / "out/film/IMG_1269.pack", CLI_DIR / "make_cli"
    template, drawing = ROOT / "assets/core/template_ict.pack", ROOT / "assets/core/render_ict"
    for needed, how in ((program, "core/build.sh"), (template, "tools/export_template.py"), (frames, "tools/film_frames.py <IMG_1269.MOV> out/film/IMG_1269.pack")):
        if not needed.exists():
            raise Skip(f"{needed.name} is missing ({how})")
    out = WORK / "long_hair"
    out.mkdir(parents=True, exist_ok=True)
    done = run([program, template, frames, drawing, out])
    if done.returncode != 0:
        raise Failure(f"make_cli failed: {done.stderr.strip()}")
    said = re.search(r"(\d+) of (\d+) frames of the bent head placed, ([\d.]+) px", done.stdout)
    report.at_least(f"frames without a face placed, of {said[2]}", int(said[1]), 30)
    report.at_most("the lids are not held where the measure fails: the blink at rest", float(re.search(r"([\d.]+) of the blink", done.stdout)[1]), 0.3)
    line = next(l for l in (out / "avatar.job").read_text().splitlines() if l.startswith("scan hair_scan")).split()
    n, raw = int(line[2]), (out / line[1]).read_bytes()
    at, uv = np.frombuffer(raw, "<f4", 3 * n).reshape(-1, 3).astype(float), np.frombuffer(raw, "<f4", 2 * n, 24 * n).reshape(-1, 2)
    w, h = int(line[5]), int(line[6])
    rgba = np.fromfile(out / line[4], np.uint8).reshape(h, w, 4)[np.clip((uv[:, 1] * h).astype(int), 0, h - 1), np.clip((uv[:, 0] * w).astype(int), 0, w - 1)]
    solid = rgba[:, 3] > 127
    hair, colour = at[solid], rgba[solid, :3].astype(float)
    back = hair[hair[:, 2] < -0.09]
    report.at_most("the hair down the back reaches, from the mouth's height", float(np.percentile(back[:, 1], 1)), -0.25, " m")
    # Seen from behind every place of the back of the head has hair, down to the shoulders.
    bare = [float(np.abs(back[:, :2] - (x, y)).max(1).min()) * 1000 for x in np.linspace(-0.05, 0.05, 11) for y in np.linspace(-0.20, 0.07, 28)]
    report.at_most("... the widest bare place", max(bare), 12, " mm")
    dark = (colour.max(1) < 60) & (np.ptp(colour, axis=1) < 22) & (hair[:, 2] < -0.10) & (np.abs(hair[:, 1]) < 0.09)
    report.at_least("the bow: hair that is black, behind", float(dark.sum()) / len(hair), 0.01)


@check("files", "whole video: short hair filmed all round comes down to one line behind the ears and at the nape, also where the camera's walk was broken")
def short_hair_all_round(report: Report):
    # (The second is a video whose hair changes from one frame to the next behind the ear: the chain of cameras breaks there.)
    program, template, drawing = CLI_DIR / "make_cli", ROOT / "assets/core/template_ict.pack", ROOT / "assets/core/render_ict"
    videos = ["IMG_1268", "kisi2-v2-tam"]
    for needed, how in [(program, "core/build.sh"), (template, "tools/export_template.py")] + [(ROOT / f"out/film/{v}.pack", f"tools/film_frames.py <the video> out/film/{v}.pack") for v in videos]:
        if not needed.exists():
            raise Skip(f"{needed.name} is missing ({how})")
    outs = [WORK / "short_hair" / v for v in videos]
    for out in outs:
        out.mkdir(parents=True, exist_ok=True)
    running = [subprocess.Popen([program, template, ROOT / f"out/film/{v}.pack", drawing, out], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) for v, out in zip(videos, outs)]
    said = [job.communicate() for job in running]
    for video, out, job, (_, error) in zip(videos, outs, running, said):
        if job.returncode != 0:
            raise Failure(f"make_cli failed on {video}: {error.strip()}")
        seen = []
        for line in (out / "avatar.job").read_text().splitlines():
            if not line.startswith("scan "):
                continue
            _, name, n, m, picture, w, h = line.split()
            n, m, w, h, raw = int(n), int(m), int(w), int(h), (out / name).read_bytes()
            at, uv = np.frombuffer(raw, "<f4", 3 * n).reshape(-1, 3).astype(float), np.frombuffer(raw, "<f4", 2 * n, 24 * n).reshape(-1, 2)
            corners = np.frombuffer(raw, "<u4", m, 36 * n).reshape(-1, 3)
            where = uv[corners].mean(1)
            rgba = np.fromfile(out / picture, np.uint8).reshape(h, w, 4)[np.clip((where[:, 1] * h).astype(int), 0, h - 1), np.clip((where[:, 0] * w).astype(int), 0, w - 1)]
            seen.append(at[corners].mean(1)[rgba[:, 3] > 127])
        hair = np.concatenate(seen)
        around = np.degrees(np.arctan2(hair[:, 0], -hair[:, 2] - 0.02))                  # 0: straight behind; 60: behind the ear
        ends = []
        for way in (-60, -45, -30, 0, 30, 45, 60):
            there = hair[(np.abs(around - way) < 8) & (hair[:, 2] < -0.02), 1]
            if len(there) < 20:
                raise Failure(f"{video}: no hair at all {way} degrees from the back")
            ends.append(float(np.percentile(there, 1)) * 1000)
        report.at_most(f"{video}: the hair's lower end, highest over lowest from ear to ear", max(ends) - min(ends), 12, " mm")
        if video == "kisi2-v2-tam":
            # Glossy hair combed back, the nape black in its own shade: its shine is no wall behind it (it was darkened to 47).
            texture = np.fromfile(out / "hair_scan.rgba", np.uint8).reshape(-1, 4)
            report.at_least(f"{video}: its brightest strands, of 255", float(np.percentile(texture[texture[:, 3] > 200][:, :3].mean(1), 95)), 70)


@check("files", "whole video: a jaw the video shows in the dark is not laid on the skin as a black band; neck and shoulders have grain")
def jaw_and_neck(report: Report):
    import cv2

    frames, program = ROOT / "out/film/IMG_1183.pack", CLI_DIR / "make_cli"
    template, drawing = ROOT / "assets/core/template_ict.pack", ROOT / "assets/core/render_ict"
    for needed, how in ((program, "core/build.sh"), (template, "tools/export_template.py"), (frames, "tools/film_frames.py <IMG_1183.MOV> out/film/IMG_1183.pack")):
        if not needed.exists():
            raise Skip(f"{needed.name} is missing ({how})")
    out = WORK / "jaw"
    out.mkdir(parents=True, exist_ok=True)

    # With drawn pictures of bared teeth beside the video's frames: 200 pixels between the pupils, 30 of upper teeth and 26 of lower
    # ones round a dark line; two that must not count, one with the jaw open and one from the side.
    pack, marks, mouth = dict(read_pack(frames)), np.zeros((478, 2), np.float32), np.full((400, 400, 3), 120, np.uint8)
    for k, at in {468: (100, 100), 473: (300, 100), 33: (80, 100), 263: (320, 100), 1: (200, 180), 13: (200, 250), 14: (200, 308)}.items():
        marks[k] = at
    mouth[250:308], mouth[279:282], mouth[305:308] = 220, 20, 60
    aside = marks.copy()
    aside[1] = (240, 180)
    pack.update(teeth_rgb=np.stack([mouth] * 8), teeth_landmarks=np.stack([marks] * 7 + [aside]), teeth_jaw=np.array([0.1] * 6 + [0.5, 0.1], np.float32))
    write_pack(out / "frames.pack", pack)
    done = run([program, template, out / "frames.pack", drawing, out])
    (out / "frames.pack").unlink()
    if done.returncode != 0:
        raise Failure(f"make_cli failed: {done.stderr.strip()}")
    bare = re.search(r"teeth in (\d+) frames, bare ([\d.]+) and ([\d.]+) mm", done.stdout)
    report.equal("frames with bared teeth that count", int(bare[1]), 6)
    line = re.search(r"^teeth ([\d.]+) ([\d.]+)$", (out / "avatar.job").read_text(), re.M)
    ball = np.fromfile(out / "positions.f32", "<f4").reshape(-1, 3).astype(float)
    corners = np.fromfile(drawing / "indices.u32", "<u4")
    apart = np.linalg.norm(ball[np.unique(corners[1569:4608])].mean(0) - ball[np.unique(corners[6177:9216])].mean(0)) * 1000
    report.at_most("the gums' line, upper and lower, from what was drawn", max(abs(float(line[1]) - 29 / 200 * apart - 0.5), abs(float(line[2]) - 26 / 200 * apart - 0.5)), 0.4, " mm")
    index, uv = np.fromfile(drawing / "indices.u32", "<u4"), np.fromfile(drawing / "uvs.f32", "<f4").reshape(-1, 2)
    parts = {line.split()[0]: slice(int(line.split()[2]), int(line.split()[2]) + int(line.split()[3])) for line in (drawing / "parts.txt").read_text().splitlines() if line.strip()}
    points = np.fromfile(out / "positions.f32", "<f4").reshape(-1, 3).astype(float)
    base = read_pack(template)
    drawn = {int(v): i for i, v in enumerate(base["render_src_v"])}

    def mark(landmark: int) -> np.ndarray:
        corners = base["tris"].reshape(-1, 3)[int(base["binding_tri"].ravel()[landmark])]
        return sum(base["binding_bary"][landmark, j] * points[drawn[int(corners[j])]] for j in range(3))

    def picture(name: str) -> np.ndarray:
        raw = np.fromfile(out / f"{name}.rgba", np.uint8)
        side = round((raw.size / 4) ** 0.5)
        return raw.reshape(side, side, 4)[..., :3].astype(np.float32)
    jaw = np.array(sorted((mark(k) for k in (172, 136, 150, 149, 176, 148, 152, 377, 400, 378, 379, 365, 397)), key=lambda p: p[0]))
    middle = (mark(234) + mark(454)) / 2
    faces = index[parts["M_Face"]].reshape(-1, 3)
    skin = cv2.GaussianBlur(picture("M_Face") @ np.array([0.2126, 0.7152, 0.0722], np.float32), (0, 0), 4)
    at = np.clip((uv[faces].mean(1) * len(skin)).astype(int), 0, len(skin) - 1)
    light, place = skin[at[:, 1], at[:, 0]], points[faces].mean(1)
    over = place[:, 1] - np.interp(place[:, 0], jaw[:, 0], jaw[:, 1])
    way = np.degrees(np.arctan2(place[:, 0] - middle[0], place[:, 2] - middle[2]))
    share = []
    for k in range(-80, 80, 16):
        here = (way >= k) & (way < k + 16)
        edge, above = here & (over > -0.008) & (over < 0.006), here & (over > 0.012) & (over < 0.028)
        if edge.sum() > 15 and above.sum() > 15:
            share.append(np.percentile(light[edge], 25) / np.median(light[above]))
    report.at_least("the jaw's edge as bright as the skin above it, in the darkest direction", float(min(share)), 0.45)
    shoulders = picture("M_BackHead")[..., 1]
    fine = (shoulders - cv2.GaussianBlur(shoulders, (0, 0), 6))[len(shoulders) // 4:3 * len(shoulders) // 4, len(shoulders) // 4:3 * len(shoulders) // 4]
    report.at_least("the grain on neck and shoulders (0.2: none)", float(fine.std()), 0.8)


@check("files", "live gains: the iPhone's brow gains are what ARKit's own mesh and the avatar's shapes give")
def live_gains(report: Report):
    import eval_live_shapes
    folder = ROOT / "out/live/arkit_shapes"
    if not (folder / "meshes.f32").exists():
        raise Skip("no ARKit shape meshes in out/live/arkit_shapes (write them on an iPhone with -arkitshapes and copy the folder here)")
    need(ROOT / "assets/core/render_ict/deltas.f32")
    measured = eval_live_shapes.peak_ratios(folder)
    swift = (ROOT / "ios-capture/Sources/LiveFace.swift").read_text()
    table = re.search(r"static let avatarGains: \[String: Float\] = \[(.*?)\]", swift, re.S)
    if not table:
        raise Failure("LiveFace.avatarGains not found")
    gains = {name: float(value) for name, value in re.findall(r'"(\w+)": ([0-9.]+)', table.group(1))}
    report.equal("shapes with a gain:", sorted(gains), ["browDown_L", "browDown_R", "browInnerUp", "browOuterUp_L", "browOuterUp_R"])
    for name, gain in sorted(gains.items()):
        avatar = name.replace("_L", "Left").replace("_R", "Right")
        report.at_most(f"{name}: gain {gain} against the measured {measured[avatar]:.3f}, off by a share of", abs(gain / measured[avatar] - 1), 0.03)


@check("files", "live lips: the iPhone's lip seal is what ARKit's own mesh and the avatars' shapes give")
def live_lip_seal(report: Report):
    import eval_live_shapes
    folder = ROOT / "out/live/arkit_shapes"
    if not (folder / "meshes.f32").exists():
        raise Skip("no ARKit shape meshes in out/live/arkit_shapes (write them on an iPhone with -arkitshapes and copy the folder here)")
    avatars = sorted(p.parent for p in (ROOT / "out/core_fixture").glob("*/avatar/avatar.job"))
    if not avatars:
        raise Skip("no avatar written by the core in out/core_fixture/*/avatar")
    swift = (ROOT / "ios-capture/Sources/LiveFace.swift").read_text()
    table = re.search(r"static let avatarLipSeal: \[String: Float\] = \[(.*?)\]", swift, re.S)
    if not table:
        raise Failure("LiveFace.avatarLipSeal not found")
    seal = {name.replace("_L", "Left").replace("_R", "Right"): float(value) for name, value in re.findall(r'"(\w+)": ([0-9.]+)', table.group(1))}
    for avatar in avatars:
        measured = eval_live_shapes.lip_seal(folder, avatar)
        report.equal(f"{avatar.parent.name}: shapes that part the avatar's lips at least 1 mm further than ARKit's:", sorted(measured), sorted(seal))
        for name in sorted(set(seal) & set(measured)):
            report.at_most(f"{avatar.parent.name}: {name}: {seal[name]} of mouthClose per unit against the measured {measured[name]:.3f}, off by a share of",
                           abs(seal[name] / measured[name] - 1), 0.15)


@check("files", "lashes: tied back to the template they stand where the template has them; on an avatar they change the eyes only")
def lashes(report: Report):
    import subprocess
    static = ROOT / "assets/core/render_ict"
    if not (static / "lashes.u8").exists():
        raise Skip("no lashes in assets/core/render_ict (tools/export_lashes.py writes them)")
    from avatarproto.export_scn import TO_SCN
    from avatarproto.pack import read_pack
    from avatarproto.templates import get_template
    head = {line.split()[0]: line.split()[1:] for line in (static / "lashes.txt").read_text().splitlines() if not line.startswith(("part", "scale", "hairs"))}
    runs = [tuple(int(x) for x in line.split()[1:]) for line in (static / "lashes.txt").read_text().splitlines() if line.startswith("hairs")]
    n, index_count, shapes, k = (int(x) for x in head["mesh"])
    blob = (static / "lashes.u8").read_bytes()
    offsets = np.frombuffer(blob, "<f4", n * 3, 0).reshape(n, 3)
    anchors = np.frombuffer(blob, "<i4", n * k, n * 12).reshape(n, k)
    weights = np.frombuffer(blob, "<f4", n * k, n * 12 + n * k * 4).reshape(n, k)
    indices = np.frombuffer(blob, "<u4", index_count, n * 12 + n * k * 8 + n * 8 + n * 4)
    tpl = get_template("ict")
    src_v = read_pack(ROOT / "assets/core/template_ict.pack")["render_src_v"]
    rest = tpl.points[src_v] @ TO_SCN.T
    placed = offsets + np.einsum("vk,vkd->vd", weights.astype(np.float64), rest[anchors])
    # The shadow's shell is the template's, each vertex once; the hairs' roots stand on the edges of the template's lids
    # (the roots of its lash cards), and no hair is longer than a lash.
    from scipy.spatial import cKDTree
    hair = np.zeros(n, bool)
    for first, count, points in runs:
        hair[first:first + count * points * 2] = True
    of = lambda name: tpl.tri_subset == tpl.subset_id(name)
    shell = tpl.points[np.unique(tpl.tris[of("M_EyeOcclusion")])] @ TO_SCN.T
    report.equal("vertices of the lids' shadow:", int((~hair).sum()), len(shell))
    report.equal("blendshapes:", shapes, len(tpl.blend_names))
    report.at_most("the shadow tied to the template itself, furthest from the template's own shell:", float(cKDTree(shell).query(placed[~hair])[0].max()) * 1000, 0.01, " mm")
    skin = tpl.points[tpl.subset_vertices(tpl.skin)] @ TO_SCN.T
    roots, lengths = [], []
    for first, count, points in runs:
        at = placed[first:first + count * points * 2].reshape(count, points, 2, 3)
        report.at_most("a hair's two sides start from one line, furthest apart:", float(np.abs(at[:, :, 0] - at[:, :, 1]).max()) * 1000, 1e-3, " mm")
        roots.append(at[:, 0, 0]); lengths.append(np.linalg.norm(np.diff(at[:, :, 0], axis=1), axis=2).sum(1))
    report.at_least("lashes of both eyes:", sum(r[1] for r in runs), 300)
    report.at_most("a root, furthest from the lids' edges (the skin's vertices are up to 2 mm apart):", float(cKDTree(skin).query(np.concatenate(roots))[0].max()) * 1000, 1.6, " mm")
    report.at_most("the longest lash (the template's lash cards are up to 10.7 mm from root to tip):", float(np.concatenate(lengths).max()) * 1000, 10.8, " mm")
    report.at_most("largest index:", int(indices.max()), n - 1)
    report.at_most("weights of a vertex, furthest from summing to 1:", float(np.abs(weights.sum(1) - 1).max()), 1e-5)

    sys.path.insert(0, str(ROOT / "tools"))
    from render_device_avatar import job_text
    from avatarproto import filament_scene as fs
    avatars = sorted(p.parent for p in (ROOT / "out/core_fixture").glob("*/avatar/avatar.job"))
    if not avatars:
        raise Skip("no avatar written by the core in out/core_fixture/*/avatar")
    fs.build()
    side = 400
    for avatar in avatars:
        shots = []
        for on in (0, 1):
            job, out = avatar / "_lashes.job", avatar / "_lashes.rgba"
            job.write_text(f"lashes {on}\n" + job_text(avatar, "ev", side, [(0.0, {}), (25.0, {"eyeBlinkLeft": 1.0, "eyeBlinkRight": 1.0})]))
            done = subprocess.run([str(fs.BINARY), str(job), str(out)], capture_output=True, text=True)
            if done.returncode != 0:
                raise Failure("drawing failed: " + (done.stdout + done.stderr)[-300:])
            shots.append(np.fromfile(out, dtype=np.uint8).reshape(2, side, side, 4)[..., :3].astype(np.int32))
            job.unlink(); out.unlink()
        for frame, pose in enumerate(("resting", "eyes shut, head turned")):
            changed = np.abs(shots[1][frame] - shots[0][frame]).max(-1) > 12
            rows = np.nonzero(changed.any(1))[0]
            report.at_least(f"{avatar.parent.name}, {pose}: pixels the lashes and the shadow change:", int(changed.sum()), 150)
            report.at_most(f"{avatar.parent.name}, {pose}: share of the picture they change:", float(changed.mean()), 0.03)
            if len(rows):
                report.at_least(f"{avatar.parent.name}, {pose}: highest changed row, as a share of the height:", rows[0] / side, 0.22)
                report.at_most(f"{avatar.parent.name}, {pose}: lowest changed row, as a share of the height:", rows[-1] / side, 0.52)


@check("files", "skin: its normal and roughness map change how it gleams, not its colour, and nothing but the skin")
def skin_surface(report: Report):
    import render_device_avatar
    from avatarproto import filament_scene
    binary = need(Path(filament_scene.BINARY))
    avatars = sorted(p.parent for p in (ROOT / "out/core_fixture").glob("*/avatar/avatar.job"))
    if not avatars:
        raise Skip("no avatars in out/core_fixture")
    WORK.mkdir(parents=True, exist_ok=True)
    seen, size = [], 700
    for on in (0, 0, 1):
        job, out = WORK / "skin.job", WORK / "skin.rgba"
        text = render_device_avatar.job_text(avatars[0], "studyo", size, render_device_avatar.FRAMES[:1]).splitlines()
        first = next(i for i, line in enumerate(text) if line.startswith("frame "))
        job.write_text("\n".join(text[:first] + [f"relief {on}"] + text[first:]) + "\n")
        done = run([binary, job, out])
        if done.returncode != 0:
            raise Failure(f"not drawn: {(done.stdout + done.stderr).strip()[-300:]}")
        seen.append(np.fromfile(out, np.uint8).reshape(size, size, 4)[..., :3].astype(float))
        out.unlink()
    report.equal("two drawings without the maps differ by", float(np.abs(seen[0] - seen[1]).max()), 0.0)
    change = seen[2] - seen[0]
    face = np.abs(change).max(2)[size // 4:size * 3 // 4, size // 3:size * 2 // 3]
    report.at_least("the maps are seen on the face: 99th percentile of the change", float(np.percentile(face, 99)), 2)
    report.at_most("the face's colour stays: change on the average", float(np.abs(change[size // 4:size * 3 // 4, size // 3:size * 2 // 3].mean((0, 1))).max()), 3)
    report.equal("outside him nothing changes (the picture's corner)", float(np.abs(change[:60, :60]).max()), 0.0)


@check("files", "gums: with the lower lip drawn down they stay behind the skin, also where the hollow under the lip is deep")
def gums(report: Report):
    from scipy import ndimage
    import render_device_avatar
    from avatarproto import filament_scene
    avatars = sorted(p.parent for p in (ROOT / "out/core_fixture").glob("*/avatar/avatar.job"))
    if not avatars:
        raise Skip("no avatar written by the core in out/core_fixture/*/avatar")
    filament_scene.build()
    side, core, work = 512, ROOT / "assets/core/render_ict", WORK / "gums"
    work.mkdir(parents=True, exist_ok=True)
    # The shared drawing data with the mouth's parts bright green: drawn with it and without, what differs is gum or tooth.
    green = work / "green"
    green.mkdir(exist_ok=True)
    for file in core.iterdir():
        if file.name != "parts.txt" and not (green / file.name).exists():
            (green / file.name).symlink_to(file)
    rows = [line.split() for line in (core / "parts.txt").read_text().splitlines()]
    (green / "parts.txt").write_text("".join(" ".join(r[:4] + ["0", "1", "0"] + r[7:] if len(r) > 7 and r[1] == "mouth" else r) + "\n" for r in rows))
    teeth = next(r for r in rows if r and r[0] == "M_Teeth")
    index = np.fromfile(core / "indices.u32", np.uint32)
    frames = [(yaw, {"mouthLowerDownLeft": 1.2, "mouthLowerDownRight": 1.2, "mouthSmileLeft": s, "mouthSmileRight": s}) for yaw in (0.0, 30.0) for s in (0.0, 1.0)]
    for avatar in avatars:
        name, folder = avatar.parent.name, work / avatar.parent.name
        shutil.copytree(avatar, folder, dirs_exist_ok=True)
        # The hollow under the lip 5 mm deeper: the skin there, 18 mm under the foremost tooth's point, moved back.
        p = np.fromfile(avatar / "positions.f32", np.float32).reshape(-1, 3)
        tooth = p[index[int(teeth[2]):int(teeth[2]) + int(teeth[3])]]
        tooth = tooth[tooth[:, 2].argmax()]
        skin = np.zeros(len(p), bool)
        for r in rows:
            if len(r) > 3 and r[1] == "skin":
                skin[index[int(r[2]):int(r[2]) + int(r[3])]] = True
        away = np.hypot(p[:, 0] / 0.016, (p[:, 1] - (tooth[1] - 0.018)) / 0.007)
        p[:, 2] -= np.where(skin & (p[:, 2] > tooth[2] - 0.03), 0.005 * np.exp(-away ** 2), 0)
        p.tofile(folder / "positions.f32")
        text = render_device_avatar.job_text(folder, "ofis", side, frames)
        text = "".join((" ".join(l.split()[:9] + ["-", "0", "0"]) if l.startswith(("part M_Teeth", "part M_Gums")) else l) + "\n" for l in text.splitlines())
        shots = []
        for static in (core, green):
            job, out = work / "gums.job", work / "gums.rgba"
            job.write_text("".join((f"static {static}" if l.startswith("static ") else l) + "\n" for l in text.splitlines()))
            done = run([filament_scene.BINARY, job, out])
            if done.returncode != 0:
                raise Failure(f"{name}: {(done.stdout + done.stderr).strip()[-300:]}")
            shots.append(np.fromfile(out, np.uint8).reshape(len(frames), side, side, 4)[..., :3].astype(int))
        seen = np.abs(shots[0] - shots[1]).max(-1) > 25
        least, through = 10 ** 9, 0
        for picture in seen:                       # the largest patch is the mouth's opening; below it there is skin
            patches, _ = ndimage.label(picture, np.ones((3, 3)))
            size = np.bincount(patches.ravel())
            size[0] = 0
            mouth = patches == size.argmax()
            least = min(least, int(mouth.sum()))
            through = max(through, int((picture & ~mouth)[np.nonzero(mouth.any(1))[0].max() + 1:].sum()))
        report.at_least(f"{name}: pixels of teeth and gums in the mouth's opening, at least", least, 100)
        report.at_most(f"{name}: pixels of them seen through the skin under the lip, at most", through, 0)


@check("files", "lips: the renderer shuts the resting lips by the amount the Python pipeline works out")
def lip_seal(report: Report):
    import render_device_avatar
    from avatarproto import filament_scene
    from avatarproto.lips import LipGauge
    from avatarproto.template import load_ict_template
    binary = need(Path(filament_scene.BINARY))
    template = load_ict_template(need(ROOT / "assets/template_ict/template.npz"))
    source = read_pack(need(ROOT / "assets/core/template_ict.pack"))["render_src_v"]
    avatars = sorted(p.parent for p in (ROOT / "out/core_fixture").glob("*/avatar/avatar.job")) + \
        [p.parent for p in [ROOT / "out/device/avatar/avatar.job"] if p.exists()]
    if not avatars:
        raise Skip("no avatar written by the core in out/core_fixture/*/avatar")
    for avatar in avatars:
        job, out = avatar / "_device.job", avatar / "_device.rgba"
        job.write_text(render_device_avatar.job_text(avatar, "ev", 64, render_device_avatar.FRAMES[:1]))
        done = run([binary, job, out])
        out.unlink(missing_ok=True)
        told = re.search(r"lips at rest ([0-9.e+-]+) mm apart; mouthClose added to every pose: ([0-9.e+-]+)", done.stdout)
        if done.returncode != 0 or not told:
            raise Failure(f"{avatar.parent.name}: the renderer did not report the lips: {(done.stdout + done.stderr).strip()[-300:]}")
        # The avatar's vertices back in the template's axes and numbering, for the Python measurement.
        drawn = np.fromfile(avatar / "positions.f32", np.float32).reshape(-1, 3).astype(np.float64)
        points = np.array(template.points, dtype=np.float64)
        points[source] = np.stack([drawn[:, 0], -drawn[:, 2], drawn[:, 1]], axis=1)
        gauge = LipGauge(template, points, template.blend_offsets)
        dose = (gauge.neutral_gap + 0.2) / -gauge.per_shape[gauge.names.index("mouthClose")] if gauge.neutral_gap > 0.1 else 0.0
        label = f"{avatar.parent.name}: lips {gauge.neutral_gap:.2f} mm apart at rest;"
        report.at_most(f"{label} the renderer's measurement differs by", abs(float(told.group(1)) - gauge.neutral_gap), 0.01, " mm")
        report.at_most(f"{label} its dose of mouthClose ({float(told.group(2)):.4f}) differs by", abs(float(told.group(2)) - dose), 5e-4)


def real_speech(clip: str, model: Path = ROOT / "assets/core/speech_model.pack",
                config: Path = ROOT / "config/speech_model.txt") -> tuple[subprocess.CompletedProcess, Path]:
    need(SPEECH_CLI)
    model = need(model)
    wav = need(RESOURCES / f"{clip}.wav")
    names, rig = need(RESOURCES / "blendshapes.txt"), need(RESOURCES / "rig.txt")
    closures = RESOURCES / f"{clip}.closures.json"
    out = WORK / "speech" / f"real_{clip}_{model.parent.name}.pack"
    out.parent.mkdir(parents=True, exist_ok=True)
    done = run([SPEECH_CLI, model, wav, names, out, closures if closures.exists() else "-", rig, need(config)])
    return done, out


@check("files", "body: walking, jumping and gestures, a standing foot stays where it is, led with the keys he goes round what stands there, he comes to rest as he began, every finger moves alone")
def body_motion(report: Report):
    folder = need(ROOT / "assets/core/body/body.txt").parent
    filament = need(ROOT / "assets/filament/filament/include").parent
    program = WORK / "motion_cli"
    built = run(["clang++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-isystem", filament / "include", ROOT / "filament_renderer/motion_cli.cpp", "-o", program,
                 "-L" + str(filament / "lib/arm64"), "-lutils"])
    if built.returncode:
        raise Failure(built.stderr.strip()[-600:])
    places = sorted((ROOT / "assets/core/places").glob("*.place"))
    done = run([program, folder, "", "", *places])
    if done.returncode:
        raise Failure(f"motion_cli failed: {done.stderr.strip()}")
    got = {line.split()[0]: float(line.split()[1]) for line in done.stdout.splitlines()}
    # 86 made-up seconds: slow, fast and long steps, turns, stops, jumps of 25 and 45 cm, back to the middle; then the same
    # alive: breathing, shifting his weight, talking with his hands, every gesture. (A weight's step was held under 0.2 while the walk was
    # keyed by hand. The recorded man's thigh and ankle are faster than that as his toes leave the ground: 400 degrees a second, which is
    # 0.2 of the 35 degrees a leg goes back in one picture, more when he walks quicker than he was recorded.)
    for how, called in (("", ""), ("alive_", "alive: ")):
        report.at_most(called + "the joints' weights leave a foot off its planned place by", got[how + "foot_from_where_it_should_be_mm"], 6, " mm")
        report.at_most(called + "a standing foot slides (the last few millimetres as he comes to rest among it)", got[how + "standing_foot_slides_mm"], 6, " mm")
        report.at_most(called + "a foot goes into the ground", got[how + "foot_in_the_ground_mm"], 15, " mm")
        report.at_least(called + "the higher jump takes the feet off the ground", got[how + "feet_off_the_ground_mm"], 400, " mm")
        report.at_most(called + "he leaves the room he has: farthest from the middle", got[how + "farthest_m"], 2.95, " m")
        report.at_most(called + "largest weight", got[how + "largest_weight"], 1)
        report.at_most(called + "a joint's weight jumps between two pictures by", got[how + "largest_step_of_a_weight"], 0.3)
        # (5 degrees where only the hands went over softly from one part of the talking to the next: seen as a stutter, 25 Dec 2026.)
        report.at_most(called + "the head's turning changes between two pictures by", got[how + "largest_step_of_the_head_degrees"], 1.2, " degrees")
    # The same time led about with the keys, over an empty ground and over each place's: held for 1.3 s each, turning on the spot,
    # at a walk and at a run, against walls and furniture, every fourth time with a jump. (In the sharpest turns the edge of a
    # sole dips in for a picture or two.)
    for how in ["led", "walls", *(p.stem for p in places)]:
        called = "led about: " if how == "led" else f"led about in {how}: "
        report.at_most(called + "the joints' weights leave a foot off its planned place by", got[how + "_foot_from_where_it_should_be_mm"], 6, " mm")
        report.at_most(called + "a standing foot slides", got[how + "_standing_foot_slides_mm"], 8, " mm")
        report.at_most(called + "a foot goes into the ground", got[how + "_foot_in_the_ground_mm"], 30, " mm")
        # (he lay into the turns by up to 15 degrees as the recorded man did, and it looked wrong: 25 Dec 2026)
        report.at_most(called + "walking and turning, his chest tips to his side by (all but the worst twentieth of the time)", got[how + "_walking_the_chest_tips_degrees"], 4, " degrees")
        report.at_least(called + "nearest his middle comes to a wall or a thing", got[how + "_nearest_thing_m"], 0.25, " m")
        report.at_least(called + "he walks", got[how + "_walked_m"], 25, " m")
        report.at_most(called + "a joint's weight jumps between two pictures by", got[how + "_largest_step_of_a_weight"], 0.45)
    for how in ["walls", *(p.stem for p in places)]:          # (walls: a made-up room with two long walls across it)
        report.at_least(f"{how}: spots he is sent back to the middle from", got[how + "_back_from_spots"], 20)
        report.at_most(f"{how}: the worst of them leaves him from the middle", got[how + "_back_left_m"], 0.1, " m")
        report.at_least(f"{how}: on the way his middle comes to a wall or a thing", got[how + "_back_nearest_thing_m"], 0.2, " m")
    report.equal("controls of the ten fingers", int(got["finger_controls"]), 40)
    report.at_least("each moves its own finger by", got["finger_moves_at_least_mm"], 5, " mm")
    report.at_most("and every other finger by", got["other_fingers_go_along_mm"], 0.001, " mm")
    # (an arm comes to rest beside the thigh a degree or two further ahead or out, as it was swinging when it was held off it: arm_room.h)
    report.at_most("largest weight left once he is back and standing", got["left_at_the_end"], 0.04)


@check("files", "body: no hand in the clothes, and the clothes swing without a jump, standing, walking, turning, talking, jumping and in every gesture")
def body_clothes(report: Report):
    folder = need(ROOT / "assets/core/body/body.txt").parent
    filament = need(ROOT / "assets/filament/filament/include").parent
    program = WORK / "motion_cli_clothes"
    built = run(["clang++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-isystem", filament / "include", ROOT / "filament_renderer/motion_cli.cpp", "-o", program,
                 "-L" + str(filament / "lib/arm64"), "-lutils"])
    if built.returncode:
        raise Failure(built.stderr.strip()[-600:])
    done = run([program, folder, "clothes"])
    if done.returncode:
        raise Failure(f"motion_cli failed: {done.stderr.strip()}")
    got = {line.split()[0]: float(line.split()[1]) for line in done.stdout.splitlines()}
    # (before 25 Dec 2026 the hands were up to 5 cm in the trousers and the shirt, in nearly every picture, even standing still)
    for how in ("standing", "walking_60", "walking_115", "walking_175", "turning", "talking", "jumping", "gestures"):
        called = how.replace("_", " at ").replace("at 60", "at 0.60 m/s").replace("at 115", "at 1.15 m/s").replace("at 175", "at 1.75 m/s")
        report.at_most(f"{called}: a hand or a forearm is in the clothes by", got[f"clothes_{how}_hand_in_mm"], 12, " mm")
        report.at_most(f"{called}: pictures with a hand in them", got[f"clothes_{how}_pictures_with_a_hand_in_percent"], 5, " %")
        report.at_most(f"{called}: a point of the clothes goes from one picture to the next, beside its joint", got[f"clothes_{how}_moves_at_most_mm_a_picture"], 40, " mm")
    report.at_most("the body and its clothes, worked out for a picture (this Mac)", got["clothes_and_body_ms_a_picture"], 8, " ms")


@check("files", "places: every 3D place is whole, nothing stands where he walks, and it is drawn with him in it")
def places(report: Report):
    import render_device_avatar
    from avatarproto import filament_scene
    folder = ROOT / "assets/core/places"
    names = sorted(p.stem for p in folder.glob("*.place"))
    if not names:
        raise Skip("no places in assets/core/places (tools/make_places.py)")
    binary = need(Path(filament_scene.BINARY))
    body = need(ROOT / "assets/core/body/body.txt").parent
    avatars = sorted(p.parent for p in (ROOT / "out/core_fixture").glob("*/avatar/avatar.job"))
    pictures = {}
    for name in names:
        lines = [line.split() for line in (folder / f"{name}.place").read_text().splitlines()]
        pieces = [(l[1], l[2], int(l[3]), int(l[4])) for l in lines if l[0] == "piece"]
        vertices, corners = next((int(l[1]), int(l[2])) for l in lines if l[0] == "mesh")
        x0, x1, z0, z1, _ = next([float(v) for v in l[1:]] for l in lines if l[0] == "room")
        gone = [f for f in [f"{name}.scene", f"{name}_ibl.ktx", f"{name}_thumb.jpg"] + [f"{name}_{piece[0]}.ktx2" for piece in pieces] if not (folder / f).exists()]
        report.equal(f"{name}: missing files", gone, [])
        data = (folder / f"{name}_mesh.bin").read_bytes()
        report.equal(f"{name}: bytes of the mesh", len(data), vertices * 28 + corners * 4)
        points = np.frombuffer(data[:vertices * 28], np.float32).reshape(vertices, 7)[:, :3]
        index = np.frombuffer(data[vertices * 28:], np.uint32)
        report.true(f"{name}: every corner has a vertex, every piece its corners",
                    index.max() < vertices and max(first + count for _, _, first, count in pieces) <= corners)
        # He walks from one point to another of an oval behind where he starts (nextGoal in body_motion.h); his shoulders and feet reach 0.25 m past it.
        near = np.concatenate([points[index[first:first + count]].reshape(-1, 3, 3) for picture, _, first, count in pieces if picture == "props"])
        standing = (near[..., 1].min(1) < 1.9) & (near[..., 1].max(1) > 0.03)
        sides, reach = np.concatenate([near[standing], near[standing].mean(1, keepdims=True)], 1), 0.25
        around = np.hypot(sides[..., 0] / (1.35 + reach), (sides[..., 2] + 1.25) / (1.1 + reach)).min(1)
        inside = around < 1
        report.equal(f"{name}: triangles standing where he walks", int(inside.sum()), 0)
        report.true(f"{name}: the camera's room holds the place he walks in", x0 < -1.4 and x1 > 1.4 and z0 < -2.4 and z1 > 0.2)
        if avatars and body:
            job, out = WORK / f"place_{name}.job", WORK / f"place_{name}.rgba"
            WORK.mkdir(parents=True, exist_ok=True)
            weights = render_device_avatar.FRAMES[:1]
            text = render_device_avatar.job_text(avatars[0], name, 160, weights).splitlines()
            first = next(i for i, line in enumerate(text) if line.startswith("frame "))
            job.write_text("\n".join(text[:first] + [f"body {body}", "shot whole 1.12"] + text[first:]) + "\n")
            done = run([binary, job, out])
            if done.returncode != 0:
                raise Failure(f"{name}: not drawn: {(done.stdout + done.stderr).strip()[-300:]}")
            pictures[name] = np.fromfile(out, np.uint8).reshape(160, 160, 4)[..., :3].astype(float)
            out.unlink()
            report.at_least(f"{name}: the picture's detail (spread of its brightness)", float(pictures[name].std()), 12)
            report.at_most(f"{name}: of it burnt out", float((pictures[name].min(2) > 250).mean()) * 100, 12, " %")
    # Two pictures of a place that differ in one thing, without the look's tone mapping: that takes a little off a colour when the
    # weakest one grows, which is no light taken away. Its edges are smoothed afterwards, so what counts is the average of 14 x 14 of 320 pixels.
    def drawn(name: str, *extra: str, side: int = 160) -> np.ndarray:
        job, out = WORK / f"place_{name}_part.job", WORK / f"place_{name}_part.rgba"
        text = (WORK / f"place_{name}.job").read_text()
        if "\nlook pbrNeutral " not in text:
            raise Failure(f"{name}: the job has no look line to change")
        job.write_text(text.replace("\nlook pbrNeutral ", "\nlook linear ").replace("\nsize 160 160\n", f"\nsize {side} {side}\n").replace("\nframe ", "\n" + "".join(line + "\n" for line in extra) + "frame ", 1))
        done = run([binary, job, out])
        if done.returncode != 0:
            raise Failure(f"{name}: not drawn with {extra}: {(done.stdout + done.stderr).strip()[-300:]}")
        picture = np.fromfile(out, np.uint8).reshape(side, side, 4)[..., :3].astype(float)
        out.unlink()
        return picture

    def spread_out(picture: np.ndarray) -> np.ndarray:
        rows = np.lib.stride_tricks.sliding_window_view(picture, (14, 14), axis=(0, 1))
        return rows.mean((-1, -2))

    matt = {name: drawn(name, "shine 0") for name in pictures}
    for name in names:                          # the light on him where he stands (tools/bake_probes.py), for the places that have it
        lines = {line.split()[0]: line.split()[1:] for line in (folder / f"{name}.place").read_text().splitlines()}
        if "probes" not in lines:
            continue
        n, heights, m, levels = int(lines["probes"][0]), int(lines["probes"][1]), int(lines["keyseen"][0]), int(lines["keyseen"][1])
        data = (folder / f"{name}_probes.bin").read_bytes()
        report.equal(f"{name}: bytes of the light", len(data), n * n * heights * 27 * 4 + m * m * levels)
        light = np.frombuffer(data[:n * n * heights * 27 * 4], "<f4").reshape(n, heights, n, 9, 3)
        report.true(f"{name}: every point has some light, none is without a number", bool(np.isfinite(light).all() and (light[..., 0, :] > 0).all()))
        # In the middle it must be the light the place's own picture gives (the .ktx), or he would change as he sets off.
        raw = (folder / f"{name}_ibl.ktx").read_bytes()
        kept = raw[64:64 + int.from_bytes(raw[60:64], "little")]
        own = np.array(kept[kept.index(b"sh\0") + 3:].split(b"\0")[0].split(), float).reshape(9, 3)
        middle = light[n // 2, 0, n // 2] * 0.35 + light[n // 2, -1, n // 2] * 0.65
        if "keyat" not in lines:
            report.at_most(f"{name}: in the middle it differs from the place's own light by", float(np.abs(middle - own).max() / own[0].max()) * 100, 10, " %")
        else:                                   # a place lit by lamps: the .ktx has not the light of those no panorama shows, the probes have
            more = middle[0] / own[0]
            report.at_least(f"{name}: in the middle, beside the place's own light without its lamps, least of a colour", float(more.min()), 0.95, " times")
            report.at_most(f"{name}: and most", float(more.max()), 3, " times")
        if name in pictures:
            # Both without the shine: where a lamp hangs is told with this light, and without it the lamp's gleam lies elsewhere.
            before = drawn(name, "shine 0", "probes 0")
            report.at_most(f"{name}: the place's own look changes with it (the picture's upper corner)", float(np.abs(before - matt[name])[:40, :40].max()), 2)
    for name in names:                          # the shine worked out from the surface maps (materials/place.mat), for the places that have them
        lines = {line.split()[0]: line.split()[1:] for line in (folder / f"{name}.place").read_text().splitlines()}
        if "shine" not in lines:
            continue
        shine = np.array(lines["shine"], float)
        report.true(f"{name}: the key's light in the shine, and the room it shows, are numbers that can be",
                    bool(len(shine) in (3, 9) and np.isfinite(shine).all() and (shine[:3] >= 0).all() and (len(shine) == 3 or (shine[3:6] < shine[6:9]).all())))
        lamps = [np.array(line.split()[1:], float) for line in (folder / f"{name}.place").read_text().splitlines() if line.startswith("lamp ")]
        report.at_most(f"{name}: lamps whose shine is worked out one by one", len(lamps), 12)
        # Where and how large, its light, which way it points, a spot's edge: a lamp under the floor or with the light of a sun was read wrongly.
        report.true(f"{name}: each hangs over the floor, gives light and points somewhere",
                    all(len(l) == 12 and np.isfinite(l).all() and 0 < l[1] < 12 and l[3] > 0 and (l[4:7] >= 0).all() and 0 < l[4:7].max() < 1000
                        and abs(np.linalg.norm(l[7:10]) - 1) < 0.01 and l[11] > 0 for l in lamps))
        maps = [f"{name}_{picture}_{what}.ktx2" for picture in ("props", "floor") for what in ("surface", "cover")] + [f"{name}_shine.ktx"]
        report.equal(f"{name}: missing surface maps", [f for f in maps if not (folder / f).exists()], [])
        # Two bytes of width and height: the pictures and their maps must cover the same.
        size = lambda f: np.frombuffer((folder / f).read_bytes()[20:28], "<u4").tolist()
        for picture in ("props", "floor"):
            report.equal(f"{name}: size of the {picture} picture's surface map", size(f"{name}_{picture}_surface.ktx2"), size(f"{name}_{picture}.ktx2"))
        if name in pictures:
            more = drawn(name) - matt[name]
            report.at_least(f"{name}: its shine is seen: most it adds to a pixel", float(more.max()), 8)
            # Twice as large: at 160 the smoothing of the edge of a white shoe on a dark street passed for light taken away (3.6; here 0.3).
            large = drawn(name, side=320) - drawn(name, "shine 0", side=320)
            report.at_most(f"{name}: its shine takes light away nowhere: most", float(-spread_out(large).min()), 3)
            report.at_most(f"{name}: and is no veil over everything: added on the average", float(more.mean()), 25)
    shown = sorted(pictures)
    alike = [f"{a}/{b}" for i, a in enumerate(shown) for b in shown[i + 1:] if np.abs(pictures[a] - pictures[b]).mean() < 10]
    report.equal("places that look the same", alike, [])


@check("files", "real model: every bundled clip as a stream gives exactly the frames of the whole clip")
def real_stream(report: Report):
    need(RESOURCES)
    clips = sorted(p.stem for p in RESOURCES.glob("*.wav"))
    if not clips:
        raise Skip("no clips in ios-capture/Resources")
    bad = []
    frames = 0
    for clip in clips:
        done, out = real_speech(clip)
        if done.returncode != 0:
            bad.append(f"{clip}: {(done.stderr.strip() or done.stdout.strip())[-160:]}")
        else:
            frames += len(read_pack(out)["avatar_frames"])
    report.equal(f"clips whose stream differs, of {len(clips)} ({frames} frames):", len(bad), 0)
    for line in bad[:4]:
        report.note("  " + line)


@check("files", "real model: C++ against the reference outputs that came with the network (tcb3)")
def real_against_reference(report: Report):
    folder = need(ROOT / "assets/models/speech_tcb3/reference")
    names = json.loads(need(ROOT / "assets/models/speech_tcb3/model/blendshape_names.json").read_text())
    names = names if isinstance(names, list) else list(names.values())[0]
    ours = json.loads(need(ROOT / "ios-capture/Resources/blendshape_names.json").read_text())
    ours = ours if isinstance(ours, list) else list(ours.values())[0]
    for wav in sorted(folder.glob("*.wav")):
        out = WORK / "speech" / f"reference_{wav.stem}.pack"
        out.parent.mkdir(parents=True, exist_ok=True)
        done = run([need(SPEECH_CLI), need(ROOT / "assets/core/speech_model.pack"), wav, need(RESOURCES / "blendshapes.txt"), out, "-", need(RESOURCES / "rig.txt"),
                    ROOT / "config/speech_model.txt"])
        if done.returncode != 0:
            raise Failure(f"speech_cli exited with {done.returncode}: {done.stderr.strip()[-600:]}")
        got, want = read_pack(out)["model_scores"], np.load(folder / f"{wav.stem}_expected.npy")
        report.equal(f"{wav.stem}: frames", len(got), len(want))
        if got.shape[1] == want.shape[1]:
            report.at_most(f"{wav.stem}: largest difference of an output", float(np.abs(got - want[:, [names.index(n[0].upper() + n[1:]) for n in ours]]).max()), 1e-4)
        else:
            report.true(f"{wav.stem}: outputs {got.shape[1]}, wanted {want.shape[1]}", False)


@check("files", "materials: the phones' compiled ones know every parameter their sources have")
def phone_materials(report: Report):
    # The apps' builds do not compile them (README: matc): a parameter the renderer sets and an old file does not know ends the app.
    import re
    for app, folder in (("iPhone", ROOT / "ios-capture/Resources"), ("Android", ROOT / "android-app/app/src/main/assets")):
        files = sorted(folder.glob("*.filamat"))
        if not files:
            raise Skip(f"no compiled materials in {folder}")
        lacking = []
        for file in files:
            source = (ROOT / "filament_renderer/materials" / f"{file.stem}.mat").read_text().split("fragment {")[0]
            source = re.sub(r"//[^\n]*", "", source)
            data = file.read_bytes()
            lacking += [f"{file.stem}: {name}" for name in re.findall(r"type\s*:\s*[\w\[\]]+\s*,\s*name\s*:\s*(\w+)", source) if name.encode() + b"\0" not in data]
        report.equal(f"{app}: parameters missing from its {len(files)} materials", lacking, [])


@check("files", "speech: no more of the upper teeth shows than a speaker shows, the lower ones stay behind them, and the lips still part")
def speech_teeth(report: Report):
    # config/speech_model.txt, "teeth" and "bares": how many mm of the upper incisors each shape bares, and the limit. Until 23 Dec 2026 the
    # network's own values showed up to 12.8 mm of them, and the lower teeth 5 mm in front of the upper ones ("like a rabbit").
    config = ROOT / "config/speech_model.txt"
    lines = [line.split("#")[0].split() for line in config.read_text().splitlines()]
    rest, start, most = next([float(v) for v in line[1:]] for line in lines if line[:1] == ["teeth"])
    bares = {line[1]: float(line[2]) for line in lines if line[:1] == ["bares"]}
    free = WORK / "speech" / "no_teeth_limit.txt"
    free.parent.mkdir(parents=True, exist_ok=True)
    free.write_text("".join(line + "\n" for line in config.read_text().splitlines() if line.split(" ")[0] not in ("teeth", "bares") and not line.startswith("map jawForward")))
    names = need(RESOURCES / "blendshapes.txt").read_text().split()
    at = names.index
    mm = np.array([bares.get(n, 0.0) for n in names])
    for clip in ("01_Chirp3-HD-Leda", "11_af_heart_3"):
        takes = []
        for settings in (config, free):
            done, out = real_speech(clip, config=settings)
            if done.returncode != 0:
                raise Failure(f"{clip}: speech_cli exited with {done.returncode}: {done.stderr.strip()[-300:]}")
            takes.append(read_pack(out)["avatar_frames"].astype(float))
        ours, before = takes
        shown, free_shown = rest + ours @ mm, rest + before @ mm
        report.at_most(f"{clip}: upper teeth that show, most", float(shown.max()), most + 1.0, " mm")          # + 1: a smile is not taken back
        report.at_least(f"{clip}: without the limit", float(free_shown.max()), most + 1.0, " mm")
        report.at_most(f"{clip}: jawForward, most", float(ours[:, at("jawForward")].max()), 0.36)
        calm = free_shown <= start
        calm &= before[:, at("jawForward")] == 0
        report.at_most(f"{clip}: pictures under the limit ({int(calm.sum())}) change by", float(np.abs(ours - before)[calm].max()) if calm.any() else 0.0, 1e-6)
        report.at_least(f"{clip}: the jaw opens no less than the network opens it: least difference", float((ours - before)[:, at("jawOpen")].min()), -1e-6)


@check("files", "speech: the upper lip comes down over the teeth of an avatar whose resting lip leaves them bare; shut lips and the opening stay")
def speech_covers_teeth(report: Report):
    # avc_controller_set_speech_teeth. Two made-up mouths on the template's measures: one that rests with 3.2 mm of its teeth bare (IMG_1220, where
    # the teeth filled 83 % of the open mouth until 24 Dec 2026), one with 0.4.
    names = need(RESOURCES / "blendshapes.txt").read_text().split()
    upper = {"mouthClose": -0.8, "jawOpen": -0.6, "mouthRollUpper": 1.6, "mouthSmileRight": 1.7, "mouthSmileLeft": 2.1, "mouthUpperUpRight": 3.5, "mouthUpperUpLeft": 4.2,
             "mouthShrugUpper": 5.3, "mouthFunnel": 5.4, "noseSneerLeft": 3.9, "noseSneerRight": 3.2}
    lower = {"mouthClose": 38.1, "jawOpen": -35.0, "mouthFunnel": -8.2, "mouthSmileLeft": 2.1, "mouthSmileRight": 1.7, "mouthPressLeft": 1.0, "mouthRollUpper": -0.1,
             "mouthUpperUpLeft": 0.3, "mouthUpperUpRight": 0.2, "noseSneerLeft": 0.5, "noseSneerRight": 0.4}
    mm = np.array([upper.get(n, 0.0) for n in names])
    parts = mm - np.array([lower.get(n, 0.0) for n in names])
    clip, model = RESOURCES / "01_Chirp3-HD-Leda.wav", need(ROOT / "assets/core/speech_model.pack")
    folder = WORK / "speech"
    folder.mkdir(parents=True, exist_ok=True)

    def spoken(doses: str) -> np.ndarray:
        out = folder / "covered.pack"
        done = run([need(SPEECH_CLI), model, need(clip), RESOURCES / "blendshapes.txt", out, "-", RESOURCES / "rig.txt", ROOT / "config/speech_model.txt", doses])
        if done.returncode != 0:
            raise Failure(f"speech_cli exited with {done.returncode}: {done.stderr.strip()[-300:]}")
        pack = read_pack(out)
        return pack["control_weights"][pack["control_clip_times"] >= 0].astype(float)

    plain = spoken("-")
    for rest in (3.2, 0.4):
        doses = folder / f"doses_{rest}.txt"
        doses.write_text(f"upper {rest}\n" + "".join(f"lips {k} {mm[k]:.4f} {parts[k]:.4f}\n" for k in range(len(names))))
        ours = spoken(str(doses))
        gap, was = ours @ parts, plain @ parts
        seen, seen_was = (np.clip(np.minimum(rest + w @ mm, w @ parts), 0, None) for w in (ours, plain))
        wide = was > 3
        if rest > 1:
            report.at_least(f"resting with {rest} mm bare: before, in the open mouth on the average", float(seen_was[wide].mean()), 3.5, " mm")
        report.at_most(f"resting with {rest} mm bare: upper teeth that show in the open mouth, on the average", float(seen[wide].mean()), 2.5, " mm")
        report.at_most(f"resting with {rest} mm bare: never more than before", float((seen - seen_was).max()), 0.05, " mm")
        report.at_least(f"resting with {rest} mm bare: some still show", float(seen[wide].mean()), 1.0, " mm")
        report.at_most(f"resting with {rest} mm bare: the lips' opening changes by", float(np.abs(gap - was).max()), 0.3, " mm")
        shut = was <= 0
        report.at_most(f"resting with {rest} mm bare: pictures with shut lips ({int(shut.sum())}) change by", float(np.abs(ours - plain)[shut].max()) if shut.any() else 0.0, 1e-6)


@check("files", "real model: C++ against what the iPhone's Core ML path gave for the same clip")
def real_against_coreml(report: Report):
    import compare_speech
    # The iPhone's recording is of the previous model (speech_v1, until 17 Dec 2026); the network code it checks is the same.
    recorded = need(ROOT / "out/device/speech_01.json")
    done, out = real_speech("01_Chirp3-HD-Leda", ROOT / "assets/models/speech_v1/speech_model_v1.pack", ROOT / "config/speech_model_v1.txt")
    if done.returncode != 0:
        raise Failure(f"speech_cli exited with {done.returncode}: {done.stderr.strip()[-600:]}")
    pack, ref = read_pack(out), json.loads(recorded.read_text())
    import contextlib
    import io
    with contextlib.redirect_stdout(io.StringIO()):
        # The Core ML path drops the clip's last incomplete block of sound, so the last frames are left out.
        mean, worst = compare_speech.report("model_scores", pack["model_scores"], np.array(ref["model_scores"], np.float32), 8)
        control = compare_speech.check_controller(pack)
    report.at_most("the network's outputs differ on average by", mean, 3e-4)
    report.at_most("and at most by", worst, 0.01)
    report.at_most("controller with the real take: largest difference from the expected weights", control, 2e-5)


# ------------------------------------------------------------------------------------- [iphone]

def on_phone(udid: str, arguments: list[str], wanted: str, seconds: int = 180) -> list[str]:
    """Launches the app with the arguments, waits for it to exit, returns its lines that contain `wanted`."""
    done = run(["xcrun", "devicectl", "device", "process", "launch", "--console", "--terminate-existing", "--device", udid, BUNDLE, "--", *arguments], timeout=seconds)
    lines = [line.strip() for line in (done.stdout + done.stderr).splitlines() if wanted in line]
    if not lines:
        raise Failure(f"the app printed nothing for {' '.join(arguments)} (is the phone unlocked and the app installed?): {(done.stderr or done.stdout).strip()[-300:]}")
    return lines


def from_phone(udid: str, source: str, target: Path):
    shutil.rmtree(target, ignore_errors=True)
    done = run(["xcrun", "devicectl", "device", "copy", "from", "--device", udid, "--domain-type", "appDataContainer", "--domain-identifier", BUNDLE,
                "--source", source, "--destination", target], timeout=180)
    if done.returncode != 0 or not target.exists():
        raise Failure(f"could not copy {source} from the phone: {(done.stderr or done.stdout).strip()[-300:]}")


@check("iphone", "stream on the phone: pieces give exactly the frames of the whole clip")
def phone_stream(report: Report, udid: str):
    for clip in ("01_Chirp3-HD-Leda", "05_Neural2-G"):
        lines = on_phone(udid, ["-stream", clip], "STREAM")
        found = [re.search(r"(\d+) frames \(whole clip: (\d+)\), largest difference ([0-9.e+-]+).*?([0-9.]+) ms each on average", line) for line in lines]
        found = [m for m in found if m]
        report.at_least(f"{clip}: runs reported:", len(found), 2)
        for m in found[-1:]:
            report.equal(f"{clip}: frames (stream, whole):", (int(m.group(1)), int(m.group(2))), (int(m.group(2)), int(m.group(2))))
            report.equal(f"{clip}: largest difference:", float(m.group(3)), 0.0)
            report.at_most(f"{clip}: a tenth of a second of sound takes", float(m.group(4)), 20, " ms")


@check("iphone", "speech on the phone: the same weights as this Mac for the same clip")
def phone_speech(report: Report, udid: str):
    clip = "01_Chirp3-HD-Leda"
    on_phone(udid, ["-speech", clip], "SPEECH")
    folder = WORK / "iphone_speech"
    from_phone(udid, f"Documents/speech_{clip}.json", folder)
    recorded = next(iter(folder.rglob("*.json")), None) if folder.is_dir() else folder
    if recorded is None:
        raise Failure("the phone's speech file did not arrive")
    phone = json.loads(Path(recorded).read_text())
    done, out = real_speech(clip)
    if done.returncode != 0:
        raise Failure(f"speech_cli exited with {done.returncode}: {done.stderr.strip()[-600:]}")
    mac = read_pack(out)
    frames = np.array(phone["avatar_frames"], np.float32)
    report.equal("frames (phone, Mac):", (len(frames), len(mac["avatar_frames"])), (len(mac["avatar_frames"]), len(mac["avatar_frames"])))
    if frames.shape == mac["avatar_frames"].shape:
        report.at_most("largest difference in the avatar's weights", float(np.abs(frames - mac["avatar_frames"]).max()), 1e-6)


@check("iphone", "video on the phone: the file holds the frames that were drawn, evenly timed, with the clip's sound")
def phone_video(report: Report, udid: str):
    for tool in ("ffmpeg", "ffprobe"):
        if not shutil.which(tool):
            raise Skip(f"{tool} is not installed on this Mac")
    from PIL import Image
    clip = "01_Chirp3-HD-Leda"
    lines = on_phone(udid, ["-export", "latest", clip, "dikey"], "EXPORT", seconds=300)
    if any("EXPORT error" in line for line in lines):
        raise Failure(lines[0])
    told = re.search(r"(\d+)x(\d+): (\d+) frames \(([0-9.]+) s of video\) in ([0-9.]+) s", " ".join(lines))
    name = re.search(r"EXPORT file \S*/(\S+\.mp4)", " ".join(lines))
    if not told or not name:
        raise Failure(f"could not read the app's report: {lines}")
    width, height, frames, length, took = int(told.group(1)), int(told.group(2)), int(told.group(3)), float(told.group(4)), float(told.group(5))
    folder = WORK / "iphone_video"
    from_phone(udid, "Documents/Videolar", folder / "videos")
    from_phone(udid, "tmp/video_check", folder / "drawn")
    video = next(iter((folder / "videos").rglob(name.group(1))), None)
    if video is None:
        raise Failure(f"{name.group(1)} did not arrive from the phone")
    report.note(f"{width}x{height}, {frames} frames ({length:.2f} s) made in {took:.2f} s")

    probe = json.loads(run(["ffprobe", "-v", "error", "-show_streams", "-of", "json", video]).stdout)
    picture = next(s for s in probe["streams"] if s["codec_type"] == "video")
    sound = next((s for s in probe["streams"] if s["codec_type"] == "audio"), None)
    report.equal("picture:", (picture["codec_name"], picture["width"], picture["height"], int(picture["nb_frames"])), ("h264", width, height, frames))
    report.true("sound: an AAC track is there", sound is not None and sound["codec_name"] == "aac")
    stamps = sorted(float(t) for t in run(["ffprobe", "-v", "error", "-select_streams", "v", "-show_entries", "packet=pts_time", "-of", "csv=p=0", video]).stdout.split())
    steps = np.diff(stamps)
    report.at_most("frame times: largest departure from 1/30 s", float(np.abs(steps - 1 / 30).max()), 1e-4, " s")

    drawn = sorted((folder / "drawn").rglob("frame_*.png"), key=lambda p: int(p.stem.split("_")[1]))
    report.at_least("drawn frames kept for comparison:", len(drawn), 3)
    pictures = {}
    for path in drawn:
        n = int(path.stem.split("_")[1])
        out = folder / f"video_{n}.png"
        run(["ffmpeg", "-v", "error", "-y", "-i", video, "-vf",
             f"select=eq(n\\,{n}),scale=in_color_matrix=bt709:in_range=tv:out_range=pc:flags=accurate_rnd+full_chroma_int+bicubic", "-vframes", "1", out])
        pictures[n] = (np.asarray(Image.open(path).convert("RGB"), np.float32), np.asarray(Image.open(out).convert("RGB"), np.float32))
    for n, (was_drawn, in_file) in pictures.items():
        report.at_most(f"frame {n}: differs from what was drawn on average by", float(np.abs(was_drawn - in_file).mean()), 3.0, " of 255")
        report.at_most(f"frame {n}: colour shift", abs(float((in_file - was_drawn).mean())), 1.0, " of 255")
    # The skin is drawn in the skin's colour (on the iPhone 16 it once came out grey: numbers of 16 bits in skin.mat).
    for n, (was_drawn, _) in pictures.items():
        high, wide = was_drawn.shape[:2]
        middle = was_drawn[int(high * .35):int(high * .6), int(wide * .3):int(wide * .7)].reshape(-1, 3)
        report.at_least(f"frame {n}: of the face in the skin's colours, red above blue", float((middle[:, 0] > middle[:, 2] * 1.15).mean()) * 100, 80, " %")
    numbers = sorted(pictures)
    if len(numbers) >= 2:           # a frame in the file must be its own moment's, not another's
        middle = numbers[len(numbers) // 2]
        own = float(np.abs(pictures[middle][0] - pictures[middle][1]).mean())
        other = min(float(np.abs(pictures[n][0] - pictures[middle][1]).mean()) for n in numbers if n != middle)
        report.at_least(f"frame {middle}: closer to its own drawing than to another moment's by a factor of", other / max(own, 1e-6), 3)

    def mono(path: Path) -> np.ndarray:
        raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(path), "-ac", "1", "-ar", "44100", "-f", "f32le", "-"], capture_output=True).stdout
        return np.frombuffer(raw, np.float32)

    in_file, original = mono(video), mono(need(RESOURCES / f"{clip}.wav"))
    part = slice(44100, min(len(in_file), len(original)) - 44100)
    shifts = range(-2000, 2001, 4)
    best = max(shifts, key=lambda k: float(np.dot(in_file[part], original[part.start + k:part.stop + k])))
    report.at_most("sound: shift against the clip", abs(best) / 44.1, 5, " ms")
    report.at_least("sound: likeness to the clip", float(np.corrcoef(in_file[part], original[part.start + best:part.stop + best])[0, 1]), 0.99)


# ---------------------------------------------------------------------------------------- main

def main():
    parser = argparse.ArgumentParser(description="Runs the checks of the shared code; exits with 0 when nothing failed.")
    parser.add_argument("--iphone", metavar="UDID", help="also run the checks that need this iPhone (connected and unlocked, app installed)")
    parser.add_argument("--only", metavar="TEXT", help="only the checks whose name contains this (the build always runs)")
    parser.add_argument("--list", action="store_true", help="list the checks and exit")
    parser.add_argument("--require-files", action="store_true", help="count a check skipped for a missing file as failed")
    args = parser.parse_args()
    if args.list:
        for kind, name, _ in CHECKS:
            print(f"[{kind}] {name}")
        return
    WORK.mkdir(parents=True, exist_ok=True)
    counts = {"passed": 0, "failed": 0, "skipped": 0}
    failed_names = []
    began = time.time()
    for kind, name, function in CHECKS:
        # The build always runs: every other check uses the programs it makes, and must not use stale ones.
        if args.only and args.only.lower() not in name.lower() and function is not build:
            continue
        if kind == "iphone" and not args.iphone:
            continue
        report = Report()
        clock = time.time()
        try:
            function(report, args.iphone) if kind == "iphone" else function(report)
            verdict = "PASS" if all(ok for ok, _ in report.lines) else "FAIL"
        except Skip as reason:
            verdict = "FAIL" if args.require_files else "SKIP"
            report.lines.append((not args.require_files, str(reason)))
        except Failure as problem:
            verdict = "FAIL"
            report.lines.append((False, str(problem)))
        except Exception as problem:  # a check that breaks is a failed check, not a crashed run
            verdict = "FAIL"
            report.lines.append((False, f"{type(problem).__name__}: {problem}"))
        counts[{"PASS": "passed", "FAIL": "failed", "SKIP": "skipped"}[verdict]] += 1
        if verdict == "FAIL":
            failed_names.append(name)
        print(f"{verdict}  [{kind}] {name}  ({time.time() - clock:.1f} s)")
        for ok, line in report.lines:
            print(f"      {'  ' if ok else '✗ '}{line}")
    print(f"\n{counts['passed']} passed, {counts['failed']} failed, {counts['skipped']} skipped in {time.time() - began:.0f} s")
    for name in failed_names:
        print(f"  failed: {name}")
    sys.exit(1 if counts["failed"] else 0)


if __name__ == "__main__":
    main()
