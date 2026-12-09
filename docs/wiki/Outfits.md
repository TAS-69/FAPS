# Outfits

*Simple guide, with the details at the end.*

Click **Outfit** next to a character in the Play window. It lists everything they wear and carry, part by part, as the
game names them.

![The Outfit panel](images/03-outfits.jpg)

## Quick buttons

| Button | What it does |
| --- | --- |
| **Hide outfit** / **Show outfit** | Everything they wear, at once |
| **Hide underwear** / **Show underwear** | Their underwear, at once |
| **Hide weapons** / **Show weapons** | Weapons and gear they carry |

## Part by part

Below the buttons, every part is listed in groups: **Outfit**, **Underwear**, **Weapons and gear**, **Other** and
**Body**. A ticked part shows; untick it to hide it, tick it again to show it.

## How long a change lasts

- **From the Outfit panel**, what you hide stays hidden, even when the game tries to show it again (it puts weapons back
  on a character's back about a second after they're hidden), until you show it there again or the character is gone
  (a loading screen, for example). What you show there is the game's again: it shows and hides it as it likes.
- **From a scene** (an action on a pack's timeline), a change is kept while the scene plays, even if the game tries to
  show the part again, and is put back when the scene ends. See [Actions](Actions).

## Who does the work

F.A.P.S asks, in this order, and the first that can do it does:

1. **Another mod** that has offered to do outfit actions through the SDK (`register_handler`).
2. **Hex Appeal**, for the witches it looks after (hide outfit, hide underwear).
3. **F.A.P.S itself**, from the game's own list of the character's parts.

F.A.P.S has no outfits of its own to put on anyone; **Wear an outfit** on the timeline needs a mod that offers it.

## If the list is empty

"Their parts cannot be read on this game version" means the part list's address was not found on your game build. The
rest of F.A.P.S still works.

## A note on other outfit mods

Live Transmog and Pywel Wardrobe offer no way for another mod to call them, so F.A.P.S cannot hand them work. A mod that
adds one can take F.A.P.S's outfit actions with `register_handler` (see the [SDK reference](SDK-Reference#outfits)).
