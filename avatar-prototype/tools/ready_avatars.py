"""The avatars that come with the iPhone app: a phone's own list, as it is arranged there, taken into the app's bundle.

    .venv/bin/python tools/ready_avatars.py <the phone's UDID>

Reads the avatars, their names and their order from the app on that phone and writes ios-capture/ReadyAvatars/: list.json (the order) and
for each avatar <id>/info.json (its name) and <id>/avatar/ (what is drawn). Nothing else of the person goes along: no video, no
photographs, no paths. The app lays them into its own folder once (AvatarLibrary.swift, bringReady); there they are avatars like any others.
Build again afterwards.

These are real people's faces: the folder is not in the repository, and whoever is in it should have agreed to being handed on.
"""
from __future__ import annotations

import json
import plistlib
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT, BUNDLE = ROOT / "ios-capture/ReadyAvatars", "com.emrehan.TrueDepthCapture"


def plain_job(text: str) -> str:
    """The avatar's drawing job without the folders of the machine it was made on (the app puts its own in: AvatarScene.jobText)."""
    lines = []
    for line in text.splitlines():
        f = line.split()
        if f[:1] in (["dir"], ["static"]):
            f = [f[0], "."]
        elif f[:1] == ["part"] and len(f) > 9 and f[9] != "-":
            f[9] = Path(f[9]).name
        lines.append(" ".join(f))
    return "\n".join(lines) + "\n"


def used(job: str) -> set[str]:
    """The files the job names."""
    names = {"avatar.job", "positions.f32", "normals.f32", "thumb.png"}
    for line in job.splitlines():
        f = line.split()
        if f[:1] == ["part"] and f[9] != "-":
            names.add(f[9])
        elif f[:1] in (["scan"], ["hair"]):
            names |= {f[1], f[4]}
        elif f[:1] == ["iris"]:
            names.add(f[1])
    return names


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    phone = ["--device", sys.argv[1], "--domain-type", "appDataContainer", "--domain-identifier", BUNDLE]

    def fetch(source: str, to: Path) -> bool:
        to.parent.mkdir(parents=True, exist_ok=True)
        return subprocess.run(["xcrun", "devicectl", "device", "copy", "from", *phone, "--source", source, "--destination", str(to)], capture_output=True).returncode == 0

    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        listing = subprocess.run(["xcrun", "devicectl", "device", "info", "files", *phone], capture_output=True, text=True)
        if listing.returncode != 0:
            raise SystemExit("the phone does not answer: " + listing.stderr.strip()[-300:])
        there = {}                                               # the avatars' files, by avatar
        for line in listing.stdout.splitlines():
            part = (line.split() or [""])[0].split("/")
            if len(part) == 4 and part[0] == "Documents" and part[2] == "avatar" and part[1].startswith(("capture_", "mac_")):
                there.setdefault(part[1], set()).add(part[3])
        ids = [i for i, files in there.items() if "avatar.job" in files]
        fetch(f"Library/Preferences/{BUNDLE}.plist", folder / "prefs.plist")
        kept = plistlib.loads((folder / "prefs.plist").read_bytes()) if (folder / "prefs.plist").exists() else {}
        order = kept.get("avatarOrder", [])
        # As the app lists them: what was never put in order first, newest first; then the person's order.
        ids = sorted((i for i in ids if i not in order), key=lambda i: i.split("_", 1)[1], reverse=True) + [i for i in order if i in ids]

        def take(one: str) -> str:
            work = folder / one
            if not fetch(f"Documents/{one}/avatar/avatar.job", work / "avatar/avatar.job"):
                raise RuntimeError(f"{one}: the avatar's job could not be read")
            fetch(f"Documents/{one}/info.json", work / "whole.json")
            said = json.loads((work / "whole.json").read_text()) if (work / "whole.json").exists() else {}
            job = plain_job((work / "avatar/avatar.job").read_text())
            (work / "avatar/avatar.job").write_text(job)
            for name in sorted(used(job) - {"avatar.job"}):
                if name not in there[one] and name == "thumb.png":
                    continue
                if not fetch(f"Documents/{one}/avatar/{name}", work / "avatar" / name):
                    raise RuntimeError(f"{one}: {name} could not be read")
            (work / "whole.json").unlink(missing_ok=True)
            info = {k: said[k] for k in ("name", "created") if said.get(k)}
            (work / "info.json").write_text(json.dumps(info | {"ready": True}, ensure_ascii=False, indent=1))
            return info.get("name", one)

        with ThreadPoolExecutor(4) as beside:
            names = list(beside.map(take, ids))
        for old in OUT.glob("*"):                                # all of it is this tool's own
            if old.name != ".gitkeep":
                shutil.rmtree(old) if old.is_dir() else old.unlink()
        OUT.mkdir(exist_ok=True)
        for one in ids:
            shutil.move(folder / one, OUT / one)
        (OUT / "list.json").write_text(json.dumps(ids, indent=1))
    size = sum(f.stat().st_size for f in OUT.rglob("*") if f.is_file())
    print("\n".join(f"{at + 1:2d}. {name}  ({one})" for at, (one, name) in enumerate(zip(ids, names))))
    print(f"{len(ids)} avatars, {size / 1e6:.0f} MB, in {OUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
