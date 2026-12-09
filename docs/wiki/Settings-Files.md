# Settings files

*Advanced guide*

## Two files

| File | What it is |
| --- | --- |
| `bin64\FAPS.ini` | The defaults F.A.P.S ships with. DMM puts it back as shipped on every install and update, so **do not edit it**: your changes would be lost |
| `bin64\FAPS\Settings.ini` | Everything you change, in game or by hand. Updates leave it alone |

F.A.P.S reads a setting from `Settings.ini` first, then `FAPS.ini`, then its own built-in default. When you change something
in game it is written to `Settings.ini`; if you set it back to the shipped value, it is taken out of `Settings.ini` again,
so a future FAPS.ini can still improve a default you never changed.

`Settings.ini` is created the first time you change something. To go back to every default, delete it (with the game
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

Keys are Windows virtual-key codes. Copy the `[Keys]` section from `FAPS.ini` into `Settings.ini` and change the
numbers.

| Key | Default | Code |
| --- | --- | --- |
| `Menu` | numpad Enter | 269 (F.A.P.S's own code for numpad Enter) |
| `Play` | numpad \* | 106 |
| `Studio` | numpad - | 109 |
| `Next` | numpad + | 107 |
| `Scene` | numpad / | 111 |

Some other codes: F5 to F12 are 116 to 123, numpad 0 to 9 are 96 to 105, numpad . is 110, Insert 45, Home 36,
Page Up 33, Page Down 34, End 35, Pause 19, Scroll Lock 145. Any code from 1 to 255 works; anything else falls back to the
default. The Settings window lists the keys in use.

A word of warning: some mods use the numpad digits too (Witching Hour uses numpad 0 to 9 for summoning and
dismissing), so check before moving F.A.P.S onto them.

## Every key

### `[Settings]`

| Key | Values | Default |
| --- | --- | --- |
| `InterfaceSize` | 75 to 200 (%) | 100 |
| `Volume` | 0 to 100 (%) | 100 |
| `AudioOffset` | 750 to 1250; 1000 is no offset | 1000 |
| `Partners` | 1 or 0 | 1 |
| `CastReach` | 10 to 200: how far, in metres, the cast lists look for characters | 60 |
| `BlockGameInput` | 1 or 0: the game gets no keys, mouse or controller while F.A.P.S is open | 1 |
| `HoldPlayer` | 1 or 0 | 1 |
| `FreeCamera` | 1 or 0 | 1 |
| `HideGameHud` | 1 or 0: the game's HUD steps aside while the free camera has the view | 1 |
| `ShowCameraHint` | 1 or 0: the line of camera keys at the top of the screen while you film | 1 |
| `MmdCamera` | 1 or 0: MMD cameras direct the free camera | 0 |
| `PackShots` | 1 or 0: a pack's placed shots direct the free camera | 1 |
| `CameraTakeBack` | 0 to 30 seconds; 0 never takes the camera back from you | 3 |
| `ScreenEffects` | 1 or 0: packs' and other mods' screen effects change the game's picture | 1 |
| `GameFieldOfView` | 20 to 120 (degrees) | 45 |
| `FadeWhilePlaying` | 1 or 0 | 1 |
| `FadeOpacity` | 5 to 100 (%) | 20 |
| `UseReShadeEvents` | 1 or 0: draw through ReShade's events when ReShade is loaded | 1 |
| `WatchOtherMods` | 1 or 0: note which mod in the game writes into F.A.P.S's folder, so `FAPS.log` can name it | 1 |

### `[Simulation]`

Every setting of [Settings > Holds and bodies](Settings#holds-and-bodies) and [Advanced](Advanced-Settings), by the
INI key given there. Switches are 1 or 0; numbers are plain decimals.

### `[Anim]`, `[Skyrim]` and `[Mmd]`

How each kind of animation plays: game and imported clips, Skyrim, MMD. Every key is in
[Advanced settings > Animation](Advanced-Settings#animation), and `FAPS.ini` lists them all with their defaults. Left at
those, every pack plays exactly as it always has.

### `[Studio]`

Where the Studio was left, in ten-thousandths of the screen: `X`, `Y`, `Width`, `Height`. Written only when you move or
size the Studio yourself. Delete the section to put the Studio back to where it first opens.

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
| `bin64\FAPS\Folders.json` | Your own folders in the Play window, and which pack is in which (by the pack's id). Delete it to have no folders; your packs are never touched |
| `bin64\FAPS\Bodies.json` | [Body](Bodies) settings for each character, by the game's own name for them |
| `bin64\FAPS.log` | This session's log. See [Troubleshooting](Troubleshooting-and-FAQ#the-log) |
