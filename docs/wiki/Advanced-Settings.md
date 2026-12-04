# Advanced settings

*Advanced guide*

Settings > **Advanced** holds everything F.A.P.S does beyond playing an animation as it is. Each group opens on its own and
has a **Defaults** button. Hover a slider to see its default; **right-click** it to put it back.

All of these are under `[Simulation]` in the INI files, and reachable from other mods as `Simulation.<key>`. Numbers
marked **x** are multiples of F.A.P.S's own value: 1 is as made.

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
| After a jump, blend over | 0 to 2 s (0.3 s) | After you jump in the timeline (scrubbing, a loop starting again), bodies blend to the new moment over this long | `JumpBlend` |
| After a jump, blend along | curve (Smooth, 1) | ...along this curve | `JumpEase` |
| Let go far off, blend over | 0 to 2 s (0.3 s) | A body let go far from its animation blends back over this long | `LetGoBlend` |

## Fitting

Fitting each animation to each body. Each switch can only turn **off** what a pack turned on; a pack that leaves one off
keeps it off.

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

## Other mods

Not a setting: the list of optional mods F.A.P.S has seen and how it goes with each. See [Other mods](Other-Mods).
