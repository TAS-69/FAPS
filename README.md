<p align="center"><img src="docs/assets/banner.jpg" alt="F.A.P.S - Framework for Animation and Posing Systems"></p>

# F.A.P.S

**Framework for Animation and Posing Systems** for Crimson Desert.

> [!IMPORTANT]
> **F.A.P.S does NOT add any animations to the game by itself.** It is a framework and a tool for creators and mod
> authors: it plays animations that you import, or packs that someone else has made, and it gives other mods an SDK to
> build on. Installed on its own, with nothing imported, it has nothing to play.

I made F.A.P.S so that any animation you can find or make can be played on the characters of CD: import an FBX, GLB or
glTF file (or an MMD dance, or a Skyrim SexLab or OStim scene), pick who plays each part, and press Play. On top of that there is a full Studio for putting several
characters, sounds, outfit changes, facial expressions and holds on one timeline, and sharing the result as a single
pack file that other players can install.

Holds are the part that took the most time and effort by far. A hand on a wrist, palms together, a hand on a hip: F.A.P.S
solves them on its own simulated skeletons, with real joint limits and gravity, and then puts the game's characters in
that pose exactly. So the hand stays on the wrist, whatever the two bodies' sizes are. Holds that actually hold,
basically.

The full guide, with simple and advanced pages for every feature and the SDK, is in the
**[wiki](https://github.com/TAS-69/FAPS/wiki)**.

## What it does

| | |
| --- | --- |
| ![Pose, animate, stage scenes](docs/showcase/01-pose-animate-stage.jpg) | ![Cast anyone nearby](docs/showcase/02-cast-anyone.jpg) |
| **Play** - your library of animations and packs, one click to play. | **Cast** - the player or anyone within 60 m, in any role. |
| ![Outfits part by part](docs/showcase/03-outfits.jpg) | ![Every body fits](docs/showcase/04-body-fitting.jpg) |
| **Outfit** - hide or show any part, or everything at once. It all comes back when the scene ends. | **Body** - fuller replacement bodies, set once per character. Shaping mods are measured for you. |
| ![The Studio](docs/showcase/05-studio.jpg) | ![Holds that actually hold](docs/showcase/06-holds.jpg) |
| **Studio** - a timeline with a lane for every character, undo, autosave and export. | **Holds** - 32 spots on every body, joint limits and gravity, within a millimetre or two. |
| ![Out of the way](docs/showcase/07-fade-while-playing.jpg) | ![Free camera](docs/showcase/08-free-camera.jpg) |
| **Fade** - while a scene plays, everything but Play and Pause gets out of the way. | **Free camera** - fly around the scene while it plays. |
| ![Every setting in game](docs/showcase/09-every-setting.jpg) | ![Plays nicely with others](docs/showcase/10-other-mods.jpg) |
| **Settings** - every switch and slider in game, and they survive updates. | **Other mods** - Two Reasons, Instant Surgery (and their remakes), Hex Appeal, Witching Hour. |

![For mod authors](docs/showcase/11-sdk.jpg)

### New in 1.0.6

- **First person** - watch a scene through your own eyes, or anyone else's in it. The view rides their head, and the
  numpad's **.** goes from one to the next.
- **MMD cameras film as they do in MMD** - through their own field of view, shot by shot, so close-ups, zooms and tilts look
  as they were made to. A dance that films too low or too high can be corrected, for that pack alone if you like.
- **Find a pack, cast a scene** - sort eight ways, filter by tags, length and number of people, keep favourites and tags of
  your own. Keep a part for someone, and save a whole cast to put back with a click.
- **More in the Play window** - loop a pack smoothly, play everyone exactly as animated, go straight to any stage, slow it
  down or step through it, make the faces softer, and hide everyone's gear in one go. It all comes back afterwards.
- **The Studio's timeline, rebuilt** - do nearly everything by hand: drag, trim, blend, zoom, scrub with sound, and move,
  copy or split several blocks at once. The numbers are all still there.
- **Skyrim scenes bring their sounds** - SexLab's, OStim's and OSoundtracks' own, from your computer and timed to the
  animation, `.bsa` archives included. Import the ones you have once more to get theirs.
- **Animations exported from Blender** - no more reversed poses, and no rest pose needed. Import yours once more.
- **Keys set in game**, where updates leave them alone, and **F11** to open F.A.P.S on a keyboard without a numpad.
- **German, French and Simplified Chinese** windows, following the game's language.
- Plus a long list of fixes, Hex Appeal's witches getting dressed again after a crash among them. All of it is in the
  [changelog](CHANGELOG.md).

### New in 1.0.4 and 1.0.5

- **Tabs and folders in Play** - your packs by kind in tabs, and folders of your own (folders in folders too). Drag a pack
  in, or right-click it.
- **Animation settings for each kind** - speed, blends, travel and more, one group each for game and imported clips,
  Skyrim and MMD, in Settings > Advanced.
- **A clean shot** - while you film with the free camera, the game's HUD steps out of the way.
- **Other mods touching F.A.P.S** - when another mod rewrites your packs or settings, patches F.A.P.S or hooks what it
  hooks, the log says who and what.
- **SDK 4** - for mods that want F.A.P.S's bodies and holds while the player simply plays: walk hand in hand with someone,
  the player still in charge of their keys and camera.
- **Crimson Desert's December 2026 updates** - F.A.P.S learns what they moved from the running game, so it should ride out
  the next shuffle by itself.

### New in 1.0.2

| | |
| --- | --- |
| ![Skyrim animations, imported](docs/showcase-1.0.2/01-skyrim-animations.jpg) | ![MikuMikuDance, camera and all](docs/showcase-1.0.2/02-mmd-dances.jpg) |
| **Skyrim** - SexLab, OStim and SexLab P+ scenes, their stages looping until Next. | **MMD** - dances, poses, faces, the song and the dance's own camera. |
| ![Faces that sing along](docs/showcase-1.0.2/03-mmd-faces.jpg) | ![Placed camera shots](docs/showcase-1.0.2/04-placed-shots.jpg) |
| **Faces** - MMD lip sync and blinks on the face lane, each on its own curve. | **Shots** - cameras that stand still or follow someone, and give the view back when you move. |
| ![Swords drawn, shields taken up](docs/showcase-1.0.2/05-carried-objects.jpg) | ![Screen effects](docs/showcase-1.0.2/06-screen-effects.jpg) |
| **Objects** - a sword from the hip to a hand, a shield off the back, or handed to someone. | **Effects** - fades, flashes, tints, blur, focus and film bars, in SDR and HDR. |
| ![Every import, sorted](docs/showcase-1.0.2/07-sorted-by-kind.jpg) | ![For mod authors, SDK 3](docs/showcase-1.0.2/08-sdk.jpg) |
| **Play** - your imports sorted by kind, each list folding away. | **SDK 3** - cameras, carried objects and screen effects for other mods. |

## What it does NOT include

F.A.P.S does not include any animations, outfits, bodies or game files. It plays the animations you import or the packs you
install, on the characters already in your game. It does not change any game files on disk either; everything happens
in memory while the game runs and stops when you close it.

MMD motions (`.vmd`) and poses (`.vpd`) are read for the motion, its face keys and its camera, with the dance's own
song beside it: no MMD models, physics or props are used or included. Hand poses lie over a dance as they do in MMD.

Skyrim animations (`.hkx`) and SexLab, OStim and SexLab P+ scene files are read from the packs you already have, on
Skyrim Special Edition's own skeleton (from your Skyrim install, or beside the clips). A scene's sounds come along when
SexLab's, OStim's or OSoundtracks' own files are found on your computer. No Skyrim animations, sounds, packs or files are
included; creatures, props and strap-ons are not carried over yet.

Packs can film themselves too: placed camera shots that stand still or follow someone, cut in or glide, and hand the
camera back to you the moment you move. They can fade to black and back, flash, tint, blur or keep the focus on a
face (screen effects), and hand a sword from the hip to a hand or from one character to another (carried objects).

## Requirements

**Mandatory**
- **[Definitive Mod Manager (DMM)](https://www.nexusmods.com/crimsondesert/mods/633)** by
  [AerowynX](https://www.nexusmods.com/profile/AerowynX), for its ASI loader.

**Optional** (none of these are needed, F.A.P.S just works nicely with them)
- **[Two Reasons - Ultimate Full-body Physics](https://www.nexusmods.com/crimsondesert/mods/3636)** by
  [AlexeySova](https://www.nexusmods.com/profile/AlexeySova), or its
  **[Remake](https://www.nexusmods.com/crimsondesert/mods/4679)** by
  [Kendoins](https://www.nexusmods.com/crimsondesert/users/134425253): it springs from the pose F.A.P.S gives each
  character, holds and all.
- **[Instant Surgery - Ultimate Body Editor](https://www.nexusmods.com/crimsondesert/mods/3660)** by
  [AlexeySova](https://www.nexusmods.com/profile/AlexeySova), or its
  **[Remake](https://www.nexusmods.com/crimsondesert/mods/4678)** by
  [Kendoins](https://www.nexusmods.com/crimsondesert/users/134425253): bodies it reshapes are measured as drawn.
- **[Hex Appeal](https://www.nexusmods.com/crimsondesert/mods/4279)** by [TASx69](https://www.nexusmods.com/profile/TASx69)
  (mine): its witches' outfit actions show up in the Studio, and its shaped bodies are measured too.
- **[Dusk and Dawn - Witching Hour](https://www.nexusmods.com/crimsondesert/mods/4348)** by
  [Restius](https://www.nexusmods.com/profile/Restiuscaesar): its summoned witches can be cast in any role.

Nothing from these mods is included in F.A.P.S or copied into it. Install them from their own pages. F.A.P.S was checked in
game with the originals (Two Reasons 1.0.7, Instant Surgery 0.9.6) and with the remakes (Two Reasons Remake 1.0.3 with
F.A.P.S 1.0.5, Instant Surgery Remake 1.0.4 with 1.0.6).

## Install

1. Close Crimson Desert.
2. In DMM, **Mods > Import** the `FAPS-1.0.6.zip` file.
3. Under **ASI Mods**, make sure **FAPS** is switched on.
4. Start the game and press **numpad Enter**.

To update, import the new ZIP the same way. Your library, bodies and settings live in `bin64\FAPS\` and are kept.
Keys you changed in `FAPS.ini` (DMM's Config) are put back by the update: set them once more, in game this time, and they
stay.

## Keys

| Numpad | |
| --- | --- |
| **Enter** | Open F.A.P.S, or put every window away |
| **\*** | Play |
| **-** | Studio |
| **+** | Next: presses the scene's on-screen button |
| **/** | Play or pause; hold it to stop |
| **.** | Camera: while a scene plays, the free camera, then your own eyes, then each other role's, and back (with Num Lock on) |

While F.A.P.S is open the game gets no keys, mouse or controller from you, so reaching for a window never turns the
camera; close it with **Enter** to play. **Block game input while F.A.P.S is open** in Settings turns that off.

While a scene plays: the mouse looks around, **WASD** moves the camera, **Space** and **Ctrl** go up and down,
**Shift** is faster and **Alt** slower. With a window open, hold the right mouse button to look. In first person
(numpad **.**) the camera rides a character's head: the mouse looks round from there and a middle click looks straight
ahead again.

**No numpad?** Press **F11**. Until you have given **Menu** a key of your own it opens F.A.P.S too, with
its keys showing: click **Menu**'s key, then press one your keyboard has. Every key is changed the same way, and they are
kept in `bin64\FAPS\Settings.ini`, so updates leave them alone. F11 stops opening F.A.P.S once you have given Menu a
key, or opened F.A.P.S with Menu's own key, so another mod can use it. If F11 is no use to you, put a code for `Menu`
under `[Keys]` in `bin64\FAPS\Settings.ini` by hand with the game closed, such as `Menu=116` for F5 (Windows key
codes: F5 to F12 are 116 to 123, Insert 45, Home 36). See
[Settings: Keys](https://github.com/TAS-69/FAPS/wiki/Settings#keys) and
[Settings files](https://github.com/TAS-69/FAPS/wiki/Settings-Files#changing-the-keys).

## Is it safe for my game?

F.A.P.S finds every game address it uses by signature when the game starts, and checks them before touching anything. It
was built on Crimson Desert 2.06.01, and 1.0.6 was tested on **2.07.03 (Steam)**. On another build, if anything is missing,
F.A.P.S changes nothing in the game and the panel tells you; `bin64\FAPS.log` has the details. Although not every animation, rig and
mod combination has been tested, the
[stress test notes](docs/stress-test-0.6.0/NOTES.md) list what has been, with screenshots.

## For mod authors

Almost everything the windows do, another mod can do through the SDK in `SDK\include\faps.h`: play packs, press triggers,
cast characters, add holds and facial expressions while a scene plays, read and change every setting by name, register
your own timeline actions and listen for events. SDK 3 (1.0.2) adds the camera (rigs of your own, cuts to a pack's
shots), carried objects and screen effects. SDK 4 (1.0.4) adds scenes that leave the player to the game and walk along
with their cast, a hand held from outside the scene, and steps for a walking NPC. It is plain C with nothing to link. See the
[SDK quick start](https://github.com/TAS-69/FAPS/wiki/SDK-Quick-Start) and the
[full reference](https://github.com/TAS-69/FAPS/wiki/SDK-Reference). For a full worked mod (an interaction-wheel prompt,
a walk-along scene, the lot), the Hold Hands example and its source are on the
[Discord](https://discord.gg/fAFPPEDgpQ), free to pick up; I'm not maintaining it myself, and it doesn't find its wheel
prompt on the game's December 2026 updates.

## Building from source

You need Visual Studio 2026 or 2022 with the x64 C++ tools, and Python 3. Run `.\build.cmd` in the repository's folder:
it builds `FAPS.asi`, runs the offline tests and writes a dev package; `.\build.cmd release` builds the release package.
The tests read the installed game, so without it use `.\build.cmd notests`. 1.0.6 was built with Visual Studio 2026
(MSVC 14.52.37025). Details, and how to check a release against its source, are in
[Building from source](https://github.com/TAS-69/FAPS/wiki/Building-From-Source).

## Licence and credits

My own F.A.P.S code is released under the [Zero-Clause BSD licence](LICENSE): use it, change it, ship it, no need to ask.
Credit is welcome but not required. The third-party code built into `FAPS.asi` keeps its own licence, and every notice
is included in the package: MinHook (BSD 2-Clause), ufbx and cgltf (MIT), Dear ImGui (MIT), the camera and scene
layout from [World Builder](https://github.com/Moon-yungg/crimson-desert-world-builder) by Moon-yungg (MIT), the
overlay adapted from Trinity by XeTrinityz and Master Looter (MIT), and ModActivator's input layer (MIT-0).

Thank you for trying it, and have a great day
-TASx69
