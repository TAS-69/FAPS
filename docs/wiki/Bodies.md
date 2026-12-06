# Bodies

*Simple guide, with the details at the end.*

F.A.P.S reads each character's bone lengths, scale and sliders from the character themselves, so animations fit tall,
short and everything between without you doing anything.

What it cannot see is a **replacement body that is fuller without changing the skeleton**: a mesh with a bigger chest or
wider hips on the same bones. Hands resting on that body would sink into it. **Body** tells F.A.P.S how full that
character really is.

![The Body panel](images/04-body-fitting.jpg)

## Using it

1. In the Play window, choose the character for a part.
2. Click **Body** next to them.
3. Move the sliders until hands rest on the surface rather than in it. You can do this while a scene plays and see it
   change.

| Slider | Range | Affects |
| --- | --- | --- |
| **Chest** | 60% to 180% | Hands on the chest and breasts, arms around the body |
| **Waist** | 60% to 180% | Hands on the waist, arms around it |
| **Hips** | 60% to 180% | Hands on the hips and buttocks |
| **Thighs** | 60% to 180% | Hands on and around the thighs, and how far legs keep apart |
| **Arms** | 60% to 180% | Hands holding arms, wrists and forearms |
| **Calves** | 60% to 180% | Hands holding calves and ankles |

- **Reset** puts every slider back to 100%.

## Plays: which parts they are given

Above the sliders, **Plays** says which parts this character is given first when a pack says whose each part is (a
man's or a woman's; see [Studio](Studio)). **Their body decides** goes by the body the game draws them with: hover it to
see whether that is a man's or a woman's. A mod that gives a character the other body is followed by itself; if a body
mod only changes the look and keeps the old skeleton, choose **Men's parts** or **Women's parts** here. Like the
sliders, it is kept per character in `Bodies.json`.
- **Fuller body** is a starting point for curvier replacement bodies such as Venus: chest 130%, hips 120%, thighs 118%,
  calves 110%, waist and arms 100%.

Settings are remembered **per character** (by the game's own name for them) in `bin64\FAPS\Bodies.json`, so you set each
one once.

## Shaping mods are measured for you

Bodies reshaped by **Instant Surgery** (or its remake), including Hex Appeal's witches through it, are measured from
their drawn bones at the start of each scene: a hand closing round a thicker thigh opens to fit it, and a hand on a
fuller chest rests on its surface. **Body** then adjusts on top of that measurement.

To turn the measuring off: Settings > Advanced > Fitting > **Body shape from shaping mods**.

## Details

- Body only changes where contacts and holds land; it never changes how a body looks.
- Mods can read and set the same values: `get_body` and `set_body` in the [SDK reference](SDK-Reference#characters).
