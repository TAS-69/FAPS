"""The strings F.A.P.S shows, and their translations (lang\\*.po).

    python tools\\strings.py update              after marking or changing strings: writes lang\\faps.pot from the source, and
                                                puts what is new into every lang\\<code>.po (extract, then merge)
    python tools\\strings.py check               what build.cmd asks: every string marked, faps.pot up to date, every
                                                translation fit to use
    python tools\\strings.py check ui\\menu.cpp   the strings of one file still to be marked, line by line
    python tools\\strings.py check --complete    and nothing left untranslated either

A string is marked with the macros of core\\lang.h. One that stays English on purpose is listed, with the reason, in
lang\\not-translated.txt. Files nobody has gone through yet are listed in lang\\not-marked-yet.txt: what is unmarked in them
is counted, and does not fail the check.
"""

import difflib
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LANG = ROOT / "lang"
POT = LANG / "faps.pot"
EXCEPTIONS = LANG / "not-translated.txt"
NOT_YET = LANG / "not-marked-yet.txt"

# ---- Reading C++ -----------------------------------------------------------------------------------------

TOKEN = re.compile(r"""
    (?P<space>[ \t\r\f\v]+|\\\r?\n)
  | (?P<line>\n)
  | (?P<comment>//[^\n]*|/\*.*?\*/)
  | (?P<raw>(?:u8|[LuU])?R"(?P<fence>[^()\\\s]{0,16})\(.*?\)(?P=fence)")
  | (?P<text>(?:u8|[LuU])?"(?:[^"\\\n]|\\.)*")
  | (?P<char>(?:u8|[LuU])?'(?:[^'\\\n]|\\.)+')
  | (?P<number>\.?\d(?:'?[\w.]|(?<=[eEpP])[+-])*)
  | (?P<name>[A-Za-z_]\w*)
  | (?P<mark>::|->|<<|>>|[=!<>]=|&&|\|\||\+=|.)
""", re.X | re.S)
DIRECTIVE = re.compile(r"[ \t]*#(?:[^\n\\]|\\.|\\\r?\n)*", re.S)
ESCAPES = {"n": 10, "t": 9, "r": 13, "0": 0, '"': 34, "'": 39, "\\": 92, "a": 7, "b": 8, "f": 12, "v": 11, "?": 63}


def unescaped(body: str) -> str:
    out, i = bytearray(), 0
    while i < len(body):
        c = body[i]
        if c != "\\":
            out += c.encode("utf-8")
            i += 1
        elif m := re.match(r"\\x([0-9a-fA-F]+)", body[i:]):
            out.append(int(m[1], 16) & 255)
            i += m.end()
        elif m := re.match(r"\\u([0-9a-fA-F]{4})", body[i:]):
            out += chr(int(m[1], 16)).encode("utf-8")
            i += m.end()
        else:
            out.append(ESCAPES.get(body[i + 1], ord(body[i + 1])))
            i += 2
    return out.decode("utf-8", "replace")


class Token:
    __slots__ = ("kind", "text", "line", "wide", "dev")

    def __init__(self, kind, text, line, wide=False, dev=False):
        self.kind, self.text, self.line, self.wide, self.dev = kind, text, line, wide, dev

    def __repr__(self):
        return f"{self.kind}:{self.text!r}@{self.line}"


