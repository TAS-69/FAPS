# Your first pack in the Studio

*Simple guide: a two-character scene with music and a hold, start to finish.*

The Studio is where packs are made. Everything you do saves by itself, with undo, so feel free to poke around.

![The Studio](images/05-studio.jpg)

## 1. Open the Studio and start a pack

Press **numpad -** (or **Studio** in the F.A.P.S window). In the toolbar at the top:

- the drop-down chooses which pack you are editing;
- **New** starts an empty pack;
- **Duplicate** copies the chosen pack, handy for trying a change without losing the original.

Click **New**.

## 2. Add characters

A new pack has one character. Click **+ Character** for a second one (up to eight). Each character gets **lanes**: a
row for their animations, one for their face, and so on. Click a character's name on the left to select them; their
place in the scene (**Left**, **Back**, **Turn**) shows in the controls below.

Cast them as you would in Play: the Studio plays on the same cast.

## 3. Add animations

Click a character, then **+ Animation** and pick a file. It is added at the **playhead** (the line on the ruler), on the
selected character's lane. **+ Game clip** adds one of the game's own animations instead.

On the timeline:

- **drag** a block to move it;
- **drag its ends** to trim it;
- **drag it up or down** to give it to another character;
- **click it** for its handles: the round knobs along its top set how gently it comes in and goes;
- hold **Alt** as you drag to go slowly and precisely, or **right-click** before letting go to put it back;
- **click or drag the ruler** to scrub, and the characters show that moment straight away.

Working on more than one block?

- hold **Shift** and click blocks, or drag a box over the empty lanes, to select several: they move, copy and delete
  together;
- hold **Shift** as you drag a block and everything after it goes along, which is how you make room in the middle;
- **Copy** what is selected, move the playhead, and **Paste**, here or in another pack;
- **Split** cuts what is selected in two at the playhead.

A panel by the pointer shows the times as you drag, and blocks catch on each other's edges, so two animations meet
without a gap. A gold stitch between them says they do; a red mark says there is still a sliver of a gap, and the body
would twitch in it. Rest the pointer on anything you wonder about and it says what it means.

To get around, turn the **wheel** to zoom at the pointer, and **drag the lanes** where they are empty to move along. Lost?
**Fit**, then **Everything**. [Getting around](Studio#getting-around), [Dragging](Studio#dragging),
[Several at once](Studio#several-at-once) and [Handles](Studio#handles) have the rest.

## 4. Add music

**+ Sound** adds a WAV, MP3, M4A, AAC, WMA or FLAC file at the playhead. Select it and tick **Keeps the time**: the
animation now follows the music exactly, instead of the other way round.

## 5. Add a hold

Move the playhead to where the hold should start and click **+ Lock**. In the controls:

1. choose **who** holds and with which part (for example the first character's **Right hand**);
2. choose who is held and where (**by** the second character's **Left wrist**);
3. choose who leads: usually **the first leads, the second follows**, so the held wrist goes wherever the hand goes;
4. drag the block's ends on the **Locks** lane to set how long it lasts.

Press **Play**: the hand takes the wrist and keeps it, whatever the two characters' sizes. [Holds](Holds) explains
every option.

Already have an animation where hands rest on a partner? **Find holds** finds those for you and locks each one.

## 6. Give it a name and save it

Click empty space on the timeline to see the pack's own controls: **Pack name**, **Author**, **Version**, **At the end**,
**Buttons say**, **About** and **Tags**, the words people find it by. There is no Save button: it is already saved.

Is a part meant for somebody in particular? Click the character's name and choose **Who may play it**: the player only,
never the player, or characters you name. See [Character](Studio#character-role).

A pack made with **New** is yours from the start, so its tags and rules are written into it. If the Studio says that a
pack isn't marked as yours and you did make it, press **This pack is mine**.

## 7. Share it

**Export** writes one `.fapspack` file with every animation and sound inside, to `bin64\FAPS\Exports`. Anyone with F.A.P.S
can **Install pack** it from the Play window.

## Where next

- [Sections and triggers](Sections-and-Triggers): stages that loop until a button is pressed.
- [Expressions](Expressions): faces on the face lanes.
- [Actions](Actions): outfit changes at a moment.
- [The Studio in full](Studio): every button and control.
