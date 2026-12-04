"""FAPS's two version numbers (version.h).

    python tools\\version.py             shows both
    python tools\\version.py dev         the next dev number, for a new build to test locally (0.6.3 -> 0.6.4)
    python tools\\version.py published   after a release is published: the next release number (1.0.0 -> 1.0.1,
                                         1.0.9 -> 1.1.0, 1.9.9 -> 2.0.0 - every digit stays below 10)
    python tools\\version.py rc OUT [--release]
                                         writes FAPS.asi's version resource (build.cmd does this), so the file's
                                         properties carry the same number and creator as the package
"""

import re
import sys
from pathlib import Path

VERSION_H = Path(__file__).resolve().parent.parent / "version.h"


def read(name: str) -> str:
    return re.search(rf'#define {name} "([^"]+)"', VERSION_H.read_text(encoding="utf-8"))[1]


def write(name: str, value: str) -> None:
    text = VERSION_H.read_text(encoding="utf-8")
    VERSION_H.write_text(re.sub(rf'(#define {name} )"[^"]+"', rf'\g<1>"{value}"', text), encoding="utf-8")


def next_release(version: str) -> str:
    """The release after this one: the last digit up by one, carrying past 9 into the digit before."""
    digits = [int(d) for d in version.split(".")]
    if len(digits) != 3 or any(d < 0 or d > 9 for d in digits):
        raise SystemExit(f"{version} is not a release number of three digits, each 0 to 9.")
    for i in (2, 1, 0):
        if digits[i] < 9:
            digits[i] += 1
            break
        digits[i] = 0
        if i == 0:
            raise SystemExit("Past 9.9.9 - time for a new numbering.")
    return ".".join(map(str, digits))


def next_dev(version: str) -> str:
    major, minor, patch = (int(d) for d in version.split("."))
    return f"{major}.{minor}.{patch + 1}"


CREATOR = "TASx69"


def resource(out: Path, release: bool) -> None:
    """FAPS.asi's VERSIONINFO: the release number for a release build, the dev number (marked pre-release) otherwise."""
    number = read("FAPS_RELEASE_VERSION_TEXT") if release else read("FAPS_DEV_VERSION_TEXT")
    text = number if release else f"{number} dev"
    digits = ",".join([*number.split("."), "0"])
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(f"""// Written by tools\\version.py from version.h; do not edit.
1 VERSIONINFO
FILEVERSION {digits}
PRODUCTVERSION {digits}
FILEFLAGSMASK 0x3fL
FILEFLAGS {"0x0L" if release else "0x2L"}
FILEOS 0x40004L
FILETYPE 0x2L
FILESUBTYPE 0x0L
BEGIN
    BLOCK "StringFileInfo"
    BEGIN
        BLOCK "080904b0"
        BEGIN
            VALUE "CompanyName", "{CREATOR}"
            VALUE "FileDescription", "FAPS - Framework for Animation and Posing Systems"
            VALUE "FileVersion", "{text}"
            VALUE "InternalName", "FAPS"
            VALUE "LegalCopyright", "Copyright (C) 2026 {CREATOR}. Zero-Clause BSD."
            VALUE "OriginalFilename", "FAPS.asi"
            VALUE "ProductName", "FAPS"
            VALUE "ProductVersion", "{text}"
        END
    END
    BLOCK "VarFileInfo"
    BEGIN
        VALUE "Translation", 0x809, 1200
    END
END
""", encoding="utf-8")


def main() -> None:
    dev, release = read("FAPS_DEV_VERSION_TEXT"), read("FAPS_RELEASE_VERSION_TEXT")
    command = sys.argv[1] if len(sys.argv) > 1 else ""
    if command == "rc" and len(sys.argv) > 2:
        resource(Path(sys.argv[2]), "--release" in sys.argv[3:])
        return
    if command == "dev":
        write("FAPS_DEV_VERSION_TEXT", next_dev(dev))
    elif command == "published":
        write("FAPS_RELEASE_VERSION_TEXT", next_release(release))
    elif command:
        raise SystemExit(__doc__)
    print(f"dev {read('FAPS_DEV_VERSION_TEXT')}, release {read('FAPS_RELEASE_VERSION_TEXT')}")


if __name__ == "__main__":
    main()
