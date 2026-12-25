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


def path_inside(binary: bytes) -> str:
    """The first path in the ASI that says where it was built or who by, in plain or wide text; empty when there is none."""
    small = binary.lower()  # bytes.lower() leaves everything but A to Z alone, wide text's zeros included
    for told in (str(ROOT) + "\\", ROOT.as_posix() + "/", "\\Users\\", "/Users/"):
        for coding, width in (("utf-8", 1), ("utf-16-le", 2)):
            at = small.find(told.encode(coding).lower())
            if at < 0:
                continue
            text = binary[max(0, at - 2 * width):at + 160 * width].decode(coding, "replace")
            return text.split("\0")[-1 if at < 2 * width else 0].strip() or told
    return ""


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
    folder = path_inside(binary)
    if folder:
        raise SystemExit(f"build\\FAPS.asi carries {folder!r}, a folder of the computer it was built on, and so would every "
                         "download. build.cmd's /d1trimfile keeps them out: is there a source it is not given for?")

    info = {"modinfo": {"title": "FAPS", "version": version, "author": "TASx69",
                        "description": "Framework for Animation and Posing Systems: poses, animations and "
                                       "multi-character scenes for Crimson Desert, with an in-game Studio."}}
    files = {
        f"{FOLDER}/FAPS.asi": asi,
        f"{FOLDER}/FAPS.ini": ROOT / "FAPS.ini",
        f"{FOLDER}/README.md": ROOT / "README.md",
        f"{FOLDER}/CHANGELOG.md": ROOT / "CHANGELOG.md",
        f"{FOLDER}/LICENSE.txt": ROOT / "LICENSE",
        # The same layout as the SDK package, so the examples' "../include/faps.h" finds the header.
        f"{FOLDER}/SDK/README.md": ROOT / "sdk" / "README.md",
        f"{FOLDER}/SDK/include/faps.h": ROOT / "sdk" / "include" / "faps.h",
        f"{FOLDER}/SDK/examples/register_action.c": ROOT / "sdk" / "examples" / "register_action.c",
        f"{FOLDER}/SDK/examples/own_trigger_button.c": ROOT / "sdk" / "examples" / "own_trigger_button.c",
        f"{FOLDER}/SDK/examples/live_hold.c": ROOT / "sdk" / "examples" / "live_hold.c",
        f"{FOLDER}/SDK/examples/follow_camera.c": ROOT / "sdk" / "examples" / "follow_camera.c",
        f"{FOLDER}/SDK/examples/walk_along.c": ROOT / "sdk" / "examples" / "walk_along.c",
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

    write(ROOT / "build" / f"FAPS-{version}.zip", files, {"mod.json": json.dumps(info, indent=2) + "\n"})

    # The SDK on its own, for mod authors: not a mod (no mod.json), so DMM never takes it for one.
    sdk = {
        "FAPS-SDK/README.md": ROOT / "sdk" / "README.md",
        "FAPS-SDK/LICENSE.txt": ROOT / "LICENSE",
        "FAPS-SDK/include/faps.h": ROOT / "sdk" / "include" / "faps.h",
        "FAPS-SDK/examples/register_action.c": ROOT / "sdk" / "examples" / "register_action.c",
        "FAPS-SDK/examples/own_trigger_button.c": ROOT / "sdk" / "examples" / "own_trigger_button.c",
        "FAPS-SDK/examples/live_hold.c": ROOT / "sdk" / "examples" / "live_hold.c",
        "FAPS-SDK/examples/follow_camera.c": ROOT / "sdk" / "examples" / "follow_camera.c",
        "FAPS-SDK/examples/walk_along.c": ROOT / "sdk" / "examples" / "walk_along.c",
    }
    write(ROOT / "build" / f"FAPS-SDK-{version}.zip", sdk, {})


def write(output: Path, files: dict, extra: dict) -> None:
    missing = [str(source) for source in files.values() if not source.is_file()]
    if missing:
        raise SystemExit("Missing from the package: " + ", ".join(missing))
    with ZipFile(output, "w", ZIP_DEFLATED) as archive:
        for name, content in extra.items():
            archive.writestr(name, content)
        for name, source in files.items():
            archive.write(source, name)
    with ZipFile(output) as archive:
        if archive.testzip() is not None or any(archive.read(n) != s.read_bytes() for n, s in files.items()):
            raise SystemExit(f"{output} did not verify.")
    print(f"Wrote {output} ({output.stat().st_size:,} bytes)")


if __name__ == "__main__":
    main()
