# Other mods

*Simple guide*

F.A.P.S needs no other mod besides DMM. These are the ones it knows and works with; Settings > Advanced > **Other mods**
says which are loaded, and `FAPS.log` lists them once at startup under `[compat]`.

![Other mods in Settings](images/10-other-mods.jpg)

Nothing from any of these mods is included in F.A.P.S or copied into it. Install each from its own page.

## Two Reasons - Ultimate Full-body Physics (and its remake)

**[Two Reasons - Ultimate Full-body Physics](https://www.nexusmods.com/crimsondesert/mods/3636)** by
[AlexeySova](https://www.nexusmods.com/profile/AlexeySova) (`BodyPhysics.asi`), or its
**[Remake](https://www.nexusmods.com/crimsondesert/mods/4679)** by
[Kendoins](https://www.nexusmods.com/crimsondesert/users/134425253), a community continuation of the same open-source
code. F.A.P.S was checked in game with the original (1.0.7); the remake should work the same way, although it has not
been tested with F.A.P.S yet.

F.A.P.S writes only the standard skeleton's joints, its root and the face, never a spring bone, and it poses each
character before the step Two Reasons springs from. So breasts, buttocks and thighs keep moving with F.A.P.S's poses,
holds and hangs included, exactly as they do with the game's own animations.

Settings > Advanced > Other mods says one of (as the game shows it):

- **loaded** - it springs from the pose FAPS gives each character, holds and all;
- **loaded, but not a Two Reasons version FAPS knows** - FAPS still never writes its bones;
- **in the game's folder but not loaded** - enable it in DMM and restart;
- **not installed (optional)**.

## Instant Surgery - Ultimate Body Editor (and its remake)

**[Instant Surgery - Ultimate Body Editor](https://www.nexusmods.com/crimsondesert/mods/3660)** by
[AlexeySova](https://www.nexusmods.com/profile/AlexeySova), or its
**[Remake](https://www.nexusmods.com/crimsondesert/mods/4678)** by
[Kendoins](https://www.nexusmods.com/crimsondesert/users/134425253). Bodies it reshapes are measured from their drawn
bones at the start of every scene, so hands closing round a thicker thigh open to fit it and hands on a fuller chest
rest on its surface. See [Bodies](Bodies). Checked in game with the original (0.9.6); the remake continues the same
open-source code and should work the same way, although it has not been tested with F.A.P.S yet.

## Hex Appeal

**[Hex Appeal](https://www.nexusmods.com/crimsondesert/mods/4279)** by [TASx69](https://www.nexusmods.com/profile/TASx69),
my own witch body and wardrobe mod. With it installed:

- its witches' bodies (shaped through Instant Surgery) are measured as above;
- its outfit and body actions are offered on pack timelines: **Change outfit**, **Change an outfit option**, **Hide the
  outfit**, **Hide underwear** (see [Actions](Actions#hex-appeals-actions));
- F.A.P.S's own **Hide the outfit** and **Hide underwear** go through Hex Appeal for its witches.

## Dusk and Dawn - Witching Hour

**[Dusk and Dawn - Witching Hour](https://www.nexusmods.com/crimsondesert/mods/4348)** by
[Restius](https://www.nexusmods.com/profile/Restiuscaesar). Its summoned witches can be cast in any role, like anyone else
nearby.

Two things to know:

- Please do not dismiss a witch (Witching Hour's numpad keys) while she is in a playing scene. Stop the scene first.
- Witching Hour uses numpad 0 to 9; F.A.P.S stays on numpad Enter, \*, -, + and /. If you change F.A.P.S's keys, keep them off
  the digits.

## Kliffhanger

Works alongside. F.A.P.S, Hex Appeal and Kliffhanger share the same overlay code and take turns drawing, in either loading
order.

## ReShade

When ReShade is loaded, F.A.P.S draws through ReShade's own events by default (`UseReShadeEvents=1` in
[Settings files](Settings-Files)), so its windows sit on top of ReShade's effects.

## Outfit mods without an API

Live Transmog and Pywel Wardrobe offer no way for another mod to call them, so F.A.P.S cannot hand them its outfit actions.
If one of them adds an API, it can take F.A.P.S's actions with `register_handler`.

## Mods using F.A.P.S

Any mod can use F.A.P.S through its SDK: play packs, press triggers, add holds and expressions, register actions. If you
make one, see [SDK quick start](SDK-Quick-Start).
