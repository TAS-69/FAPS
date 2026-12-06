# F.A.P.S 1.0.2 - upload notes

A preparation guide, not part of the mod. Nothing has been uploaded anywhere automatically.

## 1.0.2: what to do on Nexus

1.0.2 is a feature release: Skyrim animations, MikuMikuDance with its faces, song and camera, placed camera shots,
carried objects, screen effects and SDK 3, plus the fixes from a long round of testing.

1. **Files > Upload**: `build\FAPS-1.0.2.zip` as a **Main file**, version **1.0.2**, with the file description below.
   Archive the 1.0.1 main file, or keep it under Old versions.
2. Upload `build\FAPS-SDK-1.0.2.zip` as an **Optional file**, version **1.0.2** (SDK 3: the camera, carried objects and
   screen effects, and a fourth example). Archive the 1.0.1 SDK file.
3. Set the mod version to **1.0.2**.
4. Paste `Nexus Description.bbcode.txt` in place of the whole description. It is the live page as it stood on
   2026-12-06 (the Nexus-hosted banner, the boxed note, the Discord paragraph, your install wording, the shorter
   licence ending) with 1.0.2 added: a **New in 1.0.2** list, MMD and Skyrim in the boxed note and in "does NOT
   include" (the live page still said MMD is not played), the Studio's new lanes, a **No numpad?** section under
   Keys, a line for when DMM lists F.A.P.S more than once, SDK 3 with four examples, and the known limits (the rare
   crash included). 13,006 characters, every tag closed.
