"""What a piece of the app's work costs the phone (processor, memory, graphics chip, heat), measured from
outside the app with the platform's own tools. Nothing is added to the apps for this.

iPhone: Xcode's Instruments, from the command line (xctrace). The app is started in a mode of its own and
recorded with the Activity Monitor template (the process's processor time and memory, once a second) plus
the Thermal State instrument; the recording is kept as out/health/<name>.trace (open it in Instruments to
look around) and its tables are read into a summary. The battery's temperature is read meanwhile with
idevicediagnostics, if that is installed.

    .venv/bin/python tools/phone_trace.py iphone <UDID> perf15 --seconds 930 -- -perf capture_YYYYMMDD_HHMMSS 900
    .venv/bin/python tools/phone_trace.py iphone <UDID> make   --seconds 60  -- -process capture_YYYYMMDD_HHMMSS -once
    .venv/bin/python tools/phone_trace.py iphone <UDID> gpu30  --seconds 45 --gpu -- -perf capture_YYYYMMDD_HHMMSS 30
    .venv/bin/python tools/phone_trace.py iphone <UDID> leaks  --seconds 90 --template Leaks -- -perf capture_YYYYMMDD_HHMMSS 60
    .venv/bin/python tools/phone_trace.py summary out/health/perf15.trace

  --display adds the Display instrument (every frame the screen showed: frames a second, frames held too
  long); --gpu adds that and the GPU instrument (how busy the graphics chip is). Both make Instruments write
  a great deal to the Mac's disk while recording (about 12 and 30 MB a second), so keep those runs short;
  the tool does not start a recording the disk has no room for. Options come before the "--".

Android: adb. The app is started and, every few seconds, the system is asked for the process's processor
time (/proc), its memory by kind (dumpsys meminfo), the thermal status and every sensor's temperature
(dumpsys thermalservice) and the battery (dumpsys battery); the frames the screen was given are counted by
SurfaceFlinger (--timestats).

    .venv/bin/python tools/phone_trace.py android <serial> perf15 --until "PERF done" -- --ei perf 900
    .venv/bin/python tools/phone_trace.py android <serial> make --until "PROCESS (done|error)" -- --es process <session>

Everything after "--" goes to the app as it is (TrueDepthCaptureApp.swift and MainActivity.kt list the
modes; no camera is opened unless the mode given opens it). The phone must be unlocked. The run ends when the
app does (iPhone), when a line of the app matches --until (Android), or after --seconds.
The summary is printed and kept in out/health/<name>.json.
"""
from __future__ import annotations

import argparse
import json
import plistlib
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "out/health"
IOS_BUNDLE = "com.emrehan.TrueDepthCapture"
ANDROID_PACKAGE = "com.emrehan.avatarproto"
ADB = shutil.which("adb") or str(Path.home() / "Library/Android/sdk/platform-tools/adb")
MB = 1_048_576
SPARE = 3_000_000_000           # free disk space a recording must leave on the Mac, in bytes
ANDROID_THERMAL = ["none", "light", "moderate", "severe", "critical", "emergency", "shutdown"]


def number(text: str):
    try:
        return float(text)
    except (TypeError, ValueError):
        return text


def stats(values: list[float]) -> dict:
    ordered = sorted(values)
    return {"mean": sum(ordered) / len(ordered), "p95": ordered[int((len(ordered) - 1) * 0.95)], "max": ordered[-1]}


