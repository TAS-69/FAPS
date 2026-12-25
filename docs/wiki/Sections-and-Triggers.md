# Sections and triggers

*Advanced guide*

Sections split a pack into **stages**, so a scene can wait for the player before it goes on: an intro that plays once, a
middle that loops until you are ready, an ending that holds its last moment until you press the button.

## Making sections

Move the playhead to where a stage should end and click **+ Section**. The **Stages** lane at the top of the Studio shows
every stage. Click a stage's name on the lane to rename it; drag its right edge to move the join between two stages. The
blocks that begin or end on the join go along with it, so an animation that fills its stage still does, and one that
meets another on its lane still meets it. The join stops where one of them can be no shorter. Hold **Shift** as
you drag and everything after the join goes along instead, so the later stages keep their lengths.

The lane shows how each stage ends. One that loops has a gold line under its name, with an arrow back to where it goes
round from. One that holds has two short bars at its end, where the scene waits. A dashed line down a block marks where
a looping stage cuts it off: the rest of that block plays only once the scene moves on. To work on one stage by itself,
click it and choose **Fit**, then **This stage**.

## A section's controls

| Control | What it does |
| --- | --- |
| **Name** | Shown in Play as **Now:** and **Next:**, and usable in button wording |
| **It** | **plays once**, **loops until its button**, or **holds until its button** |
| **Button** | What its button says, for a section that loops or holds. Empty: what the pack's **Buttons say** says |
| **Ends** | Where the stage ends, in seconds. This moves the join by itself: the blocks stay where they are |
| **Finish the loop first** | For a looping stage: pressing the button lets the current turn of the loop play out, then goes on. Off: the scene blends on at once |
| **Speed** | 0.1x to 4x, for the whole stage: its animations, holds, actions and sounds alike. Sounds keep their pitch |
| **Speed curve** | How the speed changes across the stage (below) |

**Select its blocks** selects every block that begins in the stage, to move, copy or delete them together: copy a
stage's blocks and paste them further on to have it again. Below the controls, the stage's length and how long it takes to play at its speed: "3.00 s long, plays in 2.40 s".

## The button

When a stage that loops or holds is reached, the scene **waits** for its trigger. The trigger can be pressed by:

- the gold button that appears on screen and in the Play window, for example **Go on (Num +)**;
- **numpad +** (the Next key), with or without windows open;
- another mod, through the SDK (`trigger`, `trigger_named`) or the plain export `Faps_Trigger()`.

While the scene waits, Play shows **Now: Loop    Next: Finish**, so you always know what the button leads to.

### Button wording

Each button says, in this order of preference:

1. the section's own **Button**;
2. the pack's **Buttons say**;
3. **Next stage**.

Two placeholders are filled in: `{next}` becomes the next stage's name and `{this}` this one's. So "Play {next}" on a
stage followed by one named Groove reads **Play Groove**. On the last stage, `{next}` reads "the end".

## Speed curves

Under a section's controls is its speed curve. The presets:

| Preset | Speed across the stage |
| --- | --- |
| **Even** | One speed throughout |
| **Build up** | Starts at 0.7x, 1x by 60% of the way, ends at 1.35x |
| **Wind down** | Starts at 1.3x, 1x by 40%, ends at 0.65x |
| **Swell** | 0.75x, up to 1.3x in the middle, back to 0.75x |

On the graph, **drag** a point to change how fast that part of the stage plays, **double-click** to add a point, and
**right-click** one to take it away. While dragging, **Alt** is finer and a right-click puts the point back. The curve is
smooth and never overshoots its points. The section's **Speed** multiplies the whole curve.

## Actions on the button

An action can happen **When the button of** a looping or holding section **is pressed**, instead of at a time: take
off a cloak as the scene goes on, for example. See [Actions](Actions).

## Sounds and loops

A sound that starts inside a looping stage starts again with each turn, unless **Plays through loops** is ticked; then
it carries on, which is what you want for music under a loop.

## For other mods

| Call | What it does |
| --- | --- |
| `trigger()` | Presses the button, exactly as the on-screen button and key do |
| `trigger_named(name)` | The same, but only when the waiting section has this name or button wording (any case) |
| `go_to_section(name)` | Jumps to a section by its name or its button's wording |
| `section_count()`, `section_name(i)` | The scene's sections |
| `show_prompt(owner, shown)` | Hides F.A.P.S's own on-screen button while your mod shows one. The key and windows keep working |
| `Faps_IsWaiting()` | Plain export: 1 while a section waits |

The scene tells listeners **WAITING** when a section starts waiting (show your own button) and **TRIGGERED** when
anyone presses it (hide it again). See [SDK events](SDK-Events) and the `own_trigger_button.c` example.
