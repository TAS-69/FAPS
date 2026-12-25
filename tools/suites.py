"""Runs the offline tests side by side, each in a copy of its own of the tree as it is now. `build.cmd fast` uses it.

    python tools\\suites.py [--jobs 5] [--out FOLDER] [names]      every test build.cmd lists, or the ones named

The tests keep their work in fixed folders (build\\tests, and a few under %TEMP%), so two at once in one tree would take each
other's files away: each gets a tree and a temp folder of its own. The ones that load FAPS.asi get build\\FAPS.asi as it
stands, so build first. A test that passed has its copy deleted; one that failed keeps it, with every test's output in
FOLDER\\logs. A full run has some 5 GB on the disk at a time. Exit code 0 only when every one of them passed.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXAMPLES = ROOT.parent / "FAPS Examples"  # the Hold Hands example's test looks for it beside the tree, and does without
LOADS_ASI = {"host_tests", "sdk_tests", "sdk_pov_tests", "sdk4_tests"}
LEFT_OUT = ("checks are skipped", "not installed here", "no real files are checked", "no game here to read",
            "only what needs none")  # how a test says that it did without something


def listed() -> dict:
    """The tests in build.cmd's own list, with what it hands each: nothing is left out here that it would run."""
    lines = (ROOT / "build.cmd").read_text(encoding="utf-8").splitlines()
    found = [re.match(r"call tests\\run_(\w+)\.cmd(.*?)\|\|", line) for line in lines]
    return {m[1]: m[2].split() for m in found if m}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--jobs", type=int, default=5)
    parser.add_argument("--out")
    parser.add_argument("names", nargs="*")
    given = parser.parse_args()
    tests = listed()
    if not tests:
        raise SystemExit("build.cmd lists no tests.")
    names = given.names or list(tests)
    out = Path(given.out).resolve() if given.out else Path(tempfile.mkdtemp(prefix="faps-suites-"))
    if given.out and out.exists():
        raise SystemExit(f"{out} exists already.")
    base, logs = out / "base" / ROOT.name, out / "logs"
    shutil.copytree(ROOT, base, ignore=shutil.ignore_patterns(".git", "build", "images", "*.orig", "__pycache__"))
    logs.mkdir(parents=True)
    asi = out / "FAPS.asi"  # as it stood when the run began
    if LOADS_ASI & set(names):
        shutil.copy(ROOT / "build" / "FAPS.asi", asi)

    def run(name: str):
        began, place = time.time(), out / name
        tree, temp = place / ROOT.name, place / "tmp"
        shutil.copytree(base, tree)
        temp.mkdir()
        if name == "holdhands_tests" and EXAMPLES.is_dir():
            shutil.copytree(EXAMPLES, place / EXAMPLES.name, ignore=shutil.ignore_patterns("*.mp4", ".git"))
        if name in LOADS_ASI:
            (tree / "build").mkdir()
            shutil.copy(asi, tree / "build")
        command = ["cmd", "/d", "/c", f"tests\\run_{name}.cmd", *tests.get(name, [])]
        with open(logs / f"{name}.log", "w") as log:
            code = subprocess.call(command, cwd=tree, stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                                   env=dict(os.environ, TEMP=str(temp), TMP=str(temp)))
        if code == 0:
            shutil.rmtree(place, ignore_errors=True)
        lines = [f"{'ok    ' if code == 0 else 'FAILED'} {name} {time.time() - began:.0f} s"]
        # What a test left out here (no Skyrim, no game files) is said, not lost with its output.
        with open(logs / f"{name}.log", encoding="utf-8", errors="replace") as log:
            lines += [f"       not checked: {line.strip()}" for line in log if any(words in line for words in LEFT_OUT)]
        print("\n".join(lines), flush=True)
        return name, code

    with ThreadPoolExecutor(given.jobs) as pool:
        results = list(pool.map(run, names))
    failed = [name for name, code in results if code]
    if failed:
        print(f"{len(failed)} of {len(results)} failed: {', '.join(failed)}. Their output is in {logs}")
        return 1
    print(f"All {len(results)} passed")
    if given.out:
        shutil.rmtree(out / "base", ignore_errors=True)
    else:
        shutil.rmtree(out, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
