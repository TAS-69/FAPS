# Importing animations

*Simple at the top, details below.*

## What you can import

| Format | Notes |
| --- | --- |
| **FBX** (`.fbx`) | Binary or ASCII. The animation must be baked into the file (most exporters do this by default) |
| **GLB** (`.glb`) | Binary glTF 2.0 |
| **glTF** (`.gltf`) | glTF 2.0 with its `.bin` beside it |
| **VMD** (`.vmd`) | MikuMikuDance motions, with their face keys, cameras and the dance's song. See [MMD motions and cameras](MMD-Motions-and-Cameras) |
| **VPD** (`.vpd`) | MikuMikuDance poses |
| **HKX** (`.hkx`) | Skyrim Special Edition animations. See [Skyrim animations](#skyrim-animations) |
| **SexLab scene lists** (`.json`) | A SexLab Animation Loader pack's `SLAnims\json\*.json`: every scene in it becomes a pack. See [Skyrim animations](#skyrim-animations) |

The file needs a humanoid skeleton and at least one animation. A mesh is not needed; F.A.P.S only reads the skeleton and
its motion (an FBX from Blender is the one place a mesh helps: see [Exporting from Blender](#exporting-from-blender)).
MMD files carry no skeleton, so F.A.P.S poses a standard MMD skeleton of its own for them. Skyrim's clips carry none
either; F.A.P.S reads Skyrim's own.

## Where animations come from

Anything that exports one of the formats above: Mixamo, Blender, Cascadeur, motion capture tools, Unreal and Unity
exports, VRM tools, 3ds Max, MikuMikuDance and its many dance motions, and so on. Please respect the licence of whatever you download, especially before you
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
its joint orientations, else its nodes' defaults. A file with no bind pose whose nodes plainly rest in a frame of the
animation (kneeling, lying, lopsided: whatever was showing when it was exported) has its own animation searched for a
frame that is a rest pose, standing straight on flat feet and the same on both sides, and that is taken. Where there is
none, the rest pose is worked out from the skeleton's own shape, which never changes while it moves: where each joint
sits on the next says where every limb points, the hip and shoulder joints say what is level, and the knees and toes
say which side is the left. That gives a person's stance, so a skeleton built like an animal's keeps the pose its nodes
rest in instead. Both the file's skeleton and the game's are brought to one reference stance, so a **T-pose** or
**A-pose** file lands exactly on the game's bent-armed skeletons.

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
- **Blender**: any armature with recognisable bone names works; Rigify is not needed. A Rigify rig exports as it is:
  F.A.P.S reads its deform (`DEF-`) bones and leaves its controls, mechanism bones and widgets alone, so "Only Deform
  Bones" is tidier but not required. Apply scale on the armature before exporting, turn "Add Leaf Bones" off, and use
  FBX's "Bake Animation" or glTF's default export. The settings that matter are under
  [Exporting from Blender](#exporting-from-blender).
- **Floors**: F.A.P.S takes the floor as the flat ground under the first character. Slopes and stairs are not followed
  yet, so play lying and kneeling scenes on flat ground.
- **Hands through bodies?** If the character's replacement body is fuller than their skeleton suggests, set
  [Body](Bodies).

## Exporting from Blender

One simple character was exported from Blender (5.3) 140 ways and read back pose by pose. What came of it:

- **GLB is the safe choice.** Blender writes the character's real rest pose into a GLB whatever frame is showing. One
  character with one action needs nothing changed; leave **+Y Up** ticked.
- **An FBX of the armature alone has no rest pose.** It rests in whatever frame is showing when you press Export, and
  a kneeling or turned frame used to come in with every pose reversed or turned. F.A.P.S now does without one: it
  looks through the animation for a frame that is a rest pose (standing straight on flat feet, the same on both
  sides), and where there is none (a kneeling loop, a single pose, a dance whose first frame was showing) it works the
  rest pose out from the skeleton's own shape, standing as a person does. Arms, legs and hands then come in as you
  posed them, and a lean, a bow or lying down is kept, whichever frame was showing. The character is taken to be made
  facing the front of its armature (-Y in Blender, where most rigs face), so a scene that begins with its back turned
  begins that way here too.
- **What still wants the mesh, or GLB.** A skeleton's shape does not hold the curve its maker gave the back or how
  the shoulders lie at rest. Worked out from the shape, the back and head can sit up to 8 degrees off on a Mixamo
  skeleton (the neck of some rigs 15), the shoulders 10 to 15, and the feet as much where the character never stands
  flat on them. To have those exact too, select the body mesh together with the armature, or export GLB. Always do that
  for an animal, for a character made hunched, crouched or facing another way, and for a skeleton without toe bones
  that never stands: a shape says too little of those.
- **Bake Animation** (FBX) or **Sampling Animations** (glTF) on. Keys on IK controls only reach the body's own bones
  that way; without it the limbs stay in the rest pose.
- **Pose Position, not Rest Position** (the armature's Data tab) when you export. In Rest Position Blender writes the
  rest pose into every frame and nothing moves.
- **One action.** Blender exports every action in the file, and each comes in as a take, one after another. Delete or
  unlink the ones you don't want, or export with glTF's Animation mode **Active Actions merged** (FBX: **All Actions**
  and **NLA Strips** off). The same settings keep two characters in one file moving together.
- **No negative scale** on the armature; apply rotation and scale (Ctrl+A) before animating, and mirror a pose with
  Paste Flipped. A skeleton whose `.L` bones are on its right plays as the bones are named, the mirror image of what
  Blender shows. Keep the toe bones: they tell F.A.P.S which way a character faces. To lay a character down, turn its
  root or hips bone, not the armature object.
- **Control bones**: name IK targets and poles with a prefix (`IK_`, `POLE_`, `CTRL_`) rather than a bare `knee`,
  `elbow`, `ankle`, `wrist`, `hips` or `pelvis`, and keep the thighs and the spine parented under the hips bone. "Only
  Deform Bones" is fine either way.

The import's note says when a file had to be read around: no rest pose, a skeleton mirrored against its bone names, a
scene left Z-up (it is stood up), an animation that never leaves its rest pose, or one that only keys bones outside the
body.

## Skyrim animations

F.A.P.S reads Skyrim Special Edition's animation files itself, with no converter in between. For the step-by-step
setup (getting XP32's skeleton, where it goes, what to import) see [Skyrim animations](Skyrim-Animations).

- **A clip** (`.hkx`): import it like any other animation. Spline-compressed and uncompressed clips both read, fingers
  included, and the clip is fitted to each Crimson Desert body as any animation is.
- **Companion faces and sounds** from matching audio (Skyrim's own `.xwm` and `.fuz` too), binary `SoundPlay` markers
  (loose audio beside the clip, or the plugins' sound records), and timed face and audio cues from a matching
  `.faps.json`. See [Faces and sounds](Skyrim-Animations#faces-and-sounds).
- **A SexLab pack**: import its scene list, `SLAnims\json\<name>.json`, from the pack's own folder (or from Skyrim's
  `Data` folder once installed). Every scene becomes a pack:
  - its actors are the characters (Female 1, Male 1...), standing where their clips put them, so partners stay together;
  - its stages are sections that loop until **Next stage**;
  - each actor's offsets for a stage (forward, side, up, turn) move their clip;
  - an open mouth in a stage is the **mouth open** face.

  The import's note names what is not carried over yet: creatures, props (animated objects), strap-ons and the
  schlong's bend (SOS).
- **An OStim NG scene**: import a scene file from the pack's `SKSE\Plugins\OStim\scenes` (pick as many as you like).
  Each becomes a pack: its actors are the characters, each of its speeds is a stage that loops until **Next stage** (a
  transition plays once), and an actor whose feet are off the ground, or a scene on furniture, is not pulled down to
  the floor. OStim's actions (kissing, holding hands...), furniture and the schlong's bend are named in the note.
- **A SexLab P+ scene file** (`SKSE\SexLab\Registry\Source\*.slsb.json`): every scene for people becomes a pack, its
  stages from the first along each stage's first way on (a branching scene keeps that one way through), each
  position's offset moving its clip, and a stage of fixed length playing once. A P+ patch holds only the scenes, so
  import it from Skyrim's `Data` folder with the SexLab pack it patches installed. The pack's own SexLab scene list
  imports from there too, P+ or not.
- **Their sounds**: SexLab's effects and moans for SexLab and P+ scenes, OStim's sounds for OStim scenes, and an
  OSoundtracks song (Ballroom Dancing's) come along when their files are found, timed to the animation's beats. See
  [A scene's own sounds](Skyrim-Animations#a-scenes-own-sounds).

Clips may be in Havok's binary form or its XML form (as Leito's and some of BakaFactory's are). Clips made for a newer
XP32 Maximum Skeleton than yours move a few bones yours lacks (breasts, genitals and the like): the body is read as
usual and those bones are left still. Creatures' clips (under `meshes\actors\<creature>`) are refused: F.A.P.S plays
animations made for people. Packs' deep folders are fine, past Windows' old 260-character limit.

**Skyrim's skeleton.** Skyrim's clips name no bones; they drive Skyrim's skeleton in order. F.A.P.S takes the skeleton from
`meshes\actors\character\character assets\skeleton.hkx`: the one beside the clip when the clip lies in such a folder, or
else Skyrim Special Edition's own. SexLab and OStim packs are made for XP32 Maximum Skeleton, so have it installed in
Skyrim. Plain Skyrim keeps its skeleton inside its archives, which F.A.P.S reads for sounds only, and Mod Organizer keeps XP32
out of `Data`; then, or without Skyrim on the computer, keep the skeleton with your packs: see
[Skyrim animations](Skyrim-Animations#step-1-put-the-skeleton-where-faps-finds-it).

**Skyrim LE** files (32-bit) are refused: convert them for Special Edition first, as Skyrim mod tools do.

**Cleaning up in Blender**, as Cyberpunk's animation ports do: export the clip from Blender (FBX or GLB, with Skyrim's
bone names kept) and import that instead. Clips ported to Cyberpunk's skeletons import too.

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
| "This VMD moves a camera, not a body..." / "This VMD only has face keys..." / "The file has no keys for a humanoid's bones." | See [MMD motions and cameras](MMD-Motions-and-Cameras#when-an-import-fails) |
| "Skyrim's skeleton was not found..." | Put XPMSSE's `skeleton.hkx` where F.A.P.S finds it (in the XPMSSE download it's under `Skeleton Rig\HDT\meshes\actors\character\character assets`; the `Skeleton Meshes` one only has `skeleton.nif`): see [Skyrim animations](Skyrim-Animations#step-1-put-the-skeleton-where-faps-finds-it) |
| "This Havok file has 32-bit pointers, as Skyrim LE's do..." | A Skyrim LE file: convert it for Special Edition |
| "This is a behaviour file, not an animation." / "This is a skeleton, not an animation." | Pick the clip itself (under `animations`) |
| "The animation turns its bones in a compressed form F.A.P.S does not read yet..." | A rare compression; please report the file |
| "The SexLab scene list's clips were not found..." | Import the scene list from inside its pack, with the pack's `meshes` folder beside `SLAnims` |
| "No scene could be imported... a P+ patch holds only the scenes..." | Install the SexLab pack the P+ file patches, then import the P+ file from Skyrim's `Data` folder (or put both in one folder, the patch over the pack) |

Not every rig and exporter out there has been tested, so if a file does not come out right, the log (`bin64\FAPS.log`)
says what was recognised, and an issue on GitHub with the file's source is welcome.
