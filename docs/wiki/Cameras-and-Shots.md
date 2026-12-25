# Cameras and shots

*Simple at the top, every detail below.*

While a scene plays, F.A.P.S can take the game's camera and film the scene: you fly it yourself, or the pack films
itself with **placed shots** (cameras that stand still, or follow someone and keep them in view) and **MMD cameras**.
Or you watch it in **first person**, through the eyes of anyone in the scene. Other mods can direct the camera too,
through the [SDK](SDK-Reference#camera).

## The short version

1. Turn on **Settings > Free camera while a scene plays** (it is on unless you turned it off).
2. Play a scene. Fly with the mouse and **W A S D** (Space and Ctrl up and down, Shift faster, Alt slower). The
   **mouse wheel** sets how fast you fly.
3. To film it: in the Studio, fly the camera to where you want it, press **+ Shot**, and the shot stands there, looking
   at whoever is in front of it. Play the scene again and the camera cuts to it when the timeline reaches it.
4. Move the mouse or press a movement key at any time and the camera is yours. Leave it still for three seconds and the
   pack's shot takes it back, gliding in.
5. Press **Num .** to see the scene through your own character's eyes. Press it again for the next role's eyes, and
   again until you are back at the free camera (see [First person](#first-person)).

## Who has the view

At any moment one of these has the camera, the first that applies:

| Who | When |
| --- | --- |
| **First person** | You chose a role's eyes (the **Camera** key, or **View** in the Play window) and someone is cast in that role |
| **You** | You moved or looked in the last few seconds (**Settings > Camera comes back after**, 3 seconds unless changed) |
| **Another mod** | A mod set a camera of its own through the SDK, until it lets go |
| **A placed shot** | A cut to a shot (an action, or another mod), or the shot the timeline is on |
| **An MMD camera** | The pack has one on its Camera lane and **MMD cameras direct the free camera** is on |
| **You again** | No one else wants it |

A shot, an MMD camera or another mod's camera keeps about a metre from every face while the game hides characters the
camera is closer to than about 0.8 m: one that would go nearer backs out along its own line until it is clear. With
[Close characters](#close-characters) on and working they come closer, but never into a head. It never goes under the ground the scene stands
on, nor more than 60 m from where the scene began (the game only draws the world around where you are). Flying by hand
you can go as near as you like, and first person sits in a head wherever that head is.

At the top of the screen, while no window is open, a line says who is filming ("Filming: the shot "Close-up"", or
"First person: your own eyes") and, while you have taken it, who takes it back and when. If you'd rather not have it in
the picture, tick **Camera keys** under [Hide the game's HUD while you film](#hiding-the-hud).

## Hiding the HUD

One switch, **Hide the game's HUD while you film**, and it's on to begin with. It's in the Play window (under **Camera**)
and in Settings: the same tick in two places, so change it in one and the other follows. While the free camera has the
view, the game's minimap, quest trackers, prompts and markers step out of the shot, the way they do at the barber. That
goes for whoever moves the view: you, a shot, an MMD camera, or a character's own eyes in first person. Stop the scene,
or turn the free camera off, and they're back from the next frame.

In Settings, under the switch, you choose what it hides. A tick means out of the picture:

| Tick | To begin with | |
| --- | --- | --- |
| **The game's HUD** | hidden | Minimap, quest trackers, prompts and markers, while the free camera has the view |
| **Camera keys** | stays | F.A.P.S's line at the top while you film: who has the camera, and the keys that fly it |
| **The Next button** | stays | The button that shows with every window closed when a stage waits for it |
| **F.A.P.S's notes** | stays | What F.A.P.S says over the picture while a scene plays: the view you changed to, the camera's speed, and so on |

For a picture with nothing on it at all, tick all four and close F.A.P.S's windows. The keys work as ever: **Num +** for
the next stage, **Num /** held to stop, **Num Enter** to open F.A.P.S. If a stage then seems to go on for ever, it is
waiting for **Num +**; or let it [move on by itself](Play-Window#stages-that-move-on-by-themselves). With the switch off
everything shows, and your ticks are kept for when it's on again.

The switch can have a key of its own, **HUD**, among [the others](Settings#keys).

Another mod that hides the HUD too goes on doing so: whichever of them hides it, it's
hidden, and each hands the game's HUD on to the other untouched. **Settings > Game HUD** says whether hiding works on
your game version, and `FAPS.log` says so once, the first time a scene hands you the camera.

## First person

See the scene through a character's own eyes. The camera sits in their head and rides it: wherever the head goes, and
however it turns, nods or tilts, the view goes with it. It is the head as the game draws it, so it is right for every
kind of animation (the game's own and imported clips, MMD dances, Skyrim scenes), for you and for anyone else in the
scene, and with the simulated skeleton on or off.

The eye is put where the head was last drawn, and the picture you see next is drawn a frame after that. On a head that
is still, or moving gently, the two are the same place. In a fast move your own body can sit a frame's movement ahead of
the eye, a centimetre or so in a quick dance step.

**Whose eyes.** While a scene plays with the free camera, the **Camera** key (**Num .** unless you changed it) steps
through the views: the free camera, your own eyes when you are in the scene, each other role's eyes in turn, and the
free camera again. **View** in the Play window is the same choice by mouse, and so is **Settings > First person**. Each
change glides over, from wherever the view was; nothing jumps. The choice is kept, so the next scene starts the way you
left this one. The key does nothing where there is no view of F.A.P.S's to change: with no scene playing, with the free
camera off, or on a game version where the free camera is unavailable (**Settings > Camera:** says so, and so does the
line at the bottom of **Settings > First person**).

**Looking round.** The mouse looks (with a F.A.P.S window open, hold the right mouse button). The keys that fly the
free camera do nothing while you are in a head, and looking never hands the camera to a shot. **Recentre** (in Play and
in Settings, or a middle click with every window closed) looks straight ahead again, the way the head faces.

**Two ways to follow the head.**

| Mode | What you see |
| --- | --- |
| **Head tracking** | The view turns, nods and tilts exactly as the head does, with your look on top of it |
| **Level horizon** | The eye still rides the head, but the horizon stays level and the look is your own. With **Turn with the head** (on unless you turn it off) the view turns round when the character does |

Changing from one to the other keeps you looking the same way.

**What it does when things change.**

- You scrub, a stage goes round or moves on, the pack starts again: the view cuts with the scene, and keeps your look.
- The game stops drawing the character whose eyes you have: the view carries on from where the scene itself has their
  head, and goes back to the drawn head once the game has drawn it steadily for half a second. Both ways it glides.
- The character whose eyes you have leaves the scene: the view stays where it is and is yours to fly. Cast someone in
  that role and first person takes the view again.
- You switch it off: the view glides back to where it was before first person took it, and you fly on from there. If the
  scene has moved a long way since, it steps back two metres from the head instead.
- The scene ends: the game has its camera back, as always.

**Your own head in the way.** While you look through someone's eyes their helmet, hat, mask, hood or glasses are hidden,
so the inside of a helmet doesn't fill the picture, and put back the moment you leave (**Hide your own headgear**). They
are found by the game's names for the parts, so one with an unusual name may be missed. **Hide your own head too** is a
trial: it hides that character's head, hair and face as well, and on some characters it may hide more than it should, or
less. If your own face or hair shows at the edge of the picture, try **Eye forward** first. Nobody else's outfit is ever
touched, and after a crash everything is put back the next time the game starts. A Hex Appeal witch keeps her outfit
as it is: it is Hex Appeal's own, not parts F.A.P.S can hide one by one.

| Setting | Range (default) | What it does |
| --- | --- | --- |
| **First person view** | on/off (off) | On, the view is through a role's eyes |
| **Whose eyes** | your own role, or any role | Your own role is the one you are cast in; when you are not in the scene, the first role with someone in it |
| **Head tracking** / **Level horizon** | (head tracking) | See above |
| **Turn with the head** | on/off (on) | Level horizon only. Off, the view keeps facing where you left it until the head turns away past the look limits |
| **Eye up**, **Eye forward**, **Eye side** | -100 to 100 cm (0) | Moves the eye in the head, from where the character's own eyes are: up, out through the face, and to their right. Drag the number: a millimetre a step |
| **Mouse sensitivity** | 0x to 10x (1x) | How far the mouse turns the look. At 1 it turns as the free camera does along the horizon |
| **Invert Y** | on/off (off) | Pulling the mouse back looks up |
| **Look left and right** | 0 to 180 degrees (90) | How far the look may turn from the head's own straight ahead. 180 is all the way round |
| **Look up and down** | 0 to 90 degrees (60) | The same, up and down. With a level horizon, a look near straight up or down may rest up to 10 degrees past these, and is turned round once when the head goes right over |
| **Smoothing** | off to 0.5 s (off) | Eases the head's turns, for a calmer picture on fast animations. The eye itself always stays in the head |
| **Keep above the floor**, **Floor margin** | on/off (on), 0 to 100 cm (5 cm) | The eye never goes under the floor the scene stands on, even when the head does |
| **Hide your own headgear** | on/off (on) | See above |
| **Hide your own head too (trial)** | on/off (off) | See above |

First person needs the free camera, so a scene that leaves you to the game's own camera (another mod's scene can ask for
that) has none. The lens is the game's: F.A.P.S doesn't change its field of view there, or how near to it things are
still drawn. (Only [MMD cameras](MMD-Motions-and-Cameras) bring a lens of their own.)

## Close characters

The game hides a whole character once its camera comes within about 0.8 m of their head. Fly the free camera at someone
and they vanish; and an eye inside a head is always that close, to its own body and usually to a partner's.

**Settings > Keep characters drawn when the camera is close** asks the game not to do that while F.A.P.S's camera has
the view, so you can film as close as you like. The game's own camera is never touched: stop the scene and it hides as
it always did. The switch is on unless you turn it off.

What F.A.P.S does is clear a mark the game sets, each frame, on the camera it films through. The line under the switch,
**Close characters:**, tells you how that went, in case a game update changes it:

| The line reads | What it means |
| --- | --- |
| "off" | Not asked for |
| "on, from the first scene you film" or "on, waiting for the free camera" | It starts with a scene filmed with the free camera |
| "on and working" | The game marked someone to be hidden and F.A.P.S cleared the mark. If characters still vanish while it reads this, clearing the mark is not enough on your game version, and the switch does not help there |
| "on; the game has hidden nobody so far" | The game never set the mark. If characters vanish all the same, something else hides them on your game version, and the switch does not help there |
| "on, but the game did not take it" | F.A.P.S could not get at the mark on this game version, so nothing was changed |
| "not with this version of the game" | This game version doesn't have what it needs. An update of F.A.P.S may bring it |
| "no, as the free camera is unavailable" | It needs the free camera: the **Camera:** line says why that one is out |
| "unavailable: ..." | The reason follows. Another mod changing the same part of the game is the likely one |

First person asks for it by itself while it has the view, whatever the switch says. If characters still vanish in first
person on your game version, the free camera a step back is the way to watch for now.

While it is on and working, placed shots and other mods' cameras may come as near as 0.3 m to a head instead of a
metre, and MMD cameras as near as they were made to, just not into a head.

## Placed shots

A shot is a block on the Studio's **Shots** row. While the timeline is on it, it films; where shots overlap, the one
that began last has the view.

**+ Shot** puts one at the playhead. With a scene playing it stands exactly where the free camera is, fixed in the
scene, and looks at whoever's head, chest or hips lies nearest its line of sight (or at a place ahead, if no one is in
front of it). With no scene playing it stands three metres in front of the first character, looking at their chest.

Each shot has:

| Control | What it does |
| --- | --- |
| **Name** | Shown on the block, and how actions and other mods ask for it |
| **Cue** | Plays only when it is called (see [Triggers](#triggers)), for its length. Off, it plays at its place on the timeline |
| **Starts** / **Lasts** | Its place on the timeline |
| **Glide in** | Seconds it moves over from the view before it, as a crane or a dolly would. 0 cuts straight to it |
| **Lag** | Seconds it trails what it follows, as a person holding the camera would. 0 keeps exactly with it |
| **Stands** | Where the camera stands: **a place in the scene**, or **a character** at a part of them |
| **Looks at** | What it keeps in view: a place in the scene, or a part of a character |
| **Left**, **Up**, **Back** | Metres from there. For a place in the scene: from the first character's spot, to their left, up, and behind them (negative Back is in front). On a character: from that part of them, in their own directions, so it turns with them |
| **Stand here** | Puts the camera where the free camera is now, fixed in the scene |
| **Look where I look** | Makes it look at whoever the free camera looks at now |
| **Look through it** | Shows the scene through it now, for its length |

The parts a shot can stand at or look at are the [32 body spots](Holds#the-32-spots) (head, chest, hips, hands,
feet...) and **Feet**, where the character stands on the ground.

Some shots to start from:

| Shot | Stands | Looks at |
| --- | --- | --- |
| A fixed wide shot | A place in the scene: Up 1.6, Back -4 | Character 1, Chest |
| A close-up that follows a face | Character 1, Head: Up 0.1, Back -1.4 | Character 1, Head |
| Over the shoulder | Character 1, Head: Left -0.4, Up 0.15, Back 0.8 | Character 2, Head |
| Following from behind | Character 1, Feet: Up 1.8, Back 3 | Character 1, Head |
| A hand in close-up | Character 1, Right hand: Up 0.2, Back -1.1 | Character 1, Right hand |

Because shots stand on the scene and its characters, a pack films the same wherever it is played and whoever plays it.

## Triggers

Two [actions](Actions) work the camera, so anything that fires an action fires them: a moment on the timeline, or a
stage's trigger (the button, its key, or another mod pressing it; see [Sections and triggers](Sections-and-Triggers)).

| Action | Value | Extra | Does |
| --- | --- | --- | --- |
| **Cut to a camera shot** (`camera.shot`) | The shot's name, or its number from 1 | Seconds; empty for the shot's own length | Shows that shot now, cue or not, whatever the timeline is on |
| **Give the camera back** (`camera.free`) | - | - | Ends a cut (and another mod's camera); the timeline's shots, or you, have it again |

A shot marked **Cue** waits for these: put "Cut to a camera shot: Close-up" on a hold stage's button, and pressing it
cuts to the close-up as the scene moves on.

## MMD cameras

A pack's MMD cameras sit on their own **Camera** row and follow the rules above, under placed shots. See
[MMD motions and cameras](MMD-Motions-and-Cameras#the-free-camera-directed-by-mmd).

## Flying

Flying eases in and out of its speed, so starting and stopping are smooth at any frame rate, and a long frame (a hitch,
a load) never throws the camera. The **mouse wheel** sets how fast it flies as you go; **Free camera speed** and **Mouse sensitivity** are in Settings too. With a F.A.P.S window open, hold the right mouse button to look. A small drift of the
mouse leaves a shot alone; a real look takes the camera.

## Settings

| Setting | Range (default) | |
| --- | --- | --- |
| **Free camera while a scene plays** | on/off (on) | Everything on this page needs it |
| **Free camera speed** | 0.25x to 4x (1x) | How fast you fly |
| **Mouse sensitivity** | 0.1x to 5x (1x) | How far the mouse turns the view. First person has its own |
| **Hide the game's HUD while you film** | on/off (on) | And under it, what else it takes out of the picture. See [Hiding the HUD](#hiding-the-hud) |
| **MMD cameras direct the free camera** | on/off (off) | |
| **Camera shots direct the free camera** | on/off (on) | The Play window has the same switch for a pack with shots |
| **Camera comes back after** | never, 1 to 30 s (3 s) | How long you leave the camera still before a shot or MMD camera takes it back. **never** leaves it with you until the scene ends |
| **First person view** and the rest of **Settings > First person** | | See [First person](#first-person) |
| **Keep characters drawn when the camera is close** | on/off (on) | Lets you film right up to a face. See [Close characters](#close-characters) |

## For mod authors

The SDK can read who has the view and where it is, set a camera of its own that stands anywhere and follows or looks at
anyone (any character, cast in the scene or not), cut to a pack's shots, add a shot where the view is, and hear the view
change hands, shots begin and MMD cameras cut. While the player is in first person the view is theirs
(`FAPS_CAMERA_POV`), ahead of a mod's camera. See [SDK reference: Camera](SDK-Reference#camera) and the
`follow_camera.c` example.