def tokens(source: str):
    """The file as tokens, neighbouring literals joined; and its comments by the line they end on."""
    out, comments = [], {}
    branches = []  # for each #if open: whether it is kept out of a release
    at, line, fresh = 0, 1, True
    while at < len(source):
        if fresh and (m := DIRECTIVE.match(source, at)):
            text = m[0].strip()
            if re.match(r"#\s*ifndef\s+FAPS_RELEASE\b", text):
                branches.append("dev")
            elif re.match(r"#\s*ifdef\s+FAPS_RELEASE\b", text):
                branches.append("release")
            elif re.match(r"#\s*if", text):
                branches.append("")
            elif re.match(r"#\s*else\b", text) and branches:
                branches[-1] = {"dev": "release", "release": "dev"}.get(branches[-1], "")
            elif re.match(r"#\s*endif\b", text) and branches:
                branches.pop()
            line += m[0].count("\n")
            at = m.end()
            fresh = False
            continue
        m = TOKEN.match(source, at)
        kind, text, begun = m.lastgroup if m.lastgroup != "fence" else "raw", m[0], line
        at = m.end()
        line += text.count("\n")
        fresh = kind == "line" or (fresh and kind == "space")
        dev = "dev" in branches
        if kind in ("space", "line"):
            continue
        if kind == "comment":
            comments[line] = text
            continue
        if kind in ("text", "raw"):
            opened = text.index('"')
            prefix = text[:opened]
            if kind == "raw":
                inside = text[text.index("(") + 1:text.rindex(")")]
            else:
                inside = unescaped(text[opened + 1:-1])
            wide = prefix[:1] in ("L", "u", "U") and prefix[:2] != "u8"
            if out and out[-1].kind == "text" and out[-1].wide == wide:
                out[-1].text += inside
                continue
            out.append(Token("text", inside, begun, wide, dev))
            continue
        out.append(Token(kind, text, begun, False, dev))
    return out, comments


# ---- What is marked --------------------------------------------------------------------------------------

# The macros of core\lang.h: where the context, the text and the text for more than one stand among what they are given.
MARKERS = {
    "TR": (None, 0, None), "TRL": (None, 0, None), "TR_MARK": (None, 0, None), "TRW": (None, 0, None), "TRF": (None, 0, None), "TRLF": (None, 0, None), "TR_SAY": (None, 0, None),
    "TRC": (0, 1, None), "TRLC": (0, 1, None), "TRC_MARK": (0, 1, None),
    "TRN": (None, 1, 2), "TRNF": (None, 1, 2), "TRN_SAY": (None, 1, 2),
}
LABELS = {"TRL", "TRLC", "TRLF"}
# What takes a label, and makes its ID of it; and what draws its text as it is, "##" and all.
TAKES_LABEL = set("""ImGui::Button ImGui::SmallButton ImGui::Checkbox ImGui::RadioButton ImGui::Selectable ImGui::Combo ImGui::BeginCombo ImGui::SliderFloat
    ImGui::SliderInt ImGui::DragFloat ImGui::DragInt ImGui::DragFloat3 ImGui::InputText ImGui::InputInt ImGui::InputFloat ImGui::MenuItem ImGui::BeginMenu ImGui::TreeNode
    ImGui::TreeNodeEx ImGui::CollapsingHeader ImGui::BeginTabItem ImGui::TabItemButton ImGui::ColorEdit3 ImGui::ColorEdit4 ImGui::Begin skin::button skin::playButton
    skin::panelButton skin::begin combo""".split())
DRAWS_TEXT = set("""ImGui::Text ImGui::TextUnformatted ImGui::TextColored ImGui::TextWrapped ImGui::TextDisabled ImGui::BulletText ImGui::SetTooltip ImGui::SeparatorText
    ImGui::SetItemTooltip tip showTip chipWords""".split())


def seen(text: str) -> str:
    """What of a label is read: up to its first ##."""
    return text.split("##", 1)[0]


class String:
    def __init__(self, context, text, many):
        self.context, self.text, self.many = context, text, many
        self.files, self.notes = [], []

    @property
    def key(self):
        return self.context, self.text


