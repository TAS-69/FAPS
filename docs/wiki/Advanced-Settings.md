# Advanced settings

*Advanced guide*

Settings > **Advanced** holds everything F.A.P.S does beyond playing an animation as it is. Each group opens on its own and
has a **Defaults** button. Hover a slider to see its default; **right-click** it to put it back.

Everything up to [Faces](#faces) is under `[Simulation]` in the INI files, and reachable from other mods as
`Simulation.<key>`. [Animation](#animation) has its own three sections. Numbers marked **x** are multiples of F.A.P.S's
own value: 1 is as made.

Changing these is safe: nothing here can break a pack or your game, and **Defaults** always brings you back.

## Rotation limits

How far holds may move each region's joints, as a multiple of a body's own range. The animation's own movement is never
limited; these only limit what a hold makes a joint do.

| Setting | Range (default) | INI key |
| --- | --- | --- |
| Spine | 0.1x to 3x (1x) | `RangeSpine` |
| Neck and head | 0.1x to 3x (1x) | `RangeNeck` |
| Shoulders | 0.1x to 3x (1x) | `RangeShoulders` |
| Elbows | 0.1x to 3x (1x) | `RangeElbows` |
| Wrists | 0.1x to 3x (1x) | `RangeWrists` |
| Hips | 0.1x to 3x (1x) | `RangeHips` |
| Knees | 0.1x to 3x (1x) | `RangeKnees` |
| Ankles and toes | 0.1x to 3x (1x) | `RangeAnkles` |
| Twist of every joint | 0.1x to 3x (1x) | `RangeTwist` |
| Ends stiffen from | 0.3 to 1 (0.75) | `SoftFrom` |

**Ends stiffen from** is where, as a share of a range, a joint starts to stiffen toward its end: 0.75 means the last
quarter of the range gets stiffer and stiffer (how much is **Stiff near the end of range** in [Settings](Settings)).

Use these for flexible characters (raise Hips and Spine), or to keep a pose more modest (lower them). Knees and elbows are
hinges with one angle each, so a hold can only ever bend them the way they bend.

## Solver

How hard the simulated skeleton works each frame. More rounds: holds close tighter, at a little more time.

| Setting | Range (default) | What it does | INI key |
| --- | --- | --- | --- |
| Rounds a frame | 1 to 20 (6) | Iterations of the solve each frame | `Rounds` |
| Largest step a round | 0.02 to 0.5 rad (0.12) | The most any joint number moves in one round. Smaller is steadier, larger reaches further in one frame | `StepLimit` |
| Hold firmness | 0.1x to 5x (1x) | How firmly holds pin, against everything else the solve weighs | `HoldFirmness` |
| Speed kept a frame | 0.5 to 1 (0.95) | How much of its speed a body keeps from one 60th of a second to the next. Lower settles faster | `KeepSpeed` |

The solve of a holder and the body they hold takes about a millisecond at the defaults.

## Buffers and thresholds

When a pose counts as a cut, when a body leaves the floor, when a hold is stuck, how far bodies keep apart.

| Setting | Range (default) | What it does | INI key |
| --- | --- | --- | --- |
| A cut: joints jumping | 0.1 to 2 m (0.35 m) | A joint of the animation jumping this far in one frame is a cut: the body starts again from the new pose instead of swinging there | `CutDistance` |
| Weight lifts from | 0 to 0.2 m (0.03 m) | A body's lowest part this far over where its animation has it starts to lift its weight off the floor | `LiftStart` |
| Weight fully lifted at | 0.02 to 0.5 m (0.15 m) | ...and this far, its weight is all on the holds | `LiftFull` |
| Stuck: held parts apart | 0.005 to 0.2 m (0.02 m) | Held parts this far apart... | `StuckGap` |
| Stuck: grip turned | 5 to 90 deg (20 deg) | ...or a grip turned this far... | `StuckTurn` |
| Stuck: for frames | 1 to 30 (3) | ...for this many frames is a stuck hold: the body starts again from its animation, once | `StuckFrames` |
| Let go: back within | 0.002 to 0.1 m (0.01 m) | A body let go is back on its animation when every joint is within this | `SettleDrift` |
| Floor cushion depth | 0.02 to 0.5 m (0.15 m) | How far above the floor the cushion starts slowing what comes down | `CushionZone` |
| Trunk spacing | 0x to 2x (1x) | How far bodies' trunks keep apart, as a multiple of their depth | `TrunkSpacing` |

## Easing and blending

The curves and times F.A.P.S blends along. Curves: **Linear**, **Smooth**, **Ease in**, **Ease out**, **Sharp** (0 to 4 in
the INI).

| Setting | Range (default) | What it does | INI key |
| --- | --- | --- | --- |
| Holds come and go | curve (Smooth, 1) | The curve holds take hold and let go along, over their blend times | `HoldEase` |
| After a jump, blend over | 0 to 2 s (0.3 s) | After you jump in the timeline (scrubbing, a loop starting again; not with [Loop smoothly](Play-Window#loop-smoothly)), bodies blend to the new moment over this long | `JumpBlend` |
| After a jump, blend along | curve (Smooth, 1) | ...along this curve | `JumpEase` |
| Let go far off, blend over | 0 to 2 s (0.3 s) | A body let go far from its animation blends back over this long | `LetGoBlend` |

## Fitting

Fitting each animation to each body. Each switch can only turn **off** what a pack turned on; a pack that leaves one off
keeps it off. While [Exact alignment](Play-Window#exact-alignment) is on, hands' contacts and keeping arms and thighs
out of the body are left out whatever is set here; the feet still meet the floor, so turn that off too for the bare
animation.

| Setting | Default | What it does | INI key |
| --- | --- | --- | --- |
| Feet meet the floor | on | Whatever holds the body up in the animation (feet, hands, knees, back) meets the floor | `FitFloor` |
| Hands keep their contacts | on | Hands keep touching what they touch in the file: their own body and their partner | `FitContacts` |
| Arms and thighs stay out of the body | on | Arms and thighs are kept out of a fuller body | `FitClearance` |
| Characters share one scale | on | Characters animated together are fitted at one scale, so a duet stays together | `SharedScale` |
| Body shape from shaping mods | on | Bodies reshaped by Instant Surgery and the like are measured as drawn (see [Bodies](Bodies)) | `MeasureGirth` |

## Faces

Face expressions from packs and other mods.

| Setting | Range (default) | What it does | INI key |
| --- | --- | --- | --- |
| Expressions | on | Shows expressions at all | `Faces` |
| Expression strength | 0x to 2x (1x) | Multiplies every expression's strength | `FaceStrength` |
| Faces play | As the scene says, Softer, Gentle (as the scene says) | The same as **Faces** in the Play window. See [Your choice of faces](Expressions#your-choice-of-faces) | `FaceChoice` (0, 1, 2) |
| Softer and Gentle: strength | 0.1 to 1 (0.5) | How strong those two are | `FaceGentle` |

## Animation

How each kind of animation plays, on top of what its pack says. There are three groups, one per kind of pack, each saved
in its own section of the INI files:

- **Game and imported clips** (`[Anim]`): FBX, GLB and glTF imports, the game's own clips, and packs made in the Studio.
- **Skyrim** (`[Skyrim]`): HKX imports, SexLab, SexLab P+ and OStim packs.
- **MMD** (`[Mmd]`): VMD and VPD dances.

Left as they are, every pack plays exactly as it always has: F.A.P.S doesn't even make a copy of it. Your packs never
change either. These settings live in your `Settings.ini`, not in the pack, so a pack you share plays the way its
author made it for everyone else. Each group has a **Reset this group** button, every slider goes back on a
right-click, and a change reaches a scene that's already playing when you let go of the slider.

Every group has these:

| Setting | Range (default) | What it does | INI key |
| --- | --- | --- | --- |
| Speed | 0.25x to 3x (1x) | How fast these scenes play, on top of each stage's own speed. Sounds keep their pitch | `Speed` |
| Blend in | 0 to 3 s (0.25 s) | How long a clip takes to come in, for clips left at the usual 0.25 s. Clips an animator timed themselves keep their time | `BlendIn` |
| Blend out | 0 to 3 s (0.25 s) | The same for letting go, into the next clip or back to the game | `BlendOut` |
| Travel | 0x to 2x (1x) | How far the hips carry the body across the floor. 0 keeps them over their starting spot, so a walk walks on the spot | `Travel` |
| Floor fit | on | Feet, knees and seats meet the floor where a clip asks for it | `Floor` |
| Contacts | on | Hands and feet that touch something in the animation keep touching it on any body | `Contacts` |
| Clearance | on | Limbs keep out of the bodies they'd pass into | `Clearance` |
| Reach strength | 0x to 2x (1x) | How firmly a hand touching a partner in the animation is taken to them here | `ReachStrength` |
| Reach distance | 0.25x to 3x (1x) | How near a hand has to come to a partner to count as touching | `ReachDistance` |
| Face strength | 0x to 2x (1x) | How strongly these scenes' faces show: expressions, open mouths, MMD's morphs | `Face` |

Floor fit, contacts and clearance can only turn off what a clip turned on, just like their switches under
[Fitting](#fitting), which still apply to every kind. The two reach settings need **Hands reach partners** on.

Skyrim also has these:

| Setting | Range (default) | What it does | INI key |
| --- | --- | --- | --- |
| Next stage after laps | 0 to 20 (0) | A stage that loops until Next stage moves on by itself after going round this many times. 0 waits, as SexLab does | `NextAfterLaps` |
| Next stage after seconds | 0 to 300 s (0) | The same after this long, in real seconds, once the time round it's in has played out. With both set, whichever comes first | `NextAfterSeconds` |
| SexLab offsets | on | Each actor's per-stage offsets from the scene list (forward, to the side, up, turned) | `Offsets` |
| Offset scale | 0x to 2x (1x) | How far those offsets move each actor; turns stay as they are | `OffsetScale` |
| Actor spacing | 0.5x to 1.5x (1x) | How far apart actors animated together stand | `Spacing` |
| Height | -30 to 30 cm (0) | Raises or lowers the whole scene, for animations that sit a little high or low | `Height` |

MMD also has these:

| Setting | Range (default) | What it does | INI key |
| --- | --- | --- | --- |
| Leg IK | on | Legs follow MMD's foot IK where the dance uses it, so feet stay planted. Off, legs take their own keys alone | `LegIk` |
| Arm twist correction | on | Arm and wrist twist bones turn only about their limb, as MMD models lock them | `ArmTwist` |
| Centre and groove | 0x to 2x (1x) | How far MMD's centre and groove bones move the body: its travel and its bounce | `Centre` |
| Lip sync | 0x to 2x (1x) | How wide the mouth opens with the vowel morphs, on top of face strength | `LipSync` |
| Blinks | on | The blink morphs close the eyes | `Blinks` |
| Camera field of view | 0.5x to 2x (1x) | MMD cameras' field of view, as a multiple of the VMD's own | `CameraFov` |
| Camera distance | 0.25x to 4x (1x) | How far MMD cameras stand from what they look at | `CameraDistance` |
| Camera keep-away | 0 to 300 cm (0) | An MMD camera never comes nearer anyone's head than this; it backs out along its view | `CameraKeepAway` |

Leg IK, arm twist correction and centre and groove change how a VMD is read, so they apply to dances you import from
then on. To change one you already have, import it again.

There's no setting for MMD's unit size. F.A.P.S fits every dance to the body playing it, so 8 cm or 10 cm to the unit
comes out the same once it's on a character. **Travel** and **Camera distance** are the ones that actually change
how far things go.

## Other mods touching F.A.P.S

Not a setting, apart from its one switch: the mods that have touched F.A.P.S this session. That covers a mod that
changed one of your packs or `Settings.ini` (and which files), whether it wrote them itself or had F.A.P.S save them
through the SDK, patched F.A.P.S's own code, hooked one of the game's calls
after F.A.P.S, or used its SDK. A program outside the game that changed a file shows up as "another program".
`FAPS.log` has each one as it happened, in lines starting `[outside]`, with exactly what changed.

| Setting | Default | What it does | INI key |
| --- | --- | --- | --- |
| Watch other mods' file writes | on | Notes which mod in the game writes into F.A.P.S's folder, so the log can name it. Off, changes are still told, without the name. Takes effect after a restart | `WatchOtherMods` (under `[Settings]`) |

## Other mods

Not a setting: the list of optional mods F.A.P.S has seen and how it goes with each. See [Other mods](Other-Mods).
