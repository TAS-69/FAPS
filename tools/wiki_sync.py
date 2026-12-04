"""Copies the wiki's source (docs\\wiki) into a clone of the GitHub wiki, with the pictures it shows.

    git clone https://github.com/TAS-69/FAPS.wiki.git <folder>
    python tools\\wiki_sync.py <folder>
    (then commit and push in <folder>)

Pages go to the clone's top level and pictures to its images folder, where the pages' `images/...` links find them.
Pages in the clone that docs\\wiki no longer has are left alone; delete them there by hand.
"""

import re
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "docs" / "wiki"
PICTURES = {"banner.jpg": ROOT / "docs" / "assets" / "banner.jpg"}
PICTURES.update({p.name: p for p in (ROOT / "docs" / "showcase").glob("*.jpg")})


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    clone = Path(sys.argv[1])
    if not (clone / ".git").is_dir():
        raise SystemExit(f"{clone} is not a git clone of the wiki.")
    pages = sorted(SOURCE.glob("*.md"))
    names = {p.stem for p in pages}
    wanted = set()
    for page in pages:
        text = page.read_text(encoding="utf-8")
        for target in re.findall(r"\]\(([^)\s]+)\)", text):
            if target.startswith("images/"):
                wanted.add(target[len("images/"):])
            elif not target.startswith(("http", "#")) and target.split("#")[0] not in names:
                raise SystemExit(f"{page.name} links to a page that does not exist: {target}")
        shutil.copyfile(page, clone / page.name)
    (clone / "images").mkdir(exist_ok=True)
    for name in sorted(wanted):
        if name not in PICTURES:
            raise SystemExit(f"No picture {name} for the wiki.")
        shutil.copyfile(PICTURES[name], clone / "images" / name)
    print(f"{len(pages)} pages and {len(wanted)} pictures copied to {clone}")


if __name__ == "__main__":
    main()