class Found:
    """One file, gone through."""

    def __init__(self, name: str):
        self.name = name
        self.strings = []    # (line, String)
        self.problems = []   # (line, what)
        self.literals = []   # (line, text, call, argument, before, after, calls round it, label or not)
        self.read(tokens((ROOT / name).read_text(encoding="utf-8")))

    def read(self, given):
        all_tokens, comments = given
        opened = []       # [name of the call or the bracket, argument, marker's tokens by argument or None]
        for i, t in enumerate(all_tokens):
            before = all_tokens[i - 1] if i else None
            after = all_tokens[i + 1] if i + 1 < len(all_tokens) else None
            if t.kind == "mark" and t.text in "([{" and t.text:
                name = self.called(all_tokens, i) if t.text == "(" else t.text
                opened.append([name, 0, t.line, {} if name in MARKERS else None])
                continue
            if t.kind == "mark" and t.text in ")]}" and t.text:
                if opened:
                    name, _, line, parts = opened.pop()
                    if parts is not None and not t.dev:
                        self.marked(name, line, parts, comments, opened)
                    if opened and opened[-1][3] is not None:
                        opened[-1][3].setdefault(opened[-1][1], []).append(t)
                continue
            if t.kind == "mark" and t.text == "," and opened:
                opened[-1][1] += 1
                continue
            if opened and opened[-1][3] is not None:
                opened[-1][3].setdefault(opened[-1][1], []).append(t)
            if t.kind != "text" or t.dev:
                continue
            here = opened[-1] if opened else None
            if here and here[3] is not None and here[1] in MARKERS[here[0]]:
                continue  # it is the marker's own
            self.literals.append((t.line, t, here[0] if here else "", here[1] if here else 0, before, after, [o[0] for o in opened]))

    @staticmethod
    def called(all_tokens, i):
        """The name before a bracket: ImGui::Text, s.say, e.lead ..."""
        out, i = "", i - 1
        while i >= 0 and (all_tokens[i].kind == "name" or (all_tokens[i].kind == "mark" and all_tokens[i].text in ("::", ".", "->"))):
            here = all_tokens[i]
            if here.kind == "name" and out and re.match(r"\w", out):
                break
            out = here.text + out
            i -= 1
        return out or "("

    def marked(self, name, line, parts, comments, opened):
        context_at, text_at, many_at = MARKERS[name]
        got = []
        for at in (context_at, text_at, many_at):
            if at is None:
                got.append(None)
                continue
            these = parts.get(at, [])
            if len(these) != 1 or these[0].kind != "text" or these[0].wide:
                self.problems.append((line, f"{name} takes a plain literal and nothing else there: mark each literal of a choice by itself, and give values as {{names}}"))
                return
            got.append(these[0].text)
        context, text, many = got
        label = name in LABELS
        if "##" in text:
            if not label and name not in ("TR_MARK", "TRC_MARK"):
                self.problems.append((line, f"{name} of {text!r}: a label with an ID is marked with TRL"))
                return
            text = seen(text)
        if not text.strip():
            self.problems.append((line, f"{name} of a text with nothing to read in it"))
            return
        for one in (text, many or ""):
            if one != one.strip(" ") or "\r" in one:
                self.problems.append((line, f"{name} of {one!r}: a sentence in pieces cannot be translated. Make it one, with {{names}} for its values (TRF)"))
        if many is not None and conversions(text)[0] and conversions(text)[0] != conversions(many)[0]:
            self.problems.append((line, f"{name} of {text!r}: the values of the one and the many are not the same"))
        call = opened[-1][0] if opened else ""
        if label and call in DRAWS_TEXT:
            self.problems.append((line, f"{name} of {text!r}: {call} draws its text as it is, ID and all: TR"))
        if name in ("TR", "TRC", "TRF") and call in TAKES_LABEL and opened[-1][1] == 0:
            self.problems.append((line, f"{name} of {text!r}: {call} makes an ID of its label, which must stay the same in every language: TRL"))
        string = String(context, text, many)
        # What a comment that begins with "Translators:" says, on the line itself or just above it.
        note, at = [], line if line in comments else line - 1
        while at in comments and comments[at].startswith("//"):
            note.insert(0, comments[at][2:].strip())
            if note[0].startswith("Translators:"):
                string.notes = [" ".join(note)[len("Translators:"):].strip()]
                break
            at -= 1
        self.strings.append((line, string))


# ---- What ought to be ------------------------------------------------------------------------------------

LOGS = {"LOG", "LOG_OK", "LOG_ERR", "DEV_LOG", "ml::Log::Write", "Write", "std::printf", "printf", "std::fprintf", "OutputDebugStringA", "static_assert", "throw"}
KEYS = {"ImGui::PushID", "ImGui::OpenPopup", "ImGui::BeginPopup", "ImGui::BeginPopupContextItem", "ImGui::BeginChild", "ImGui::BeginTabBar", "ImGui::BeginTable", "ImGui::InvisibleButton",
        "ImGui::SetDragDropPayload", "ImGui::AcceptDragDropPayload", "ImGui::IsPopupOpen", "ImGui::GetID", "ImGui::TableSetupColumn", "ImGui::SetWindowFocus", "ImGui::FindWindowByName", "GetProcAddress",
        "GetModuleHandleA", "LoadLibraryA", "std::getenv", "payload->IsDataType", "std::strcmp", "strcmp", "std::strncmp", "_stricmp", "_strnicmp", "startsWith", "starts", "stage::runNow", "placeFirst",
        "std::sscanf", "sscanf", "std::strchr", "strchr", "std::strstr", "strstr", "std::fopen", "std::memcmp", "sdk", "lang::use", "language::choose", "known", "widthOf", "noteWidth"}
