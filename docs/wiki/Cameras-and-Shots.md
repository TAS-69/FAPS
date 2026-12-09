# Cameras and shots

*Simple at the top, every detail below.*

While a scene plays, F.A.P.S can take the game's camera and film the scene: you fly it yourself, or the pack films
itself with **placed shots** (cameras that stand still, or follow someone and keep them in view) and **MMD cameras**.
Other mods can direct it too, through the [SDK](SDK-Reference#camera).

## The short version

1. Turn on **Settings > Free camera while a scene plays** (it is on unless you turned it off).
2. Play a scene. Fly with the mouse and **W A S D** (Space and Ctrl up and down, Shift faster, Alt slower).
3. To film it: in the Studio, fly the camera to where you want it, press **+ Shot**, and the shot stands there, looking
   at whoever is in front of it. Play the scene again and the camera cuts to it when the timeline reaches it.
4. Move the mouse or press a movement key at any time and the camera is yours. Leave it still for three seconds and the
   pack's shot takes it back, gliding in.

## Who has the view

At any moment one of these has the camera, the first that applies:

| Who | When |
| --- | --- |
| **You** | You moved or looked in the last few seconds (**Settings > Camera comes back after**, 3 seconds unless changed) |
| **Another mod** | A mod set a camera of its own through the SDK, until it lets go |
| **A placed shot** | A cut to a shot (an action, or another mod), or the shot the timeline is on |
| **An MMD camera** | The pack has one on its Camera lane and **MMD cameras direct the free camera** is on |
| **You again** | No one else wants it |

Whoever has it, the camera never comes within about a metre of a face: the game fades a character out when the camera
is closer than about 0.8 m, so a shot that would go nearer backs out along its own line until it is clear. It never
goes under the ground the scene stands on, nor more than 60 m from where the scene began (the game only draws the world
around where you are).

At the top of the screen, while no window is open, a line says who is filming ("Filming: the shot "Close-up"") and,
while you have taken it, who takes it back and when. Turn off **Settings > Show the camera keys at the top** and it's
gone, so nothing of F.A.P.S's is on screen.

## The game's HUD

While the free camera has the view, the game's own HUD (minimap, quest trackers, prompts, markers) steps out of the
shot, the way it does at the barber. Stop the scene, or turn the free camera off, and it's back from the next frame. If
you'd rather keep it, turn off **Settings > Hide the game's HUD while you film**.

Another mod that hides the HUD too goes on doing so: whichever of them hides it, it's
hidden, and each hands the game's HUD on to the other untouched. **Settings > Game HUD** says whether hiding works on
your game version, and `FAPS.log` says so once, the first time a scene hands you the camera.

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
a load) never throws the camera. With a F.A.P.S window open, hold the right mouse button to look. A small drift of the
mouse leaves a shot alone; a real look takes the camera.

## Settings

| Setting | Range (default) | |
| --- | --- | --- |
| **Free camera while a scene plays** | on/off (on) | Everything on this page needs it |
| **MMD cameras direct the free camera** | on/off (off) | |
| **Camera shots direct the free camera** | on/off (on) | The Play window has the same switch for a pack with shots |
| **Camera comes back after** | never, 1 to 30 s (3 s) | How long you leave the camera still before a shot or MMD camera takes it back. **never** leaves it with you until the scene ends |

## For mod authors

The SDK can read who has the view and where it is, set a camera of its own that stands anywhere and follows or looks at
anyone (any character, cast in the scene or not), cut to a pack's shots, add a shot where the view is, and hear the view
change hands, shots begin and MMD cameras cut. See [SDK reference: Camera](SDK-Reference#camera) and the
`follow_camera.c` example.
