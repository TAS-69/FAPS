"""Showcase cards for the Nexus page, the README and the wiki: one in-game screenshot each, framed in FAPS's own look
(the logo's candy pink and plum, the banner's cream serif, gold light).

    python tools\\showcase\\make_cards.py            every card, to docs\\showcase
    python tools\\showcase\\make_cards.py 03 sdk     only the cards whose name has one of these in it
    python tools\\showcase\\make_cards.py --set 1.0.2   what 1.0.2 adds, from docs\\screens-1.0.2 to docs\\showcase-1.0.2

Drawn as SVG and photographed by headless Chrome at 1.5x, so the text is sharp: 2136 x 1440 JPEGs. The screenshots
come from the game's HDR frame mapped to SDR (tools\\hdrshot --game), so they look as the game does.
"""

import subprocess
import sys
import tempfile
from base64 import b64encode
from html import escape
from io import BytesIO
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
SHOTS = [ROOT / "docs" / "screens-1.0.0", ROOT / "docs" / "stress-test-0.6.0"]
OUT = ROOT / "docs" / "showcase"
LETTERING = ROOT / "ui" / "art" / "lettering.png"
FONTS = [Path.home() / "AppData/Local/Microsoft/Windows/Fonts/Marcellus-Regular.ttf", Path("C:/Windows/Fonts/Marcellus-Regular.ttf")]
CHROME = [Path("C:/Program Files/Google/Chrome/Application/chrome.exe"),
          Path("C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe")]
W, H, SCALE = 1424, 960, 1.5
PICTURE = (56, 143, 1312, 738)  # x, y, width, height: 16:9

# Palette: ui/skin.h and the banner.
NIGHT, WELL, PLUM = "#2c0c34", "#1b0622", "#4e1652"
CREAM, LAVENDER, CORAL, CORAL_TOP, ROSE, GOLD = "#fff1e8", "#d8bce0", "#f75c7c", "#ff9e9a", "#ce3468", "#ffcd5c"

# name, title, where in FAPS, three tags, screenshot, crop (left, top, right, bottom) or None for all of it.
CARDS = [
    ("01-pose-animate-stage", "Pose, Animate, Stage Scenes", "NUMPAD ENTER  /  F.A.P.S",
     ["IMPORT FBX, GLB OR GLTF", "ANY COMMON SKELETON", "PLAY IT ON ANYONE"], "02-menu-and-play.png", (0, 0, 1920, 1080)),
    ("02-cast-anyone", "Cast Anyone Nearby", "PLAY  /  HOLDER  /  HELD",
     ["THE PLAYER INCLUDED", "ANYONE WITHIN 25 M", "ONE CHARACTER PER ROLE"], "04-cast-list.png", (630, 20, 2230, 920)),
    ("03-outfits", "Outfits, Part By Part", "PLAY  /  OUTFIT",
     ["HIDE ANY PART", "OUTFIT, UNDERWEAR, WEAPONS", "ALL BACK WHEN IT ENDS"], "06-outfit-panel.png", (520, 360, 2440, 1440)),
    ("04-body-fitting", "Every Body Fits", "PLAY  /  BODY",
     ["CHEST TO CALVES", "REMEMBERED PER CHARACTER", "SHAPING MODS MEASURED"], "32-body-panel-calves.png", (560, 300, 2160, 1200)),
    ("05-studio", "The Studio", "NUMPAD -  /  STUDIO",
     ["A LANE FOR EVERY ROLE", "DRAG, TRIM AND SCRUB", "SAVES ITSELF, WITH UNDO"], "31-studio-hold-tour-061.png", (0, 360, 1920, 1440)),
    ("06-holds", "Holds That Actually Hold", "STUDIO  /  + LOCK",
     ["32 SPOTS ON EVERY BODY", "JOINT LIMITS AND GRAVITY", "WITHIN A MILLIMETRE"], "27-hold-lift-3s-close.png", (0, 110, 1300, 841)),
    ("07-fade-while-playing", "Out Of The Way", "SETTINGS  /  WINDOWS FADE",
     ["ONLY PLAY AND PAUSE STAY", "MOVE THE MOUSE TO BRING BACK", "FADE FROM 5 TO 100%"], "35-final-faded-while-playing.png", (0, 0, 2560, 1440)),
    ("08-free-camera", "Free Camera", "WHILE A SCENE PLAYS",
     ["MOUSE LOOKS, WASD MOVES", "SPACE AND CTRL RISE AND SINK", "SHIFT FASTER, ALT SLOWER"], "08-tour-free-camera.png", (440, 0, 3000, 1440)),
    ("09-every-setting", "Every Setting, In Game", "SETTINGS  /  ADVANCED",
     ["A SWITCH OR SLIDER FOR EACH", "RESET BY GROUP", "KEPT THROUGH UPDATES"], "34-settings-advanced-061.png", (880, 0, 2800, 1080)),
    ("10-other-mods", "Plays Nicely With Others", "SETTINGS  /  ADVANCED  /  OTHER MODS",
     ["TWO REASONS BODY PHYSICS", "HEX APPEAL AND INSTANT SURGERY", "WITCHING HOUR WITCHES"], "13-settings-other-mods.png", (0, 0, 1920, 1080)),
    ("11-sdk", "For Mod Authors", "SDK 2  /  FAPS.H",
     ["PLAIN C, NOTHING TO LINK", "LIVE HOLDS AND FACES", "EVERY SETTING BY NAME"], None, None),
]