def rise_per_minute(points: list[tuple[float, float]]) -> float | None:
    """How fast a value rises over the second half of the run (a straight line through its samples)."""
    if len(points) < 40:
        return None
    points = points[len(points) // 2:]
    mean_t = sum(t for t, _ in points) / len(points)
    mean_v = sum(v for _, v in points) / len(points)
    spread = sum((t - mean_t) ** 2 for t, _ in points)
    return sum((t - mean_t) * (v - mean_v) for t, v in points) / spread * 60 if spread else None


# ---------------------------------------------------------------- iPhone: Instruments

def trace_contents(trace: Path) -> str:
    return subprocess.run(["xcrun", "xctrace", "export", "--input", str(trace), "--toc"], capture_output=True, text=True).stdout


def trace_detail(trace: Path, track: str, detail: str) -> list[dict]:
    """A result list of one of the older instruments (Leaks, Allocations), as rows of their attributes."""
    xml = subprocess.run(["xcrun", "xctrace", "export", "--input", str(trace), "--xpath",
                          f'/trace-toc/run[@number="1"]/tracks/track[@name="{track}"]/details/detail[@name="{detail}"]'], capture_output=True).stdout
    return [dict(row.attrib) for row in ET.fromstring(xml).iter("row")] if xml.strip() else []


def trace_table(trace: Path, schema: str) -> list[dict]:
    """One table of a recording as rows of {column: value}. Sizes are in bytes, times in nanoseconds."""
    xml = subprocess.run(["xcrun", "xctrace", "export", "--input", str(trace), "--xpath",
                          f'/trace-toc/run[@number="1"]/data/table[@schema="{schema}"]'], capture_output=True).stdout
    if not xml.strip():
        return []
    node = ET.fromstring(xml).find(".//node")
    if node is None:
        return []
    columns = [col.findtext("mnemonic") for col in node.find("schema").findall("col")]
    seen: dict[str, ET.Element] = {}          # a value written once is referred to by its id afterwards
    rows = []
    for row in node.findall("row"):
        cells = []
        for cell in row:
            for element in cell.iter():
                if element.get("id"):
                    seen[element.get("id")] = element
            if cell.tag == "sentinel":
                cells.append(None)
                continue
            element = seen.get(cell.get("ref"), cell) if cell.get("ref") else cell
            text = (element.text or "").strip()
            cells.append(number(text) if text and len(element) == 0 else element.get("fmt"))
        rows.append(dict(zip(columns, cells)))
    return rows


def summarize_trace(trace: Path) -> dict:
    toc = trace_contents(trace)
    have = set(re.findall(r'<table [^>]*schema="([^"]+)"', toc))
    out: dict = {"trace": trace.name}
    process = [r for r in trace_table(trace, "sysmon-process") if isinstance(r.get("memory-physical-footprint"), float)]
    if process:
        out["process"] = process[0]["process"]
        out["seconds"] = process[-1]["time"] / 1e9
        cpu = [r["cpu-percent"] for r in process if isinstance(r.get("cpu-percent"), float)]
        if cpu:
            out["cpu_percent_of_one_core"] = stats(cpu)
        used = [(r["time"] / 1e9, r["memory-physical-footprint"] / MB) for r in process]
        settled = [m for t, m in used if t >= min(10, used[-1][0] / 2)]       # past the app's launch
        out["memory_mb"] = {"settled": settled[0], "end": used[-1][1], "max": max(m for _, m in used),
                            "rise_per_minute": rise_per_minute(used)}
        threads = [r["thread-count"] for r in process if isinstance(r.get("thread-count"), float)]
        if threads:
            out["threads_most"] = max(threads)
        out["per_second"] = [{"t": round(r["time"] / 1e9, 1), "cpu": r.get("cpu-percent"), "mem_mb": round(r["memory-physical-footprint"] / MB, 1)}
                             for r in process]
    system = trace_table(trace, "activity-monitor-system")
    load = [r["cpu-total-load"] for r in system if isinstance(r.get("cpu-total-load"), float)][1:]
    if load:
        out["whole_phone_cpu_percent"] = stats(load)
    thermal = trace_table(trace, "device-thermal-state-intervals") if "device-thermal-state-intervals" in have else []
    if thermal:
        out["thermal"] = [{"from_s": round(r["start"] / 1e9, 1), "state": r["thermal-state"]} for r in thermal]
    shown = trace_table(trace, "displayed-surfaces-per-second") if "displayed-surfaces-per-second" in have else []
    whole = [r["count"] for r in shown if r.get("duration") == 1e9][3:]        # the first seconds are the app's launch
    if whole:
        out["shown_frames_per_second"] = {"mean": sum(whole) / len(whole), "min": min(whole), "seconds": len(whole),
                                          "seconds_under_30": sum(1 for c in whole if c < 30),
                                          "by_minute": [round(sum(whole[i:i + 60]) / len(whole[i:i + 60]), 1) for i in range(0, len(whole), 60)]}
    frames = trace_table(trace, "displayed-surfaces-interval") if "displayed-surfaces-interval" in have else []
    held = [r["duration"] / 1e6 for r in frames if isinstance(r.get("duration"), float) and r["start"] > 3e9]
    if held:
        refresh = sorted(held)[len(held) // 2]
        out["frames_on_screen"] = {"count": len(held), "refresh_ms": refresh, "held_two_refreshes_or_more": sum(1 for d in held if d > refresh * 1.5),
                                   "held_three_or_more": sum(1 for d in held if d > refresh * 2.5), "longest_ms": max(held)}
    if "metal-gpu-state-intervals" in have:
        states = [r for r in trace_table(trace, "metal-gpu-state-intervals") if isinstance(r.get("duration"), float) and r["start"] > 3e9]
        total = sum(r["duration"] for r in states)
        if total:
            out["gpu_busy_percent"] = 100 * sum(r["duration"] for r in states if r["state"] == "Active") / total
    if '<track name="Leaks">' in toc:          # the Leaks template: its two instruments keep their results as "details"
        out["leaks_found"] = len(trace_detail(trace, "Leaks", "Leaks"))
        kinds = trace_detail(trace, "Allocations", "Statistics")
        whole = next((k for k in kinds if k.get("category", "").startswith("All Heap & Anonymous")), None)
        if whole:
            out["allocations"] = {"still_held_mb": int(whole["persistent-bytes"]) / MB, "made_and_freed_mb": int(whole["transient-bytes"]) / MB,
                                  "made_and_freed_count": int(whole["count-transient"]),
                                  "largest_held_mb": {k["category"]: round(int(k["persistent-bytes"]) / MB, 1) for k in kinds[3:11]}}
    return out


def iphone_battery(udid: str) -> dict | None:
    """The battery's temperature (°C), current (mA) and charge, as the phone tells the Mac."""
    tool = shutil.which("idevicediagnostics")
    if not tool:
        return None
    try:
        raw = subprocess.run([tool, "-u", udid, "ioregentry", "AppleSmartBattery"], capture_output=True, timeout=8).stdout
        entry = plistlib.loads(raw).get("IORegistry", {})
        return {"battery_c": entry["Temperature"] / 100.0, "current_ma": entry.get("InstantAmperage"), "level": entry.get("CurrentCapacity"),
                "plugged": bool(entry.get("ExternalConnected"))}
    except Exception:
        return None


def run_iphone(args, extra: list[str]) -> dict:
    trace = OUT / f"{args.name}.trace"
    if trace.exists():
        shutil.rmtree(trace)
    command = ["xcrun", "xctrace", "record", "--template", args.template, "--device", args.device, "--time-limit", f"{int(args.seconds)}s",
               "--output", str(trace), "--no-prompt"]
    for instrument in (["Thermal State"] if args.template == "Activity Monitor" else []) + (["Display"] if args.display or args.gpu else []) \
            + (["GPU"] if args.gpu else []) + args.instrument:
        command += ["--instrument", instrument]
    command += ["--launch", "--", IOS_BUNDLE, *extra]
    # While it records, Instruments writes to a file in the Mac's temporary folder: about 12 MB a second with the
    # Display instrument, about 30 with the GPU one too (measured here; next to nothing with neither). A full disk
    # stops everything else on the Mac as well, so a recording that would not fit is not started, and one that
    # runs the disk low is stopped.
    temporary = Path(tempfile.gettempdir())
    need = args.seconds * MB * (30 if args.gpu else 12 if args.display else 1)
    free = shutil.disk_usage(temporary).free
    if free - need < SPARE:
        raise SystemExit(f"not started: the recording may take {need / 1e9:.1f} GB and the disk has {free / 1e9:.1f} GB free "
                         f"(at least {SPARE / 1e9:.0f} GB are left alone). A shorter --seconds, or without --display/--gpu.")
    readings: list[dict] = []
    stop = threading.Event()
    began = time.time()

    def poll() -> None:
        while not stop.is_set():
            reading = iphone_battery(args.device)
            if reading:
                readings.append({"at": round(time.time() - began, 1), **reading})
            stop.wait(args.every)

    threading.Thread(target=poll, daemon=True).start()
    recording = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    cut_short = False
    working = 0                                           # the largest Instruments' working file got, in bytes
    while recording.poll() is None:
        working = max([working] + [f.stat().st_size for f in temporary.glob("instruments*.ktrace") if f.stat().st_mtime >= began])
        if not cut_short and shutil.disk_usage(temporary).free < SPARE:
            cut_short = True
            recording.send_signal(signal.SIGINT)         # as Ctrl-C: it stops and saves what it has
        time.sleep(1)
    said = recording.stdout.read() if recording.stdout else ""
    stop.set()
    for left in temporary.glob("instruments*.ktrace"):  # xctrace leaves its working file behind, saved or not
        if left.stat().st_mtime >= began:
            left.unlink()
    if not trace.exists():
        print(said)
        raise SystemExit("the recording was not made")
    summary = summarize_trace(trace)
    summary["recording_working_file_mb"] = round(working / MB)
    if cut_short:
        summary["cut_short"] = "the disk ran low; the recording was stopped early"
    if readings:
        during = [r for r in readings if r["at"] <= summary.get("seconds", 1e9) + 15] or readings
        summary["battery_c"] = {"start": during[0]["battery_c"], "end": during[-1]["battery_c"], "max": max(r["battery_c"] for r in during)}
        summary["battery_plugged"] = during[0]["plugged"]
        summary["battery_readings"] = during
    return summary


# ---------------------------------------------------------------- Android: adb

def adb(serial: str, *command: str, timeout: float = 20) -> str:
    try:
        return subprocess.run([ADB, "-s", serial, *command], capture_output=True, text=True, timeout=timeout, errors="replace").stdout
    except subprocess.TimeoutExpired:
        return ""


def android_memory(serial: str) -> dict | None:
    text = adb(serial, "shell", "dumpsys", "meminfo", ANDROID_PACKAGE)
    found = {}
    for label, key in (("Java Heap", "java"), ("Native Heap", "native"), ("Code", "code"), ("Stack", "stack"), ("Graphics", "graphics"),
                       ("Private Other", "other"), ("System", "system"), ("TOTAL PSS", "total")):
        match = re.search(rf"{label}:\s+(\d+)", text)
        if match:
            found[key] = int(match.group(1)) / 1024
    return found if "total" in found else None


def android_state(serial: str, pid: str) -> dict:
    text = adb(serial, "shell", f"cat /proc/{pid}/stat; echo; echo =====; cat /proc/uptime; echo =====; dumpsys battery; echo =====; dumpsys thermalservice")
    stat, uptime, battery, thermal = (text.split("=====") + ["", "", "", ""])[:4]
    out: dict = {}
    fields = stat.rsplit(")", 1)[-1].split()
    if len(fields) > 20:
        out["cpu_seconds"] = (int(fields[11]) + int(fields[12])) / 100.0          # utime + stime, in hundredths of a second
        out["threads"] = int(fields[17])
    if uptime.split():
        out["uptime"] = float(uptime.split()[0])
    match = re.search(r"temperature: (\d+)", battery)
    if match:
        out["battery_c"] = int(match.group(1)) / 10
    match = re.search(r"level: (\d+)", battery)
    if match:
        out["level"] = int(match.group(1))
    match = re.search(r"Thermal Status: (\d+)", thermal)
    if match:
        out["thermal"] = ANDROID_THERMAL[min(int(match.group(1)), len(ANDROID_THERMAL) - 1)]
    at = thermal.find("Current temperatures from HAL")
    sensors = {}
    for line in thermal[at:].splitlines()[1:] if at >= 0 else []:
        match = re.search(r"mValue=([-\d.]+).*?mName=([^,}]+)", line)
        if not match:
            break
        sensors[match.group(2).strip()] = float(match.group(1))
    if sensors:
        out["sensors_c"] = sensors
    return out


def run_android(args, extra: list[str]) -> dict:
    serial = args.device
    adb(serial, "shell", "am", "force-stop", ANDROID_PACKAGE)
    adb(serial, "logcat", "-c")
    adb(serial, "shell", "dumpsys", "SurfaceFlinger", "--timestats", "-clear", "-enable")
    started = adb(serial, "shell", "am", "start", "-n", f"{ANDROID_PACKAGE}/.MainActivity", *extra)
    if "Error" in started:
        raise SystemExit(started)
    pid = ""
    for _ in range(50):
        pid = adb(serial, "shell", "pidof", ANDROID_PACKAGE).strip()
        if pid:
            break
        time.sleep(0.1)
    if not pid:
        raise SystemExit("the app did not start")
    began = time.time()
    lines: list[str] = []
    finished = threading.Event()
    until = re.compile(args.until) if args.until else None
    logcat = subprocess.Popen([ADB, "-s", serial, "logcat", "-s", "AvatarProto:I", "-v", "raw"], stdout=subprocess.PIPE, text=True, errors="replace")

    def read() -> None:
        for line in logcat.stdout:
            line = line.rstrip("\n")
            if re.match(r"(PERF|PROCESS|VIDEO|STREAM|SPEECH|LIVE|TRACK)\b", line):
                lines.append(line)
                print(f"{time.time() - began:7.1f}  {line}", flush=True)
            if until and until.search(line):
                finished.set()

    threading.Thread(target=read, daemon=True).start()
    samples: list[dict] = []
    memory: list[dict] = []
    last_memory = 0.0
    while not finished.is_set() and time.time() - began < args.seconds:
        state = android_state(serial, pid)
        if "cpu_seconds" not in state:                      # the process is gone
            break
        state["t"] = round(time.time() - began, 1)
        samples.append(state)
        if time.time() - last_memory >= args.memory_every:
            last_memory = time.time()
            parts = android_memory(serial)
            if parts:
                memory.append({"t": round(time.time() - began, 1), **parts})
        finished.wait(args.every)
    frames = adb(serial, "shell", "dumpsys", "SurfaceFlinger", "--timestats", "-dump")
    adb(serial, "shell", "dumpsys", "SurfaceFlinger", "--timestats", "-disable")
    logcat.terminate()
    if not args.keep_open:
        adb(serial, "shell", "am", "force-stop", ANDROID_PACKAGE)

    out: dict = {"seconds": samples[-1]["t"] if samples else 0}
    cpu = [(b["cpu_seconds"] - a["cpu_seconds"]) / (b["uptime"] - a["uptime"]) * 100 for a, b in zip(samples, samples[1:])
           if b.get("uptime", 0) > a.get("uptime", 0)]
    if cpu:
        out["cpu_percent_of_one_core"] = stats(cpu)
    if memory:
        totals = [(m["t"], m["total"]) for m in memory]
        settled = [v for t, v in totals if t >= min(15, totals[-1][0] / 2)]       # past the app's launch
        out["memory_mb"] = {"settled": settled[0], "end": totals[-1][1], "max": max(v for _, v in totals), "rise_per_minute": rise_per_minute(totals)}
        out["memory_by_kind_mb_at_most"] = {key: max(m.get(key, 0) for m in memory) for key in memory[-1] if key not in ("t", "total")}
    states = [s["thermal"] for s in samples if "thermal" in s]
    if states:
        changes, last = [], None
        for s in samples:
            if s.get("thermal") != last:
                last = s.get("thermal")
                changes.append({"from_s": s["t"], "state": last})
        out["thermal"] = changes
    battery = [s["battery_c"] for s in samples if "battery_c" in s]
    if battery:
        out["battery_c"] = {"start": battery[0], "end": battery[-1], "max": max(battery)}
    sensors: dict = {}
    for s in samples:
        for sensor, value in s.get("sensors_c", {}).items():
            sensors.setdefault(sensor, []).append(value)
    if sensors:
        out["sensors_c"] = {sensor: {"start": v[0], "end": v[-1], "max": max(v)} for sensor, v in sensors.items() if max(v) > 0}
    layers = []
    for block in frames.split("layerName = ")[1:]:
        if ANDROID_PACKAGE not in block.splitlines()[0]:
            continue
        total = re.search(r"totalFrames = (\d+)", block)
        fps = re.search(r"averageFPS = ([\d.]+)", block)
        dropped = re.search(r"droppedFrames = (\d+)", block)
        if total and int(total.group(1)) > 0:
            layers.append({"layer": block.splitlines()[0].strip(), "frames": int(total.group(1)), "average_fps": float(fps.group(1)) if fps else None,
                           "dropped": int(dropped.group(1)) if dropped else None})
    if layers:
        out["screen_layers"] = sorted(layers, key=lambda l: -l["frames"])[:3]
    out["app_lines"] = [line for line in lines if "RESULT" in line or re.search(r"(toplam|total| s of video)", line)]
    out["samples"] = samples
    out["memory_samples"] = memory
    return out


# ---------------------------------------------------------------- both

def show(name: str, s: dict) -> None:
    def f(value, digits=0):
        return "-" if not isinstance(value, (int, float)) else f"{value:.{digits}f}"
    print(f"\nSUMMARY {name}: {f(s.get('seconds'))} s")
    if "cpu_percent_of_one_core" in s:
        c = s["cpu_percent_of_one_core"]
        print(f"  processor (the app): mean {f(c['mean'])} % of one core, 95th percentile {f(c['p95'])} %, most {f(c['max'])} %")
    if "whole_phone_cpu_percent" in s:
        c = s["whole_phone_cpu_percent"]
        print(f"  processor (whole phone): mean {f(c['mean'])} %, most {f(c['max'])} % (100 % = one core)")
    if "memory_mb" in s:
        m = s["memory_mb"]
        first = m.get("settled", m.get("start"))
        rise = "" if m.get("rise_per_minute") is None else f"; rising {m['rise_per_minute']:+.2f} MB a minute over the second half"
        print(f"  memory: {f(first)} -> {f(m['end'])} MB, most {f(m['max'])}{rise}")
    if "memory_by_kind_mb_at_most" in s:
        print("  memory by kind, at most (MB): " + ", ".join(f"{k} {f(v)}" for k, v in s["memory_by_kind_mb_at_most"].items()))
    if "thermal" in s:
        print("  thermal state: " + ", ".join(f"{t['state']} from {f(t['from_s'])} s" for t in s["thermal"]))
    if "battery_c" in s:
        b = s["battery_c"]
        print(f"  battery: {f(b['start'], 1)} -> {f(b['end'], 1)} °C, most {f(b['max'], 1)}")
    for sensor, v in s.get("sensors_c", {}).items():
        print(f"  sensor {sensor}: {f(v['start'], 1)} -> {f(v['end'], 1)} °C, most {f(v['max'], 1)}")
    if "shown_frames_per_second" in s:
        d = s["shown_frames_per_second"]
        print(f"  frames shown a second: mean {f(d['mean'], 1)}, lowest second {f(d['min'])}, under 30: {d['seconds_under_30']} of {d['seconds']} s; by minute {d['by_minute']}")
    if "frames_on_screen" in s:
        d = s["frames_on_screen"]
        print(f"  frames on screen: {d['count']}; held for two refreshes or more: {d['held_two_refreshes_or_more']}, three or more: {d['held_three_or_more']}, longest {f(d['longest_ms'])} ms")
    if "gpu_busy_percent" in s:
        print(f"  graphics chip busy: {f(s['gpu_busy_percent'])} % of the time")
    if "leaks_found" in s:
        print(f"  leaks found: {s['leaks_found']}")
    if "allocations" in s:
        a = s["allocations"]
        print(f"  allocations: {f(a['still_held_mb'])} MB still held at the end; {f(a['made_and_freed_mb'])} MB made and freed again in {a['made_and_freed_count']} pieces")
    for layer in s.get("screen_layers", []):
        print(f"  screen layer {layer['layer'][:60]}: {layer['frames']} frames, {f(layer['average_fps'], 1)} a second, dropped {layer['dropped']}")
    for line in s.get("app_lines", []):
        print("  app: " + line)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("platform", choices=["iphone", "android", "summary"])
    parser.add_argument("device", help="the iPhone's UDID, the Android phone's adb serial, or (summary) a .trace")
    parser.add_argument("name", nargs="?", help="names the run: out/health/<name>.json")
    parser.add_argument("--seconds", type=float, default=120, help="end the run after this long at the latest")
    parser.add_argument("--until", help="Android: end the run when a line of the app matches this")
    parser.add_argument("--every", type=float, default=3, help="seconds between two readings made from here")
    parser.add_argument("--memory-every", type=float, default=10, help="Android: seconds between two readings of the memory by kind (each takes the phone about a second)")
    parser.add_argument("--template", default="Activity Monitor", help="iPhone: the Instruments template")
    parser.add_argument("--instrument", action="append", default=[], help="iPhone: one more instrument (may be given more than once)")
    parser.add_argument("--display", action="store_true", help="iPhone: add the Display instrument: every frame the screen showed (about 12 MB a second)")
    parser.add_argument("--gpu", action="store_true", help="iPhone: add the Display and GPU instruments: how busy the graphics chip is (about 30 MB a second)")
    parser.add_argument("--keep-open", action="store_true", help="Android: leave the app open at the end")
    # Everything after the first "--" is the app's; argparse sees only what comes before it.
    given = sys.argv[1:]
    cut = given.index("--") if "--" in given else len(given)
    args = parser.parse_args(given[:cut])
    extra = given[cut + 1:]
    OUT.mkdir(parents=True, exist_ok=True)
    if args.platform == "summary":
        trace = Path(args.device)
        name, summary = trace.stem, summarize_trace(trace)
    else:
        if not args.name:
            parser.error("a name for the run is needed")
        name = args.name
        summary = run_iphone(args, extra) if args.platform == "iphone" else run_android(args, extra)
        summary["started_with"] = extra
    show(name, summary)
    (OUT / f"{name}.json").write_text(json.dumps(summary, indent=1, ensure_ascii=False))
    print(f"  kept in out/health/{name}.json")
    return 0


if __name__ == "__main__":
    sys.exit(main())
