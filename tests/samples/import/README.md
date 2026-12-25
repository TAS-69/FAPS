# Import samples

The files `tests\import_tests.cpp` reads (`tests\run_import_tests.cmd`). Fourteen are kept from the 167 files made
in December 2026 to find out why animations taken through Blender sometimes came into F.A.P.S "reversed": 140 exported
from Blender 5.3.1 (headless) every way a Blender user plausibly would, 27 written by hand for what Blender will not
export. The others were made the same ways for these tests: `hand_wrist_helper_first.glb` and
`fbx_lefthanded_notoes.fbx`, the eight under "Added after the first change was reviewed", the five under "Added when
rest poses began to be worked out from the skeleton's own shape" and the twelve under "Added when that was reviewed"
below.

Every sample is the same simple humanoid (a T rest pose, `.L`/`.R` or Mixamo-style names, toe bones unless said), and
all but those that say otherwise play the same three poses half a second apart:

| At | Pose |
| --- | --- |
| 0 s | the rest pose |
| 0.5 s | LEFT arm up, right arm and RIGHT knee forward, hips turned 30 degrees to its left |
| 1 s | kneeling, leaning 25 degrees forward, shins and toes pointing back |

The tests measure where each upper arm, forearm, thigh and shin points and which way the pelvis, chest and head face
against where Blender showed them (the numbers are in `import_tests.cpp`).

## The samples

"Was" is what F.A.P.S made of the file before the importer was changed for these; the worst limb is measured against
the pose as posed.

