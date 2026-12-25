# Actions

*Advanced guide*

Actions are things that happen at a moment in a scene: a cloak comes off, the weapons go away, Hex Appeal changes a
witch's outfit, or anything another mod offers. By default every action is **put back** when the scene ends.

## Adding one

In the Studio, move the playhead, select the character it is for and click **+ Action**. It goes on the **Actions** lane.

## Controls

| Control | What it does |
| --- | --- |
| **Action** | Which action, grouped by who offers it. An action whose mod is not loaded says so, and one that cannot run on this game version says why when you rest the pointer on it |
| **Character** | Who it happens to |
| **Put back after** | The change is undone when the scene ends (default on) |
| Value | What the action takes, for example the part's name. For part actions, **Their parts** lists the character's own parts to pick from |
| Who | For Hex Appeal's actions: Lyselia, Bari, Areciel, Elowen, Sylvia, White Crow, or All of them |
| **Label** | Shown on the block. Picking a part fills in "Hide Cloak" and so on |
| **When** | **At a time** (then **Time**, in seconds), or **When the button of** a looping or holding section **is pressed** |

## F.A.P.S's own actions

| Action | Value | Done by |
| --- | --- | --- |
| **Hide the outfit** (`outfit.hide`) | 1 to hide, 0 to show | A mod that offers it through the SDK; else Hex Appeal for its witches; else F.A.P.S itself |
| **Hide underwear** (`outfit.underwear`) | 1 to hide, 0 to show | The same |
| **Hide weapons and gear** (`outfit.gear`) | 1 to hide, 0 to show | A mod that offers it; else F.A.P.S itself |
| **Hide everything worn** (`outfit.all`) | 1 to hide, 0 to show | The three above in turn, each by whoever does it, and F.A.P.S for what is under **Other**. Never the body. From F.A.P.S 1.0.6; an older one skips it |
| **Wear an outfit** (`outfit.wear`) | The outfit's id, such as `author/dress` | A mod that offers it; else Hex Appeal for its witches. F.A.P.S has no outfits of its own to wear |
| **Hide an outfit part** (`part.hide`) | The game's part name, such as `Cloak`, `Helm` or `Underwear` | A mod that offers it; else F.A.P.S itself |
| **Show an outfit part** (`part.show`) | The game's part name | The same |

## Hex Appeal's actions

Offered when Hex Appeal is installed, for its six witches:

| Action | Value |
| --- | --- |
| **Change outfit** (`hexappeal.outfit`) | The outfit's id, such as `author/dress`; empty for the default |
| **Change an outfit option** (`hexappeal.option`) | `option=number`, or `outfit\|option=number` |
| **Hide the outfit** (`hexappeal.hide_outfit`) | 1 to hide, 0 to show |
| **Hide underwear** (`hexappeal.hide_underwear`) | 1 to hide, 0 to show |

## Other mods' actions

Any mod can add its own actions with `register_action`, and they show in the list under that mod's group, ready for pack
authors to use. A pack that uses an action from a mod you do not have still plays; that action is simply skipped. See
`register_action.c` in [SDK examples](SDK-Examples).

## How F.A.P.S keeps a change

F.A.P.S's own item hider works from the game's list of each character's parts, by their names. While a scene plays it
keeps what the scene hid hidden, even when the game shows it again by itself: while a scene holds parts, the game's
own calls to show or hide a part come through F.A.P.S first, and one that goes against the scene is left out, so a
shield, bow or quiver on the back never flashes back on (`FAPS.log` names each part the game reached for). Everything
goes back when the scene reaches its end or is stopped
(for actions with **Put back after**), to what the game last wanted of it: a part that was hidden before - by the game,
or by a mod that hides equipment through the game's own data, such as Item Hider - stays hidden, and a weapon the game
sheathed meanwhile isn't drawn again.

**If the game closes or crashes mid-scene.** Closing the game stops the scene and puts everything back. Until a change is
put back it is also written to `bin64\FAPS\Put back.txt`, so after a crash the next session puts it back. Outfit parts
follow a few seconds after you're back in the world (not during the loading screen). Hex Appeal's outfits, options and
hidden outfit or underwear follow as soon as Hex Appeal takes changes again, usually about half a minute after that.
F.A.P.S asks it until it has said yes, in a later session if need be. Another mod's own actions are up to that mod.

**Another mod's way of doing it.** A mod with its own outfit or item hiding can take these actions over through the SDK
(`register_handler`): F.A.P.S asks it first, before Hex Appeal and before its own. A mod that works only through the
game's data, as Item Hider does, has nothing to take over, and is simply left to do what it does.