SDK_CODE = [
    ("c", "/* Find FAPS. There is nothing to link. */"),
    ("", "const FapsApi* faps = get(FAPS_VERSION);"),
    ("", ""),
    ("c", "/* Role 0's right hand takes role 1's left wrist, over half a second. */"),
    ("", "uint32_t wrist = faps->add_hold(0, \"r_hand\", 1, \"l_wrist\", .5f, 0.f, 1.f);"),
    ("", ""),
    ("c", "/* When it has hold of her, she looks worried for three seconds. */"),
    ("", "faps->add_event_listener(heard, NULL, FAPS_EVENT_BIT(FAPS_EVENT_HOLD_BEGAN));"),
    ("", "faps->add_expression(1, \"worry\", .8f, .4f, 3.f, .6f, 0);"),
    ("", ""),
    ("c", "/* Any switch or slider, by name; not saved unless you ask. */"),
    ("", "faps->set_setting(\"Simulation.Speed\", 2.5, 0);"),
    ("", ""),
    ("c", "/* Every pack, every section, every trigger. */"),
    ("", "faps->play_pack(\"Hold tour\", cast, 2);"),
    ("", "faps->trigger_named(\"Go on\");"),
]
SDK_FILE = "faps.h  -  SDK 2, in the package's SDK folder with three examples"

