# Settings

*Simple at the top, every detail below.*

Open **Settings** from the F.A.P.S window. Everything here takes effect at once, including on a scene that is playing,
and is saved to `bin64\FAPS\Settings.ini` when you let go of the control. Updates never reset it (see
[Settings files](Settings-Files)).

Hover over any control for a moment to see what it does. The keys in use are listed at the bottom of the window.

![Settings](images/09-every-setting.jpg)

## The window's own settings

| Setting | Range (default) | What it does | INI key under `[Settings]` |
| --- | --- | --- | --- |
| **Interface size** | 75% to 200% (100%) | Size of every F.A.P.S window, on top of your display's own scaling | `InterfaceSize` |
| **Volume** | 0% to 100% (100%) | Volume of every pack's sounds | `Volume` |
| **Audio offset** | -250 to 250 ms (0) | Raise it if sound comes late through your speakers or headset | `AudioOffset` (1000 is no offset) |
| **Hands reach partners** | on/off (on) | Hands that touch another character in the animation touch them here, whatever their size | `Partners` |
| **List characters within** | 10 to 200 m (60 m) | How far the Play window and the Studio look for characters to cast, in metres from you. A camp or a town square can reach further than you think; very far off, the game may not be drawing someone until they are brought in. | `CastReach` |
| **Block game input while F.A.P.S is open** | on/off (on) | The game gets no keys, mouse or controller from you while F.A.P.S is open, so reaching for a window never turns the camera. Close F.A.P.S with its key to play. Off, the mouse turns the game's camera away from the windows | `BlockGameInput` |
| **Hold the player still while a scene plays** | on/off (on) | The game gets no keys or mouse from you until the scene stops, so nobody walks or swings mid-dance | `HoldPlayer` |
| **Free camera while a scene plays** | on/off (on) | Fly the view anywhere: mouse to look, WASD to move, Space and Ctrl for up and down, Shift faster, Alt slower | `FreeCamera` |
| **Hide the game's HUD while you film** | on/off (on) | While the free camera has the view, the game's minimap, quest trackers, prompts and markers step out of the shot, the way they do at the barber. They're back the moment the scene stops. Needs the free camera | `HideGameHud` |
| **Show the camera keys at the top** | on/off (on) | The line at the top of the screen while you film: who has the camera, and the keys that fly it. Off, nothing of F.A.P.S's is left on screen while the scene plays with every window closed. Needs the free camera | `ShowCameraHint` |
| **MMD cameras direct the free camera** | on/off (off) | A pack with an MMD camera on its Camera lane films the scene itself. Needs the free camera. See [MMD motions and cameras](MMD-Motions-and-Cameras) | `MmdCamera` |
| **Camera shots direct the free camera** | on/off (on) | A pack's placed shots film the scene. Needs the free camera. See [Cameras and shots](Cameras-and-Shots) | `PackShots` |
| **Camera comes back after** | never, 1 to 30 s (3 s) | Moving or looking takes the camera from a shot; it goes back once you leave it still this long | `CameraTakeBack` (0 is never) |
| **Screen effects** | on/off (on) | A pack's fades, flashes, colour, blur and focus over the game's picture, and other mods'. See [Screen effects](Screen-Effects) | `ScreenEffects` |
| **Game's field of view** | 20 to 120 degrees (45) | The game's own vertical field of view, so MMD shots keep their framing and a focus effect finds its part. Raise it if MMD shots look too close | `GameFieldOfView` |
| **Windows fade while a scene plays** | on/off (on) | Every window but its Play/Pause button turns see-through while a scene plays | `FadeWhilePlaying` |
| **Faded windows show** | 5% to 100% (20%) | How much of a faded window still shows | `FadeOpacity` |

Under the camera switch, **Camera:** says whether the free camera is ready on this game version, and **Game HUD:**
whether F.A.P.S can hide the game's HUD on it ("starts with the first scene you film", "ready", "hidden now", or
"unavailable" and why).

### Windows fade while a scene plays

![Faded windows while a scene plays](images/07-fade-while-playing.jpg)

While a scene plays, every F.A.P.S window fades to **Faded windows show**, except its **Play** / **Pause** button, which stays
solid so you can always pause. A window comes back:

- while the mouse moves over it;
- while you are using something in it (dragging a slider, an open drop-down);
- when the scene is paused or stopped.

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

## For other mods

Every setting on this page and in Advanced can be read and changed by name, with `Settings.<key>` for the window's
own (`Settings.Volume`) and `Simulation.<key>` for the rest (`Simulation.Speed`). The Animation groups are the
exception for now: they're the player's own, in `Settings.ini` only. See
[SDK reference: settings](SDK-Reference#settings).
