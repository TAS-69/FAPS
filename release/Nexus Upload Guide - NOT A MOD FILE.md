# F.A.P.S 1.0.3 - upload notes

A preparation guide, not part of the mod. Nothing has been uploaded anywhere automatically.

## 1.0.3: what to do on Nexus

1.0.3 is a fix release for faces: expressions no longer swell faces (Damiane's most of all), and MMD dances move only
the parts of the face their morphs move. Nothing else in the mod changed.

1. **Files > Upload**: `build\FAPS-1.0.3.zip` as a **Main file**, version **1.0.3**, with the file description below.
   Archive the 1.0.2 main file, or keep it under Old versions.
2. Upload `build\FAPS-SDK-1.0.3.zip` as an **Optional file**, version **1.0.3**. The SDK itself is unchanged (SDK 3);
   the new upload only keeps the numbers together. Archive the 1.0.2 SDK file.
3. Set the mod version to **1.0.3**.
4. In the description, add the **Fixed in 1.0.3** list above **New in 1.0.2**, and the brows/eyes/mouth wording on the
   **Expressions** line of Main features (both already in `Nexus Description.bbcode.txt`: paste the whole file).
5. Summary, images, requirements, licence and credits: unchanged from 1.0.2.
6. **Changelog** for 1.0.3 (Nexus's changelog field takes one line per entry):

   > Expressions no longer swell faces: each one now goes on over the face of the head the character actually wears (Damiane's was the worst, her face is narrower than the shared skeleton's). Ogres and other big faces are matched too.
   > MMD dances: a smirk, smiling brows, an eye smile or angry brows now moves only its own part of the face, at the dance's full strength, instead of putting on the game's whole smug or happy face.
   > A blink held shut no longer squeezes the whole face, and a smile's cheeks now give way to an open mouth during lip sync.
   > Damiane and Kliff now wear their own expressions; everyone else keeps the faces of their kind.
   > Two of the game's own face clips carry a broken track (the men's blink throws the ears 1.7 m away); F.A.P.S now leaves those bones alone.
   > Studio: + Animation keeps an MMD file's faces and camera, and a face block can keep to the brows, the eyes or the mouth.
   > MMD dances imported with 1.0.2 keep their old whole-face blocks: import the dance again for the new faces.

7. Reply to the Damiane face report with `Reply - VMD faces swell Damiane.txt` once 1.0.3 is up.

## Files

| File | Nexus category | Who needs it |
| --- | --- | --- |
| `build\FAPS-1.0.3.zip` | **Main files** | Everyone. It is the whole mod: `FAPS.asi`, `FAPS.ini`, README, CHANGELOG, LICENSE, the SDK and every third-party notice |
| `build\FAPS-SDK-1.0.3.zip` | **Optional files** | Mod authors only. Unchanged SDK 3: `faps.h`, the four examples, a README and the 0BSD licence. Not a mod |

Use **1.0.3** as the file version for both, and as the mod version. The dev number (0.6.x) is never shown on Nexus.
`build.cmd release` writes both ZIPs.

Suggested file description for the main file (same as 1.0.2):

> The whole mod: import the ZIP in DMM and switch FAPS on under ASI Mods. F.A.P.S adds no animations by itself; it plays
> what you import or install. The SDK for mod authors is in the SDK folder inside, and as its own download.

Suggested file description for the SDK (same as 1.0.2):

> For mod authors: the F.A.P.S SDK 3 (faps.h) and four example mods, plain C with nothing to link. This is NOT a mod
> and players do not need it; it is the same SDK as in the main download's SDK folder. Zero-Clause BSD.

## What changed since 1.0.2 (checked against the v1.0.2 tag)

Only face and expression handling, and the MMD import that feeds it:

- `core/mmd.*`: MMD morphs mapped to parts of the game's faces (brows, eyes, mouth) instead of whole faces.
- `core/motion.*`, `game/stage.cpp`, `game/pose.cpp`: the expression pipeline - heads read from the game's files and
  matched to the face each character wears, expressions put on over that head, only the bones a clip moves, Damiane's
  and Kliff's own clips, broken tracks left out. These apply to every expression (packs, the Studio, the SDK), not only
  MMD ones.
- `core/rig.*`: the skeleton reader keeps each bone's second parent from the skeleton file, which only the head
  matching uses (it let ogres' heads be read whole).
- `core/pack.*`: a face block's optional `part` (packs without it read and write as before).
- `ui/builder.cpp`, `ui/menu.cpp`, `game/library.*`: the Studio's face-lane part choice, and + Animation keeping an MMD
  file's faces and camera.
- Tests for all of the above. Nothing in holds, physics, cameras, screen effects, Skyrim import, input or the SDK.

## Before publishing

- [x] `build.cmd release` passes every test (2026-12-07 15:53, all 10 suites; `FAPS.asi` sha256 b65009de6d920d8a...).
- [x] The zip imported through DMM and checked in game by TASx69 (2026-12-07): "Verified working". Faces checked on
      Damiane, Kliff, a female soldier, a witch, townsfolk and an ogre during the dev rounds (0.6.69).
- [ ] DMM shows FAPS 1.0.3 by TASx69, and `FAPS.asi`'s file properties say 1.0.3.
- [ ] GitHub: commit, tag v1.0.3 and release (both zips attached), and push the wiki from `docs\wiki` if it changed.
- [ ] After publishing: `python tools\version.py published` moves the release number on to 1.0.4 for next time.