# What 1.0.2 adds: its own screenshots and its own folder of cards.
SHOTS_102 = [ROOT / "docs" / "screens-1.0.2"]
OUT_102 = ROOT / "docs" / "showcase-1.0.2"
CARDS_102 = [
    ("01-skyrim-animations", "Skyrim Animations, Imported", "PLAY  /  IMPORT ANIMATION",
     ["SEXLAB, OSTIM AND P+ SCENES", "STAGES LOOP UNTIL NEXT", "HKX READ BY F.A.P.S ITSELF"], "08-skyrim-stages-next-stage.png", (600, 0, 3000, 1350)),
    ("02-mmd-dances", "MikuMikuDance, Camera And All", "PLAY  /  MMD CAMERA DIRECTS THE VIEW",
     ["VMD DANCES AND VPD POSES", "THE DANCE'S OWN CAMERA", "THE SONG KEEPS TIME"], "02-mmd-camera-lyselia-dance.png", (900, 0, 3200, 1294)),
    ("03-mmd-faces", "Faces That Sing Along", "STUDIO  /  FACE LANE",
     ["LIP SYNC AND BLINKS", "EACH MORPH'S OWN CURVE", "WHOLE FACES BLEND"], "05-studio-mmd-faces.png", (0, 600, 1494, 1440)),
    ("04-placed-shots", "Placed Camera Shots", "STUDIO  /  + SHOT",
     ["STAND ANYWHERE, LOOK AT ANYONE", "CUT OR GLIDE IN", "YOURS AGAIN WHEN YOU MOVE"], "07-studio-placed-shot.png", (0, 540, 1600, 1440)),
    ("05-carried-objects", "Swords Drawn, Shields Taken Up", "STUDIO  /  + OBJECT",
     ["ANYTHING THEY CARRY", "TO A HAND OR ANY BODY SPOT", "OR HANDED TO SOMEONE"], "11-carried-shield-film-bars.png", (440, 0, 3000, 1440)),
    ("06-screen-effects", "Screen Effects", "STUDIO  /  + EFFECT",
     ["FADES, FLASHES AND TINTS", "BLUR, FOCUS AND FILM BARS", "IN SDR AND HDR"], "09-studio-effect-menu.png", (0, 600, 1494, 1440)),
    ("07-sorted-by-kind", "Every Import, Sorted", "PLAY  /  IMPORTED ANIMATIONS",
     ["FBX, GLB, MMD, HKX AND MORE", "EACH LIST FOLDS AWAY", "SEARCH OPENS WHAT IT FINDS"], "01-play-grouped-by-kind.png", (300, 0, 1900, 900)),
    ("08-sdk", "For Mod Authors", "SDK 3  /  FAPS.H",
     ["CAMERAS OF YOUR OWN", "CARRIED OBJECTS", "SCREEN EFFECTS"], None, None),
]
SDK3_CODE = [
    ("c", "/* A camera of your own: on her face, from a step in front of her. */"),
    ("", "FapsCameraRig rig = {sizeof rig};"),
    ("", "rig.eye = (FapsCameraPoint){her, \"head\", {.4f, .1f, -1.2f}};"),
    ("", "rig.target = (FapsCameraPoint){her, \"head\"};"),
    ("", "rig.glide = 1.5f;"),
    ("", "faps->set_camera(&rig);"),
    ("", ""),
    ("c", "/* His sword, out of its sheath and into his hand. */"),
    ("", "faps->attach_object(0, \"hip_l\", 0, \"r_grip\", NULL, NULL, .4f, 0.f);"),
    ("", ""),
    ("c", "/* Film bars, a tenth of the screen each, for ten seconds. */"),
    ("", "FapsScreenEffect bars = {sizeof bars, \"bars\", .1f};"),
    ("", "faps->add_screen_effect(&bars, 10.f);"),
    ("", ""),
    ("c", "/* Then the pack's own shots again. */"),
    ("", "faps->release_camera(1.f);"),
]
SDK3_FILE = "faps.h  -  SDK 3, in the package's SDK folder; mods built for SDK 1 and 2 work as before"
SETS = {"1.0.0": (CARDS, SHOTS, OUT, SDK_CODE, SDK_FILE), "1.0.2": (CARDS_102, SHOTS_102, OUT_102, SDK3_CODE, SDK3_FILE)}


def find(name: str, shots: list) -> Path:
    """The full-size PNG where it is kept locally, else the half-size JPG the repository holds (crops are in PNG pixels)."""
    for folder in shots:
        if (folder / name).exists():
            return folder / name
    for folder in shots:
        small = (folder / name).with_suffix(".jpg")
        if small.exists():
            return small
    raise SystemExit(f"No screenshot {name} in " + ", ".join(map(str, shots)))


def data_url(image: Image.Image, kind: str = "jpeg") -> str:
    buffer = BytesIO()
    if kind == "jpeg":
        image.convert("RGB").save(buffer, "JPEG", quality=95, subsampling=0)
    else:
        image.save(buffer, "PNG")
    return f"data:image/{kind};base64," + b64encode(buffer.getvalue()).decode("ascii")


def font_face() -> str:
    for font in FONTS:
        if font.exists():
            return ("@font-face{font-family:Marcellus;src:url(data:font/ttf;base64,"
                    + b64encode(font.read_bytes()).decode("ascii") + ")}")
    print("Marcellus is not installed; the titles fall back to Georgia.")
    return ""


def sparkle(x: float, y: float, r: float, fill: str, opacity: float = 1) -> str:
    """The logo's four-pointed star."""
    k = r * .28
    return (f'<path d="M{x} {y - r}Q{x + k} {y - k} {x + r} {y}Q{x + k} {y + k} {x} {y + r}Q{x - k} {y + k} {x - r} {y}'
            f'Q{x - k} {y - k} {x} {y - r}z" fill="{fill}" opacity="{opacity}"/>')