ASKS = (".find", ".rfind", ".compare", ".count", ".contains", ".find_first_of", ".find_last_of", ".find_first_not_of", ".erase", ".at", ".get", ".getText", ".hasTag", ".put", ".field")
CONVERSION = re.compile(r"%[-+0#]*(?:\*|\d*)(?:\.(?:\*|\d*))?((?:hh|h|ll|l|L|z|j|t|q|w|I64|I32)?[diouxXeEfFgGaAcspn])")
CONVERSION_SPACED = re.compile(r"%[-+0# ]*(?:\*|\d*)(?:\.(?:\*|\d*))?((?:hh|h|ll|l|L|z|j|t|q|w|I64|I32)?[diouxXeEfFgGaAcspn])")
NAME = re.compile(r"\{(\w+)\}", re.A)
UNITS = {"s", "ms", "m", "cm", "mm", "deg", "rad", "fps", "hz", "khz", "kg", "px", "kb", "mb", "gb", "bpm", "db"}


def conversions(text: str, spaced: bool = False):
    """The printf conversions in order; whether there is a % at all; and whether one is only a sign ("100% of it")."""
    takes, any_, loose, i = [], False, False, 0
    while (i := text.find("%", i)) >= 0:
        any_ = True
        if text[i + 1:i + 2] == "%":
            i += 2
        elif m := (CONVERSION_SPACED if spaced else CONVERSION).match(text, i):
            takes.append(("*" * m[0].count("*")) + m[1])
            i = m.end()
        else:
            loose = True
            i += 1
    return takes, any_, loose


def words(text: str):
    plain = NAME.sub(" ", CONVERSION.sub(" ", seen(text)))
    return re.findall(r"[^\W\d_]{2,}(?:'[^\W\d_]+)?", plain)


def unmarked(found: Found):
    """What of a file is likely read by the player and is not marked: (line, text). In ui\\ every literal that has words
    and is not plainly a key; elsewhere, where most literals are keys, those that read as a sentence or a name."""
    window = found.name.startswith("ui/")
    for line, t, call, argument, before, after, calls in found.literals:
        text = seen(t.text)
        if t.wide:
            # Only what Windows' own dialogs say.
            if call == "pickFiles" and argument < 2 and words(text):
                yield line, t.text
            continue
        if not text.strip() or any(c in LOGS for c in calls) or call in KEYS or call.startswith(("config::", "std::filesystem::", "outsiders::SdkCall")) or call.endswith(ASKS):
            continue
        if call in ("lang::trc", "lang::labelc") and argument == 0:
            continue  # the context
        beside = {n.text for n in (before, after) if n is not None and n.kind == "mark"}
        if beside & {"==", "!="} or (before is not None and before.kind == "name" and before.text in ("case", "extern")):
            continue
        found_words = words(text)
        if not found_words or all(w.lower() in UNITS for w in found_words):
            continue
        if re.fullmatch(r"[a-z0-9_.:/\\*;-]+", text.strip()) and call not in TAKES_LABEL and call not in DRAWS_TEXT:
            continue  # an id, a file's ending ...
        if not window:
            sentence = re.search(r"[^\W\d_]{2,}[ ,.:;!?']+[^\W\d_]", text) or re.search(r"[^\W\d_]{3,}[.!?]$", text.strip())
            title = call == "{" and re.fullmatch(r"[A-Z][a-z]+(?: [A-Za-z+/'-]+)*", text)
            if not sentence and not title:
                continue
        yield line, t.text


# ---- .po files -------------------------------------------------------------------------------------------

