"""Sorts the game's people into children and grown people, by what its own files give them, and checks F.A.P.S's lists.

    tools\\people\\run.cmd "<Crimson Desert folder>"          check core\\children.h and the lists of the grown and of things against the game
    tools\\people\\run.cmd "<Crimson Desert folder>" write    and write core\\grown.inc, grown_builds.inc and things.inc anew

F.A.P.S reads the same files itself at every start (core/census.h), so an update of the game needs no run of this. Run it when
a new version is made anyway, so that its lists - what that reading is held against, and what is gone by if it ever fails -
are of today's game. Whoever it says is missing from children.h goes in there by hand, and is looked at.
"""
import collections
import pathlib
import re
import struct
import sys

HERE = pathlib.Path(__file__).resolve().parent
CORE = HERE.parent.parent / "core"
M = 0xFFFFFFFF


def looked_up(data, init):
    """The game's hash of a look's name (Bob Jenkins' hashlittle)."""
    def rot(x, k):
        return ((x << k) | (x >> (32 - k))) & M
    left, i = len(data), 0
    a = b = c = (0xDEADBEEF + left + init) & M
    while left > 12:
        x, y, z = struct.unpack_from("<III", data, i)
        a, b, c = (a + x) & M, (b + y) & M, (c + z) & M
        a = (a - c) & M; a ^= rot(c, 4); c = (c + b) & M
        b = (b - a) & M; b ^= rot(a, 6); a = (a + c) & M
        c = (c - b) & M; c ^= rot(b, 8); b = (b + a) & M
        a = (a - c) & M; a ^= rot(c, 16); c = (c + b) & M
        b = (b - a) & M; b ^= rot(a, 19); a = (a + c) & M
        c = (c - b) & M; c ^= rot(b, 4); b = (b + a) & M
        i += 12; left -= 12
    if not left:
        return c
    x, y, z = struct.unpack("<III", data[i:i + left] + b"\0" * (12 - left))
    a, b, c = (a + x) & M, (b + y) & M, (c + z) & M
    for p, q, k in (("c", "b", 14), ("a", "c", 11), ("b", "a", 25), ("c", "b", 16), ("a", "c", 4), ("b", "a", 14), ("c", "b", 24)):
        v = {"a": a, "b": b, "c": c}
        v[p] ^= v[q]
        v[p] = (v[p] - rot(v[q], k)) & M
        a, b, c = v["a"], v["b"], v["c"]
    return c


def fnv(text):
    """As core/children.h has it: FNV-1a of the id in small letters."""
    h = 0x811C9DC5
    for byte in text.lower().encode():
        h = ((h ^ byte) * 0x01000193) & M
    return h


def tables(folder):
    """Each character table (the game's, each DLC's): ids, tags and looks by key."""
    for path in sorted(folder.glob("*.characterinfo.*staticinfoheader")):
        pair = lambda name: (folder / name).read_bytes()
        other = path.name.replace(".characterinfo.", ".characterappearanceindexinfo.")
        ids, tags, looks = {}, {}, collections.defaultdict(list)
        head, body = pair(path.name), pair(path.name.replace("infoheader", "infobody"))
        at = 2
        for _ in range(struct.unpack_from("<H", head)[0]):
            key, length = struct.unpack_from("<II", head, at)
            at += 8
            ids[key] = head[at:at + length].decode("utf-8", "replace")
            at += length
            start, size = struct.unpack_from("<II", head, at)
            at += 8
            tags[key] = {m.decode() for m in re.findall(rb"_(Child|Adult|OldMan)_", body[start:start + size])}
        head, body = pair(other), pair(other.replace("infoheader", "infobody"))
        at = 4
        for _ in range(struct.unpack_from("<I", head)[0]):
            key, _, _, start, size = struct.unpack_from("<IiIII", head, at)
            at += 20
            if size >= 29:
                looks[key].append(struct.unpack_from("<If", body, start + 17))
        yield path.name.split(".characterinfo.")[0], ids, tags, looks


