# The Play window

*Simple guide*

Open it with **numpad \*** or the **Play** button in the F.A.P.S window. It has your library at the top, and the chosen
pack's details, cast and playback below.

![The Play window](images/01-pose-animate-stage.jpg)

## The library

Everything you import or install becomes a **pack** in your library. A single imported animation is a pack with one
part; a duet is a pack with two; a pack made in the Studio can have up to eight characters, sounds, holds and more.

Each row shows the pack's name, its length, and **x2**, **x3**... when it has more than one part.

| Button | What it does |
| --- | --- |
| **Import animation** | Pick one or more FBX, GLB or glTF files. Each is kept in the library from then on |
| **Install pack** | Pick a `.fapspack` file someone shared. It is added to the library |
| **Remove** | Removes the chosen pack. Asks first; its files move to `bin64\FAPS\Removed`, so nothing is lost |
| **Search** | Filters the list by name as you type |

- **Click** a pack to choose it. **Double-click** to choose it and play it straight away.
- **Several files at once**: F.A.P.S asks whether they play **Together, in sync** (one pack, one part per file, all on one
  clock, for duets and group scenes) or **Separately** (one pack per file).
- **A file with several animated skeletons** (a duet exported as one file) becomes one part per skeleton.
- **The drop folder**: files put in `bin64\FAPS\Drop animations here` are imported by themselves the next time the
  F.A.P.S window opens.

Importing happens in the background; the window says what it is doing and when it is done.

## The chosen pack

Under the list: the pack's name, **by** its author, and its description, if it has them.

### Cast: who plays each part

One row per part (role). The role's name is on the left; it lights up while that character is in the playing scene.

Open the drop-down and choose the player or anyone within **60 m**, with their distance. The player says whom you are
playing: **Player (Kliff)**, **Player (Damiane)** or **Player (Oongka)**; the other two, standing nearby as NPCs, are
listed by name like anyone else. **List characters within** in Settings sets how far the list reaches (10 to 200 m). The list keeps its order while
it is open, so nobody walking about moves a name under your mouse. Nobody can play two parts: choosing someone for a
second part takes them off the first.

![Choosing who plays each part](images/02-cast-anyone.jpg)

Next to each row:

- **Outfit**: what they wear and carry, part by part. See [Outfits](Outfits).
- **Body**: how full their body is. See [Bodies](Bodies).

### Playback

| Control | What it does |
| --- | --- |
| **Play** / **Pause** | Starts or pauses the scene. Greyed out until the pack has something to play and someone is cast |
| **Stop** | Ends the scene. Everyone gets their own animation back; the player gets their controls and camera back |
| **The gold button** | Appears when a section waits for its trigger, with the wording the pack gave it, for example **Go on (Num +)**. See [Sections and triggers](Sections-and-Triggers) |
| **Time slider** | Shows where the scene is, and its length. Drag it to jump |
| **Now: ... Next: ...** | Which stage is playing and which one comes when the button is pressed |

### At the end

What happens when the pack reaches its end. Kept with the pack.

| Choice | What happens |
| --- | --- |
| **Go back to the start** | Everyone returns to where they started. The cast stays held at the scene's place until you press Stop, so Play replays it there |
| **Stay where it ends** | Everyone F.A.P.S can move stands where the animation leaves them. The player goes back to where they stood |
| **Loop** | It plays again from the start until you stop it |

## Changing the cast mid-scene

You can pick someone else for a part while the scene is open. The character who had it is let go and gets their own
animation back, and the new one takes over from that moment. Changing who plays the **first** part places the scene
again, where the new first character stands.

## Tips

- If someone you want is not in the list, walk closer: only characters within 60 m are offered (or as far as **List characters within** says).
- The scene is placed where the first character stands, on the flat ground under them. Slopes and stairs are not
  followed yet, so pick a flat spot for lying and kneeling scenes.
- Please do not dismiss or despawn someone (a summoned witch, for example) while they are in a playing scene. Stop the
  scene first.