def corner(x: float, y: float, fx: int, fy: int) -> str:
    return (f'<g transform="translate({x} {y}) scale({fx} {fy})" fill="none" stroke="{GOLD}">'
            f'<path d="M0 34V0h34" opacity=".75"/><path d="M6 22V6h16" opacity=".45"/></g>'
            + sparkle(x, y, 8, CORAL_TOP))


def screenshot(name: str, crop, shots: list) -> str:
    x, y, w, h = PICTURE
    source = find(name, shots)
    with Image.open(source) as shot:
        part = shot.convert("RGB")
        if source.suffix != ".png":
            part = part.resize((part.width * 2, part.height * 2), Image.LANCZOS)  # the half-size copy, back to PNG pixels
        left, top, right, bottom = crop or (0, 0, part.width, part.height)
        if top < 20 and left < 90:
            top = 20  # under the game's frame counter
        part = part.crop((left, top, right, bottom))
        # Cut to 16:9 around the middle, then to 1.5x the frame (sharp at 1.5x).
        aspect = w / h
        if part.width / part.height > aspect + .01:
            keep = round(part.height * aspect)
            part = part.crop(((part.width - keep) // 2, 0, (part.width - keep) // 2 + keep, part.height))
        elif part.width / part.height < aspect - .01:
            keep = round(part.width / aspect)
            part = part.crop((0, (part.height - keep) // 2, part.width, (part.height - keep) // 2 + keep))
        part = part.resize((round(w * SCALE), round(h * SCALE)), Image.LANCZOS)
    return (f'<image x="{x}" y="{y}" width="{w}" height="{h}" preserveAspectRatio="none" href="{data_url(part)}"/>'
            f'<path d="M{x} {y}h{w}v{h}H{x}z" fill="none" stroke="#b0608a"/>')


def code_panel(code: list, file: str) -> str:
    x, y, w, h = PICTURE
    rows = [f'<path d="M{x} {y}h{w}v{h}H{x}z" fill="{WELL}" stroke="#b0608a"/>',
            f'<path d="M{x} {y}h{w}v40H{x}z" fill="{PLUM}"/>',
            sparkle(x + 22, y + 20, 7, CORAL_TOP),
            f'<text x="{x + 40}" y="{y + 26}" class="file">{escape(file)}</text>']
    line_y = y + 92
    for kind, text in code:
        if text:
            cls = "comment" if kind == "c" else "code"
            rows.append(f'<text x="{x + 46}" y="{line_y}" class="{cls}" xml:space="preserve">{escape(text)}</text>')
        line_y += 38
    return "".join(rows)


def card(title: str, route: str, tags: list, inner: str, fonts: str, lettering: str) -> str:
    marks = "".join(corner(cx, cy, fx, fy) for cx, cy, fx, fy in [(26, 26, 1, 1), (1398, 26, -1, 1), (26, 934, 1, -1), (1398, 934, -1, -1)])
    footer = "".join(f'<g transform="translate({x} 918)">{sparkle(0, 0, 7, CORAL)}<text x="16" y="6" class="tag">{escape(tag)}</text></g>'
                     for x, tag in zip((66, 518, 971), tags))
    return f'''<svg width="{W}" height="{H}" viewBox="0 0 {W} {H}" xmlns="http://www.w3.org/2000/svg">
<defs>
  <linearGradient id="base" x1="0" x2="1" y1="0" y2="1"><stop stop-color="#341040"/><stop offset=".55" stop-color="{WELL}"/><stop offset="1" stop-color="#2a0b30"/></linearGradient>
  <linearGradient id="rule"><stop stop-color="{CORAL}"/><stop offset=".5" stop-color="{GOLD}"/><stop offset="1" stop-color="{ROSE}"/></linearGradient>
  <radialGradient id="glow"><stop stop-color="{CORAL}" stop-opacity=".30"/><stop offset="1" stop-color="{CORAL}" stop-opacity="0"/></radialGradient>
  <radialGradient id="gold"><stop stop-color="{GOLD}" stop-opacity=".12"/><stop offset="1" stop-color="{GOLD}" stop-opacity="0"/></radialGradient>
  <style>
    {fonts}
    .title{{font:52px Marcellus,Georgia,serif;fill:{CREAM};letter-spacing:.5px}}
    .route{{font:600 17px 'Segoe UI',sans-serif;letter-spacing:2px;fill:{GOLD}}}
    .tag{{font:600 16px 'Segoe UI',sans-serif;letter-spacing:1.8px;fill:#f3d6cc}}
    .file{{font:600 16px 'Segoe UI',sans-serif;letter-spacing:.6px;fill:{CREAM}}}
    .code{{font:22px 'Cascadia Mono',Consolas,monospace;fill:{CREAM}}}
    .comment{{font:22px 'Cascadia Mono',Consolas,monospace;fill:{LAVENDER};opacity:.8}}
  </style>
</defs>
<path d="M0 0H{W}V{H}H0z" fill="url(#base)"/>
<ellipse cx="1180" cy="-20" rx="560" ry="260" fill="url(#glow)"/>
<ellipse cx="180" cy="980" rx="520" ry="200" fill="url(#gold)"/>
<path d="M36 36H1388V924H36z" stroke="#6b2a63" fill="none"/>
{marks}
<image x="54" y="30" height="34" width="108" href="{lettering}"/>
{sparkle(176, 47, 6, GOLD, .9)}<path d="M186 47h22" stroke="{GOLD}" opacity=".6"/>
<text x="56" y="118" class="title">{escape(title)}</text>
<text x="1364" y="112" text-anchor="end" class="route">{escape(route)}</text>
<path d="M56 132H1368" stroke="url(#rule)" stroke-width="2"/>
{inner}
<path d="M56 896H1368" stroke="#6b3a5e"/>
{footer}
</svg>'''


def browser() -> Path:
    for path in CHROME:
        if path.exists():
            return path
    raise SystemExit("Chrome or Edge is needed to draw the cards.")


def export(name, title, route, tags, shot, crop, fonts, lettering, profile, chosen):
    cards, shots, out, code, file = chosen
    inner = screenshot(shot, crop, shots) if shot else code_panel(code, file)
    page = Path(profile) / f"{name}.html"
    page.write_text('<!doctype html><meta charset="utf-8"><style>body{margin:0;background:#1b0622;overflow:hidden}svg{display:block}</style>'
                    + card(title, route, tags, inner, fonts, lettering), encoding="utf-8")
    picture = Path(profile) / f"{name}.png"
    command = [str(browser()), "--headless=new", "--disable-gpu", "--disable-extensions", "--no-first-run",
               "--no-default-browser-check", "--hide-scrollbars", f"--user-data-dir={Path(profile) / 'profile'}",
               f"--force-device-scale-factor={SCALE}", f"--window-size={W},{H}", f"--screenshot={picture}", page.as_uri()]
    done = subprocess.run(command, capture_output=True, timeout=60)
    if done.returncode or not picture.exists():
        raise SystemExit(done.stderr.decode(errors="replace"))
    with Image.open(picture) as photo:
        want = (round(W * SCALE), round(H * SCALE))
        if photo.size != want:
            raise SystemExit(f"{name}: drawn at {photo.size}, not {want}")
        photo.convert("RGB").save(out / f"{name}.jpg", quality=92, subsampling=0, optimize=True)
    print(f"{name}.jpg {(out / f'{name}.jpg').stat().st_size:,} bytes", flush=True)


def main() -> None:
    wanted = sys.argv[1:]
    release = "1.0.0"
    if "--set" in wanted:
        at = wanted.index("--set")
        if at + 1 >= len(wanted) or wanted[at + 1] not in SETS:
            raise SystemExit("--set takes one of: " + ", ".join(SETS))
        release = wanted[at + 1]
        del wanted[at:at + 2]
    chosen = SETS[release]
    cards, out = chosen[0], chosen[2]
    out.mkdir(parents=True, exist_ok=True)
    fonts = font_face()
    with Image.open(LETTERING) as art:
        letters = art.convert("RGBA")
        letters.thumbnail((384, 120), Image.LANCZOS)
        lettering = data_url(letters, "png")
    with tempfile.TemporaryDirectory() as profile:
        for name, title, route, tags, shot, crop in cards:
            if not wanted or any(w in name for w in wanted):
                export(name, title, route, tags, shot, crop, fonts, lettering, profile, chosen)


if __name__ == "__main__":
    main()