HEAD_ORDER = ["Project-Id-Version", "Language", "X-Language-Name", "MIME-Version", "Content-Type", "Content-Transfer-Encoding", "Plural-Forms"]


def quoted(text: str) -> str:
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\t", "\\t") + '"'


class Entry:
    def __init__(self):
        self.context, self.id, self.many = None, None, None
        self.texts, self.notes, self.line, self.old = [], [], 0, False

    @property
    def key(self):
        return self.context, self.id

    @property
    def fuzzy(self):
        return any(n.startswith("#,") and "fuzzy" in n for n in self.notes)

    @property
    def done(self):
        return bool(self.texts) and all(self.texts) and not self.fuzzy

    def lines(self):
        ahead = "#~ " if self.old else ""
        out = list(self.notes)
        if self.context is not None:
            out.append(f"{ahead}msgctxt {quoted(self.context)}")
        out.append(f"{ahead}msgid {quoted(self.id)}")
        if self.many is None:
            out.append(f"{ahead}msgstr {quoted(self.texts[0] if self.texts else '')}")
        else:
            out.append(f"{ahead}msgid_plural {quoted(self.many)}")
            out += [f"{ahead}msgstr[{i}] {quoted(text)}" for i, text in enumerate(self.texts)]
        return out


class Po:
    def __init__(self, path: Path = None):
        self.notes, self.head, self.entries, self.problems = [], {}, [], []
        if path is None:
            return
        entry, into = Entry(), None

        def done():
            nonlocal entry, into
            if entry.id is not None:
                if entry.id == "" and entry.context is None and not entry.old:
                    self.notes = entry.notes
                    for one in "".join(entry.texts).split("\n"):
                        name, colon, value = one.partition(":")
                        if colon:
                            self.head[name.strip()] = value.strip()
                else:
                    self.entries.append(entry)
            entry, into = Entry(), None

        for number, line in enumerate(path.read_text(encoding="utf-8-sig").splitlines(), 1):
            line = line.strip()
            if not line:
                done()
                continue
            if line.startswith("#") and not line.startswith("#~"):
                if entry.id is not None:
                    done()
                entry.notes.append(line)
                continue
            old = line.startswith("#~")
            if old:
                line = line[2:].strip()
            m = re.fullmatch(r'(msgctxt|msgid_plural|msgid|msgstr(?:\[(\d+)\])?)?\s*"((?:[^"\\]|\\.)*)"', line)
            if not m or (not m[1] and into is None):
                self.problems.append((number, "this is no line of a .po file"))
                continue
            text = re.sub(r"\\(.)", lambda e: {"n": "\n", "t": "\t", "r": ""}.get(e[1], e[1]), m[3])
            if m[1]:
                if m[1] in ("msgctxt", "msgid") and entry.id is not None:
                    done()
                if m[1] == "msgid":
                    entry.line, entry.old = number, old
                into = m[1]
                if into.startswith("msgstr"):
                    at = int(m[2] or 0)
                    entry.texts += [""] * (at + 1 - len(entry.texts))
            if into == "msgctxt":
                entry.context = (entry.context or "") + text
            elif into == "msgid":
                entry.id = (entry.id or "") + text
            elif into == "msgid_plural":
                entry.many = (entry.many or "") + text
            else:
                entry.texts[-1] += text
        done()

    def write(self, path: Path):
        out = list(self.notes) + ['msgid ""', 'msgstr ""']
        names = [n for n in HEAD_ORDER if n in self.head] + [n for n in self.head if n not in HEAD_ORDER]
        out += [quoted(f"{name}: {self.head[name]}\n") for name in names]
        for entry in self.entries:
            out += ["", *entry.lines()]
        text = "\n".join(out) + "\n"
        if not path.exists() or path.read_text(encoding="utf-8") != text:
            path.write_text(text, encoding="utf-8", newline="\n")
            print(f"Wrote {path.relative_to(ROOT)}")

    @property
    def forms(self):
        """How many forms the language has for numbers, and which one a number takes."""
        m = re.search(r"nplurals\s*=\s*(\d+)\s*;\s*plural\s*=\s*([^;]+)", self.head.get("Plural-Forms", ""))
        if not m:
            return 2, lambda n: int(n != 1)
        return int(m[1]), lambda n: int(ruled(m[2], n))


