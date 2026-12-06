# Troubleshooting and FAQ

*Simple guide*

## Questions

**Does F.A.P.S come with animations?**
No. F.A.P.S does NOT add any animations to the game by itself. It is a framework and a tool: it plays animations you
import, or packs that other creators make and share. Installed on its own, with nothing imported, there is nothing to
play yet.

**Where do I get animations?**
Anywhere that gives you FBX, GLB or glTF files of a humanoid: Mixamo, Blender, motion capture tools, MMD dance
motions (`.vmd`), or packs other players share. See [Importing animations](Importing-Animations).

**Does it change my game files or saves?**
No. Everything happens in memory while the game runs. Switch F.A.P.S off and the game is exactly as before.

**Does it work on NPCs?**
Yes, anyone within 60 m (or as far as **List characters within** in Settings says): the player, companions, NPCs, summoned witches.

**Does it need Two Reasons / Hex Appeal / Instant Surgery?**
No. They are optional; F.A.P.S works nicely with them. See [Other mods](Other-Mods).

**Will my settings survive an update?**
Yes, from 1.0 on. In-game changes are kept in `bin64\FAPS\Settings.ini`, which updates leave alone.

**Can I use F.A.P.S in my own mod?**
Yes. Through the [SDK](SDK-Quick-Start) without asking, and its code under the Zero-Clause BSD licence. See
[Credits and licence](Credits-and-Licence).

**Can I share packs I make?**
Yes, as `.fapspack` files. Please only share animations and sounds you are allowed to share.

**MMD?**
Yes: `.vmd` motions and `.vpd` poses, with their lip sync, blinks and cameras. MMD models, physics and props are not
used. See [MMD motions and cameras](MMD-Motions-and-Cameras).

## Problems

**Numpad Enter does nothing.**
- Check **FAPS** is switched on under DMM's **ASI Mods**, and that DMM's ASI loader is installed.
- Open `bin64\FAPS.log`. If there is no log at all, F.A.P.S did not load. If the first line is there, read on in the log.
- Another mod might use the same key. Change F.A.P.S's keys (see [Settings files](Settings-Files#changing-the-keys)).

**The window says the game version is not supported / something is unavailable.**
F.A.P.S checks every game address when the game starts and changes nothing if any is missing. This happens after a game
update. Please wait for a F.A.P.S update; `FAPS.log` lists what was not found.

**Play is greyed out.**
Choose a pack, and choose someone for at least one part.

**Someone I want is not in the cast list.**
Only characters within 60 m are listed: walk closer, or raise **List characters within** in Settings (up to 200 m).

**The character floats or sinks.**
F.A.P.S takes the floor as the flat ground under the first character. On slopes and stairs, move to flat ground. If
only one clip is off, adjust its **Height** in the Studio.

**Hands go into the body.**
The character's replacement body is fuller than their skeleton suggests: set [Body](Bodies). If the body comes from
Instant Surgery or Hex Appeal, check Advanced > Fitting > **Body shape from shaping mods** is on.

**A hold does not close.**
- The controls under the hold say how far apart the parts are while the scene is open.
- The parts may be out of reach within the characters' joints: give the hold more **Spacing up to**, or move a
  character closer (**Left** / **Back** on the role).
- Make sure **Strength** is 1 and **Simulated skeletons** is on.
- The log says "kept so, not started again" when a hold is out of reach: F.A.P.S keeps the closest pose instead of
  jittering.

**A held character jitters.**
Usually two holds pulling against each other, or a hold out of reach. Try a longer **Blend in**, lower **Hold
firmness** (Advanced > Solver), or remove one of the holds.

**After "Go back to the start" the characters stay where the scene was.**
That is on purpose: the cast is held at the scene's place until you press **Stop**, so Play replays there.

**Sound is late or early.**
Settings > **Audio offset**.

**The windows are too small or too big.**
Settings > **Interface size**, 75% to 200%.

**The Studio is off the screen or an odd size.**
Delete the `[Studio]` section from `bin64\FAPS\Settings.ini` with the game closed.

**I want everything back to default.**
Delete `bin64\FAPS\Settings.ini` with the game closed. Your library and bodies are not touched.

**The game crashed.**
Please do not dismiss or despawn characters (for example summoned witches) while they are in a playing scene; stop the
scene first. If it crashes otherwise, an issue on GitHub with `FAPS.log` and what you were doing is very welcome.

## The log

`bin64\FAPS.log` is written fresh each time the game starts. The first line is the version (`FAPS 1.0.0.`), then every
game address F.A.P.S found, the optional mods it saw (`[compat]`), and what happened: imports, scenes, holds that could not
close, and anything that went wrong.

**Settings > Holds and bodies > Log every frame** adds a line per frame per hold and limb. That is for testing only and
the log grows quickly, so turn it off again afterwards.

## Reporting a problem

Open an issue on [GitHub](https://github.com/TAS-69/FAPS/issues) with:

- your F.A.P.S version and game version;
- `bin64\FAPS.log` from the session where it happened;
- what you did, and what you expected;
- for import problems, where the animation file came from.
