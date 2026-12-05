# F.A.P.S 1.0.1 - upload notes

A preparation guide, not part of the mod. Nothing has been uploaded anywhere automatically.

## 1.0.1: what to do on Nexus

1.0.1 is a fix release on top of 1.0.0. The page itself stays as it is, apart from the description (below).

1. **Files > Upload**: `build\FAPS-1.0.1.zip` as a **Main file**, version **1.0.1**, with the same file description as
   1.0.0 (below). Archive the 1.0.0 main file, or keep it under Old versions.
2. Upload `build\FAPS-SDK-1.0.1.zip` as an **Optional file**, version **1.0.1**. The SDK itself has not changed; this
   keeps the numbers together. Archive the 1.0.0 SDK file.
3. Set the mod version to **1.0.1**.
4. Paste `Nexus Description.bbcode.txt` again: it now says 60 m where it said 25 m, and how the menu holds the game's
   input.
5. **Changelog** for 1.0.1 (Nexus's changelog field takes one line per entry):

   > Playing as Damiane or Oongka works: the character list was empty (or had Kliff as the player) and scenes waited for someone forever. F.A.P.S now asks the game who is actually being played.
   > The player in the character list says who you are playing, e.g. Player (Damiane). Kliff, Damiane and Oongka as NPCs are listed by name.
   > The character lists reach 60 m instead of 25 m, so the whole camp turns up. Settings > List characters within sets how far (10 to 200 m).
   > While F.A.P.S is open the game gets no keys, mouse or controller, so reaching for a window no longer spins the camera. Settings > Block game input while F.A.P.S is open turns it off.
   > The Play button under a scene's name in the main window works again (it was quietly pressing a different Play button).

6. Reply to the comment that reported the two bugs, once the file is up.

## Files

| File | Nexus category | Who needs it |
| --- | --- | --- |
| `build\FAPS-1.0.1.zip` | **Main files** | Everyone. It is the whole mod: `FAPS.asi`, `FAPS.ini`, README, CHANGELOG, LICENSE, the SDK (`SDK\include\faps.h`, three examples, its README) and every third-party notice |
| `build\FAPS-SDK-1.0.1.zip` | **Optional files** | Mod authors only. `faps.h`, the three examples, a README and the 0BSD licence. Not a mod: no `mod.json`, nothing to install, and players do not need it |

Use **1.0.1** as the file version for both, and as the mod version. The dev number (0.6.x) is never shown on Nexus.
`python package.py --release` (or `build.cmd release`) writes both ZIPs.

Suggested file description for the main file:

> The whole mod: import the ZIP in DMM and switch FAPS on under ASI Mods. F.A.P.S adds no animations by itself; it plays
> what you import or install. The SDK for mod authors is in the SDK folder inside, and as its own download.

Suggested file description for the SDK:

> For mod authors: the F.A.P.S SDK 2 (faps.h) and three example mods, plain C with nothing to link. This is NOT a mod
> and players do not need it; it is the same SDK as in the main download's SDK folder. Zero-Clause BSD.

The source does not need a separate download: it is on GitHub (https://github.com/TAS-69/FAPS).

## Page

- **Name**: F.A.P.S - Framework for Animation and Posing Systems
- **Summary** (short description, 255 characters at most):

  > A framework and tool for creators: play FBX/GLB/glTF animations on anyone, build multi-character scenes in an in-game
  > Studio, holds that actually hold, and an SDK for mod authors. Adds no animations by itself.

- **Description**: paste `Nexus Description.bbcode.txt`. Its banner points at the GitHub copy
  (`docs/assets/banner.jpg`), which works once the repository is pushed; or upload the banner to the page first and
  swap in its Nexus image URL.
- **Category**: Utilities (or Animation, if the game's Nexus has one).
- **Tags**: animation, framework, tools, modders resource, posing.
- **Disclosure tags** (as for Hex Appeal): **AI-Generated Content**, since much of the implementation was generated;
  **AI Media** as well if the banner and logo art were generated. See the current
  [tagging rules](https://help.nexusmods.com/article/28-file-submission-guidelines).
- **Adult content**: the banner and the in-game logo show a suggestive, partly nude illustration, so mark the page as
  adult content. F.A.P.S itself ships no adult animations; packs people share might have them.

## Images

Upload in this order (the first is the page's main image):

1. `docs\assets\banner.jpg`
2. `docs\showcase\01-pose-animate-stage.jpg` - Pose, Animate, Stage Scenes
3. `docs\showcase\02-cast-anyone.jpg` - Cast Anyone Nearby
4. `docs\showcase\03-outfits.jpg` - Outfits, Part By Part
5. `docs\showcase\04-body-fitting.jpg` - Every Body Fits
6. `docs\showcase\05-studio.jpg` - The Studio
7. `docs\showcase\06-holds.jpg` - Holds That Actually Hold
8. `docs\showcase\07-fade-while-playing.jpg` - Out Of The Way
9. `docs\showcase\08-free-camera.jpg` - Free Camera
10. `docs\showcase\09-every-setting.jpg` - Every Setting, In Game
11. `docs\showcase\10-other-mods.jpg` - Plays Nicely With Others
12. `docs\showcase\11-sdk.jpg` - For Mod Authors

The cards are drawn by `tools\showcase\make_cards.py` from in-game screenshots; run it again after replacing a screenshot.

## Requirements to add on Nexus

**Required**: [Definitive Mod Manager (DMM)](https://www.nexusmods.com/crimsondesert/mods/633), "for its ASI loader".

Do not mark Two Reasons, Instant Surgery (or their remakes), Hex Appeal or Dusk and Dawn - Witching Hour as
requirements; they are optional and described as such on the page.

## Licence and credits text

Only the description takes BBCode; these two are plain text.

- `Nexus License.txt`: the licence, for the permissions / Author notes field. The part above "FULL LICENCE TEXTS" stands
  on its own; below it are the 0BSD text and every third-party licence in full, read from the package's NOTICE files. If
  the field is too short for all of it, stop at that line: the full texts are in the package anyway.
- `Nexus Credits.txt`: the open-source code F.A.P.S uses or repurposes, for the File credits field. Mods visible in
  screenshots are not credited: none of their assets are in F.A.P.S.

## Permissions

Use custom permissions / Author notes. F.A.P.S ships no game assets and no other creators' files, so the code settings can
be permissive throughout:

| Field | Setting |
| --- | --- |
| Other users' assets | All assets are mine, or openly licensed libraries whose notices are included |
| Upload permission | Allowed |
| Modification permission | Allowed |
| Conversion permission | Allowed |
| Asset use permission | Allowed |
| Use in sold files | Allowed (0BSD) |
| Use in files earning Donation Points | Allowed |

Author notes:

> My original F.A.P.S code, SDK and examples are released under the Zero-Clause BSD licence (0BSD). You may use, copy,
> modify and redistribute them, including commercially, without asking me. Credit is welcome but is not a condition.
> Please keep the notices of the included third-party libraries (MinHook, ufbx, cgltf, Dear ImGui, World Builder,
> Trinity / Master Looter, ModActivator). F.A.P.S includes no game files, animations or other mods; packs people share
> keep their own rights.

## Before publishing

- [x] `build.cmd release` passed every test.
- [x] FAPS-1.0.0.zip installed through DMM and checked in game (2026-12-04): the log says `FAPS 1.0.0.`, no frame
      logging, a scene plays and fades the windows, settings changed in game land in `bin64\FAPS\Settings.ini` and come
      out again when set back, the game closes cleanly.
- [x] DMM shows FAPS 1.0.0 by TASx69 (mod.json), and `FAPS.asi`'s file properties say 1.0.0 and TASx69.
- [x] GitHub repository and wiki pushed (2026-12-04); the description's links and banner load.
- [x] 1.0.1: `build.cmd release` passed every test (2026-12-05).
- [x] 1.0.1: FAPS.asi installed through DMM and checked in game (2026-12-05): the log says `FAPS 1.0.1.`; played as
      Damiane at the camp with Kliff standing a kilometre away, the list said Player (Damiane) and Dancing Twerk played
      on her; switching between Kliff and Damiane followed straight away; in Hernand the list reached people 59 m off;
      with F.A.P.S open, sweeping the pointer over the game left the camera where it was.
- [x] 1.0.1: GitHub repository and wiki pushed (2026-12-05).
- [ ] After publishing: `python tools\version.py published` moves the release number on to 1.0.2 for next time.
