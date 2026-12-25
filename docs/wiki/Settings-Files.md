# Settings files

*Advanced guide*

## Two files

| File | What it is |
| --- | --- |
| `bin64\FAPS.ini` | The defaults F.A.P.S ships with. DMM puts it back as shipped on every install and update, so **do not edit it**: your changes would be lost |
| `bin64\FAPS\Settings.ini` | Everything you change, in game or by hand. Updates leave it alone |

F.A.P.S reads a setting from `Settings.ini` first, then `FAPS.ini`, then its own built-in default. When you change something
in game it is written to `Settings.ini`; if you set it back to the shipped value, it is taken out of `Settings.ini` again,
so a future FAPS.ini can still improve a default you never changed. Keys go their own way: see
[Changing the keys](#changing-the-keys).

`Settings.ini` is created the first time F.A.P.S starts. To go back to every default, delete it (with the game
closed).

## Editing by hand

Put the same section and key in `Settings.ini` as in `FAPS.ini`. For example, to make holds respond faster and turn the
windows' fading off:

```ini
[Settings]
FadeWhilePlaying=0

[Simulation]
Speed=3
```

Edit with the game closed: F.A.P.S reads most settings when it starts, and rewrites what you change in game.

## Changing the keys

Set them in game, with the [Controls](Settings#keys) button in F.A.P.S's first window. A key is kept in `Settings.ini` under `[Keys]` whenever it
isn't F.A.P.S's own, and also when it is but `FAPS.ini` has another, so a `FAPS.ini` edited by hand can't bring an old
key back. Updates leave them alone.

A key changed by hand in `FAPS.ini` (DMM's **Config** button opens it) counts only while `Settings.ini` has no key for
that action. Then it is used, and copied into `Settings.ini` the next time the game starts, so the next update doesn't
lose it; `FAPS.log` says which (a line starting `Keys:`). Once `Settings.ini` has a key for that action, set in game or
copied before, that one wins: changing `FAPS.ini` again does nothing, and `FAPS.log` says it isn't used.

By hand, keys are Windows virtual-key codes, under `[Keys]` in `Settings.ini` (with the game closed).

| Key | Default | Code |
| --- | --- | --- |
| `Menu` | numpad Enter | 269 (F.A.P.S's own code for numpad Enter) |
| `Play` | numpad \* | 106 |
| `Studio` | numpad - | 109 |
| `Next` | numpad + | 107 |
| `Scene` | numpad / | 111 |
| `Camera` | numpad . | 110 |
| `Exact`, `Gear`, `HideHud` | none | 0. Empty or 0 is no key, for these three alone |

Some other codes: F5 to F12 are 116 to 123, numpad 0 to 9 are 96 to 105, numpad . is 110, Insert 45, Home 36,
Page Up 33, Page Down 34, End 35, Scroll Lock 145. A code for a key F.A.P.S doesn't take (see
[Which keys](Settings#keys)) is left out, `FAPS.log` says why, and that key falls back to `FAPS.ini`'s, then the default.
Two actions given one key: the one `Settings.ini` gives it to keeps it, and the other takes back its own (or another of
F.A.P.S's own that is free). `Exact`, `Gear` and `HideHud` go without one instead. Whatever F.A.P.S settles on at start is written into `Settings.ini` (`FAPS.log` says
which), so the keys stay as Settings shows them through later starts and updates. That includes a `FAPS.ini` key in use
behind a `Settings.ini` value that isn't a key, which it writes over.

A word of warning: some mods use the numpad digits too (Witching Hour uses numpad 0 to 9 for summoning and
dismissing), so check before moving F.A.P.S onto them.

Two more entries under `[Keys]` belong to [the emergency key](Settings#the-emergency-key), F11, which opens F.A.P.S on
a keyboard without Menu's key until Menu has been given one:

| Key | File | Values |
| --- | --- | --- |
| `Emergency` | `FAPS.ini`, or `Settings.ini` (which wins) | The key's code (122 is F11, the default). Empty or 0: no emergency key at all |
| `EmergencyRetired` | `Settings.ini` | Written by F.A.P.S. 1: Menu was given a key; 2: F.A.P.S was opened with Menu's key; 3: keys were set already; 0: on, and staying on though keys are set |

## Every key

### `[Settings]`

| Key | Values | Default |
| --- | --- | --- |
| `Language` | `auto`, `en`, `de`, `fr`, `zh-Hans`, or the name of a file of your own in `bin64\FAPS\Languages`. See [Languages](Languages) | auto |
| `InterfaceSize` | 75 to 200 (%) | 100 |
| `Volume` | 0 to 100 (%) | 100 |
| `AudioOffset` | 750 to 1250; 1000 is no offset | 1000 |
| `Partners` | 1 or 0 | 1 |
| `CastReach` | 10 to 200: how far, in metres, the cast lists look for characters | 60 |
| `BlockGameInput` | 1 or 0: the game gets no keys, mouse or controller while F.A.P.S is open | 1 |
| `HoldPlayer` | 1 or 0 | 1 |
| `FreeCamera` | 1 or 0 | 1 |
| `HideGameHud` | 1 or 0: the switch **Hide the game's HUD while you film** (see [Hiding the HUD](Cameras-and-Shots#hiding-the-hud)) | 1 |
| `ShowCameraHint` | 1 or 0: the line of camera keys at the top of the screen while you film. 0 hides it while `HideGameHud` is 1 | 1 |
| `MmdCamera` | 1 or 0: MMD cameras direct the free camera | 0 |
| `MmdCameraCorrect` | 1 or 0: MMD cameras are corrected (see [MMD motions and cameras](MMD-Motions-and-Cameras#when-it-films-too-low-or-too-high)). What every pack shares; a pack's own is in `Library.json`, below | 0 |
| `MmdCameraAuto` | 1 or 0: the correction is worked out from the dance and the cast; 0 leaves only the offset | 1 |
| `MmdCameraOffset` | -60 to 60 (cm): the camera raised or lowered by that much | 0 |
| `MmdCameraLens` | 1: MMD cameras film through their own field of view; 0: through the game's, from nearer or further | 1 |
| `PackShots` | 1 or 0: a pack's placed shots direct the free camera | 1 |
| `CameraTakeBack` | 0 to 30 seconds; 0 never takes the camera back from you | 3 |
| `ScreenEffects` | 1 or 0: packs' and other mods' screen effects change the game's picture | 1 |
| `GameFieldOfView` | 20 to 120 (degrees) | 45 |
| `FadeWhilePlaying` | 1 or 0 | 1 |
| `FadeOpacity` | 5 to 100 (%) | 20 |
| `UseReShadeEvents` | 1 or 0: draw through ReShade's events when ReShade is loaded | 1 |
| `WatchOtherMods` | 1 or 0: note which mod in the game writes into F.A.P.S's folder, so `FAPS.log` can name it | 1 |
| `FirstPerson` | 1 or 0: the view is through a role's own eyes (see [First person](Cameras-and-Shots#first-person)) | 0 |
| `FirstPersonRole` | 0: the role you are cast in (the first role cast when you are not in the scene); 1 to 16: that role | 0 |
| `FirstPersonHeadTracking` | 1: the view turns, nods and tilts as the head does; 0: a level horizon | 1 |
| `FirstPersonTurnWithHead` | 1 or 0: with a level horizon, the view turns round when the character does | 1 |
| `FirstPersonEyeUp`, `FirstPersonEyeForward`, `FirstPersonEyeSide` | -100 to 100 (cm, decimals allowed): where the eye sits from the character's own eyes | 0 |
| `FirstPersonSensitivity` | 0 to 10 (decimals allowed): how far the mouse turns the look | 1 |
| `FirstPersonInvertY` | 1 or 0 | 0 |
| `FirstPersonLookYaw` | 0 to 180 (degrees): how far the look may turn left and right of the head's straight ahead | 90 |
| `FirstPersonLookPitch` | 0 to 90 (degrees): the same, up and down | 60 |
| `FirstPersonSmoothing` | 0 to 0.5 (seconds): the head's turns eased over that long; 0 follows it exactly | 0 |
| `FirstPersonAboveFloor` | 1 or 0: the eye is kept above the floor the scene stands on | 1 |
| `FirstPersonFloorMargin` | 0 to 100 (cm) | 5 |
| `FirstPersonHideHeadgear` | 1 or 0: the viewer's own headgear is hidden while first person has the view | 1 |
| `FirstPersonHideHead` | 1 or 0: their head, hair and face too (a trial) | 0 |
| `ExactAlignment` | 1 or 0: everyone moves exactly as the animation has them (see [Exact alignment](Play-Window#exact-alignment)) | 0 |
| `LoopPacks` | 1 or 0: packs you play go round smoothly until you stop them (see [Loop smoothly](Play-Window#loop-smoothly)). What every pack shares; a pack's own is in `Library.json`, below | 0 |
| `AutoNext` | 0: stages wait for their button; 1: they move on after `AutoNextLaps` times round; 2: after `AutoNextSeconds` (see [Stages that move on by themselves](Play-Window#stages-that-move-on-by-themselves)) | 0 |
| `AutoNextLaps` | 1 to 50 | 3 |
| `AutoNextSeconds` | 1 to 600 | 15 |
| `HudHidesGame` | 1 or 0: `HideGameHud` hides the game's HUD while the free camera has the view | 1 |
| `HudHidesNext` | 1 or 0: it hides the Next button too | 0 |
| `HudHidesNotes` | 1 or 0: and what F.A.P.S says over the picture while a scene plays | 0 |
| `HudOneSwitch` | 1: the switches 1.0.5 had for the HUD were carried over to the ones above. Written by F.A.P.S at its first start; nothing to change | 0 |
| `KeysPage` | F.A.P.S's keys in its first window: 0 shown only when the emergency key opened F.A.P.S; 1 shown; 2 hidden. The **Controls** button there sets it | 0 |
| `FreeCameraSpeed` | 0.25 to 4: how fast the free camera flies | 1 |
| `FreeCameraSensitivity` | 0.1 to 5: how far the mouse turns the free camera | 1 |
| `Welcome` | 1: the welcome is still to be read. Written by F.A.P.S at its very first start, and gone once you click **Got it** | 0 |
| `KeepCloseCharacters` | 1 or 0: the game is asked not to hide characters the free camera comes close to | 1 |

### `[Simulation]`

Every setting of [Settings > Holds and bodies](Settings#holds-and-bodies) and [Advanced](Advanced-Settings), by the
INI key given there. Switches are 1 or 0; numbers are plain decimals.

### `[Anim]`, `[Skyrim]` and `[Mmd]`

How each kind of animation plays: game and imported clips, Skyrim, MMD. Every key is in
[Advanced settings > Animation](Advanced-Settings#animation), and `FAPS.ini` lists them all with their defaults. Left at
those, every pack plays exactly as it always has.

### `[Play]`

| Key | Values | Default |
| --- | --- | --- |
| `Order` | How the Play window's list is sorted, for example `length descending favourites`. Not there for the usual order, by name. | none |
| `Filter` | The filter you left on, for example `tag:Slow -tag:Tavern`. Not there without one. A filter longer than `Settings.ini` can hold is not remembered; the window says so | none |

### `[Studio]`

| Key | Values | Default |
| --- | --- | --- |
| `Snap` | 1 or 0: **Snap** in the Studio's toolbar, what you drag on the timeline is caught by what is near it | 1 |
| `Follow` | 1 or 0: **Follow** in the Studio's toolbar, the view goes along with the playhead while the scene plays | 1 |
| `ScrubSound` | 1 or 0: **Scrub sound** in the Studio's toolbar, a moment of the pack's sounds is heard as you drag the playhead | 1 |
| `Frames` | How the Studio shows and takes times: 0 is seconds, 24, 30 or 60 is frames, so many to a second | 0 |
| `X`, `Y`, `Width`, `Height` | Where the Studio was left, in ten-thousandths of the screen. Written only when you move or size it yourself | none |

Delete the section to put the Studio back to where it first opens, with Snap, Follow and Scrub sound on and times in seconds.

### `[StudioBeats]`

The beats you set with **Beats** in the [Studio](Studio#beats), a line for each pack: its id, then the tempo in beats a
minute, where one of them falls in seconds, and 1 or 0 for **Snap to the beats**. For example
`my-dance=128 0.35 1`. (A pack whose id has anything but plain letters, digits and dashes in it goes by a number, as
in `pack-1234567890`.) Take a pack's line out, or the whole section, to forget the beats.

### `[Debug]`

| Key | Values | Default |
| --- | --- | --- |
| `HeldBody` | 1 tries the held body as a weighted body hanging from its holds, its held limbs within hard limits. In testing; leave it at 0 | 0 |
| `StepNpcs` | 0 refuses every step another mod asks for an NPC walking along (SDK `step_character`). For testing | 1 |

Older names (`SimSkeleton`, `TrackPoses`) are still read, if present, for files written before 1.0; `[Simulation]`'s
`On` and `LogFrames` take their place.

## Other files

| File | What it is |
| --- | --- |
| `bin64\FAPS\Folders.json` | Your own folders in the Play window, and which pack is in which (by the pack's id). Delete it to have no folders; your packs are never touched. It is never written over unread, and a damaged one is put aside as `Folders.damaged.json`, as for `Library.json` below |
| `bin64\FAPS\Library.json` | What you chose for one pack rather than for all of them, by the pack's id. That is **Loop smoothly** (`play.loop`, true or false; only where it differs from every pack's), and **Correct MMD camera** with **This pack** chosen in the Play window: `mmdCamera.correct`, `mmdCamera.auto` (true or false) and `mmdCamera.offset` (centimetres). Created the first time there is something to keep. Delete it and every pack follows Settings again; your packs are never touched. A file that is damaged is put aside as `Library.damaged.json` rather than written over, and F.A.P.S's windows say so until you press **Got it** (a second one as `Library.damaged-2.json`, so the first stays): after a second and a half, in case another program is only halfway through writing it. It also holds your favourites and tags, the author's tags you hid, when a pack was added, when and how often you played it, whether it is yours, your own rules for who may take a part, and your saved casts; delete the file and all of that is gone too. Change or delete it only while the game is closed: F.A.P.S reads it once, and writes what it has over it at the next thing there is to keep. Whatever else a later version keeps in it is left as it is. If another program has the file open when F.A.P.S asks for it, it is not written over either: nothing is kept for one pack alone until it can be read, and F.A.P.S asks again every few seconds. A choice that cannot be saved (the file is read-only, or open elsewhere) holds until the game closes and is tried again as often |
| `bin64\FAPS\Languages\*.po` | Languages you added or corrected. They go over F.A.P.S's own, line by line, and updates leave them alone. See [Languages](Languages) |
| `bin64\FAPS\Bodies.json` | [Body](Bodies) settings for each character, by the game's own name for them |
| `bin64\FAPS.log` | This session's log. See [Troubleshooting](Troubleshooting-and-FAQ#the-log) |