def ruled(rule: str, n: int) -> int:
    """A Plural-Forms rule for a number, by C's operators."""
    rule = rule.strip()
    deep = 0
    for i, c in enumerate(rule):
        deep += (c == "(") - (c == ")")
        if c == "?" and not deep:
            level = 0
            for j in range(i + 1, len(rule)):
                if rule[j] in "?(":
                    level += 1
                elif rule[j] == ")":
                    level -= 1
                elif rule[j] == ":":
                    if not level:
                        return ruled(rule[i + 1:j] if ruled(rule[:i], n) else rule[j + 1:], n)
                    level -= 1
            raise ValueError(rule)
    if rule.startswith("(") and "?" in rule:
        return ruled(rule[1:-1], n)
    if not re.fullmatch(r"[n\d\s()<>=!&|%*/+-]+", rule):
        raise ValueError(rule)
    plain = re.sub(r"!(?!=)", " not ", rule.replace("&&", " and ").replace("||", " or "))
    return int(eval(plain, {"__builtins__": {}}, {"n": n}))


def refused(entry: Entry, po: Po):
    """Why F.A.P.S would not use a translation, by the rules of core\\lang.cpp; None when it would."""

    def mismatch(english, text):
        want, english_any, sign = conversions(english)
        have, text_any, loose = conversions(text, True)
        if not sign:
            if not english_any and text_any:
                return "the English has no %, and here one would be taken for a value"
            if loose:
                return "a % that is only a sign is written %% here"
            if want != have:
                return f"its values must be the English's, in the same order: {want}, not {have}"
        if set(NAME.findall(english)) != set(NAME.findall(text)):
            return f"its names must be the English's: {sorted(set(NAME.findall(english)))}, not {sorted(set(NAME.findall(text)))}"
        return None

    count, form = po.forms
    if entry.many is not None and len(entry.texts) != count:
        return f"the language has {count} forms for numbers, and this has {len(entry.texts)}"
    for i, text in enumerate(entry.texts):
        if "##" in text:
            return "it has ## in it"
        why = mismatch(entry.id if entry.many is None else entry.many, text)
        if why and entry.many is not None:
            if all(n == 1 or form(n) != i for n in range(220)) and not mismatch(entry.id, text):
                why = None
        if why:
            return why
    return None


# ---- The commands ----------------------------------------------------------------------------------------

def sources():
    first = ["ui/menu.cpp", "ui/library_panel.cpp", "ui/cast_panel.cpp", "ui/builder.cpp"]
    rest = sorted(p.relative_to(ROOT).as_posix() for folder in ("ui", "game", "core") for p in (ROOT / folder).iterdir() if p.suffix in (".cpp", ".h"))
    return first + [n for n in rest if n not in first and n not in ("core/lang.h", "core/lang.cpp")] + ["api.cpp", "main.cpp"]


def gathered(founds):
    """Every marked string once, in the order they are met; and what does not go together."""
    out, problems = {}, []
    for found in founds:
        for line, string in found.strings:
            kept = out.setdefault(string.key, string)
            if found.name not in kept.files:
                kept.files.append(found.name)
            for note in string.notes:
                if note not in kept.notes:
                    kept.notes.append(note)
            if kept.many is None:
                kept.many = string.many
            elif string.many is not None and string.many != kept.many:
                problems.append((found.name, line, f"{string.text!r} has another text for more than one elsewhere: {kept.many!r}"))
    return list(out.values()), problems


def template(strings) -> Po:
    po = Po()
    po.notes = ["# F.A.P.S's strings, as tools\\strings.py finds them in the source. The languages' files are made from this one: do not",
                "# translate it, and do not edit it."]
    po.head = {"Language": "", "MIME-Version": "1.0", "Content-Type": "text/plain; charset=UTF-8", "Content-Transfer-Encoding": "8bit"}
    for string in strings:
        entry = Entry()
        entry.context, entry.id, entry.many = string.context, string.text, string.many
        entry.notes = [f"#. {note}" for note in string.notes] + [f"#: {' '.join(string.files)}"]
        # What reads the values of a format has to know it is one ("%%" alone is one too).
        takes, any_, loose = conversions(string.many or string.text)
        if any_ and not loose:
            entry.notes.append("#, c-format")
        entry.texts = [""] * (1 if string.many is None else 2)
        po.entries.append(entry)
    return po


