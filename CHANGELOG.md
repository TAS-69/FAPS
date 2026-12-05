# Changelog

Release numbers only move when a release is published (1.0.0, 1.0.1 ... 1.0.9, 1.1.0). Local test builds carry their own
dev number and say "dev" in `FAPS.log`, so the two never get mixed up.

## 1.0.1 - fix

- Playing as Damiane or Oongka, nobody could be cast, or Kliff was taken for the player: the Play window's character
  list was empty and every scene said "Waiting for a character to come into view". The game keeps naming Kliff as its
  player after a switch, and Kliff can be in the world as an NPC meanwhile. F.A.P.S now takes whoever the game marks as
  being played.
- The player in the Play window's character list says whom you are playing: **Player (Kliff)**, **Player (Damiane)** or
  **Player (Oongka)**. Kliff, Damiane and Oongka standing nearby as NPCs are listed by those names too.
- The character lists reached only 25 m, so most of a camp was missing from them. They now reach 60 m, and
  **List characters within** in Settings sets how far (10 to 200 m).
- The **Play** button under a scene's name in the main F.A.P.S window did nothing once the scene had played or been
  paused, and Dear ImGui showed "Programmer error: 2 visible items with conflicting ID": it shared its ID with the
  window's own **Play** row, which took the click. It now plays. The Play window's own Play button was never affected.
- **Block game input while F.A.P.S is open** (Settings, on as made): the game gets no keys, mouse or controller from
  you while F.A.P.S is open, so reaching for a window no longer turns the camera. Close F.A.P.S with its key to play.
  Off, the mouse turns the game's camera away from the windows, as before.

## 1.0.0 - first public release

Everything below is new to anyone who has not been following the test builds, so this is more of a "what is in it"
than a "what changed".

### Playing animations
- Import FBX, GLB and glTF animations into a library that is kept between sessions. Joints are recognised by name, so
  Mixamo, Blender/Rigify, Unreal, Unity, VRM and 3ds Max Biped rigs all work, and a T-pose file lands on the game's
  bent-armed skeletons without anyone ending up in a T-pose.
- Play any animation on the player or anyone within 25 m, several characters at once, with sound kept in sync.
- Bone lengths and scale come from each character as drawn, so presets, sliders and shaping mods are followed.
- Feet stay planted, a lying pose lies on the floor and hands keep touching what they touched in the file.
- Free camera while a scene plays (mouse looks, WASD moves, Space/Ctrl up and down, Shift faster, Alt slower) and the
  player is held still so nobody wanders off mid-dance. Both can be turned off.
- Windows fade while a scene plays, except Play and Pause, and come back when the mouse moves over them.

### Characters
- **Outfit**: hide or show what someone wears and carries, part by part, or the whole outfit, underwear or weapons in
  one click. Scenes put everything back when they end.
- **Body**: chest, waist, hips, thighs, arms and calves for replacement bodies that are fuller without changing the
  skeleton, remembered per character. Bodies reshaped by Instant Surgery (or Hex Appeal through it) are measured as
  they are drawn.

### Studio
- A timeline for building packs: animations, the game's own clips, sounds, actions, sections, holds, expressions and up
  to eight characters. Drag, trim and scrub, with undo, redo and autosave.
- Resizable from any edge, keeps its place and size as a share of the screen, and scales with the interface size.
- Sections that play once, loop until their button is pressed, or hold until it is, with speed curves and custom button
  wording.
- Export a pack as one `.fapspack` file with everything inside, and install other people's.

### Holds and the simulated skeleton
- Holds between 32 spots on each body: a hand on a wrist, palms together, a hand on a hip, a head on a shoulder and so
  on. They fit any pair of bodies, whatever their sizes.
- Holds are solved on F.A.P.S's own simulated skeletons, with joint limits, gravity and the holder leading, and the game's
  skeletons are put in that pose exactly. In testing, held parts stayed within a millimetre or two of each other.
- **Find holds** looks through a pack's animations for hands and feet resting on a partner and locks each one.
- A hold that cannot close within someone's joints keeps the closest pose instead of jittering.

### Settings
- Every switch and slider is in game, under Settings, Holds and bodies, and Advanced (rotation limits, solver, buffers
  and thresholds, easing and blending, fitting, faces), each with a Defaults button.
- Anything changed in game is saved to `bin64\FAPS\Settings.ini`, which updates leave alone. `FAPS.ini` is only the
  shipped defaults now, so DMM replacing it on an update no longer resets your settings.
- Frame-by-frame logging is off by default (it is a testing tool and the log grows quickly).

### For mod authors
- SDK 2 in `SDK\faps.h`: settings by name, holds and face expressions added while a scene plays, sections, simulated
  body state, body spots and faces by name, and event listeners that hear holds begin and end, cuts and stuck holds.
- Mods built against SDK 1 keep working without a rebuild.

### Known limits
- Checked on Crimson Desert 2.06.01 (Steam). On another game build, F.A.P.S checks its addresses first and changes nothing
  if any are missing; the panel and `bin64\FAPS.log` say so.
- The floor is taken as flat ground under the first character; slopes and stairs are not followed yet.
- With **At the end: Go back to the start**, the cast stays held where the scene is until Stop. That is on purpose, but
  it can look like the scene is stuck.
- Please do not dismiss or despawn a character (for example a summoned witch) while they are in a playing scene. Stop
  the scene first.