| File | Made by | How | Was | Must be |
| --- | --- | --- | --- | --- |
| `fbx_default_f1.fbx` | Blender | Armature only, FBX defaults, the rest frame showing at export | right | the same, with no note |
| `fbx_default_f25.fbx` | Blender | The same scene, the kneeling frame showing | read as mirrored: every pose back to front, limbs up to 171 degrees off | as posed, the same motion as `fbx_default_f1.fbx`; noted |
| `fbx_single_pose_kneel.fbx` | Blender | One keyframe, the kneeling pose | back to front, limbs up to 171 degrees off | as posed, the 25 degree lean too: its rest pose is worked out from the skeleton's own shape; noted |
| `fbx_mesh_f25.fbx` | Blender | The armature with a skinned mesh, the kneeling frame showing | right: the skin's bind pose is the rest pose | the same, with no note |
| `fbx_lefthanded_notoes.fbx` | `make_lefthanded_fbx.py` | `fbx_faceplusY_mirrornames_notoes.fbx` of the Blender set (no toe bones) with one number of its header changed, so that it declares left-handed axes | right | the same, with no note: its transforms are a mirror image only because of the declaration, which says nothing about the character |
| `hand_rest_lying.glb` | by hand | Nodes rest lying flat, no skin; the take stands | trunk 90 degrees off | as posed: a rest pose to work out, not a Z-up scene; noted |
| `hand_rest_kneeling_skin.glb` | by hand | Nodes rest kneeling, a skin binds the T | right | the same, with no note |
| `hand_knee_pole_under_hips_first.glb` | by hand | Poles `LeftKnee`/`RightKnee` under the hips, ahead of the legs in the file | the poles were the calves: limbs up to 49 degrees off, the leg 1.29 m | as posed, the leg 0.82 m |
| `hand_knee_pole_under_hips_after.glb` | by hand | The same poles after the legs | right | the same |
| `hand_bip_helpers_first.glb` | by hand | The game's bone names with its helpers `Bip01 L/R Knee`, `Ankle` and `Elbow` ahead of the real joints | the helpers were calf, foot and forearm: limbs up to 77 degrees off | as posed |
| `hand_wrist_helper_first.glb` | by hand | Helpers `LeftWrist`/`RightWrist` on the forearms ahead of the hands, which alone have a finger | the helpers were the hands: forearms 24 degrees off | as posed |
| `hand_zup_noroot.glb` | by hand | Z-up, written as it is with no root to turn it (Blender's glTF export with **+Y Up** unticked gives the same) | lying, read as mirrored: limbs up to 129 degrees off | stood up, as posed; noted |
| `hand_zup_rootconv.glb` | by hand | Z-up under a root that turns it, as exporters write it | right | the same, with no note |
| `hand_mirrored_toes.glb` | by hand | The skeleton under a root scaled -1 on X | plays as its bones are named (the mirror image of what a viewer shows) | the same; noted |
| `glb_restposition_f25.glb` | Blender | glTF defaults with the armature switched to **Rest Position** | the rest pose in every frame | the same; noted |
| `glb_ik_nosampling.glb` | Blender | An action keyed on IK controls, **Sampling Animations** off | only the hips move | the same; noted |

### Added after the first change was reviewed

The importer's first change took any frame that stood for the rest pose of a file without one. A review found what
that broke; these pin it. "First change" is what that version made of the file.

| File | Made by | How | Was | First change | Must be |
| --- | --- | --- | --- | --- | --- |
| `fbx_bent_rest_f1.fbx` | Blender (`make_blender_more.py`) | The humanoid with its knees bent 30 degrees in its rest pose, armature only, the rest frame showing. Plays: rest, legs straight with the hips turned 40 degrees and the arms forward, rest with the left arm up | right | took a frame between two poses for the rest pose: everything 20 degrees off, with a note | as it was, with no note: a rest pose need not be a stance |
| `hand_bent_rest.glb` | by hand | The same rest pose and take, the nodes resting in it with no skin | right | 10 degrees off, with a note | as it was, with no note |
| `hand_jump_toes_back.glb` | by hand | Nodes rest in the arm-up pose, no skin. Plays: that pose, a jump (legs straight, toes pointed down and a little back), the kneel | turned 30 degrees with its rest pose, limbs up to 30 degrees off | took the jump for the rest pose and read its toes as mirrored: every pose back to front, limbs up to 171 degrees off | as posed, facing as it was made to: no frame is a rest pose, so the skeleton's own shape gives one, and the jump's pointed feet are not taken for flat ones; noted |
| `hand_lie_then_kneel.glb` | by hand | Nodes rest lying on the back, no skin. Plays: lying, the kneel, lying | limbs right, the trunk 90 degrees off | took the kneel for the rest pose and read it as mirrored: limbs up to 175 degrees off | as posed, lying on its back and all: the skeleton's own shape gives its rest pose; noted |
| `hand_two_own_takes.glb` | by hand | Two characters without skins, one resting in the kneel and one in the arm-up pose, each keyed by a take of its own (as two armatures exported from Blender with the last frame showing are) | the first back to front, the second turned 30 degrees | the first's trunk 25 degrees off, the second as before: no frame has both standing | each plays its take as posed; noted |
| `hand_zup_lies_down_skin.glb` | by hand | Z-up with no root to turn it, under a skin that binds the T. Plays: rest, arm-up pose, lying on the back | lying, limbs up to 129 degrees off | not stood up, limbs 90 degrees off, no note: read with +Y for up its last frame stands | stood up, as posed; noted |
| `hand_zup_lies_down.glb` | by hand | The same without the skin | the same | not stood up: its last frame taken for the rest pose, everything 90 degrees off | stood up, as posed; noted |
| `hand_prone_then_stands.glb` | by hand | +Y up, nodes rest lying on the face with the head toward +Z (as a Z-up rest pose lies), no skin. Plays: lying, the kneel, the T | back to front, limbs up to 175 degrees off | as posed | as posed, and not stood up; noted |

### Added when rest poses began to be worked out from the skeleton's own shape

A body with no bind pose, whose nodes rest in a frame, and with no frame of its takes fit to be a rest pose now gets
one from its skeleton's own shape (`core\motion.cpp`, `stanceFromShape`). "Before" is what the importer made of the
file until then.

| File | Made by | How | Before | Must be |
| --- | --- | --- | --- | --- |
| `hand_stands_uneven.glb` | by hand | Nodes rest in a waiting stance, no skin: standing, hips turned 4 degrees, arms hanging and not alike (as a dance's first frame is, showing when its armature was exported alone). Plays: that stance, the arm-up pose, the kneel | the stance kept for the rest pose: everything turned 4 degrees, no note | as posed, facing as it was made to, feet flat where it stands; noted |
| `hand_turned_parent.glb` | by hand | Nodes rest in the kneel under a root turned 30 degrees about the upright, no skin. Plays: the kneel, the arm-up pose, the kneel | limbs right, the trunk 25 degrees off | as posed, facing along its parent's axes as a Blender export under a turned armature object does; noted |
| `hand_mirrored_notoes_kneeling.glb` | by hand | The skeleton without toes under a root scaled -1 on X, nodes resting in the kneel. Plays: the kneel, the arm-up pose, the kneel | read as not mirrored: every pose back to front, limbs up to 171 degrees off | plays as its bones are named: its knees say which side is its left; noted twice |
| `fbx_single_pose_bow.fbx` | Blender | One keyframe: a bow of 40 degrees from the waist, the head turned 50 degrees | the pose taken for the rest pose: the bow and the turned head gone | as posed; noted |
| `hand_rest_nearly_even.glb` | by hand | Nodes rest in the T with the left hand 0.6 mm higher than the right, no skin (modelled skeletons are even to a thousandth of a leg, not to nothing) | right | the same, with no note: a rest pose all the same |

### Added when that was reviewed

What a skeleton's shape and its takes were wrongly taken to say, or might be. "First" is what the first version of
`stanceFromShape` made of the file. All are written by hand (`make_hand_glb.py`), with no skin.

| File | How | First | Must be |
| --- | --- | --- | --- |
| `hand_knees_locked.glb` | Nodes rest standing with knees and elbows locked 6 degrees past straight, three fingers on each hand. Plays: that, the hips turned 10 degrees right, that | read as mirrored and turned right round, limbs up to 34 degrees off | as posed, thumbs and shins to the front; noted once |
| `hand_mirrored_flying.glb` | The skeleton under a root scaled -1 on X, in flight: leaning 50 degrees forward, legs straight, feet pointed. Plays: that, the left arm reaching ahead, that | right | the same: plays as its bones are named; noted twice |
| `hand_pointed_flying.glb` | The same, not mirrored, with the toes past the line of the shins | right | the same; noted |
| `hand_rest_in_orientations.fbx` | An FBX in text whose joints hold the rest pose in their own orientations (`PreRotation`), as Maya's and MotionBuilder's do: a T with the left arm 3 degrees lower and a curved back; the nodes rest in the kneel. Plays: the kneel, the arm-up pose, the kneel | the rest pose thrown away: the trunk up to 14 degrees off, with a note | as posed, with no note |
| `hand_uneven_skeleton.glb` | Nodes rest in the T of a skeleton uneven in itself: the hips joint 8 mm off its middle, the left leg 4 cm longer, the back curved | the rest pose thrown away: the trunk up to 14 degrees off, with a note | as posed, with no note |
| `hand_straightens_toes_up.glb` | The skeleton of `hand_bent_rest.glb`, its nodes resting where the take straightens the legs without the feet, toes 9 degrees up. Plays: its rest pose, that, its rest pose with the left arm up | the feet tipped 21 degrees | the feet within 15 degrees (it has them slope as most do); noted |
| `hand_own_axes.glb` | Nodes rest in the kneel. The hips joint's own axes are upside down, `Spine1`'s rolled a quarter turn, the head's tipped forward a quarter turn. Plays: the kneel, the arm-up pose, the kneel | the trunk up to 180 degrees off | as posed but for the head, within 16 degrees (the neck is upright, and is taken to lean 15); noted |
| `hand_toe_bones.glb` | The same rest and take; a leaf bone stands straight up on the left toe and the right one has a joint for each toe | the left toe 85 degrees off, the right 52 | the toes along their feet; noted |
| `hand_begins_turned.glb` | Z-up under a root that turns it, as a Blender armature is. Nodes rest standing with the back turned (170 degrees). Plays: that, the arm-up pose, the kneel | turned right round: it was taken to be made facing as the take begins | as posed, facing the front of its armature; noted |
| `hand_rolled_root.glb` | Nodes rest in the kneel under a root bone rolled 30 degrees about the upright and keyed so, the character not turned by it. Plays: the kneel, the arm-up pose, the kneel | turned 30 degrees, facing along the root bone's axes | as posed, facing the front; noted |
| `hand_animal.glb` | An animal's skeleton (back level, long neck and shins), its nodes resting as it stands. Plays: that, turned 20 degrees, that | stood up like a person: the trunk 90 degrees off | as posed from the pose its nodes hold; noted as holding no rest pose |
| `hand_no_legs.glb` | The skeleton without legs, its arms resting not alike | as posed, with a note that it may lean or turn | the same, with no note |

## Making them again

- The Blender samples: `blender --background --factory-startup --python make_blender.py -- <folder> <name>` writes
  `<name>.fbx` or `<name>.glb` (`fbx_default_f25` and so on; without a name, all 140) with a `.truth.json` beside each
  that says how it was made and where the limbs pointed.
- `fbx_bent_rest_f1.fbx`: `blender --background --factory-startup --python make_blender_more.py -- <folder>`.
- The hand-made samples: `python make_hand_glb.py <folder>` writes exactly the thirty-two here (thirty-one GLB, one
  FBX), byte for byte.
- `python make_lefthanded_fbx.py fbx_faceplusY_mirrornames_notoes.fbx fbx_lefthanded_notoes.fbx`.
