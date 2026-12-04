# Importing animations

*Simple at the top, details below.*

## What you can import

| Format | Notes |
| --- | --- |
| **FBX** (`.fbx`) | Binary or ASCII. The animation must be baked into the file (most exporters do this by default) |
| **GLB** (`.glb`) | Binary glTF 2.0 |
| **glTF** (`.gltf`) | glTF 2.0 with its `.bin` beside it |

The file needs a humanoid skeleton and at least one animation. A mesh is not needed; F.A.P.S only reads the skeleton and
its motion. F.A.P.S does not play MMD (`.vmd`) motions.

## Where animations come from

Anything that exports one of the formats above: Mixamo, Blender, Cascadeur, motion capture tools, Unreal and Unity
exports, VRM tools, 3ds Max, and so on. Please respect the licence of whatever you download, especially before you
share a pack made from it.

## Importing

- **Play > Import animation**, or **Studio > + Animation** (which adds it to the pack you are editing, at the playhead).
- Or put files in `bin64\FAPS\Drop animations here`: they are imported the next time the F.A.P.S window opens, and
  remembered so the same file is not imported twice.

Each import is converted and kept in the library (`bin64\FAPS\Packs\<pack>\motions`), so you can delete or move the
original file afterwards.

### Several files at once

F.A.P.S asks:

- **Together, in sync**: one pack, each file one character, all starting together. For duets and group scenes exported
  as separate files. Only each file's first take is used.
- **Separately**: one pack per file.

### Several characters in one file

A file whose skeletons are animated together (a duet exported as one file) becomes one character per skeleton, in one
pack, standing where the file puts them (**Shared space**). Up to eight.

### Several takes in one file

From **Import animation**, every take is added, one after another on the timeline. From the Studio's **+ Animation**,
the first take is added and the window says the file has more.

## What F.A.P.S does with an animation

**Any common skeleton.** Joints are recognised by name, not by order: Mixamo (`mixamorig:`), Blender and Rigify,
Unreal, Unity, VRM (`J_Bip_`), 3ds Max Biped (`Bip01`, `Bip001`), Character Creator (`CC_Base_`) and plain names such
as `Hips`, `Spine`, `LeftUpperArm`.

**A neutral starting point.** The file's most neutral rest pose is used: its skin bind pose, else its bind pose, else
its joint orientations, else its nodes' defaults. Both the file's skeleton and the game's are brought to one reference
stance, so a **T-pose** or **A-pose** file lands exactly on the game's bent-armed skeletons.

**Any build.** Turns come from the file; lengths and scale come from the character as drawn, so presets, sliders and
mods that reshape the skeleton are followed. Characters animated together are fitted at one scale, so a duet stays
together (Advanced > Fitting > **Characters share one scale**).

**Contacts, not angles.** Whatever holds the body up in the file holds it up here: feet, hands, knees, elbows, back or
head. Planted feet stay planted, a handstand stands on its hands, lying down lies on the floor. Hands keep touching the
body, and the partner, that they touch in the file (**Hands reach partners** in [Settings](Settings)).

**The game's own helpers.** The pose goes in before the game runs its twist, knee, elbow and muscle bones, so it drives
them as it does for its own animations.

**One clock.** Every character, sound and action reads the same moment, taken once a game frame. A sound marked **Keeps
the time** leads it, so the animation follows the music exactly.

**Sampling.** Animations are baked at 60 samples a second (30 for clips over two and a half minutes) and interpolated
between them. A single animation can be up to 30 minutes long.

## Tips for clean results

- **Export with the animation baked**, at the frame rate you made it at. F.A.P.S reads keys as they are; no need to
  resample.
- **Root motion**: if the hips travel in the file, the character travels in the scene. To walk on the spot, tick
  **Stay in place** on the clip in the Studio.
- **Mixamo**: "Without Skin" is fine and smaller. "In Place" keeps a walk on the spot.
- **Blender**: Rigify exports work as they are (the `DEF-` bones are recognised). Apply scale on the armature before
  exporting, and use FBX's "Bake animation" or glTF's default export.
- **Floors**: F.A.P.S takes the floor as the flat ground under the first character. Slopes and stairs are not followed
  yet, so play lying and kneeling scenes on flat ground.
- **Hands through bodies?** If the character's replacement body is fuller than their skeleton suggests, set
  [Body](Bodies).

## When an import fails

The window says why. The common ones:

| Message | What to do |
| --- | --- |
| "The FBX holds no animation. Export it with baked animation." | Re-export with the animation baked in |
| "The glTF holds no animation." | Export with animations included |
| "A glTF buffer is missing. Keep its buffers beside it, or export a GLB." | Put the `.bin` next to the `.gltf`, or export a single `.glb` |
| "...too many nodes or takes" | Over 32,768 nodes or 64 takes: split the file |
| "An animation is longer than 30 minutes or has invalid times." | Trim it, or split it into several takes |
| "No humanoid skeleton was found. Export the deform bones with recognisable names." | The joint names are not recognised: export the deform bones, named in a common convention (Mixamo or Unity names work well) |

Not every rig and exporter out there has been tested, so if a file does not come out right, the log (`bin64\FAPS.log`)
says what was recognised, and an issue on GitHub with the file's source is welcome.
