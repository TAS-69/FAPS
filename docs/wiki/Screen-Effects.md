# Screen effects

*Simple at the top, every detail below.*

While a scene plays, a pack can do things to the whole picture: fade to black or white and back, flash, drain or
heighten the colour, tint it, blur it, keep the focus on a part of someone, add film bars. F.A.P.S's own windows stay as
they are, and the picture is the game's own again the moment an effect ends.

## The short version

1. In the Studio, put the playhead where it should start.
2. Press **+ Effect** and pick one: **Fade to black and back**, **Flash white**, **Black and white**, **Focus on
   someone**...
3. Play. Drag its block on the **Effects** row to move it, and its ends to make it longer or shorter.

## The effects

| Effect | Its amount | What it does |
| --- | --- | --- |
| **Fade to a colour** | How far, 0 to 1 | The picture goes to a colour and back: black, white or any other. A short one is a flash |
| **Colour strength** | Times, 0 to 3 | 0 is black and white, below 1 less colour, above 1 more |
| **Hue shift** | -180 to 180 degrees | Every colour turns round the colour wheel |
| **Tint** | How far, 0 to 1 | The picture takes on a colour and keeps its light and shade: sepia, a cold blue... |
| **Brightness** | -5 to 5 stops | Each stop doubles or halves the light |
| **Contrast** | Times, 0.2 to 3 | Above 1 the darks go darker and the lights lighter |
| **Warmth** | -1 to 1 | Warmer (redder) above 0, cooler (bluer) below |
| **Blur** | 0 to 5% of the screen | The whole picture softens |
| **Focus on a part** | 0 to 5% of the screen | One part of someone - their face, a hand - stays sharp and the picture blurs away from it |
| **Chromatic aberration** | 0 to 1 | Red and blue fringe toward the edges, as through a lens |
| **Vignette** | 0 to 1 | The corners darken |
| **Film bars** | 0 to 30% of the screen's height each | Black bars above and below |

**+ Effect** has them ready-made: fades to black and to white and back, white and black flashes, more and less colour,
black and white, a hue shift, sepia and cold blue tints, brighter, darker, more contrast, warmer, cooler, blur, focus on
someone, chromatic aberration, a vignette and film bars.

## Controls

| Control | What it does |
| --- | --- |
| **Effect** | Its kind. Changing it starts its amount afresh |
| *Its amount* | As in the table above; its name changes with the kind |
| **Colour**, **Black**, **White** | A fade's or a tint's colour |
| **On**, **part** | A focus: on whom, and on which of the [32 body spots](Holds#the-32-spots) |
| **Sharp within** | A focus: how many metres around that part stay sharp |
| **Starts**, **Lasts** | Its block on the **Effects** row |
| **Fade in**, **out** | Seconds it takes to come and go, within its block. 0 cuts |
| **Label** | Shown on the block; empty shows what it is |

## Good to know

- Effects that overlap add up: one fade lays over another, colour strengths multiply, brightness and hue add, and the
  strongest focus holds.
- They change the game's picture, the game's own HUD with it; F.A.P.S's windows stay as they are.
- The focus follows that part as the free camera sees it. F.A.P.S cannot see the game's depth, so the focus blurs by
  distance on the screen: something beside the part blurs as much as something far behind it. It finds where the part
  shows by the game's own field of view, which F.A.P.S reads from the game. Only where it can't (after a game update, say)
  is **Settings > Game's field of view** used: if the sharp circle sits off the part then, set that to the game's own.
  With the game's own camera (the free camera off), the focus is the middle of the screen.
- Blur and focus cost the most to draw; the rest cost next to nothing.
- **Settings > Screen effects** off leaves the picture as the game draws it, whatever a pack or another mod asks.
- Effects work in SDR and HDR alike: white is the game's own white.

## For mod authors

`add_screen_effect`, `remove_screen_effect`, `clear_screen_effects`, `screen_effect_count` and `screen_effect_name` do
the same while a scene plays (see [SDK reference: Screen effects](SDK-Reference#screen-effects)); a pack's `effects` are
in its [pack.json](Packs#the-packjson-format).
