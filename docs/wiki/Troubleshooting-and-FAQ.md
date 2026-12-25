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
- No numpad Enter on your keyboard? Until you have given **Menu** a key of your own, **F11** opens F.A.P.S too, with its keys showing: click
  **Menu**'s key, then press one your keyboard has (see [The emergency key](Settings#the-emergency-key)).
- Check **FAPS** is switched on under DMM's **ASI Mods**, and that DMM's ASI loader is installed.
- Open `bin64\FAPS.log`. If there is no log at all, F.A.P.S did not load. If the first line is there, read on in the log.
  A line starting `Keys: The emergency key` says whether F11 still opens F.A.P.S.
- Another mod might use the same key. Open F.A.P.S with **F11** while that still works and give **Menu** another key,
  or put one in `Settings.ini` by hand (see [Settings files](Settings-Files#changing-the-keys)); once F.A.P.S opens,
  every key can be changed with the [Controls](Settings#keys) button in F.A.P.S's first window.

**Frame generation is on and the window flickers or won't open.**
F.A.P.S's windows are tested with AMD FSR frame generation and work with it. NVIDIA DLSS frame generation hasn't been
tested yet (my PC is AMD). If it gives you trouble, turn frame generation off in the game's settings to check, and send
me your `FAPS.log`: its `[frames]` line says which frame generation the game loaded.

**The window says the game version is not supported / something is unavailable.**
F.A.P.S checks every game address when the game starts. If one it can't do without is missing it changes nothing in the
game; if only an extra is (the free camera, say), just that is unavailable. This happens after a game update. Please wait for a F.A.P.S update; `FAPS.log` lists what was not found.

**A pack loops forever, its clips last 120 s, or its holds have gone.**
Something rewrote the pack, and it wasn't F.A.P.S. Look in `FAPS.log` for lines starting `[outside]`, or in
**Settings > Advanced > Other mods touching F.A.P.S**: they name the mod and list what it changed. One mod known to do
this is Intimate Vision 0.0.1 with its `AutoPatchExistingPacks=1`: at start it rewrites every pack (Loop on, clips
stretched to 120 s, blends to 0, the ending to loop) and takes the pack's holds out. Turn that option off in its own
settings, then put your packs back (install their `.fapspack` again, or restore them from a backup).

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
Settings > **Interface size**, 75% to 200%. Windows you haven't dragged move to their places at the new size; any
you've dragged stay where you put them.

**The Studio is off the screen or an odd size.**
Delete the `[Studio]` section from `bin64\FAPS\Settings.ini` with the game closed.

**I want everything back to default.**
Delete `bin64\FAPS\Settings.ini` with the game closed. Your library and bodies are not touched.

**The game crashed.**
Please do not dismiss or despawn characters (for example summoned witches) while they are in a playing scene; stop the
scene first. If it crashes otherwise, an issue on GitHub with `FAPS.log` and what you were doing is very welcome.

## The log

`bin64\FAPS.log` is written fresh each time the game starts. The first line is the version (`FAPS 1.0.6.`), then every
game address F.A.P.S found, the optional mods it saw (`[compat]`), and what happened: imports, scenes, holds that could not
close, and anything that went wrong.

Lines starting `[outside]` are other mods touching F.A.P.S. They show which mod rewrote a pack or `Settings.ini` and
what it changed, field by field ("1 sound's Loop turned on, 1 clip 10 s -> 120 s (Dance)"), along with any mod that
patched F.A.P.S's code or hooked a call after it, and any mod using the SDK. A short summary follows at start and after
the first minute, and the same list is in **Settings > Advanced > Other mods touching F.A.P.S**. If a pack starts
behaving in a way you never set up (looping forever, say), look there first.

**Settings > Holds and bodies > Log every frame** adds a line per frame per hold and limb. That is for testing only and
the log grows quickly, so turn it off again afterwards.

## Reporting a problem

Open an issue on [GitHub](https://github.com/TAS-69/FAPS/issues) with:

- your F.A.P.S version and game version;
- `bin64\FAPS.log` from the session where it happened;
- what you did, and what you expected;
- for import problems, where the animation file came from.
