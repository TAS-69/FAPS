# Expressions

*Advanced guide*

Expressions put a face on a character for a while: smiling, worried, eyes closed, mouth open. They are the game's own
expressions, as that character's face makes them, so they suit every face.

## Adding one

Select a character in the Studio, move the playhead, and click **+ Expression**. It goes on that character's **face**
lane, under their animations. Drag it to move it, drag its ends to change how long it lasts.

## The faces

| | | | | | |
| --- | --- | --- | --- | --- | --- |
| mouth open | happy | smug | calm | normal | embarrassed |
| uneasy | worry | sadness | fear | anger | rage |
| arrogant | boring | injury | get hit | eyes closed | blink |

**mouth open** is the character's own "ah", taken from a line they speak in the game, and moves only the mouth: lips,
jaw, teeth, tongue and chin. So it goes with any other expression (a happy face with the mouth open, for example).

**From MMD.** An MMD motion's face keys arrive as blocks already: its lip sync as **mouth open**, blinks as **eyes
closed**, and smiles, anger and smirks as **happy**, **anger** and **smug**. They are ordinary blocks, so you can move,
trim or delete them. See [MMD motions and cameras](MMD-Motions-and-Cameras).

## Controls

| Control | Range | What it does |
| --- | --- | --- |
| **Who** | role | Whose face |
| Face | 18 faces | Which expression |
| **moving** | whole face, brows, eyes or mouth | Which part of the face it moves; the rest stays as the game has it. Not there for **mouth open**, which is always the mouth |
| **Strength** | 0 to 1 | How much of it shows at its fullest. 0 none, 1 all of it (default 1) |
| **Play its motion** | on/off | Plays the expression's own movement, its blinks and twitches, over and over. Off (default): the face holds the expression at its strongest |
| **Starts** / **Lasts** | seconds | When it is on (default 2 s long) |
| Ease | five curves | How it comes and goes (below) |
| **Fade in** / **Fade out** | 0 to 30 s | How long it takes to come and to go (default 0.4 s) |
| **Label** | text | Shown on the block. Empty: the face's name |

Under the controls a small graph shows its strength over its length, as it will play.

### Ease curves

| Curve | Shape |
| --- | --- |
| **Even** | At a steady pace |
| **Smooth** | Easing at both ends (default) |
| **Slow start** | Creeping in |
| **Slow end** | Settling |
| **Snap** | Quick, then easing to its fullest |

## Overlapping expressions

Expressions that overlap **blend as whole faces**: a happy face fading out while a calm one fades in crossfades
naturally, and two at half strength make one at full. Past that, they share the face rather than pile up: eyes closed on
a smile close as far as either closes them, never further, so no eyelid or lip is pushed past where a face can go.

An expression takes the face **towards its own shape** rather than adding to whatever the face is doing: at full
strength the face is exactly that expression, whatever the game's own face was doing (its blinks, a word half spoken),
and in between it is that far along the way.

**mouth open** has the mouth to itself as far as it is open: a smile with the mouth open keeps its eyes and cheeks, while
the jaw and lips open as the open mouth opens them. So a smile sung over a vowel never leaves a lip stuck halfway.

## Your choice of faces

**Faces**, in the Play window and in Settings, is for whoever watches. It changes no pack.

| Choice | What you see |
| --- | --- |
| **As the scene says** | The expressions exactly as the pack has them. As made |
| **Softer** | The same ones, less strong |
| **Gentle** | The same, and a mild face for whoever the pack gives none: a calm mouth. Their eyes and brows stay the game's, so they blink and look about as ever |

The slider beside it says how strong **Softer** and **Gentle** are (50% as made). **mouth open**, **eyes closed** and
**blink** stay as strong as the pack has them: a song stays sung, and eyes shut stay shut. Changed while a scene plays,
faces go over to it in half a second.

## Settings

Settings > Advanced > [Faces](Advanced-Settings#faces) has **Expressions** (turns every expression off, packs' and other
mods') and **Expression strength** (0x to 2x, multiplies them all).

## For other mods

`add_expression(role, face, strength, fade_in, seconds, fade_out, play)` puts one on the scene playing, `remove_expression`
and `clear_expressions` take them off, and `face_count` / `face_name` list the faces. See the
[SDK reference](SDK-Reference#faces-live).

Expressions are added onto each character's face as the game draws it; they do not touch the body or the simulated
skeleton.
