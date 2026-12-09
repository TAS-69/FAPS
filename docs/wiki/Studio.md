# The Studio in full

*Advanced guide. New to the Studio? Start with [Your first pack](Studio-Basics).*

![The Studio](images/05-studio.jpg)

The Studio window has three parts, top to bottom: the **toolbar**, the **lanes** (the timeline), and the **controls**
for whatever is selected. A bar between the lanes and the controls shares the room between them: drag it, or
double-click it to give the lanes as much as they need. Everything saves by itself, and **Undo** / **Redo** (Ctrl+Z,
Ctrl+Y) cover every change.

The window can be sized from any edge or its bottom-right corner. It remembers its place and size as a **share of the
screen**, so it comes back the same on any display or resolution, and everything in it scales with **Interface size**
in [Settings](Settings).

## Toolbar

The toolbar's rows wrap to the window's width, so nothing is ever hidden off the edge.

**First row: the pack**

| Control | What it does |
| --- | --- |
| Pack drop-down | Which pack you are editing. It is also the pack Play shows |
| **New** | An empty pack |
| **Duplicate** | A copy of this pack, to try something without losing the original |
| **Export** | One `.fapspack` file to share, with every animation, sound and camera inside, in `bin64\FAPS\Exports` |

**Second row: playing and adding**