def read(folder):
    """Everybody by id, whichever table has them: their tags and looks (hash, size); and each look's text by its hash."""
    tags, looks = collections.defaultdict(set), collections.defaultdict(set)
    for name, ids, table_tags, table_looks in tables(folder):
        print(name, "table:", len(ids), "characters,", len([i for i in ids.values() if i not in tags]), "of them new")
        for key, person in ids.items():
            tags[person] |= table_tags[key]
            looks[person] |= {(look, round(size, 3)) for look, size in table_looks[key]}
    texts = {}
    data, at = (folder / "looks.txt").read_bytes(), 0
    while at < len(data):
        line = data.index(b"\n", at)
        path, size = data[at:line].decode().split("\t")
        at = line + 1 + int(size)
        texts[path] = data[line + 1:at].decode("utf-8", "replace").lower()
    named = {looked_up(path.encode(), 0xC5EDE): text for path, text in texts.items()}
    return tags, looks, named


def quoted(source, name):
    start = source.index(name + "[]{")
    return re.findall(r'"([^"]+)"', source[start:source.index("};", start)])


# The numbers the game's grown bodies and faces go by, after the first: phm_00_nude_>20<_0001. A child's is 40. Any other is
# new, and somebody has to look at who wears it before they are called grown.
GROWN = {"nude": {"00", "01", "10", "15", "20", "25"}, "head": {"00", "10", "20"}}

# Which skeleton each race's body is drawn on. The game has four for people (character/model/1_pc): a man's, a woman's, a
# giant's, and ppdm's, which F.A.P.S casts nobody with unseen. Goblins and orcs wear the man's and the woman's own underwear.
BUILDS = {"phm": "m", "pdm": "m", "pgm": "m", "pom": "m", "phw": "w", "pdw": "w", "pgw": "w", "pow": "w", "ptm": "t"}

# Creatures that are people enough to be cast: a harpy is a grown woman with wings (all five the game has are tagged Adult and
# drawn full size), on a skeleton of her own that has every joint of a person's. F.A.P.S reads that one too.
HARPY = re.compile(r'<prefab name="cd_m0047_00_karanda_')
# The other families of bodies belong to nobody: animals and what they are ridden as, machines, ships, wagons, plants, drones,
# objects (m0002 and on, r0002 and on, t...). m0001 is whatever goes on two feet, trolls and knights and marionettes among them,
# and the bears, which are bears.
# (The game has a second harpy's body, a siren's, on another skeleton: she is looked at when she is drawn.)
THING = re.compile(r"(?:cd_)?(?:m(?!0001|0003_00_siren)\d{4}|r\d{4}|t\d{4}|m0001_00_bear)_")
NOT_PEOPLE = ("Animal_", "Monster_", "Vehicle_", "Horse", "Gimmick", "Riding_")  # as notPersonsId in children.h