5. Replace the **Summary** (below) and add the eight new images (below).
6. **Changelog** for 1.0.2 (Nexus's changelog field takes one line per entry):

   > Skyrim animations: import Skyrim SE HKX clips, and SexLab, OStim and SexLab P+ scenes from the packs you already have. Each actor is a character and each stage loops until Next.
   > MikuMikuDance: VMD dances and VPD poses, with lip sync, blinks and smiles on the face lane, the dance's song kept in time, and its camera on a Camera lane.
   > Placed camera shots: cameras that stand still, follow someone or keep a face in view, cut or glide in, and give the view back the moment you move.
   > Carried objects: a sword from the hip to a hand, a shield off the back, or a weapon handed to someone else.
   > Screen effects: fades, flashes, tints, colour, blur, focus, vignette and film bars, in SDR and HDR (Settings > Screen effects turns them off).
   > Play window: imports sorted by kind (FBX, GLB, MMD, Skyrim HKX, SexLab...), each list folding away.
   > Parts know whose they are: a woman's part goes to a woman nearby, and Plays in the Body panel says which parts a character takes.
   > A partner moved from far off now arrives before the scene starts, and short moves to a mark hold.
   > A scene that was playing when the game crashed has its changes (outfits included) put back the next time you load in.
   > Weapons and gear no longer flash on for a moment while a scene hides them.
   > Children are never cast, whoever is standing nearby.
   > Show outfit now brings back what Hide outfit took, and an MMD camera keeps filming after its dancer stops.
   > A fault inside the game's own part switch or AI hold is now written to FAPS.log, and F.A.P.S stops using that call for the session.
   > Blender Rigify exports import, deform bones only or the full rig.
   > SDK 3: the camera (rigs of your own, cuts to a pack's shots), carried objects and screen effects for other mods.

7. Reply to Lockheart23's no-numpad question with `Nexus reply - no numpad.txt` (it works on 1.0.1 too).
8. Reply to nsfwseeker77's Mixamo question (06 Dec, 7:59 PM) with `Nexus reply - Mixamo rigs.txt`. Its answers were
   checked against the importer's own name matching (mixamorig:LeftArm, Arm.L and mixamorig2:LeftArm are read;
   LeftArm.L, with the side said twice, and mixamorig2_LeftArm are not).

## Files

| File | Nexus category | Who needs it |
| --- | --- | --- |
| `build\FAPS-1.0.2.zip` | **Main files** | Everyone. It is the whole mod: `FAPS.asi`, `FAPS.ini`, README, CHANGELOG, LICENSE, the SDK (`SDK\include\faps.h`, four examples, its README) and every third-party notice |
| `build\FAPS-SDK-1.0.2.zip` | **Optional files** | Mod authors only. `faps.h`, the four examples, a README and the 0BSD licence. Not a mod: no `mod.json`, nothing to install, and players do not need it |

Use **1.0.2** as the file version for both, and as the mod version. The dev number (0.6.x) is never shown on Nexus.
`build.cmd release` writes both ZIPs.

Suggested file description for the main file:

> The whole mod: import the ZIP in DMM and switch FAPS on under ASI Mods. F.A.P.S adds no animations by itself; it plays
> what you import or install. The SDK for mod authors is in the SDK folder inside, and as its own download.

Suggested file description for the SDK:

> For mod authors: the F.A.P.S SDK 3 (faps.h) and four example mods, plain C with nothing to link. This is NOT a mod
> and players do not need it; it is the same SDK as in the main download's SDK folder. Zero-Clause BSD.

The source does not need a separate download: it is on GitHub (https://github.com/TAS-69/FAPS).

## Page

- **Name**: F.A.P.S - Framework for Animation and Posing Systems
- **Summary** (short description, 255 characters at most):

  > A framework and tool for creators: play FBX/GLB/glTF, MMD and Skyrim (SexLab/OStim) animations on anyone, build
  > multi-character scenes with cameras and effects in an in-game Studio, holds that actually hold, and an SDK. Adds no
  > animations by itself.

  (249 characters. The 1.0.1 one it replaces: "A framework and tool for creators: play FBX/GLB/glTF animations on
  anyone, build multi-character scenes in an in-game Studio, holds that actually hold, and an SDK for mod authors. Adds
  no animations by itself.")

- **Description**: paste `Nexus Description.bbcode.txt`.
- **Category**, **tags**, **disclosure tags** and **adult content**: as for 1.0.0 (Utilities; animation, framework,
  tools, modders resource, posing; AI-Generated Content, and AI Media for the generated art; adult content for the
  banner and logo).

## Images

Keep the 1.0.0 images (banner first, then `docs\showcase\01` to `11`). Add the 1.0.2 cards after them, in this order:

1. `docs\showcase-1.0.2\01-skyrim-animations.jpg` - Skyrim Animations, Imported
2. `docs\showcase-1.0.2\02-mmd-dances.jpg` - MikuMikuDance, Camera And All
3. `docs\showcase-1.0.2\03-mmd-faces.jpg` - Faces That Sing Along
4. `docs\showcase-1.0.2\04-placed-shots.jpg` - Placed Camera Shots
5. `docs\showcase-1.0.2\05-carried-objects.jpg` - Swords Drawn, Shields Taken Up
6. `docs\showcase-1.0.2\06-screen-effects.jpg` - Screen Effects
7. `docs\showcase-1.0.2\07-sorted-by-kind.jpg` - Every Import, Sorted
8. `docs\showcase-1.0.2\08-sdk.jpg` - For Mod Authors (SDK 3)

They are drawn by `python tools\showcase\make_cards.py --set 1.0.2` from the in-game captures in `docs\screens-1.0.2`
(kept locally, not in git).

## Requirements to add on Nexus

Unchanged: **Required**: [Definitive Mod Manager (DMM)](https://www.nexusmods.com/crimsondesert/mods/633), "for its ASI
loader". Two Reasons, Instant Surgery (and their remakes), Hex Appeal and Dusk and Dawn - Witching Hour stay optional.

## Licence, credits and permissions

Unchanged from 1.0.0: `Nexus License.txt` for the permissions / Author notes field, `Nexus Credits.txt` for the File
credits field, and the same permissive settings (all allowed; 0BSD for my own code, notices kept for the libraries).

## Before publishing

- [ ] 1.0.2: `build.cmd release` passes every test.
- [ ] 1.0.2: FAPS.asi installed through DMM and checked in game: the log says `FAPS 1.0.2.` and has none of the
      developer lines (`[move]`, `[hold]`, `[objects]`, `[outfit]`...); Advanced has no Developer sections; a scene plays,
      the Studio's object block has no Physics box.
- [ ] DMM shows FAPS 1.0.2 by TASx69, and `FAPS.asi`'s file properties say 1.0.2.
- [ ] GitHub: commit, tag v1.0.2 and release (both zips attached), and push the wiki from `docs\wiki`
      (`python tools\wiki_sync.py <wiki clone>`), so the description's links and the README's new cards load.
- [ ] After publishing: `python tools\version.py published` moves the release number on to 1.0.3 for next time.
