# FAPS 0.6.0 to 0.6.2: in-game stress test (2026-12-04)

Crimson Desert 2.06.01 (build 6b0d18e9), 3440x1440 HDR. Witching Hour's witches (numpad 9) cast in every role;
Two Reasons body physics, Hex Appeal, Instant Surgery, Kliffhanger, DesertLink and others loaded alongside. Screenshots
are the game window alone, captured from its HDR frame (scRGB) and mapped to SDR with Windows' SDR white level, so
they look as the game does; `preview-*` pictures are the interface drawn offline (tests\ui_preview.cpp). The numbers in
brackets below are the screenshots' file names (`01-...` to `35-...`), kept here as half-size JPGs.

## Results

| Area | Result |
| --- | --- |
| Menu, Play window, pack list, description | Works (01-03) |
| Cast lists (25 m, distances) | Works (04). 0.6.1: the list keeps the order it opened in |
| Body panel | Works (05). 0.6.1: Calves slider added (32) |
| Outfit panel, part ticks, hide/show outfit, underwear, weapons | Works, also mid-scene (06) |
| Hold tour, Woosa holds HexeMarie (legs 1.16 m), two runs | 3738 and 4076 fully held frames; 1 and 0 frames over 5 mm; grips over 3 deg: 1 and 0; knees 0 deg sideways, 0 deg the wrong way; drawn skeleton within 2 mm / 1 mm of the simulated one (95%) |
| Hold tour, Maegu holds HexeMarie | Found the stuck-restart loop (below); fixed in 0.6.1 and confirmed in game |
| Hold lift, the player lifts Crow's ankle | 331 fully held frames, none over 5 mm, grip 0 deg, drawn within 1 mm (27, 28) |
| Free camera, Hold player | Work; both switches save to FAPS.ini at once (07-09, 10) |
| Settings, Holds and bodies, Advanced (every group), Other mods | Work (10-20); Other mods names Two Reasons, Hex Appeal, Witching Hour, Instant Surgery, Kliffhanger; `[compat]` logged once |
| Studio: lanes, + Lock, + Expression, Undo/Redo, Duplicate, Play from Studio | Work (21-26). Sections and triggers: "Go on" then "Finish", scene ends; Remove moves a pack to `FAPS\Removed` |
| Studio rework (0.6.1/0.6.2) | All lanes and the inspector fit; rows wrap; resizable from its edges and corner; size kept in FAPS.ini as shares of the screen (31, preview-studio-*) |
| Fading while a scene plays (0.6.1) | Windows mostly see-through, only Play/Pause solid; back while the mouse moves over them (33, preview-faded-while-playing) |
| Shaped bodies (girth) | Every cast body measured 1.00 (no reshaped body in this save); offline test covers a 1.3x one |
| SDK 2 in game (tests\ingame_sdk) | Final 0.6.2: **46 of 46** (settings by name, spots, faces, body with calves, play_pack, sections, live holds 0.0 mm, live faces, refusals, pause, seek, resume, release, go_to_section, trigger_named, stop, every event including TRIGGERED). Earlier runs: 45 of 46 before the TRIGGERED fix |
| Final pass, 0.6.2 (18:02) | Hold tour, Crow holds HexeMarie: drawn within 1 mm (95%), knees 0 deg; stop 20's unreachable hold restarted once, then held still. Windows faded with Play/Pause solid (35). Game stable after the SDK check's scene |

## Found and fixed

1. **Stuck-restart loop (0.6.0).** In "sit 2 ankles" (Maegu holds HexeMarie) the hold could not close within her joints
   (24 mm, 33 deg), so every 3 frames (Stuck: for frames) her body started again from its animation: 56 restarts in
   3 s, a 10-20 cm jitter. Fix: a held body is started again at most once while the same holds stay on; after that the
   solve's closest pose is kept and logged once. Offline (arm limits 0.3x): restarts 59 to 1, gap jumps over 2 cm 66-78
   to 6. In game, 0.6.1, the same pairing: 1 restart, then "kept so"; jumps over 2 cm in stop 20: 277 to 24; drawn
   against meant, median 48 to 0 mm, worst 238 to 74 mm.
2. **Studio layout (0.6.0).** Lanes got the window less five rows, so Sound, Actions and Locks fell below; the inspector
   was cut off (its Delete half hidden); long rows ran off the right; the wheel zoomed and scrolled at once; the size
   grip was drawn over and edge sizing was off; the timeline showed twice the seconds at 4K. Reworked: rows wrap;
   lanes take the height they need with a draggable bar to the controls, which scroll; wheel zooms, Shift+wheel along,
   Ctrl+wheel or the wheel over the names up and down; edge and corner sizing with a visible grip; place and size kept
   as shares of the screen and fitted again on a new resolution; zoom follows the interface size; a ? lists the keys.
3. **Studio opening over F.A.P.S and Play (0.6.1).** Opened in the same frame as them, it measured them before ImGui had
   and took the whole screen (30). 0.6.2 waits until they are measured and places it below them.
4. **Body panel lacked Calves**, which shaped bodies now measure. Added to the panel, Bodies.json and the SDK's
   FapsBody (a mod built with SDK 1's shorter struct still works; checked).
5. **Cast list re-sorted while open**, so picks could land on the wrong witch. It keeps its order while open now.
6. **Advanced group titles** in lower case and their descriptions running past the window. Capitalised and wrapped.
7. **TRIGGERED lost** when a trigger is pressed and the scene stopped in the same frame (seen through the SDK check).
   The press is now queued as it happens; events of a stopped scene are told before CLOSED. New stage test.

## Not a FAPS problem

- The Studio close button "not working" was Claude's own on-screen panel lying over it.
- `nearby()` answering only 2 characters: Witching Hour had dismissed the witches (numpad 0, see the crash below).

## Open

- **Game crash at 17:49:45** (0.6.2 + SDK check 1.1), 24 s after the check stopped its scene: an access violation
  reading 0xFFFFFFFFFFFFFFFF at CrimsonDesert.exe+0x4CF17C4 on a game worker thread whose stack is only the game's code.
  FAPS's and the check's threads were idle. **Likely cause:** the check's hotkey, numpad 0, is also Witching Hour's
  DismissAll - so the check cast Crow into its scene, held her, posed her, added holds and let her go, all while Witching
  Hour was despawning her. (Every later numpad-0 run found the witches gone; with the key moved to numpad . the check
  passed 46 of 46 and the game stayed up.) Not proven: a deliberate repro - dismiss a witch mid-scene - would settle it,
  and if it crashes, FAPS should drop a cast member another mod is removing before it touches them again.
  Dump: `nexus_downloads\dmm_update\crash_dumps\crash_2925d95d...dmp`.
- DMM replaces FAPS.ini on every install, so settings (and the Studio's place) go back to as shipped after an update.
- After "Go back to the start" the cast stays held at the scene's place until Stop; Play replays there. As designed,
  but easy to mistake for the scene being stuck.
- Her legs 1.45x (offline only): "lying face down, 2 ankles" cannot be reached within the holder's arms (98 mm).