def main():
    folder, write = pathlib.Path(sys.argv[1]), "write" in sys.argv[2:]
    tags, looks, texts = read(folder)
    source = (CORE / "children.h").read_text(encoding="utf-8")
    young, listed = set(quoted(source, "young")), {n.lower() for n in quoted(source, "childrenByName")}

    def by_word(name):
        for run in re.findall("[A-Za-z]+", name):
            if run.lower() in young or any(w.lower() in young for w in re.findall(r"[A-Z]+(?=[A-Z][a-z])|[A-Z]?[a-z]+|[A-Z]+", run)):
                return True
        return False

    def wears(name):
        """The bodies and faces of a people (not a monster's) somebody has: their race, nude or head, and the number."""
        return {found for look, _ in looks[name]
                for found in re.findall(r'name="(?:cd_)?(p[a-z]{2,3})_\d\d_(nude|head)_(\w\w)', texts.get(look, ""))}

    def harpy(name):
        return any(HARPY.search(texts.get(look, "")) for look, _ in looks[name])

    def thing(name):
        """Whether all there is of somebody is an animal's body or a thing's."""
        parts = [p for look, _ in looks[name] for p in re.findall(r'<prefab name="([^"]+)"', texts.get(look, ""))]
        return bool(parts) and not harpy(name) and all(THING.match(p) for p in parts)

    every = sorted(n for n in tags if not n.startswith(NOT_PEOPLE))
    things = {n for n in every if thing(n) and not by_word(n) and n.lower() not in listed}
    person = [n for n in every if n not in things]
    left_out = {n for n in person if by_word(n) or n.lower() in listed}
    childs = {n for n in person if "Child" in tags[n] or any(number == "40" for _, _, number in wears(n))}
    unread = [n for n in person if any(look not in texts for look, _ in looks[n])]
    grown, doubtful = set(), {}
    for n in person:
        if n in left_out or n in childs or n in unread or not tags[n] & {"Adult", "OldMan"} or not looks[n]:
            continue
        strange = {"%s_%s_%s" % found for found in wears(n) if found[2] not in GROWN[found[1]]}
        human = any(race in ("phm", "phw") for race, _, _ in wears(n))
        small = min(size for _, size in looks[n])
        if strange or (human and small < .85):
            doubtful[n] = sorted(strange) or "drawn at %.2f" % small
        else:
            grown.add(n)
    dwarves = {n for n in person if any(race in ("pdm", "pdw") and kind == "nude" for race, kind, _ in wears(n))}
    missing = sorted(childs - left_out)
    print(len(tags), "characters,", len(person), "of them people,", len(unread), "with a look that could not be read")
    print("children by body, face or tag:", len(childs), "- left out by id:", len(left_out))
    print("MISSING FROM children.h:", missing or "nobody")
    print("TO BE LOOKED AT, called grown but small or with a body or face of a new kind:", doubtful or "nobody")
    print("listed there and not in the game:", sorted(listed - {n.lower() for n in tags}) or "nobody")
    print("grown:", len(grown), "- dwarves among them:", len(dwarves & grown), "of", len(dwarves))
    hashes = sorted({fnv(n) for n in grown})
    # The build of each, in the order of the numbers; "." for whoever has no such body (a creature, a machine, armour through
    # and through) or more than one kind: F.A.P.S looks at those once the game draws them.
    build = {}
    for n in grown:
        kinds = {BUILDS.get(race, ".") for race, kind, _ in wears(n) if kind == "nude"}
        build[fnv(n)] = "h" if harpy(n) else kinds.pop() if len(kinds) == 1 else "."
    builds = "".join(build[h] for h in hashes)
    print("their builds:", {kind: builds.count(kind) for kind in "mwth."})
    print("no people at all:", len(things), "things and animals,", len([n for n in tags if n.startswith(NOT_PEOPLE)]), "by their ids' first word")
    lifeless = sorted({fnv(n) for n in things})
    clash = [n for n in tags if (n not in grown and fnv(n) in set(hashes)) or (n not in things and fnv(n) in set(lifeless))]
    print("somebody else with the same number as a grown person or a thing:", clash or "nobody")
    bad = bool(missing or doubtful or clash)
    target = CORE / "grown.inc"
    before = len(re.findall("0x", target.read_text(encoding="utf-8"))) if target.exists() else 0
    if len(unread) > 10 or len(hashes) < 5000 or len(hashes) < .95 * before:
        print("ERROR: too much is missing (%d looks not read, %d grown people, %d before): nothing written" % (len(unread), len(hashes), before))
        sys.exit(1)
    rows = [", ".join("0x%08x" % h for h in hashes[i:i + 10]) + "," for i in range(0, len(hashes), 10)]
    text = "\n".join(["// Made by tools\\people from the game's files: do not edit. The %d ids of grown people, as grownsId has them." % len(hashes)] + rows) + "\n"
    rows = ['"' + builds[i:i + 100] + '"' for i in range(0, len(builds), 100)]
    kinds = "\n".join(["// Made by tools\\people with grown.inc: do not edit. The build of each of them, in the same order."] + rows) + "\n"
    rows = [", ".join("0x%08x" % h for h in lifeless[i:i + 10]) + "," for i in range(0, len(lifeless), 10)]
    objects = "\n".join(["// Made by tools\\people with grown.inc: do not edit. The %d ids that are no people, as notPersonsId has them." % len(lifeless)] + rows) + "\n"
    for file, new in ((target, text), (CORE / "grown_builds.inc", kinds), (CORE / "things.inc", objects)):
        if write:
            file.write_text(new, encoding="utf-8", newline="\n")
            print("wrote", file)
        elif not file.exists() or file.read_text(encoding="utf-8") != new:
            print("core\\%s is OUT OF DATE: run again with write" % file.name)
            bad = True
        else:
            print("core\\%s is up to date" % file.name)
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
