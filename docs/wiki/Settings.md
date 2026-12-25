# Settings

*Simple at the top, every detail below.*

Open **Settings** from the F.A.P.S window. Everything here takes effect at once, including on a scene that is playing,
and is saved to `bin64\FAPS\Settings.ini` when you let go of the control. Updates never reset it (see
[Settings files](Settings-Files)).

Hover over any control for a moment to see what it does. F.A.P.S's keys have a page of their own (see
[Keys](#keys)).

![Settings](images/09-every-setting.jpg)

## The window's own settings

| Setting | Range (default) | What it does | INI key under `[Settings]` |
| --- | --- | --- | --- |
| **Language** | Automatic, English, Deutsch, Français, 简体中文, or your own (Automatic) | The language of F.A.P.S's windows. Automatic follows the game's text, then Steam, then Windows. See [Languages](Languages) | `Language` (`auto`, or a code such as `de`) |
| **Interface size** | 75% to 200% (100%) | Size of every F.A.P.S window, on top of your display's own scaling | `InterfaceSize` |
| **Volume** | 0% to 100% (100%) | Volume of every pack's sounds | `Volume` |
| **Audio offset** | -250 to 250 ms (0) | Raise it if sound comes late through your speakers or headset | `AudioOffset` (1000 is no offset) |
| **Hands reach partners** | on/off (on) | Hands that touch another character in the animation touch them here, whatever their size | `Partners` |
| **Faces** | As the scene says, Softer, Gentle (as the scene says) | How strongly a scene's expressions show, with a slider for the last two. Gentle also gives a mild face to whoever the scene gives none. The same choice as in the Play window. See [Your choice of faces](Expressions#your-choice-of-faces) | `FaceChoice`, `FaceGentle` under `[Simulation]` |
| **Loop packs smoothly** | on/off (off) | Every pack you play goes round and round until you stop it, its end running straight on into its start. The Play window can set it for one pack, and that wins. Nothing is written into a pack, and packs other mods play end as they always have. See [Loop smoothly](Play-Window#loop-smoothly) | `LoopPacks` |
| **List characters within** | 10 to 200 m (60 m) | How far the Play window and the Studio look for characters to cast, in metres from you. A camp or a town square can reach further than you think; very far off, the game may not be drawing someone until they are brought in. | `CastReach` |
| **Block game input while F.A.P.S is open** | on/off (on) | The game gets no keys, mouse or controller from you while F.A.P.S is open, so reaching for a window never turns the camera. Close F.A.P.S with its key to play. Off, the mouse turns the game's camera away from the windows | `BlockGameInput` |
| **Hold the player still while a scene plays** | on/off (on) | The game gets no keys or mouse from you until the scene stops, so nobody walks or swings mid-dance | `HoldPlayer` |
| **Free camera while a scene plays** | on/off (on) | Fly the view anywhere: mouse to look, WASD to move, Space and Ctrl for up and down, Shift faster, Alt slower | `FreeCamera` |
| **Free camera speed** | 0.25x to 4x (1x) | How fast the free camera flies. The mouse wheel sets it too, while you fly. Shift and Alt still make it faster and slower. Right-click for as made | `FreeCameraSpeed` |
| **Mouse sensitivity** | 0.1x to 5x (1x) | How far the mouse turns the free camera. First person has its own. Right-click for as made | `FreeCameraSensitivity` |
| **Keep characters drawn when the camera is close** | on/off (on) | The game hides a character once the camera comes within about 0.8 m of their head. On, F.A.P.S asks the game not to while its own camera has the view, so you can film as close as you like. The line under it says how it stands. First person asks for this by itself. Needs the free camera. See [Close characters](Cameras-and-Shots#close-characters) | `KeepCloseCharacters` |
| **Hide the game's HUD while you film** | on/off (on) | While the free camera has the view, the game's minimap, quest trackers, prompts and markers step out of the shot, the way they do at the barber. They're back the moment the scene stops. The Play window has the same tick. What it hides is chosen under it. See [Hiding the HUD](Cameras-and-Shots#hiding-the-hud) | `HideGameHud` |
| **The game's HUD** (under it) | on/off (on) | Off, the game keeps its HUD up, and the switch is for the three below alone. Needs the free camera | `HudHidesGame` |
| **Camera keys** (under it) | on/off (off) | On, the line at the top of the screen while you film is gone: who has the camera, and the keys that fly it | `ShowCameraHint` (0 hides it) |
| **The Next button** (under it) | on/off (off) | On, the button that shows with every window closed when a stage waits for it is gone. Its key works without it | `HudHidesNext` |
| **F.A.P.S's notes** (under it) | on/off (off) | On, F.A.P.S says nothing over the picture while a scene plays | `HudHidesNotes` |
| **MMD cameras direct the free camera** | on/off (off) | A pack with an MMD camera on its Camera lane films the scene itself. Needs the free camera. See [MMD motions and cameras](MMD-Motions-and-Cameras) | `MmdCamera` |
| **MMD cameras use their own lens** | on/off (on) | The game zooms as the MMD camera does, shot by shot, and has its own field of view back when the camera lets go. Off, the game's stays and the camera moves nearer or further instead | `MmdCameraLens` |
| **Correct MMD cameras** | on/off (off) | For MMD cameras that film too low or too high. Off, they film exactly as they always have. This is what every pack shares: the Play window can give a pack its own (**This pack**). Nothing is written into a pack. See [MMD motions and cameras](MMD-Motions-and-Cameras#when-it-films-too-low-or-too-high) | `MmdCameraCorrect` |
| **Auto** (under it) | on/off (on) | Works the correction out from the dance and whoever is cast: the floor the dance really stands on, and the chest matched to the character's. Off, only the offset is used | `MmdCameraAuto` |
| **Offset** (under it) | -60 to +60 cm (0) | Moves the camera, and what it looks at, straight up or down, on top of Auto or without it. For a dance made on a taller or shorter model than usual. Right-click for none | `MmdCameraOffset` |
| **Camera shots direct the free camera** | on/off (on) | A pack's placed shots film the scene. Needs the free camera. See [Cameras and shots](Cameras-and-Shots) | `PackShots` |
| **Camera comes back after** | never, 1 to 30 s (3 s) | Moving or looking takes the camera from a shot; it goes back once you leave it still this long | `CameraTakeBack` (0 is never) |
| **Screen effects** | on/off (on) | A pack's fades, flashes, colour, blur and focus over the game's picture, and other mods'. See [Screen effects](Screen-Effects) | `ScreenEffects` |
| **Game's field of view** | 20 to 120 degrees (45) | Read from the game, so there is normally nothing to set. Where F.A.P.S can't read it, set it here: the game's vertical field of view, for MMD shots through the game's lens and for a focus effect. Raise it if MMD shots look too close | `GameFieldOfView` |
| **Windows fade while a scene plays** | on/off (on) | Every window but its Play/Pause button turns see-through while a scene plays | `FadeWhilePlaying` |
| **Faded windows show** | 5% to 100% (20%) | How much of a faded window still shows | `FadeOpacity` |

**Exact alignment** is in the Play window (see [Exact alignment](Play-Window#exact-alignment)), and kept with these as
`ExactAlignment`. While it is on, a line under **Hands reach partners** and one in **Holds and bodies** say so: those
settings are left as you have them, but don't count. **Moves on**, for stages that move on by themselves, is there too
(see [Stages that move on by themselves](Play-Window#stages-that-move-on-by-themselves)), and kept as `AutoNext`,
`AutoNextLaps` and `AutoNextSeconds`.

Under the camera switch, **Camera:** says whether the free camera is ready on this game version, **Close characters:**
what F.A.P.S did to keep them drawn ("off"; "on, ..." while it waits for a scene; "on and working" once the game marked
someone to be hidden and F.A.P.S cleared the mark; or why it can't), and **Game HUD:** whether F.A.P.S can hide the game's HUD on it ("starts with
the first scene you film", "ready", "hidden now", or "unavailable" and why). The **Close characters:** line counts
what F.A.P.S did, not what you see: [Close characters](Cameras-and-Shots#close-characters) has what each wording means.

The window is never taller than the screen. Where its settings don't all fit (on a 1080p screen at 100% interface size
they don't, even with nothing unfolded) they scroll in a part of their own, with a bar at its right.

### Windows fade while a scene plays

![Faded windows while a scene plays](images/07-fade-while-playing.jpg)

While a scene plays, every F.A.P.S window fades to **Faded windows show**, except its **Play** / **Pause** button, which stays
solid so you can always pause. A window comes back:

- while the mouse moves over it;
- while you are using something in it (dragging a slider, an open drop-down);
- when the scene is paused or stopped.

## First person

The scene through a character's own eyes, the camera riding their head. Unfold **First person** to see these. What
each does, and what happens when the scene or the cast changes, is in
[Cameras and shots: First person](Cameras-and-Shots#first-person). **Defaults** puts every one back but the first two.
Under `[Settings]` in the INI.

| Setting | Range (default) | What it does | INI key |
| --- | --- | --- | --- |
| **First person view** | on/off (off) | The view is through a role's eyes. Needs the free camera | `FirstPerson` |
| **Whose eyes** | your own role, or any role (your own) | Your own role is the one you are cast in; when you are not in the scene, the first role with someone in it. The Play window's **View** is the same choice | `FirstPersonRole` (0 your own, or the role's number) |
| **Head tracking** / **Level horizon** | (head tracking) | Head tracking: the view turns, nods and tilts as the head does. Level horizon: the eye rides the head, the horizon stays level and the look is your own | `FirstPersonHeadTracking` (1 or 0) |
| **Turn with the head** | on/off (on) | With a level horizon: the view turns round when the character does. Off, it keeps facing where you left it until the head turns away past the look limits | `FirstPersonTurnWithHead` |
| **Eye up** | -100 to 100 cm (0) | Moves the eye up in the head, or down, from where the character's own eyes are. This and the next two are dragged, a millimetre a step | `FirstPersonEyeUp` |
| **Eye forward** | -100 to 100 cm (0) | Out through the face, or back. A little forward keeps your own face and hair out of the picture | `FirstPersonEyeForward` |
| **Eye side** | -100 to 100 cm (0) | To the character's right, or below zero to their left | `FirstPersonEyeSide` |
| **Mouse sensitivity** | 0x to 10x (1x) | How far the mouse turns the look. At 1 it turns as the free camera does along the horizon | `FirstPersonSensitivity` |
| **Invert Y** | on/off (off) | Pulling the mouse back looks up | `FirstPersonInvertY` |
| **Look left and right** | 0 to 180 degrees (90) | How far the look may turn from the head's own straight ahead, either way. 180 is all the way round | `FirstPersonLookYaw` |
| **Look up and down** | 0 to 90 degrees (60) | The same, up and down | `FirstPersonLookPitch` |
| **Smoothing** | off to 0.5 s (off) | Eases the head's turns over about this long. Off, the view follows the head exactly | `FirstPersonSmoothing` (seconds) |
| **Keep above the floor** | on/off (on) | The eye never goes under the floor the scene stands on, even when the head does | `FirstPersonAboveFloor` |
| **Floor margin** | 0 to 100 cm (5 cm) | The least height the eye keeps above that floor | `FirstPersonFloorMargin` |
| **Hide your own headgear** | on/off (on) | While you look through someone's eyes, their helmet, hat, mask, hood or glasses are hidden, and put back when you leave | `FirstPersonHideHeadgear` |
| **Hide your own head too (trial)** | on/off (off) | Also hides that character's head, hair and face. A trial: on some characters it may hide more than it should, or less | `FirstPersonHideHead` |
| **Recentre** | | Looks straight ahead again, the way the head faces. With every window closed, a middle click does the same | |

The line at the bottom of the block says how first person stands: off, whose eyes it is through, what it is waiting
for, or that it is unavailable because the free camera is, and why.

## Holds and bodies

Every setting of the [simulated skeleton](Simulated-Skeleton). **Defaults** puts every one back. Under `[Simulation]` in
the INI.

| Setting | Range (default) | What it does | INI key |
| --- | --- | --- | --- |
| **Simulated skeletons** | on/off (on) | Holds are solved on F.A.P.S's own skeletons (joints within their ranges, weight, the holder leading) and the characters are put in their pose exactly. Off: holds are solved on the animated pose, as in early versions | `On` |
| **Response speed** | 0.25x to 4x (2x) | How fast a body moves under its holds and its weight: swinging, falling, following the hand, going back to its animation. 1 is as first made; 2 twice as fast | `Speed` |
| **Gravity** | on/off (on) | What a hold lifts off the floor is pulled down, and hangs from the hold | `Gravity` |
| **Gravity strength** | 0x to 3x (1x) | How strongly what is off the floor is pulled down | `GravityStrength` |
| **Joint limits** | on/off (on) | Movement a hold causes never takes a joint past its range. The animation's own movement is never limited | `JointLimits` |
| **Stiff near the end of range** | 0x to 4x (1x) | Joints resist more and more toward the ends of their ranges, so a falling limb slows before its limit | `EndStiffness` |
| **Damping** | on/off (on) | A living body, not a rag doll: movement away from the animation is slowed | `Damping` |
| **Limbs** | 0x to 4x (1x) | How much limbs resist turning away from their animation | `LimbDamping` |
| **Swinging** | 0x to 4x (1x) | How much a body off the floor resists swinging as a whole | `SwingDamping` |
| **Back to the animation** | 0x to 4x (1x) | How gently a body standing on its animation, pulled from it and let go, goes back to it | `ReturnDamping` |
| **Floor cushion** | on/off (on) | What comes down onto the floor slows as it nears it and does not skate along it | `FloorCushion` |
| **Bodies keep apart** | on/off (on) | Bodies held together do not pass through each other | `KeepApart` |
| **Holds close exactly** | on/off (on) | The last step of every frame puts each held part exactly in the hand, and keeps its turn there | `ExactHolds` |
| **Grip keeps the part's turn** | 0x to 3x (1x) | How firmly a closed hand keeps the turn of what it holds | `GripTurn` |
| **Holder's wrist gives** | 0 to 1 (0.5) | How far the holder's wrist turns, before the held body does, when what it holds cannot turn as far as the hand. 0: never | `HolderWrist` (stored as 1 minus this) |
| **Held body follows the hold** | 0 to 1 (0.75) | How much the held body's place and turn are the hold's rather than its animation's | `HeldPlace` (stored as 1 minus this) |
| **Held limb follows the hold** | 0 to 1 (0.97) | How much a held limb, from its hip or shoulder to the hold, is the hold's rather than its animation's | `HeldLimb` (stored as 1 minus this) |
| **Let go: simulated for** | 0 to 10 s (3 s) | A body let go falls, if lifted, then goes back to its animation; this long at most | `LetGoTime` |
| **Log every frame** | on/off (off) | Every frame of a scene to `FAPS.log`: holds, limbs and the simulated bodies. For testing; the log grows quickly | `LogFrames` |

The three "follows" and "gives" settings are stored the other way round in the INI and the SDK (how much of its
**animation** the part keeps), so `HeldPlace=0.25` is "Held body follows the hold: 0.75".

### Tuning tips

- **Holds feel floaty or slow to settle**: raise **Response speed**, or the **Swinging** damping.
- **Held bodies swing too stiffly**: lower **Limbs** and **Swinging**.
- **A held character drifts away from their own animation too much**: lower **Held body follows the hold**.
- **A lifted body falls too fast or too slow**: **Gravity strength**.
- **Something looks wrong and you want to start over**: **Defaults** here, and the **Defaults** of each Advanced group.

## Advanced

Rotation limits, the solver, buffers and thresholds, easing and blending, fitting, faces, how each kind of animation
plays (game and imported clips, Skyrim, MMD), the list of other mods F.A.P.S has seen, and the mods that have touched
F.A.P.S this session. Each has its own page: [Advanced settings](Advanced-Settings).

## Keys

The small **Controls** button in F.A.P.S's first window shows the keys below it, and puts them away
again. (**Controls...** at the bottom of Settings goes there too.) They're away until you ask for them, unless
[the emergency key](#the-emergency-key) opened F.A.P.S. Once you have shown or hidden them yourself, they stay that way,
whichever key you open F.A.P.S with; a right-click on **Controls** goes back to how it was made. **What's new**, beside it,
shows what this version brings in the same place (what is new, what has changed and what is fixed), and the flag the [languages](Languages): one of them at a time, and a
second click puts it away.
**Wiki / guides** opens this wiki in your browser.

Each of F.A.P.S's keys is a button showing its key. To change one, click it: it reads
**Press a key...**, and the next key you press becomes that action's key. **Esc** keeps the key it had, and so does a
click anywhere else. Right-click a key for F.A.P.S's own, or click **Default keys** for all of them. A change works at
once: the buttons, the scene's prompt and the camera line show the new key straight away.

| Key | Default | What it does | INI key under `[Keys]` |
| --- | --- | --- | --- |
| **Menu** | Num Enter | Opens the F.A.P.S window; pressed again, puts every F.A.P.S window away | `Menu` |
| **Play** | Num \* | Opens or closes **Play** | `Play` |
| **Studio** | Num - | Opens or closes the **Studio** | `Studio` |
| **Next** | Num + | Presses the scene's trigger | `Next` |
| **Scene** | Num / | Plays or pauses the scene; held, stops it | `Scene` |
| **Camera** | Num . | While a scene plays with the free camera: steps from the free camera through each role's eyes (your own first) and back. See [First person](Cameras-and-Shots#first-person) | `Camera` |

Two actions never share a key. Give one a key another has and they swap: the other takes the old key, and the window
says so.

Keys set here are kept in `bin64\FAPS\Settings.ini`, which updates leave alone, so an update never resets them. A key
changed by hand in `FAPS.ini` (DMM's **Config** button opens it) counts only while `Settings.ini` has no key for that
action. Then it is used, and copied into `Settings.ini` the next time the game starts (`FAPS.log` says which), so the
next update doesn't lose it. Once `Settings.ini` has a key for that action, set here or copied before, that one wins: a
later change in `FAPS.ini` does nothing but a line in `FAPS.log` saying it isn't used. Change it here instead.

**Actions without a key.** Three have none until you give them one, and a right-click takes it away again: **Exact**
([Exact alignment](Play-Window#exact-alignment) on or off), **Gear** ([everyone's gear](Outfits#everyone-at-once) hidden
or back) and **HUD** ([hiding the HUD](Cameras-and-Shots#hiding-the-hud) on or off). The others always have one, so while
one of these has no key to swap, it can't take theirs: the window says whose it is, and waits for another.

**Which keys.** Letters, digits, F1 to F24, the numpad (numpad Enter too), Insert, Home, End, Page Up, Page Down,
Scroll Lock and punctuation. These are not taken, and the window says why when you press one: mouse buttons; Esc, which
puts the windows away and stops a scene; the Windows keys; Alt, Shift, Ctrl, W, A, S, D and Space, which fly the free
camera; Enter, Tab and the arrows, which work F.A.P.S's windows (numpad Enter is fine); Delete, which removes what is
chosen in the Studio; Caps Lock, Num Lock and Print Screen; and Pause, which Windows lets go of the moment it is
pressed, too soon for F.A.P.S to see. A key the game uses as well does both, so pick one it leaves free.

F.A.P.S 1.0.5 did take most of those when they were written into the file by hand. If `Settings.ini` still has one, its
action goes back to F.A.P.S's own key, and the first window says so, once: which action, which key it had and why
that can't be one, and the key it is on now.

**Num Lock.** With Num Lock off, the numpad's digits and its **.** work as Insert, End, the arrows, Delete and the rest,
and the window says so when you press one. Turn Num Lock on to give an action a numpad digit. Numpad 0, 1, 3, 7 and 9
pressed with Num Lock off are taken as Insert, End, Page Down, Home and Page Up, so the key of that name works it too.
Camera's own key, Num ., is Delete while Num Lock is off, so it does nothing then: turn Num Lock on, or give Camera
another key.

**An update that brings a new key.** If you had already given one of your keys to something a later version gives a
key of its own (Num . for Camera), yours stays where you put it, the new action takes the first of F.A.P.S's own keys
that is free, and `FAPS.log` says which.

### The emergency key

Menu's key opens F.A.P.S, and the keys are changed inside F.A.P.S. On a keyboard without numpad Enter that would leave
no way in, so one more key opens F.A.P.S as well: **F11**.

- **When it works.** On an install where you haven't set a key yet, until it stops (below). A line at the top of the
  screen says so for a few seconds once you are in the world, each time the game starts: which key opens F.A.P.S, and
  that F11 does too.
- **What it does.** F11 opens F.A.P.S as Menu's key would, with the keys showing and a note on what to do (if you have
  put the keys away yourself they stay away, and the **Controls** button is gold instead): click **Menu**'s key, then press a key your keyboard has. Pressed again, it puts the windows away.
- **When it stops.** As soon as you give **Menu** a key here by pressing it, or open F.A.P.S with Menu's own key.
  Either shows that your keyboard has Menu's key. From then on F.A.P.S doesn't read F11 at all, so a mod with its own
  menu on F11 has it to itself. Until then, F11 opens both. `Settings.ini` remembers, so an update doesn't bring it
  back. If one of these keys was already set in `Settings.ini` before this version, it never comes on at all.
- **Another action's key doesn't stop it.** Set Play's key first, say, and F11 goes on opening F.A.P.S, at later starts
  too: Menu may still be on a key you can't press.
- **When it comes back.** If Menu ends up on a key you didn't press for it, F11 opens F.A.P.S again, and the window
  says so. That happens with **Default keys**, a right-click on Menu's key, or a swap that hands Menu another action's
  key. It stops again by the same two rules.
- **The line under the keys** says how it stands: **Emergency key: F11, on** or **retired**. Retired, it has a
  **Turn on again** button. Turned on again, it works until you next give Menu a key or open F.A.P.S with Menu's key.
- While one of the keys above is F11 itself, F11 is that action's key and nothing else. Give it to an action other
  than Menu while Menu is still on a key you can't press, and the window warns you to give Menu a key before you close
  the window.

`FAPS.log` says how the emergency key stands at every start, and whenever that changes (lines starting `Keys:`).

| INI key under `[Keys]` | File | Values |
| --- | --- | --- |
| `Emergency` | `FAPS.ini`, or `Settings.ini` (which wins) | The key's code, as for the other keys (122 is F11, the default). Empty or 0: no emergency key at all |
| `EmergencyRetired` | `Settings.ini` | Written by F.A.P.S. 1: Menu was given a key here; 2: F.A.P.S was opened with Menu's key; 3: keys were set already; 0: on, and staying on though keys are set (turned on again, back on after Menu's key moved, or only another action's key set so far) |

## For other mods

Every setting on this page and in Advanced can be read and changed by name, with `Settings.<key>` for the window's
own (`Settings.Volume`) and `Simulation.<key>` for the rest (`Simulation.Speed`). The Animation groups are the
exception for now: they're the player's own, in `Settings.ini` only. See
[SDK reference: settings](SDK-Reference#settings).
