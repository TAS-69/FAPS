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

**mouth open** moves only the jaw and lips, so it goes with any other expression (a happy face with the mouth open, for
example).

## Controls

| Control | Range | What it does |
| --- | --- | --- |
| **Who** | role | Whose face |
| Face | 18 faces | Which expression |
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

Expressions that overlap **add together**: a happy face fading out while a calm one fades in crossfades naturally, and
two at half strength make one at full. Keep the total around 1 for a natural look.

## Settings

Settings > Advanced > [Faces](Advanced-Settings#faces) has **Expressions** (turns every expression off, packs' and other
mods') and **Expression strength** (0x to 2x, multiplies them all).

## For other mods

`add_expression(role, face, strength, fade_in, seconds, fade_out, play)` puts one on the scene playing, `remove_expression`
and `clear_expressions` take them off, and `face_count` / `face_name` list the faces. See the
[SDK reference](SDK-Reference#faces-live).

Expressions are added onto each character's face as the game draws it; they do not touch the body or the simulated
skeleton.
