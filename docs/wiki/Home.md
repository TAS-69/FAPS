![F.A.P.S - Framework for Animation and Posing Systems](images/banner.jpg)

# Welcome to the F.A.P.S wiki

> **F.A.P.S does NOT add any animations to the game by itself.** It is a framework and a tool for creators and mod
> authors. It plays animations you import, or packs other creators have made, and it gives other mods an SDK to build
> on. Installed on its own, with nothing imported, there is nothing for it to play.

F.A.P.S (Framework for Animation and Posing Systems) lets you play animations on the characters of Crimson Desert, build
multi-character scenes on a timeline, and share them as packs. Holds between characters are solved on F.A.P.S's own
simulated skeletons, so a hand on a wrist stays on the wrist, whatever the two bodies look like.

This wiki has two kinds of page:

- **Simple guides** get you from nothing to a playing scene, one step at a time. Start here if you just want to use it.
- **Advanced guides** explain every switch, every number and every call, for when you want to know exactly what is going
  on, tune it, or build something on top of it.

Version covered: **F.A.P.S 1.0.6** on Crimson Desert 2.07.03 (Steam).

## Simple guides

| Page | What it covers |
| --- | --- |
| [Installation](Installation) | What you need, installing with DMM, updating, removing |
| [Quick start](Quick-Start) | Your first scene in a couple of minutes |
| [Keys and controls](Keys-and-Controls) | Every key, the free camera, the Studio's mouse and keyboard |
| [The Play window](Play-Window) | Library, importing, casting, playing, what happens at the end |
| [Outfits](Outfits) | Hiding and showing what characters wear and carry |
| [Bodies](Bodies) | Fitting fuller replacement bodies, and shaping mods |
| [Languages](Languages) | German, French and Chinese windows, and adding your own language |
| [Your first pack in the Studio](Studio-Basics) | Making a scene of your own, step by step |
| [Troubleshooting and FAQ](Troubleshooting-and-FAQ) | When something does not do what you expected |

## Advanced guides

| Page | What it covers |
| --- | --- |
| [The Studio in full](Studio) | Every button, lane and control of the timeline |
| [Sections and triggers](Sections-and-Triggers) | Stages that loop or wait for a button, speed curves, button wording |
| [Holds](Holds) | Every hold setting, the 32 body spots, who leads, Find holds |
| [Expressions](Expressions) | The 18 faces, strength, fades and easing |
| [MMD motions and cameras](MMD-Motions-and-Cameras) | VMD and VPD files, their faces, and MMD cameras directing the free camera |
| [Skyrim animations](Skyrim-Animations) | Step by step: XP32's skeleton, where it goes, and importing SexLab, OStim and P+ packs |
| [Cameras and shots](Cameras-and-Shots) | The free camera, first person, hiding the HUD, and placed shots |
| [Carried objects](Carried-Objects) | Swords, shields and what hands hold, moved to a hand or handed over |
| [Screen effects](Screen-Effects) | Fades, flashes, colour, blur and focus over the picture |
| [Actions](Actions) | Outfit and part changes on the timeline, and other mods' actions |
| [The simulated skeleton](Simulated-Skeleton) | How holds, joint limits, gravity and the floor are solved |
| [Settings](Settings) | The Settings window and Holds and bodies, every setting explained |
| [Advanced settings](Advanced-Settings) | Rotation limits, solver, buffers, easing, fitting and faces |
| [Settings files](Settings-Files) | `FAPS.ini`, `Settings.ini`, changing keys, every INI key |
| [Importing animations](Importing-Animations) | Formats, rigs, rest poses, retargeting, contacts and tips |
| [Packs and the library](Packs) | Folders, sharing packs, and the `pack.json` format |
| [Other mods](Other-Mods) | Two Reasons and Instant Surgery (and their remakes), Hex Appeal, Dusk and Dawn - Witching Hour |
| [Versioning](Versioning) | Dev and release numbers |
| [Building from source](Building-From-Source) | Building, tests and the tools in the repository |

## For mod authors

| Page | What it covers |
| --- | --- |
| [SDK quick start](SDK-Quick-Start) | Finding F.A.P.S from your mod, the first calls, threads and versions |
| [SDK reference](SDK-Reference) | Every call, structure and constant in `faps.h` |
| [SDK events](SDK-Events) | Listeners, events, their details and their order |
| [SDK examples](SDK-Examples) | The five examples explained, plus recipes |

## What F.A.P.S does NOT include

No animations, outfits, bodies or game files are included. F.A.P.S plays what you import or install, on characters already
in your game, and it changes nothing on disk: everything happens in memory while the game runs.

[Credits and licence](Credits-and-Licence)