def languages():
    return sorted(p for p in LANG.glob("*.po"))


def merge(pot: Po):
    for path in languages():
        po = Po(path)
        if po.problems:
            raise SystemExit(f"{path.relative_to(ROOT)}, line {po.problems[0][0]}: {po.problems[0][1]}. Mend that first.")
        count, _ = po.forms
        before = {e.key: e for e in reversed(po.entries)}
        wanted = {e.key for e in pot.entries}
        gone = [e for e in po.entries if e.key not in wanted and any(e.texts)]
        after = []
        for new in pot.entries:
            entry = Entry()
            entry.context, entry.id, entry.many = new.context, new.id, new.many
            forms = 1 if new.many is None else count
            entry.texts = [""] * forms
            old = before.get(new.key)
            notes = [n for n in new.notes if not n.startswith("#,")]
            flags = [n[2:].strip() for n in new.notes if n.startswith("#,")]
            theirs = []
            if old and any(old.texts):
                theirs = [n for n in old.notes if re.match(r"#(?: |$|\|)", n)]
                if (old.many is None) == (new.many is None) and len(old.texts) == forms:
                    entry.texts = old.texts
                    if old.fuzzy or old.many != new.many:
                        flags.insert(0, "fuzzy")
                else:
                    entry.texts = (old.texts + [old.texts[0]] * forms)[:forms]
                    flags.insert(0, "fuzzy")
            elif gone and not old:
                # An English sentence that was only reworded: its translation is a start, to be looked at.
                near = difflib.get_close_matches(new.id, [e.id for e in gone if e.context == new.context and (e.many is None) == (new.many is None)], 1, .85)
                if near:
                    old = next(e for e in gone if e.id == near[0] and e.context == new.context)
                    entry.texts = (old.texts + [""] * forms)[:forms]
                    flags.insert(0, "fuzzy")
                    theirs = [n for n in old.notes if re.match(r"# ", n)] + [f"#| msgid {quoted(old.id)}"]
            entry.notes = [n for n in theirs if not n.startswith("#|")] + notes + ([f"#, {', '.join(dict.fromkeys(flags))}"] if flags else []) + [n for n in theirs if n.startswith("#|")]
            after.append(entry)
        for old in gone:
            old.old, old.notes = True, [n for n in old.notes if re.match(r"# ", n)]
        po.entries = after + gone
        po.write(path)


def listed(path: Path):
    if not path.exists():
        return []
    return [line.strip() for line in path.read_text(encoding="utf-8").splitlines() if line.strip() and not line.startswith("#")]


def exceptions():
    """lang\\not-translated.txt: file | text | why. The text is as the source has it; * is the whole file, and one that ends
    in ... is whatever begins so. A file of * is every file."""
    out = []
    for line in listed(EXCEPTIONS):
        parts = [p.strip() for p in line.split(" | ")]
        if len(parts) != 3 or not all(parts):
            raise SystemExit(f"lang/not-translated.txt: \"{line}\" is not file | text | why.")
        out.append((parts[0].replace("\\", "/"), parts[1], parts[2]))
    return out


def excepted(rules, name, text):
    shown = text.replace("\\", "\\\\").replace("\n", "\\n").replace('"', '\\"').strip()
    return any(file in ("*", name) and (wanted == "*" or wanted == shown or (wanted.endswith("...") and shown.startswith(wanted[:-3]))) for file, wanted, _ in rules)