| Control | What it does |
| --- | --- |
| **Play** / **Pause** | Plays the pack on the cast, from the playhead |
| **\|<** | Back to the start |
| **+ Animation** | An FBX, GLB, glTF, VMD or VPD file, at the playhead, on the selected character. An MMD face or camera file adds its faces or its camera. See [MMD motions and cameras](MMD-Motions-and-Cameras) |
| **+ Game clip** | One of the game's own animations: type at least three letters to search (for example `phw dance`), then click one. The few that can't play in F.A.P.S (a bow's string, a clip for another skeleton) say why when you click them |
| **+ Sound** | A WAV, MP3, M4A, AAC, WMA or FLAC file, at the playhead |
| **+ Action** | An outfit change, a part hidden, or anything another mod offers, at the playhead. See [Actions](Actions) |
| **+ Expression** | A face for the selected character at the playhead. See [Expressions](Expressions) |
| **+ Section** | Splits the timeline at the playhead. See [Sections and triggers](Sections-and-Triggers) |
| **+ Shot** | A camera placed in the scene at the playhead, standing where the free camera is and looking at whoever is in front of it. See [Cameras and shots](Cameras-and-Shots) |
| **+ Object** | Something the selected character carries (the sword on the hip, the shield on the back, what a hand holds) put in a hand or on any part of anyone, from the playhead. See [Carried objects](Carried-Objects) |
| **+ Effect** | Something done to the whole picture from the playhead: a fade to black or white and back, a flash, colour drained or heightened, a tint, a blur, the focus on a part of someone, film bars. See [Screen effects](Screen-Effects) |
| **+ Lock** | Holds two body parts together from the playhead. See [Holds](Holds) |
| **Find holds** | Looks through the animations for hands and feet resting on a partner and locks each one. Needs two characters |
| **+ Character** | Another role, up to eight |
| **Undo** / **Redo** | Every change, back and forth |
| **?** | The mouse and keyboard help |

## Lanes

From top to bottom:

| Lane | Holds |
| --- | --- |
| **Stages** | The pack's sections, if it has any. Click a stage's name to rename it; drag its right edge to move the join |
| *One per character*, named after the role | That character's animations and game clips. An overlay (an MMD hand pose or head turn laid over the animation under it) is a slimmer pale block along the bottom |
| **face** under each character | That character's expressions |
| **Sound** | Every sound, one row each |
| **Camera** | MMD cameras, only when the pack has one. See [MMD motions and cameras](MMD-Motions-and-Cameras) |
| **Shots** | Placed camera shots, only when the pack has one; a cue in a paler block. See [Cameras and shots](Cameras-and-Shots) |
| **Actions** | Every action |
| **Objects** | Every carried object. See [Carried objects](Carried-Objects) |
| **Effects** | Every screen effect. See [Screen effects](Screen-Effects) |
| **Locks** | Every hold |

Blocks are coloured by kind. Clicking one selects it and shows its controls; clicking a character's name selects the
character; clicking empty space shows the pack's own controls.

### Mouse and keys

| Input | What it does |
| --- | --- |
| Wheel | Zoom the timeline |
| Shift + wheel | Along the timeline |
| Ctrl + wheel, or the wheel over the names | Up and down through the lanes |
| Middle button drag | Drag the timeline |
| Click or drag the ruler | Scrub: the characters show that moment at once |
| Drag a block / its ends | Move / trim. **Alt** while dragging turns snapping off |
| Space | Play or pause |
| Delete | Remove the selection |
| Ctrl + Z / Ctrl + Y | Undo / redo |

## Controls for each kind

### Animation (clip)

| Control | What it does |
| --- | --- |
| **Name** | Shown on the block |
| **Character** | Which role plays it |
| **Loop** | Repeats the file for as long as the block lasts |
| **Stay in place** | Takes steady travel out, so a walk walks on the spot |
| **Shared space** | Stands where the file puts them, so characters animated together in one file stay together |
| **Starts** / **Lasts** | Where the block sits and how long it is, in seconds |
| **From** | Where in the file it starts playing (trims the front) |
| **Speed** | 0.05x to 8x |
| **Blend in** / **out** | Seconds to blend from and back to whatever plays before and after |
| **Left** / **Back** / **Turn** / **Height** | Moves this clip in the scene, from the character's place: metres and degrees |
| **Floor** | Whatever holds the body up in the animation (feet, hands, knees, back) meets the floor |
| **Contacts** | Hands keep touching what they touch: their own body and their partner |
| **Clearance** | Arms and thighs stay out of a fuller body |

**Floor**, **Contacts** and **Clearance** can also be turned off for every pack in [Advanced settings](Advanced-Settings#fitting).

### Sound

| Control | What it does |
| --- | --- |
| **Name** | Shown on the block |
| **Volume** | 0 to 2 |
| **Loop** | Repeats for as long as the block lasts |
| **Keeps the time** | The animation follows this sound exactly. Use it for the music |
| **Plays through loops** | Goes on when a section loops, instead of starting again with it |
| **Starts** / **Lasts** / **From** | As for animations |
| **Offset** | The song against a dance that starts at 0, in MMD's frames (30 a second): 0 starts it with the dance's first frame, above 0 that many frames later, below 0 that far into the song. Sets **Starts** and **From** |

### Camera

An MMD camera. It films the scene while **MMD cameras direct the free camera** is on (in [Settings](Settings), or **MMD
camera directs the view** in the Play window).

| Control | What it does |
| --- | --- |
| **Name** | Shown on the block |
| **Frames** | The character it films: each shot is laid over their body, so a close-up stays on their face whatever their proportions |
| **Distance** | 0.25x to 4x: how far it stands from what it looks at, as a multiple of the MMD camera's own distance |
| **Starts** / **Lasts** / **From** | As for animations. Outside its block you fly the free camera yourself |

### Shot

A placed camera shot: where it stands, what it looks at, how it cuts or glides in and how closely it follows. Its
controls are described in [Cameras and shots](Cameras-and-Shots#placed-shots).

### Action

See [Actions](Actions). In short: **Action** (from every action F.A.P.S and other mods offer), **Character**,
**Put back after**, the action's value (a part can be picked from **Their parts**), **Label**, and **When**: **At a
time**, or **When the button of** a section is pressed.

### Section

See [Sections and triggers](Sections-and-Triggers): **Name**, **It** plays once / loops until its button / holds until its
button, **Button**, **Ends**, **Finish the loop first**, **Speed** and the **Speed curve**.

### Lock (hold)

See [Holds](Holds): the two parts, who leads, **Starts**, **Lasts**, **Blend in/out**, **Strength**, **Body gives**,
**Gap**, **Spacing up to**, **Nudge**, **Label**. While the scene is open it also says how far apart the two parts are
right now: green when the hold is closed to its gap, red when it is not.

### Expression

See [Expressions](Expressions): **Who**, the face, **Strength**, **Play its motion**, **Starts**, **Lasts**, the ease,
**Fade in**, **Fade out**, **Label**, and a small graph of its strength over time.

### Character (role)

| Control | What it does |
| --- | --- |
| **Name** | The role's name, shown in Play and on the lanes |
| **Part for** | Whose part this is: **anyone**, **a man** or **a woman**. The cast gives people parts made for them first; nobody is left out for it. Unset, a part named "Male 1" or "Her", or whose clips are named for him or her, is taken as theirs (hover to see) |
| **Left** / **Back** / **Turn** | Where they stand, from the first character: metres and degrees |

### The pack (nothing selected)

| Control | What it does |
| --- | --- |
| **Pack name**, **Author**, **Version** | Shown in Play and kept in exports |
| **At the end** | Go back to the start, Stay where it ends, or Loop (see [Play](Play-Window#at-the-end)) |
| **Buttons say** | The wording of every section's button, unless a section has its own. Empty: "Next stage" |
| **About** | The description Play shows under the name |

**Delete** (or the Delete key) removes the selection; a pack's last character cannot be removed.

## Good to know

- The Studio plays on the cast chosen in Play, and casting works the same in both.
- Edits made while the scene plays show at once: move a hold's nudge and watch the hand move.
- Another mod changing a pack (`set_pack_json`) shows up in the Studio, unless you have unsaved edits open there.
- The Studio's place is saved under `[Studio]` in `bin64\FAPS\Settings.ini`, only when you move or size it yourself.
