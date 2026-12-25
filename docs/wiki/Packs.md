# Packs and the library

*Simple at the top, the file format below.*

## What a pack is

Everything in F.A.P.S's library is a **pack**: one or more characters' animations, plus whatever the Studio added - sounds,
actions, sections, holds, expressions and MMD cameras. A single imported animation is a pack too, just a small one.

## Sharing packs

- **Export** (in the Studio's toolbar) writes one `.fapspack` file, with every animation and sound inside, to
  `bin64\FAPS\Exports`.
- **Install pack** (in the Play window) adds a `.fapspack` to the library.

A `.fapspack` only holds F.A.P.S's own converted motions, the pack's sounds and its MMD camera files, never game
files. When you share one, please make sure you are allowed to share the animations, sounds and cameras inside it.

Installing checks the file thoroughly first: damaged or hostile files (paths that try to leave the pack's folder,
oversized entries and so on) are refused, and nothing is written.

## Removing packs

**Remove** in the Play window asks first, then moves the pack's folder to `bin64\FAPS\Removed`. To bring one back,
move its folder back into `bin64\FAPS\Packs` with the game closed.

## The library on disk

```
bin64\FAPS\Packs\
    Studio test duet\
        pack.json          the pack: roles, clips, sounds, actions, sections, holds, expressions
        motions\           converted animations (.motion)
        sounds\            the pack's sound files
        cameras\           MMD camera motions (.vmd), kept as they came; only when the pack has any
```

## The pack.json format

*Advanced: for tools and mods that write packs. Other mods can also read and write it at runtime with `get_pack_json`
and `set_pack_json` (see the [SDK](SDK-Reference#library-and-packs)).*

All times are seconds from the start of the timeline, places are metres, turns degrees. Roles are numbered from 0.

```json
{
  "format": 1,
  "id": "5f0c1d2e3a4b49c8a7b6d5e4f3a29101",
  "name": "Studio test duet",
  "author": "",
  "about": "",
  "tags": ["dance", "partner work"],
  "version": "1.0",
  "ending": "start",
  "button": "Next stage",
  "roles": [
    { "name": "Lead", "x": 0, "z": 0, "yaw": 0 },
    { "name": "Partner", "x": 1.3, "z": 0, "yaw": 0 }
  ],
  "clips": [
    { "role": 0, "motion": "Gangnam_Groove.motion", "name": "Groove", "start": 0, "length": 10.13, "in": 0,
      "speed": 1, "blendIn": 0.25, "blendOut": 0.25, "loop": false, "inPlace": false, "shared": false,
      "x": 0, "z": 0, "yaw": 0, "lift": 0, "floor": true, "contacts": true, "clearance": true }
  ],
  "sounds": [
    { "file": "clicks.wav", "name": "Clicks", "start": 0, "length": 10, "in": 0, "volume": 0.6,
      "loop": false, "through": false, "clock": true }
  ],
  "cameras": [
    { "file": "camera.vmd", "name": "Camera", "role": 0, "start": 0, "length": 10.13, "in": 0, "distance": 1 }
  ],
  "shots": [
    { "name": "Close-up", "start": 4, "length": 3, "cue": false, "glide": 0.8, "lag": 0.2,
      "eye": { "role": 0, "spot": "head", "x": 0, "y": 0.1, "z": -1.4 },
      "target": { "role": 0, "spot": "head", "x": 0, "y": 0, "z": 0 } }
  ],
  "events": [
    { "role": 0, "time": 1, "section": -1, "action": "part.hide", "value": "Cloak", "extra": "",
      "label": "Cloak off", "restore": true }
  ],
  "sections": [
    { "name": "Intro", "start": 0, "end": 3, "mode": "once", "button": "Continue", "finish": true },
    { "name": "Loop", "start": 3, "end": 5, "mode": "loop", "button": "Go on", "finish": true }
  ],
  "locks": [
    { "role": 0, "part": "r_hand", "other": 1, "otherPart": "l_wrist", "start": 0.3, "length": 3.7,
      "blendIn": 0.5, "blendOut": 0.25, "mover": "second", "gap": 0, "spacing": 0.5, "strength": 1, "give": 1,
      "x": 0, "y": 0, "z": 0, "label": "" }
  ],
  "expressions": [
    { "role": 0, "face": "happy", "start": 0.2, "length": 3.6, "strength": 1, "fadeIn": 0.6, "fadeOut": 0.5,
      "easeIn": "smooth", "easeOut": "smooth", "play": false, "label": "" }
  ]
}
```

### Fields

**Pack**

| Field | Meaning |
| --- | --- |
| `format` | 1, or 2 when a sound has a lap pattern (`every`, `phase` or `after`). F.A.P.S writes 2 only then, so other packs still open in older versions, which refuse format 2 |
| `id` | The pack's permanent id (32 hex characters). Other mods name packs by it |
| `name`, `author`, `about`, `version` | Shown in Play |
| `tags` | Optional list of labels shown and searchable in Play. Set them in the Studio's pack inspector, and imports keep the labels supplied by SexLab, SexLab P+ and OStim |
| `ending` | `start` (go back to the start), `stay` (stay where it ends) or `loop` |
| `button` | What every section's button says unless it has its own |

**roles**: `name`; `x` (left), `z` (back) and `yaw` (turn): where they stand, from the first character. `sex` (`male` or
`female`): whose part it is, left out for anyone. `rule`: who may play it, from F.A.P.S 1.0.6 (older ones ignore it), with
`who` (`player`, `notPlayer` or `named`; left out for anyone), `people` (for `named`: `key`, `id` and `name` of each),
`sex`, `bodies` (a list of builds) and `locked`. `sexWithoutRule` keeps the part's own `sex` beside a rule's.

**Clips** name their `role` and source `motion` file in `motions`. The `name` labels the clip. Its timing uses `start`,
`length`, `in` (where in the motion it starts), `speed`, `blendIn`, `blendOut` and `loop`. Set `loopBlend` from 0 to 1
second to soften a loop seam, with 0 as the default. Set `holdLast` to freeze the pose under the next clip's blend at
an end-to-end cut. Use `inPlace` to remove steady travel, `shared` to use the file's placement, and `x`, `z`, `yaw`
and `lift` to move the clip. The fitting switches are `floor`, `contacts` and `clearance`.

**sounds**: `file` (in `sounds`); `name`; `start`, `length`, `in`; `volume` (0 to 2); `loop`; `through` (plays through
loops); `clock` (keeps the time); `every` (0 to 64, default 1: which times round its looping section it plays - 1 every
time, 0 only the first, N on every Nth); `phase` (0 to `every` - 1, default 0: which of those N it plays on, counted from
0); `after` (0 to 64, default 0: the laps it sits out before it plays at all, while `every` and `phase` still count from
the section's first). Laps count from 0 as the section starts. `every`, `phase` and `after` are written only when they
differ from the default.

**cameras** (MMD cameras, see [MMD motions and cameras](MMD-Motions-and-Cameras)): `file` (a `.vmd` in `cameras`);
`name`; `role` (the character it films; dancers imported together are each framed in
their own shots); `start`, `length`, `in` (where in the camera
motion it starts); `distance` (0.25 to 4: how far it stands from what it looks at, as a multiple of the MMD camera's
own). Up to 64.

**attachments** (carried objects, see [Carried objects](Carried-Objects)): `role` (who carries it); `object` (a carrying
bone: `r_grip`, `l_grip`, `back_r`, `back_l`, `hip_l`, `hip_r`, `back_upper`, `back_middle`, `back_lower`, `waist`, `chest`,
`side`); `other` (whose part it goes to); `to` (one of those, or a [body spot](Holds#the-32-spots)); `start`, `length`,
`blendIn`, `blendOut`; `x`, `y`, `z` (metres) and `yaw`, `pitch`, `roll` (degrees) from there, in that part's own axes;
`size` (1 as the game draws it, 0.1 to 5); `label`. Up to 512.

**effects** (screen effects, see [Screen effects](Screen-Effects)): `kind` (`fade`, `saturation`, `hue`, `tint`,
`exposure`, `contrast`, `warmth`, `blur`, `focus`, `aberration`, `vignette` or `bars`); `start`, `length`; `fadeIn`,
`fadeOut`; `amount` (as the kind takes it); `red`, `green`, `blue` (a fade's or a tint's colour, 0 to 1); for a focus,
`role`, `spot` (a [body spot](Holds#the-32-spots)) and `radius` (metres kept sharp); `label`. Up to 512.

**shots** (placed camera shots, see [Cameras and shots](Cameras-and-Shots)): `name`; `start`, `length`; `cue` (plays only
when called); `glide`, `lag` (seconds); `eye` (where it stands) and `target` (what it looks at), each a point: `role` (-1
for a place in the scene, or the character it is on), `spot` (a [body spot](Holds#the-32-spots) or `"feet"`), and `x`,
`y`, `z` (metres to the left, up and behind: from the first character's spot for a place in the scene, from the spot in
the character's own directions otherwise). Up to 256. Older F.A.P.S versions leave shots out.

**events** (actions): `role`; `time`, or `section` (the index of the section whose button fires it; -1 for a time);
`action` (its id, such as `part.hide`, `outfit.hide`, `hexappeal.outfit`, or another mod's); `value`, `extra`; `label`;
`restore` (put back after).

**sections**: `name`; `start`, `end`; `mode` (`once`, `loop` or `hold`); `speed` (0.1 to 4); `curve`, a list of
`[along, speed]` points, `along` from 0 (the stage's start) to 1 (its end), for example `[[0, 0.7], [0.6, 1], [1, 1.35]]`
for Build up, or `[]` for even; `button`; `finish` (finish the loop first).

**locks** (holds): `role` and `part` (who holds, with which [spot](Holds#the-32-spots)); `other` and `otherPart` (whom,
by which spot); `start`, `length`; `blendIn`, `blendOut`; `mover`: who **moves** - `second` (the first leads, the default),
`first` (the second leads), `both` (they meet half way) or `neither` (only spacing); `gap` (metres beyond touching);
`spacing` (how far the scene may move a character, metres); `strength` (0 to 1); `give` (body gives, 0 to 1); `x`, `y`,
`z` (nudge left, up, forward, metres); `label`.

**expressions**: `role`; `face` (one of the [18 faces](Expressions#the-faces)); `part` (`brows`, `eyes` or `mouth`;
left out for the whole face); `start`, `length`; `strength` (0 to 1);
`fadeIn`, `fadeOut`; `easeIn`, `easeOut` (`linear`, `smooth`, `easeIn`, `easeOut` or `sharp`); `play` (play its
motion); `label`.

Fields left out take their defaults, so a hand-written pack can be short. F.A.P.S tidies a pack when it loads it (sorting,
clamping values to their ranges) and refuses one it cannot read, with the reason in the log.
