# Installation

*Simple guide*

> **F.A.P.S does NOT add any animations to the game by itself.** It is a framework and tool: it plays animations you
> import, or packs made by other creators. Installed on its own, with nothing imported, there is nothing to play yet.

## What you need

| | |
| --- | --- |
| **Crimson Desert** | F.A.P.S 1.0.6 was built and tested on **2.07.03 (Steam)**. See [Other game versions](#other-game-versions) below. |
| **[Definitive Mod Manager (DMM)](https://www.nexusmods.com/crimsondesert/mods/633)** | By AerowynX. F.A.P.S is an ASI mod and uses DMM's ASI loader. |
| **Something to play** | An animation file (FBX, GLB, glTF or MMD's VMD) or a `.fapspack` from a pack author. |

Every other mod mentioned in this wiki is optional; see [Other mods](Other-Mods).

## Installing

1. Close Crimson Desert completely.
2. Open DMM and go to **Mods**. Choose **Import** and pick `FAPS-1.0.6.zip` (you do not need to unzip it).
3. Go to **ASI Mods** and make sure **FAPS** is switched on.
4. Start the game from DMM.
5. Once you are in the world, press **numpad Enter**. The F.A.P.S window opens.

**No numpad?** Press **F11** instead. Until you have given **Menu** a key of your own it opens F.A.P.S too, with its keys showing: click
**Menu**'s key, then press a key your keyboard has. F11 stops opening F.A.P.S once you have given Menu a key, or opened
it with Menu's own key (see [The emergency key](Settings#the-emergency-key)). A line at the top of the screen reminds
you of both keys for a few seconds after you load in.

If nothing opens, see [Troubleshooting](Troubleshooting-and-FAQ).

## Updating

Import the new ZIP in DMM the same way. If DMM shows **"Newer version in your mods folder: update"**, click it.

Your animations, packs, body settings and in-game settings are all kept: they live in `bin64\FAPS\`, which the update
does not touch. DMM does put `bin64\FAPS.ini` back as shipped on every update, which is exactly why F.A.P.S 1.0 keeps
everything you change in `bin64\FAPS\Settings.ini` instead (see [Settings files](Settings-Files)).

## Removing

Switch **FAPS** off under **ASI Mods**, or remove it under **Mods**. F.A.P.S changes nothing on disk in the game, so there is
nothing to undo. Your library stays in `bin64\FAPS\` in case you come back; delete that folder if you want it gone.

## Where F.A.P.S keeps things

Everything is in the game's `bin64` folder (for Steam, usually
`C:\Program Files (x86)\Steam\steamapps\common\Crimson Desert\bin64`).

| Path | What it is |
| --- | --- |
| `FAPS.asi` | The mod itself |
| `FAPS.ini` | The shipped defaults. Replaced on every update, so do not edit it |
| `FAPS.log` | What F.A.P.S did this session. Written fresh each time the game starts |
| `FAPS\Settings.ini` | Everything you changed: settings, keys, the Studio's place. Kept through updates |
| `FAPS\Packs\` | Your library: one folder per pack |
| `FAPS\Exports\` | Packs you exported to share |
| `FAPS\Drop animations here\` | Files put here are imported by themselves when the F.A.P.S window opens |
| `FAPS\Removed\` | Packs you removed from the library, in case it was a slip |
| `FAPS\Bodies.json` | Body settings for each character |
| `FAPS\Folders.json` | Your folders in Play |
| `FAPS\Library.json` | What you set for a pack without changing it: favourites, tags, casts, your own rules, looping, the MMD camera's correction |
| `FAPS\Languages\` | Language files of your own, if you made any (see [Languages](Languages)) |

## Other game versions

F.A.P.S finds every game address it uses by code signature when the game starts and checks them before changing anything.
If one it can't do without is missing on your game build (for example after a game update), F.A.P.S changes nothing in
the game and the F.A.P.S window says so. If only an extra is missing (the free camera, say, or hiding the HUD), that one is
off and the rest works. `bin64\FAPS.log` lists what was not found. In that case please wait for an update of F.A.P.S
rather than forcing it.

## Checking it loaded

Open `bin64\FAPS.log`. The first line says `FAPS 1.0.6.` for the release (a test build says `dev` after its number).
Lines after it say which addresses were found and which optional mods were seen.