def check(names, complete):
    rules = exceptions()
    bad = 0

    def say(text):
        nonlocal bad
        bad += 1
        print(text)

    if names:
        # One file, or a few: everything there is to do in them.
        for name in names:
            found = Found(name)
            left = [(line, text) for line, text in unmarked(found) if not excepted(rules, name, text)]
            for line, what in sorted([(line, f"not marked: {quoted(text)}") for line, text in left] + found.problems):
                say(f"{name}({line}): {what}")
            print(f"{name}: {len(found.strings)} marked, {len(left)} not, {len(found.problems)} marked wrongly.")
        return bad

    waiting = [n.replace("\\", "/") for n in listed(NOT_YET)]
    founds = [Found(name) for name in sources()]
    to_do, unknown = {}, False
    for found in founds:
        for line, what in found.problems:
            say(f"{found.name}({line}): {what}")
        left = [(line, text) for line, text in unmarked(found) if not excepted(rules, found.name, text)]
        if found.name in waiting:
            if left:
                to_do[found.name] = len(left)
            else:
                print(f"{found.name} has nothing left to mark: take it out of lang/not-marked-yet.txt.")
            continue
        for line, text in left:
            say(f"{found.name}({line}): not marked: {quoted(text)}")
            unknown = True
    if unknown:
        print("Mark them with the macros of core/lang.h; what stays English goes into lang/not-translated.txt, with the reason.")
    strings, problems = gathered(founds)
    for name, line, what in problems:
        say(f"{name}({line}): {what}")

    pot = template(strings)
    stands = Po(POT) if POT.exists() else Po()
    if [(e.key, e.many) for e in stands.entries] != [(e.key, e.many) for e in pot.entries]:
        say("lang/faps.pot is not what the source has: python tools\\strings.py update")
    wanted = {e.key: e for e in stands.entries}
    for path in languages():
        name = path.relative_to(ROOT).as_posix()
        po = Po(path)
        for line, what in po.problems:
            say(f"{name}({line}): {what}")
        for field in ("Language", "X-Language-Name", "Plural-Forms"):
            if not po.head.get(field):
                say(f"{name}: its header has no {field}")
        live = [e for e in po.entries if not e.old]
        keys = [e.key for e in live]
        for key in {k for k in keys if keys.count(k) > 1} if len(set(keys)) != len(keys) else ():
            say(f"{name}: {key[1]!r} is there twice")
        if set(keys) != set(wanted):
            say(f"{name} does not have the strings of lang/faps.pot: python tools\\strings.py update")
        done = 0
        for e in live:
            if not e.done:
                continue
            done += 1
            if why := refused(e, po):
                say(f"{name}({e.line}): {e.id!r}: {why}")
            for text in e.texts:
                if odd := [c for c in text if ord(c) > 0xFFFF]:
                    say(f"{name}({e.line}): {odd[0]!r} cannot be drawn")
                if text.count("\n") != (e.many or e.id).count("\n") and e.id.count("\n") != text.count("\n"):
                    say(f"{name}({e.line}): {e.id!r}: the lines of the English are not the lines of this")
                if text != text.strip(" ") or not text.strip():
                    say(f"{name}({e.line}): {e.id!r}: there is a space before or after it")
        left = len(live) - done
        if left and complete:
            say(f"{name}: {left} of {len(live)} are not translated")
        elif live:
            print(f"{name}: {done} of {len(live)} translated.")
    if to_do:
        print(f"Still to be marked, in the {len(to_do)} files of lang/not-marked-yet.txt: {sum(to_do.values())} strings.")
        if "--list" in sys.argv:
            for name, count in to_do.items():
                print(f"  {count:5} {name}")
    print(f"{len(strings)} strings marked; {'no problems' if not bad else str(bad) + ' to mend'}.")
    return bad


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    given = [a for a in sys.argv[1:] if not a.startswith("--")]
    command, names = (given[0] if given else ""), []
    for name in given[1:]:
        path = Path(name) if Path(name).is_absolute() else ROOT / name
        if not path.is_file():
            raise SystemExit(f"There is no {name}.")
        names.append(path.resolve().relative_to(ROOT).as_posix())
    if command in ("extract", "update") and not names:
        founds = [Found(name) for name in sources()]
        for found in founds:
            for line, what in found.problems:
                print(f"{found.name}({line}): {what}")
        if any(found.problems for found in founds):
            raise SystemExit("Nothing is written until these are mended.")
        template(gathered(founds)[0]).write(POT)
        if command == "update":
            merge(Po(POT))
    elif command == "merge" and not names:
        merge(Po(POT))
    elif command == "check":
        sys.exit(1 if check(names, "--complete" in sys.argv) else 0)
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main()
