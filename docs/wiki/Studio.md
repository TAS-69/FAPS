# The Studio in full

*Advanced guide. New to the Studio? Start with [Your first pack](Studio-Basics).*

![The Studio](images/05-studio.jpg)

The Studio window has three parts, top to bottom: the **toolbar**, the **lanes** (the timeline), and the **controls**
for whatever is selected. A bar between the lanes and the controls shares the room between them: drag it, or
double-click it to give the lanes as much as they need. Everything saves by itself, and **Undo** / **Redo** (Ctrl+Z,
Ctrl+Y) cover every change.

If a pack's file can't be written (it is read-only, or another program has it open), a gold line says **Not saved yet**
with the pack's name, here and in the other windows. Your changes hold, also while you look at another pack, and F.A.P.S
goes on trying until they are in the file. They don't outlive the game, so see to it before you close that.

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
| The number beside it | Where the playhead is. Drag it, or double-click it to type a time. The arrow keys can move it too: see [Scrubbing](#scrubbing) |
| **+ Animation** | An FBX, GLB, glTF, VMD or VPD file, at the playhead, on the selected character. An MMD face or camera file adds its faces or its camera. See [MMD motions and cameras](MMD-Motions-and-Cameras) |
| **+ Game clip** | One of the game's own animations: type at least three letters to search (for example `phw dance`), then click one. The few that can't play in F.A.P.S (a bow's string, a clip for another skeleton) say why when you click them |
| **+ Sound** | A WAV, MP3, M4A, AAC, WMA or FLAC file, or Skyrim's own XWM or FUZ (it goes into the pack as a WAV), at the playhead |
| **+ Action** | An outfit change, a part hidden, or anything another mod offers, at the playhead. See [Actions](Actions) |
| **+ Expression** | A face for the selected character at the playhead. See [Expressions](Expressions) |
| **+ Section** | Splits the timeline at the playhead. See [Sections and triggers](Sections-and-Triggers) |
| **+ Shot** | A camera placed in the scene at the playhead, standing where the free camera is and looking at whoever is in front of it. See [Cameras and shots](Cameras-and-Shots) |
| **+ Object** | Something the selected character carries (the sword on the hip, the shield on the back, what a hand holds) put in a hand or on any part of anyone, from the playhead. See [Carried objects](Carried-Objects) |
| **+ Effect** | Something done to the whole picture from the playhead: a fade to black or white and back, a flash, colour drained or heightened, a tint, a blur, the focus on a part of someone, film bars. See [Screen effects](Screen-Effects) |
| **+ Lock** | Holds two body parts together from the playhead. See [Holds](Holds) |
| **Find holds** | Looks through the animations for hands and feet resting on a partner and locks each one. Needs two characters |
| **+ Character** | Another role, up to eight |
| **Paste** | Puts the blocks you copied last at the playhead. See [Copy, paste and split](#copy-paste-and-split) |
| **Undo** / **Redo** | Every change, back and forth. A drag is one step, however long it takes. A click that only selects something is none, so **Redo** is still there after it |
| **Snap** | Whether what you drag is caught by what is near it. See [Dragging](#dragging) |
| **Follow** | While the scene plays, the view goes along with the playhead. Move the view yourself and it stays where you put it until the playhead is back in it |
| **Scrub sound** | While you drag the playhead, or step it with the arrow keys, a moment of the pack's sounds there is heard, so you can find a beat or a word by ear. Untick it to scrub in silence |
| **Beats** | The music's beats, to drag blocks to. See [Beats](#beats) |
| **Seconds** / **Frames** | How times show and are typed all over the Studio: in seconds, or in frames at 24, 30 or 60 a second (MMD has 30). Packs keep seconds either way |
| **?** | The mouse and keyboard help |

## Lanes

Along the top, always in sight, are the **-**, **Fit** and **+** buttons, a strip that shows the whole scene, and the
**ruler**. [Getting around](#getting-around) has what they do. Under them, from top to bottom:

| Lane | Holds |
| --- | --- |
| **Stages** | The pack's sections, if it has any. Click a stage's name to rename it; drag its right edge to move the join, and the blocks that begin or end there with it |
| *One per character*, named after the role | That character's animations and game clips. Clips that overlap get a row each. An overlay (an MMD hand pose or head turn laid over the animation) is a paler block on a slimmer row under them |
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

Blocks that overlap on any lane are put on rows of their own, so there is nothing hidden under another block. Only
where they show changes: when they play does not. A lane is as tall as the rows it needs, and rows stay put while you
drag, so nothing jumps about under the pointer.

### Mouse and keys

| Input | What it does |
| --- | --- |
| Wheel | Zoom the timeline. What is under the pointer stays under it |
| Shift + wheel, or a wheel that tilts sideways | Along the timeline |
| Ctrl + wheel, or the wheel over the names | Up and down through the lanes |
| Drag the lanes where they are empty, or anywhere with the middle button | Move the view |
| Click or drag the ruler | Scrub: the playhead goes to the pointer, and the characters show that moment at once |
| Left / Right, with blocks selected | The blocks back or on by a hundredth of a second, or by a frame while times show as frames |
| Left / Right, with none selected or after a click on the ruler | The playhead back or on by a tenth of a second, or by a frame |
| **Shift** + Left / Right | Ten of those steps |
| **Alt** + Left / Right | A tenth of one |
| Up / Down | The playhead to the last / next place where something begins or ends |
| **Shift** + Up / Down | The playhead to the very start / end |
| Drag a block / its ends | Move / trim |
| Drag a clip or an expression up or down | To another character's lanes |
| **Shift** + click a block | Select it with the others, or leave it out again |
| **Shift** + drag over empty lanes | A box: every block it touches is selected with the others |
| **Shift** while dragging a block, its right end or a stage's end | All that follows goes along |
| Click a block, then drag one of its handles | Its blends, which part of its file plays, and its speed. See [Handles](#handles) |
| **Alt** while dragging | Finer: a tenth of the speed, and nothing snaps |
| **Shift** while dragging a number | Ten times the speed |
| Right-click while dragging on the timeline | Put it back where it was |
| Space | Play or pause |
| Delete | Remove the selection |
| Ctrl + C / Ctrl + X | Copy / cut the selected blocks |
| Ctrl + V | Paste them at the playhead, in this pack or another |
| Ctrl + J | Duplicate the selected blocks, right after them |
| Ctrl + K | Split the selected blocks at the playhead |
| Ctrl + Z / Ctrl + Y | Undo / redo |

These keys work while the Studio is the window you last clicked, and not while you type in a field. If you have given
one of F.A.P.S's own [keys](Keys-and-Controls) the letter C, X, V, J, K, Z or Y, that letter does only that; the buttons
do the rest. After **Tab** the arrows go from control to control instead, until you use the mouse on the timeline again.

### Getting around

- **Zoom** with the wheel, or with **-** and **+**, which zoom about the playhead while it is in view.
- **Fit** opens a short list: **Everything**, **This stage** (the one selected, or the one the playhead is in) and
  **The selection**.
- **The strip over the ruler** is the whole scene, however far you have zoomed in. The box on it is what you see now.
  Drag the box to move the view, drag its ends to zoom, click beside it to go there, or double-click the strip for
  everything.
- **Drag the lanes** where they are empty to move the view, sideways and up and down. The middle button does the same
  anywhere, blocks included.
- **Follow** keeps the playhead in view while the scene plays, and goes back to the start with it when you stop.

A short pack opens as wide as the timeline, a long one at its start. Each comes back at the place and zoom you left it,
until you close the game.

### Scrubbing

Click or drag the ruler, drag the number beside Play, or use the arrow keys. Left and Right move whatever you took hold
of last: the playhead after a click on the ruler, the selected blocks after a click on one of them. Up and Down are
always the playhead's. A scene that is playing pauses while you
drag the ruler and plays on when you let go. The arrow keys leave it paused, so you can step through a moment.

On the ruler the playhead is caught by the same things as a block, with **Snap** ticked, but it lets go sooner, so it
is easy to stop just beside something. Hold **Alt** for a tenth of the speed.

### Dragging

Every lane drags alike: a block by its middle to move it, by either end to trim it (two short lines mark the ends), a
stage by its right edge, and the playhead by the ruler.

**A stage's right edge takes along what touches it.** An animation that fills the stage from end to end grows or shrinks
with it, and the next stage's still begins at its own beginning. So does an animation, an MMD camera or a shot whose
other end touches another on its lane: the two go on meeting. Anything else that begins or ends there keeps its length
and moves whole. Blocks that run on through the join stay as they are. The panel says how many go along. A join goes no
further than leaves every one of them something of its length, and the panel then names the one that can be no shorter.
To move the join by itself, use the stage's **Ends** number.

A narrow block has its marks just outside it. Where another block is in the way they are inside it after all, and one too
thin even for that can only be moved: zoom in to trim it.

- **A panel beside the pointer** says where the block starts and ends, how long it is, how far it has moved, and what it
  has met.
- **Snapping.** With **Snap** ticked, what you drag is caught by the start and end of every other block on every lane,
  the stages' ends, the playhead, the start of the timeline, and the beats if you have set them. A gold line down the
  lanes shows what caught it. An MMD dance can bring hundreds of expressions, and those packed close together catch
  nothing until you zoom in on them.
- **Steps.** A drag lands on hundredths of a second, or on whole frames while times show as frames. An edge that caught
  it is matched exactly.
- **Finer.** Hold **Alt**: the block goes a tenth as far as the pointer, in thousandths of a second or tenths of a frame,
  and nothing snaps. Press it halfway through if you like: the block carries on from where it is. The numbers under the
  lanes have the same rule, Alt slower and Shift faster, and so has the free camera. Let go of Alt and the button in
  either order: it stays where you put it.
- **Further.** Hold a block at either edge of the lanes and the view moves along, slowly with **Alt**, until the block can
  go no further. The wheel works during a drag too, so you can zoom in for the last of it.
- **Where the file ends.** The end of a clip, a sound or a camera is also caught where its file runs out. If it is set
  to **Loop**, that is each place where the file comes round.
- **To someone else.** Drag a clip or an expression up or down to another character's lanes and it becomes theirs. It
  keeps its time unless you move it along as well, and the panel says whose it will be.
- **Changed your mind?** Right-click before letting go, and it is back where it was.

Nothing is written to the pack until you let go.

An action tied to a stage's button sits at that stage's end and can't be dragged. Change its **When** to give it a time.

### Several at once

**Shift** + click blocks to select several, on any lanes. Or hold **Shift** and drag a box over the lanes, starting where
they are empty; one more box adds to the first. **Shift** + click a selected block to leave it out again. A stage's
controls have **Select its blocks**, and a character's **Select their blocks**.

- **Drag any of them** and they all move, by the same amount, as one step of Undo. The panel says how many there are,
  where the first starts and where the last ends. Both of those can snap, and so can the block you hold.
- **Drag them up or down** and the clips and expressions among them go that many characters up or down, as far as there
  is someone for all of them.
- Several are never trimmed, wherever you take hold of them, and they show no handles. Click one of them to have it by
  itself again.
- The controls under the lanes are for the block you selected last. **Split**, **Copy**, **Duplicate** and **Delete** are
  for all of them.
- **Left** and **Right** move them a hundredth of a second, or a frame. **Shift** makes it ten, **Alt** a tenth.

### Making room, or closing a gap

Hold **Shift** while you drag, and all that follows goes along: every block on every lane that begins with the one you
hold or later, and the stages' ends after it.

- **A block moved** takes along what comes after it.
- **A block's right end** takes along what begins once the block is over, so you can make a clip longer in the middle of a
  finished scene.
- **A stage's right edge** takes along everything after it, and the other stages keep their lengths.

A block that fills a stage which grows this way grows with it. You can press or let go of **Shift** in the middle of the
drag, and the panel always says which it is.

### Copy, paste and split

These are buttons under the lanes and keys, for one block or as many as you have selected.

- **Copy** (Ctrl+C), then **Paste** in the toolbar (Ctrl+V). The first of them lands at the playhead, and the rest keep
  their distance from it. Everyone's blocks go back to the character they were for. Blocks of a single character go to
  the character you have selected, if one is.
- **Into another pack**: copy, choose the other pack at the top, and paste. The animations, sounds and cameras the blocks
  play are copied into that pack with them. Its own files are never replaced: a different one of the same name is put
  beside it as "Name 2". The blocks go to the characters of the same names there, or else in the same order; if there
  are too few, nothing is pasted and it says how many you need.
- **Duplicate** (Ctrl+J) puts the same again right after them.
- **Split** (Ctrl+K) cuts them in two at the playhead. The second half goes on from where the first leaves off, so it
  plays as it did before. The one thing it can cost is a **Loop blend**: that needs one animation all the way across the
  looping stage, or the looping pack. Split one of those and the pose may jump each time it comes round; the Studio says
  so when it happens, and Undo joins the halves again. Actions and cues can't be split.
- An action tied to a stage's button gets a time when it is pasted, since the button may not be there.
- An action that cuts to a camera shot goes on calling the same one. Copy the two together and the copy calls the copy,
  which gets a name of its own ("Close 2").

Nothing is ever pasted by halves: if a pack can't hold all of it, it stays as it was and you are told why.

### Handles

Click a block and it shows a handle for each of its times that has a number under the lanes. The number and the handle
are the same thing: change either and the other follows. Rest the pointer on a handle and it says what it does.

| Handle | Where it is | What it does | On |
| --- | --- | --- | --- |
| **Blend in** | A round knob on the block's top edge, near its start | How long it takes to come in. Called **Fade in** on expressions and effects, and **Glide in** on shots | Clips, locks, objects, expressions, effects, shots |
| **Blend out** | A round knob on the top edge, near its end | How long it takes to go. Called **Fade out** on expressions and effects | Clips, locks, objects, expressions, effects |
| **Loop blend** | A gold diamond on the top edge, where the clip first comes round | How long it eases over from its last pose each time | Clips that loop, or that span a looping stage or pack |
| **Slip** | Two arrows with a piece of film between them, at the lower right | Which part of the file plays, the same as **From**. The block stays where it is | Clips, sounds, MMD cameras |
| **Stretch** | An arrow pointing both ways, in the lower right corner | Plays the same part of the file slower or faster, by making the block longer or shorter | Clips |

- **Handles never get in the way of moving.** They show only on the block you have selected, and the first press on a
  block always moves or trims it. On the selected block, everything between the handles still moves it.
- **A narrow block has none.** Zoom in, or use **Fit**, **The selection**, and they appear.
- **A hollow knob** is a blend that is not used at the moment, because a neighbouring clip decides it. Rest the pointer
  on it to read why. You can still set it.
- A blend at zero has its knob right at the end of the block. Drag it inwards to open the blend.

### What the timeline shows you

Blocks are drawn as they will play, so you can see a gap or a cut before you hear about it from the characters. Rest the
pointer on any of these and it says what happens there, in a sentence.

| You see | It means |
| --- | --- |
| A darker slope at a block's start or end | It is not fully in there: it is blending in or out. Where two clips meet, the slope is on the one coming in, and where they overlap both cross over |
| Slanted lines over the end of a block | Its file has run out. A clip holds its last pose there, a camera its last view, and a sound is silent |
| Thin lines across a looping block | Where its file comes round |
| A gold stitch between two clips | They meet, and the body goes straight from one to the other |
| A red mark between two clips | They nearly meet. In a gap this short (a quarter of a second or less) the body starts back to the game's own pose, which shows as a twitch. Move them together to close it |
| A gold line with an arrow under a stage's name | The stage loops, and goes back to where the arrow points. A pack that loops has the same line for the whole scene |
| A gold dashed line down a block | A looping stage goes back to its start here. The rest of the block plays only once the scene moves on |
| Two short bars at a stage's end | The scene waits here until the stage's button is pressed |
| A dark stretch past the last line | The scene is over by then, and nothing plays there |

### Beats

**Beats** opens a small panel. Play the music and press **Tap** on each beat: after four it has the tempo, and the longer
you go on, the closer it comes. Or set **Tempo** and **First beat at** yourself (**First beat at the playhead** takes it
from there). Dots on the ruler mark the beats, and dragged blocks are caught by them while **Snap to the beats** and
**Snap** are both ticked. One tempo serves the whole pack, so in a song that changes pace the beats fit only one part of
it at a time.

A pack has no place for a tempo, so your beats are kept on your own computer and don't travel with the pack.

## Controls for each kind

Drag a number, or double-click it to type. Times are described in seconds here; choose frames in the toolbar and the
Studio shows and takes them in frames.

### Animation (clip)

| Control | What it does |
| --- | --- |
| **Name** | Shown on the block |
| **Character** | Which role plays it |
| **Loop** | Repeats the file for as long as the block lasts |
| **Stay in place** | Takes steady travel out, so a walk walks on the spot |
| **Shared space** | Stands where the file puts them, so characters animated together in one file stay together |
| **Starts** / **Lasts** | Where the block sits and how long it is, in seconds |
| **From** | Where in the file it starts playing (trims the front). The slip [handle](#handles) sets it by hand |
| **Speed** | 0.05x to 8x. The number leaves the block as long as it is; the stretch [handle](#handles) changes both, so the same part plays |
| **Blend in** / **out** | Seconds to blend from and back to whatever plays before and after |
| **Loop blend** | Seconds to ease from the outgoing pose when a clip loops, or when it spans both ends of a looping stage or pack. Zero keeps the cut as authored |
| **Hold last pose** | At an end-to-end cut, freeze this clip's last pose while the next clip blends in |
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
| **Every** | How often it plays while its section loops: 1 every time round (the default), 0 the first time only, 2 or more every second, third... time. A pattern of sounds can then be longer than one lap |
| **Lap** | With **Every** at 2 or more: which of those times round it plays on, counted from 0. Every 3, Lap 1 plays on the second, fifth, eighth... time round |
| **From lap** | The first time round its section it may play on, counted from 0: it sits out the ones before. 0 (the default) sits out none. **Every** and **Lap** still count from the section's first time round, so Every 2, Lap 0, From lap 1 plays on the third, fifth, seventh... time round |
| **Starts** / **Lasts** / **From** | As for animations |
| **Offset** | The song against a dance that starts at 0, in MMD's frames (30 a second): 0 starts it with the dance's first frame, above 0 that many frames later, below 0 that far into the song. Sets **Starts** and **From** |

Laps are counted from when the section starts, and from 0 again after you scrub or the pack plays again. Outside
sections every sound is on its first lap. **Every**, **Lap** and **From lap** go by the laps of the section the scene is
in. A sound on such a pattern whose block runs on over several sections, as a song over a scene's stages does, plays to
its end once and doesn't start again in a later section or lap; scrub into a later section, or play from there, and it
plays from its own place there. A sound that plays through loops and is still playing when a lap it skips comes round,
or the next section, finishes first; any other sound stops there. Paused, a sound playing through loops picks up where
it was. Changing a sound while the scene plays (its volume, say) or moving another block leaves a playing sound alone;
a sound moved to where the scene is now starts again from there. When the scene ends, one playing through loops on
every lap from the first and not set to **Loop** plays on to its end (a song's tail); any other stops with the scene,
one playing through loops fading out over a second.

### Camera

An MMD camera. It films the scene while **MMD cameras direct the free camera** is on (in [Settings](Settings), or **MMD
camera directs the view** in the Play window).

| Control | What it does |
| --- | --- |
| **Name** | Shown on the block |
| **Frames** | The character it films: each shot is laid over their body, so a close-up stays on their face whatever their proportions. Dancers imported together are each framed in their own shots instead (see [MMD motions and cameras](MMD-Motions-and-Cameras#how-it-is-laid-over-the-character)) |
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

For a looping section, **Smooth stage loop** sets a 0.12-second loop blend on clips spanning the stage that have no loop blend set. Adjust it from each clip's controls. For a short lap, the blend uses at most a quarter of that lap. When body clips overlap at the seam, their authored crossfade takes precedence. The timeline and sound timing stay where you put them.

See [Sections and triggers](Sections-and-Triggers): **Name**, **It** plays once / loops until its button / holds until its
button, **Button**, **Ends**, **Finish the loop first**, **Speed** and the **Speed curve**. **Select its blocks** selects
every block that begins in the stage.

### Lock (hold)

See [Holds](Holds): the two parts, who leads, **Starts**, **Lasts**, **Blend in/out**, **Strength**, **Body gives**,
**Gap**, **Spacing up to**, **Nudge**, **Label**. While the scene is open it also says how far apart the two parts are
right now: green when the hold is closed to its gap, red when it is not.

### Expression

See [Expressions](Expressions): **Who**, the face, **moving**, **Strength**, **Play its motion**, **Starts**, **Lasts**, the ease,
**Fade in**, **Fade out**, **Label**, and a small graph of its strength over time.

### Character (role)

| Control | What it does |
| --- | --- |
| **Name** | The role's name, shown in Play and on the lanes |
| **Part for** | Whose part this is: **anyone**, **a man** or **a woman**. The cast gives people parts made for them first; nobody is left out for it. Unset, a part named "Male 1" or "Her", or whose clips are named for him or her, is taken as theirs (hover to see) |
| **Left** / **Back** / **Turn** | Where they stand, from the first character: metres and degrees |
| **Who may play it** | **Anyone**, **The player only**, **Anyone but the player**, or **Characters I name**. The part stays open rather than go to somebody who may not have it |
| **Men or women** / **Body** | Only men or only women, by the body the game draws them with; and which builds. Goblins, dwarves and orcs have a man's or a woman's build, trolls and ogres a giant's, harpies one of their own |
| **Someone near** / **or the game's name for them** | For **Characters I name**, up to 64 of them: pick from who is near, or type the game's own name for somebody who isn't (`NHW_Lyselia_Unique`, say). The cross on a name takes it off again |
| **Lock this for people who download the pack** | Off, those who install the pack can change who may play the part, for themselves. On, they can't |
| **Select their blocks** | Selects every animation and expression of theirs |

**Part for** and **Who may play it** are two things. The first is a preference: who is given the part when there is a
choice. The second is a rule: nobody else gets it at all.

Whose pack it is decides where a rule goes. In a pack of your own it is written into the pack, and goes with it when you
share it. In anybody else's it is kept for you alone, in `bin64\FAPS\Library.json`, and the pack isn't touched: the
Studio says so. **Undo** doesn't take such a rule back; **Back to the author's** does. A part its author has locked stays
as it is for everyone who hasn't said the pack is their own.

If you made or imported the pack yourself and F.A.P.S doesn't know it, press **This pack is mine**. You are asked first,
and told if other packs in your library are signed with the same name, since those count as yours too from then on. The
rules you had set go into the pack, and so do the tags and rules you give it after that. Changed your mind? **This pack
is not mine** is with the pack's tags, when nothing is selected.

To find the game's name for somebody, stand near them, choose **Characters I name**, open **Someone near** and rest the
pointer on their name. Two people with the same name are listed with the game's names behind them, so you can tell which
is which. Somebody who isn't listed hasn't been seen yet: turn the camera to them.

Children are never cast, whatever a rule says, and can't be named in one. The game has to have shown that somebody near
is grown before they can be named.

### The pack (nothing selected)

| Control | What it does |
| --- | --- |
| **Pack name**, **Author**, **Version** | Shown in Play and kept in exports |
| **At the end** | Go back to the start, Stay where it ends, or Loop (see [Play](Play-Window#at-the-end)) |
| **Buttons say** | The wording of every section's button, unless a section has its own. Empty: "Next stage" |
| **About** | The description Play shows under the name |
| **Tags** | The words Play can find the pack by. Type one, or several with commas, and press Enter or **Add**; words that are already in use are suggested as you type, click one to take it. The cross on a tag takes it off. In a pack that isn't yours the tags you add are kept for you alone (below). The pale ones without a cross are worked out by F.A.P.S from what is in the pack (how many it is for, whether it has sound, a camera, faces and so on), so there is no need to add those yourself |

The same tag isn't added twice, however it is spelt: "doggy" and "Doggystyle" are one.

In a pack of your own, its tags are written into it and go with it when you share it. Anybody else's pack is never
written into: tags you add there are listed under **Your own**, just as those you give it in the Play window, and never
leave your computer. The cross on one of its author's tags hides that tag for you, and a click on the pale one has it
back. **Undo** doesn't cover these, their crosses do. If the pack is yours after all, **This pack is mine** is right
there; see [Character](#character-role) for what it does.

**Delete** (or the Delete key) removes the selection; a pack's last character cannot be removed.

## Good to know

- The Studio plays on the cast chosen in Play, and casting works the same in both.
- Edits made while the scene plays show at once: move a hold's nudge and watch the hand move.
- Another mod changing a pack (`set_pack_json`) shows up in the Studio, unless you have unsaved edits open there.
- The Studio's place is saved under `[Studio]` in `bin64\FAPS\Settings.ini`, only when you move or size it yourself.
  **Snap**, **Follow**, **Scrub sound** and the choice of seconds or frames are kept there too, and beats under `[StudioBeats]`.
