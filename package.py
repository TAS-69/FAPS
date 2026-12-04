"""Writes the DMM package for FAPS.

    python package.py            the dev package, FAPS-<dev>-dev.zip
    python package.py --release  the release package, FAPS-<release>.zip

The numbers come from version.h (see tools\\version.py). The ASI must have been built the same way - build.cmd and
build.cmd release do both steps together - and the script checks the number inside it before writing anything.
"""

import json
import re
import sys
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parent
FOLDER = "FAPS"


def version_text(name: str) -> str:
    return re.search(rf'#define {name} "([^"]+)"', (ROOT / "version.h").read_text(encoding="utf-8"))[1]


def main() -> None:
    release = "--release" in sys.argv[1:]
    if any(a != "--release" for a in sys.argv[1:]):
        raise SystemExit(__doc__)
    dev, published = version_text("FAPS_DEV_VERSION_TEXT"), version_text("FAPS_RELEASE_VERSION_TEXT")
    version = published if release else f"{dev}-dev"
    carried = published if release else f"{dev} dev"

    asi = ROOT / "build" / "FAPS.asi"
    binary = asi.read_bytes()
    if b"\0" + carried.encode() + b"\0" not in binary or (release and f"{dev} dev".encode() in binary):
        kind = "build.cmd release" if release else "build.cmd"
        raise SystemExit(f"build\\FAPS.asi does not carry {carried}. Build it with {kind} first.")

    info = {"modinfo": {"title": "FAPS", "version": version, "author": "TASx69",
                        "description": "Framework for Animation and Posing Systems: poses, animations and "
                                       "multi-character scenes for Crimson Desert, with an in-game Studio."}}
    files = {
        f"{FOLDER}/FAPS.asi": asi,
        f"{FOLDER}/FAPS.ini": ROOT / "FAPS.ini",
        f"{FOLDER}/README.md": ROOT / "README.md",
        f"{FOLDER}/CHANGELOG.md": ROOT / "CHANGELOG.md",
        f"{FOLDER}/LICENSE.txt": ROOT / "LICENSE",
        f"{FOLDER}/SDK/faps.h": ROOT / "sdk" / "include" / "faps.h",
        f"{FOLDER}/SDK/register_action.c": ROOT / "sdk" / "examples" / "register_action.c",
        f"{FOLDER}/SDK/own_trigger_button.c": ROOT / "sdk" / "examples" / "own_trigger_button.c",
        f"{FOLDER}/SDK/live_hold.c": ROOT / "sdk" / "examples" / "live_hold.c",
        f"{FOLDER}/NOTICE-Game-Layout.txt": ROOT / "NOTICE-Game-Layout.txt",
        f"{FOLDER}/NOTICE-World-Builder.txt": ROOT / "NOTICE-World-Builder.txt",
        f"{FOLDER}/NOTICE-MinHook.txt": ROOT / "vendor" / "minhook" / "LICENSE.txt",
        f"{FOLDER}/NOTICE-ufbx.txt": ROOT / "vendor" / "ufbx" / "LICENSE",
        f"{FOLDER}/NOTICE-cgltf.txt": ROOT / "vendor" / "cgltf" / "LICENSE",
    }
    for notice in sorted((ROOT / "overlay" / "licenses").iterdir()):
        files[f"{FOLDER}/NOTICE-{notice.name}"] = notice
    missing = [str(source) for source in files.values() if not source.is_file()]
    if missing:
        raise SystemExit("Missing from the package: " + ", ".join(missing))

    output = ROOT / "build" / f"FAPS-{version}.zip"
    with ZipFile(output, "w", ZIP_DEFLATED) as archive:
        archive.writestr("mod.json", json.dumps(info, indent=2) + "\n")
        for name, source in files.items():
            archive.write(source, name)
    with ZipFile(output) as archive:
        if archive.testzip() is not None or any(archive.read(n) != s.read_bytes() for n, s in files.items()):
            raise SystemExit(f"{output} did not verify.")
    print(f"Wrote {output} ({output.stat().st_size:,} bytes)")


if __name__ == "__main__":
    main()
