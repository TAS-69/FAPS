# Keys and controls

*Simple guide*

## F.A.P.S's keys

As shipped, all on the numpad, so they stay out of the game's way. They work with the windows closed, and wait while you
are typing in a text box.

| Key | What it does |
| --- | --- |
| **Numpad Enter** | Opens the F.A.P.S window. Pressed again, puts every F.A.P.S window away |
| **Numpad \*** | Opens or closes **Play** |
| **Numpad -** | Opens or closes the **Studio** |
| **Numpad +** | **Next**: presses the scene's on-screen button (the trigger of a section that loops or holds) |
| **Numpad /** | Plays or pauses the scene. **Hold it** to stop the scene |
| **Numpad .** | **Camera**: while a scene plays with the free camera, steps from the free camera to your own eyes, then each other role's eyes, then back (see [First person](Cameras-and-Shots#first-person)). Needs Num Lock on. It does nothing with no scene, with the free camera off, or where the free camera is unavailable on your game version |

Three more actions have no key until you give them one:

| Action | What it does |
| --- | --- |
| **Exact** | Turns [Exact alignment](Play-Window#exact-alignment) on or off |
| **Gear** | Hides [everyone's gear](Outfits#everyone-at-once) while a scene plays, or brings it back |
| **HUD** | Turns [hiding the HUD while you film](Cameras-and-Shots#hiding-the-hud) on or off |

To change them, click the small **Controls** button in F.A.P.S's first window, click a key, then press the one you want (see
[Keys](Settings#keys)).
They're kept in `bin64\FAPS\Settings.ini`, which updates leave alone.

**No numpad?** On an install where no key has been set yet, **F11** opens F.A.P.S too, with its
keys showing. Click **Menu**'s key and press one your keyboard has. F11 is only there to get you in: once you have
given Menu a key, or opened F.A.P.S with Menu's own key, it stops opening F.A.P.S, so another mod can use it (see
[The emergency key](Settings#the-emergency-key)).

## While a scene plays

By default the player is held still and the camera is free. Both can be turned off in [Settings](Settings).

![The free camera](images/08-free-camera.jpg)

| Input | Camera |
| --- | --- |
| **Mouse** | Look around (with a F.A.P.S window open, hold the **right mouse button** to look) |
| **W A S D** | Move forward, left, back, right |
| **Space** / **Ctrl** | Rise / sink |
| **Shift** | Faster |
| **Alt** | Slower |
| **Wheel** | How fast it flies, from 0.25x to 4x: four notches for twice as fast. It's remembered. Over a F.A.P.S window the wheel scrolls that window instead |

**Free camera speed** and **Mouse sensitivity** (how far the mouse turns it) are in [Settings](Settings) too.

In first person the mouse looks round from the head you are in, the flying keys do nothing, and a **middle click**
looks straight ahead again.

The game gets no keys or mouse from you while the player is held, so pressing W moves the camera, not your character.
While a pack's shot or MMD camera films the scene, moving or looking takes the camera from it; leave it still for three
seconds and the shot takes it back (see [Cameras and shots](Cameras-and-Shots)).
Stopping the scene gives the game its camera and your character back.

## In the windows

- Drag a window by its title area. The Studio can also be sized from any edge or its bottom-right corner.
- The **x** in a window's corner closes it.
- While a scene plays, every window but its **Play/Pause** button fades (see [Settings](Settings#windows-fade-while-a-scene-plays)).
  Move the mouse over a window to bring it back.
- Hover over most controls for a moment to see what they do.
- In Advanced settings, **right-click** a slider to put it back to its default.

## In the Studio

| Input | What it does |
| --- | --- |
| **Wheel** | Zoom the timeline in and out |
| **Shift + wheel** | Move along the timeline |
| **Ctrl + wheel**, or the wheel over the names column | Scroll up and down through the lanes |
| **Drag the lanes** where they are empty, or anywhere with the **middle button** | Move the view |
| **Click or drag the ruler** | Scrub: the characters show that moment at once |
| **Drag a block** | Move it. Drag its ends to trim it. Drag a clip or an expression up or down for another character's lanes |
| **Click a block, then drag one of its handles** | Its blends, which part of its file plays, and its speed (see [Handles](Studio#handles)) |
| **Shift + click** a block | Select it with the others, or leave it out again |
| **Shift + drag** over empty lanes | A box: every block it touches is selected with the others |
| **Shift** while dragging a block, its right end or a stage's end | All that follows goes along |
| **Alt** while dragging a block, its ends, the playhead or a number | Finer: a tenth of the speed, and nothing snaps |
| **Shift** while dragging a number | Ten times the speed |
| **Right-click** while dragging on the timeline | Put it back where it was |
| **Left** / **Right** | With blocks selected, moves them by a hundredth of a second (or a frame); with none, the playhead by a tenth. **Shift**: ten of those steps. **Alt**: a tenth of one |
| **Up** / **Down** | The playhead to the last / next place where something begins or ends |
| **Space** | Play or pause |
| **Delete** | Remove the selection |
| **Ctrl + C** / **Ctrl + X** / **Ctrl + V** | Copy or cut the selected blocks; paste them at the playhead, in this pack or another |
| **Ctrl + J** | Duplicate the selected blocks, right after them |
| **Ctrl + K** | Split the selected blocks at the playhead |
| **Ctrl + Z** / **Ctrl + Y** | Undo / redo |
| **Drag the bar under the lanes** | Share the room between the lanes and the controls. Double-click it: as much as the lanes need |

The **?** button in the Studio's toolbar lists these too.
