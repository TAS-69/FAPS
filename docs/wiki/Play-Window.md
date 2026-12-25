# The Play window

*Simple guide*

Open it with **numpad \*** or the **Play** button in the F.A.P.S window. It has your library at the top, and the chosen
pack's details, cast and playback below.

![The Play window](images/01-pose-animate-stage.jpg)

## The library

Everything you import or install becomes a **pack** in your library. A single imported animation is a pack with one
part; a duet is a pack with two; a pack made in the Studio can have up to eight characters, sounds, holds and more.

Each row shows the pack's name, its length, and **x2**, **x3**... when it has more than one part.

**Search** looks through names, creators, descriptions, sources and tags, your own tags included. Everything else is
under **Filters**: how the list is sorted, and which packs it shows. You never need it to find a pack and play it.

Under the search bar are tabs for the kinds of files your packs came from. **All** covers everything, followed by **FBX**, **GLB**, **glTF**,
**MMD**, **Skyrim HKX**, **SexLab**, **SexLab P+**, **OStim** and **Studio** (packs made in the Studio), whichever you
have. Packs imported before F.A.P.S kept track of this are under **Earlier imports** (MMD dances still go under MMD).

### Your own folders

Within each tab, your own folders come first, each folding away like a drop-down, then the packs that aren't in one.

- **Make a folder** with the **+** after the tabs. Right-click a folder to make one inside it, rename it, or delete it.
  Deleting a folder never deletes a pack: its packs stay in your library, in no folder.
- **Put a pack in a folder** by dragging it onto the folder, or right-click it: **Move to folder**. While you drag, a
  **no folder** spot shows at the bottom to take it back out.
- A folder shows in every tab with the packs of that tab's kind that are in it; the **All** tab shows everything.
- **Search** looks through the tab that's open (**All** for everything) and opens every folder with something found.
- Your folders live in `bin64\FAPS\Folders.json`, not in the packs, so a pack you share or export is exactly as it was.
  The Studio's pack list shows the same folders. If that file can't be read just now (another program has it open, say),
  the window tells you and leaves your folders alone until it can; a change that couldn't be saved is tried again.

| Button | What it does |
| --- | --- |
| **Import animation** | Pick one or more FBX, GLB, glTF, VMD, VPD or Skyrim HKX files, or a SexLab, SexLab P+ or OStim scene file (see [Skyrim animations](Importing-Animations#skyrim-animations)). Each is kept in the library from then on |
| **Install pack** | Pick a `.fapspack` file someone shared. It is added to the library |
| **Remove** | Removes the chosen pack. Asks first; its files move to `bin64\FAPS\Removed`, so nothing is lost |
| **Search** | Finds packs in the open tab as you type |
| **Filters** | Sorts the list, and shows only the packs you ask for: favourites, tags, number of people, length, who is near |

- **Click** a pack to choose it. **Double-click** to choose it and play it straight away.
- **Several files at once**: F.A.P.S asks whether they play **Together, in sync** (one pack, one part per file, all on one
  clock, for duets and group scenes) or **Separately** (one pack per file).
- **A file with several animated skeletons** (a duet exported as one file) becomes one part per skeleton.
- **The drop folder**: files put in `bin64\FAPS\Drop animations here` are imported by themselves the next time the
  F.A.P.S window opens.

Importing happens in the background; the window says what it is doing and when it is done.

### Sorting
Open **Filters** and choose under **Sort by**: name, length, number of people, kind, author, date added, last played or
most played. The button beside it turns the list round (**A to Z** or **Z to A**, **Shortest first** or **Longest
first**). **Favourites first** puts your favourites above the rest, whatever the order.

Sorting applies within each folder and to the packs in no folder. Sorted by kind, author, a date or how often you played
them, each row shows that instead of its length. Your choice is remembered.

### Filters

Under **Show only** you can ask for:

| Choice | What it shows |
| --- | --- |
| **My favourites** | Packs you have made a favourite |
| **Fits who is near** | Packs whose every part somebody near you can take, by whose part it is and the rules on it |
| **People** | Packs for that many, exactly, or more, or up to a number |
| **Length** | Packs that long or longer, that short or shorter, or both |
| **Tags** | Click a tag once for packs with it, again for packs without it, and once more to leave it open. The number is how many of the packs shown have it. Find one by typing part of its name |

**Every tag chosen** shows packs with all the tags you ticked; **Any one of them** shows packs with at least one.

What you asked for stands under the search box, each part a small label with a cross to take it out. Click the label to
change how it counts. Beside them is how many packs are left, for example **312 of 704 packs**, and **Clear** shows every
pack again. The filter is remembered until you clear it; what you typed in the search box is not.

A label turns pale when it can't count just now: no pack has that tag any more, or nobody is near for **Fits who is
near**. It is then left out, so an old filter never empties your list. Rest the mouse on it to see why.

### Favourites

Click the star beside the chosen pack's name, or right-click a pack in the list: **Favourite**. A favourite's star is gold,
there and in the list.

### Your own tags

Click **Tags...** beside the chosen pack's name, or right-click a pack: **Tags...**. Type a tag, or several with commas
between, and press **Add**. Tags you already use are offered as you type; click one to add it.

- Labels with a gold edge are yours. The cross takes one off the pack.
- The others come from the pack's author, or F.A.P.S worked them out from the pack (how many people it is for, what kind it
  is). The cross hides one for you. Hidden ones are listed below; click one to show it again.

Your tags, favourites and hidden tags stay with you, in `bin64\FAPS\Library.json`. The pack is not changed, and neither is
what you share.

If Windows won't let F.A.P.S write that file, the window says **Not saved yet: Library.json cannot be written**, and tries
again until it works. What you changed holds until you close the game.

### Several packs at once

Hold **Ctrl** and click packs to mark them, or **Shift** to mark everything from the last one you clicked. Right-click one of
them to move them all to a folder, make them favourites, tag them, or say they are yours. Dragging one drags them all.
**Unmark**, or a plain click, lets go of them.

### This pack is mine

F.A.P.S keeps apart the packs you made or imported yourself and the ones you got from someone else. Packs you import or make
from now on are known to be yours. For older ones, right-click the pack: **This pack is mine**. It works for several marked
packs too.

It matters for one thing: [who may play a part](#who-may-play-a-part). In your own pack, the rules you set are written into
the pack and go with it when you share it. In anyone else's they stay with you.

## The chosen pack

Under the list: the pack's name, **by** its author, and its description, if it has them.

On the line with the name are a star, to make it a favourite, and **Tags...**; its tags stand below. Under the Play button are
**Saved casts**, **Who may take part**, **Fill in**, and when the pack was added and last played. Packs you had before this version show the
date their folder was made. Only what you play yourself counts, not what another mod plays.

### Cast: who plays each part

One row per part (role). The role's name is on the left; it lights up while that character is in the playing scene.

Open the drop-down and choose the player or anyone within **60 m**, with their distance. The player says whom you are
playing: **Player (Kliff)**, **Player (Damiane)** or **Player (Oongka)**; the other two, standing nearby as NPCs, are
listed by name like anyone else. **List characters within** in Settings sets how far the list reaches (10 to 200 m). The list keeps its order while
it is open, so nobody walking about moves a name under your mouse. Nobody can play two parts: choosing someone for a
second part takes them off the first.

**Who is cast first.** Choosing a pack fills its parts for you: the player first, then whoever is nearest (within
12 m). When the pack says whose each part is (a man's or a woman's), everyone is given a part made for them first, so
Kliff takes the man's side of a duet and Damiane the woman's, whatever order the parts are in. Whose body someone has
is read from the body the game draws them with, so a mod that gives a character the other body is followed; if a body
mod keeps the old skeleton, set **Plays** in their **Body** panel. Nobody is left out for this: with no part made for
them, they take any. Anyone you choose yourself stays where you put them.

**Fill in**, under the Play button, does the same for the parts still open with everyone up to 75 m away. Those it finds
count as chosen by you, so they keep the part wherever they wander off to. A scene brings them over when it starts.

Everyone the game itself has can be chosen straight away, wherever they stand: F.A.P.S knows them by who they are. That
includes the people a game update, a DLC or a mod's own files bring, even ones newer than your F.A.P.S: it reads them each
time the game starts. A character another mod makes up while you play has to have been in view once first. F.A.P.S looks at those in
passing, so it's usually done before you open the list. Until then they stand at its end, greyed: turn the camera to them
and they can be chosen. Animals, mounts and machines aren't listed.
When two people near have the same name, the second is listed with a number, like "Beggar (2)", and a part's box shows it too.
Somebody who leaves while the list is open keeps their row, greyed and marked "(gone)", so no other name slips under your
pointer. The row goes once the pointer is off the list.

A part belongs to the character, not to the spot they stand on. If they leave, their part is open, and whoever the game
brings in next isn't given it unmeasured. Children are never cast, by the list or by another mod, and F.A.P.S never takes
anything off them.

That goes by who somebody is in the game's own files, not by how tall they are. Dwarves can be cast like anyone else, and so can
a witch or a companion you've made smaller with another mod's sliders, and so can any race still to come. Your own
character is always allowed, with any face, voice or height. The one exception is somebody of a child's height of whom
nothing clear can be found, because a mod makes them up while you play, or because the files call them an adult and draw them
as nobody grown is drawn. F.A.P.S has nothing to go by there, so it leaves them out.

![Choosing who plays each part](images/02-cast-anyone.jpg)

Next to each row:

- **Outfit**: what they wear and carry, part by part. See [Outfits](Outfits).
- **Body**: how full their body is, and **Plays**: which parts they are given first, men's or women's. **Their body
  decides** goes by the body the game draws them with (hover it to see which); choose **Men's parts** or **Women's
  parts** to say otherwise. Remembered per character. See [Bodies](Bodies).

### Who may play a part

A pack can keep a part for someone: the player only, anyone but the player, a man, a woman, someone of a certain build, or
certain characters by name. The rule stands under the part, for example **Who may take it: a woman only.** Choosing a pack
fills its parts by these rules, and a part nobody near may take stays open and says why. In the drop-down, those who may not
take the part come last, greyed, under the reason.

To set a rule yourself, click **Who may take part** under the Play button:

- **Anyone**, **The player only**, **Anyone but the player**, or **People I choose**: tick them in the list.
- **Men and women**, **Men only** or **Women only**.
- **Any build**, or the builds you tick. Goblins, dwarves and orcs have a man's or a woman's build; trolls and ogres a giant's, and harpies one of their own. Below those come any others your game has, by the game's own name for them (**the build ppdm**), so a new race can have parts of its own as well.

On someone else's pack, your rule is for you alone, and **Back to the author's** puts theirs back. If the author locked the
rule, it can't be changed. On [your own pack](#this-pack-is-mine) the rule goes into the pack, and **Locked for whoever
installs it** keeps others from changing it.

Someone you chose by hand gives up a part that a new rule keeps from them, and the window tells you. A scene that is already
open keeps everyone it has.

### Saved casts

Click **Saved casts** under the Play button to keep who is cast now by a name, for this pack. Click the name another day and everyone
is back in their part. **Rename** and **Remove** are beside it; saving under a name you already have replaces that one.

If someone in it isn't near, or hasn't been in view yet, their part waits for them, and the window says so: go to them, or
choose someone else. It waits for that very person, not for another of the same name. Someone who may no longer take the part
is left out, with the reason.

### Playback

| Control | What it does |
| --- | --- |
| **Play** / **Pause** | Starts or pauses the scene. Greyed out until the pack has something to play and someone is cast |
| **Stop** | Ends the scene. Everyone gets their own animation back; the player gets their controls and camera back |
| **The gold button** | Appears when a section waits for its trigger, with the wording the pack gave it, for example **Go on (Num +)**. See [Sections and triggers](Sections-and-Triggers) |
| **Time slider** | Shows where the scene is, and its length. Drag it to jump |
| **Now: ... Next: ...** | Which stage is playing and which one comes when the button is pressed |
| **Stage** | Only for a pack with stages. **Back** goes to the stage before; the list goes straight to any of them, each from its start. What a later stage did to someone's outfit stays that way when you go back, until the scene ends or a stage changes it again |
| **Moves on** | Only for a pack with stages, or whose one stage waits for its button. **When you press Next**, as made; **After so many times round** or **After so many seconds**, and stages that wait for a button move on by themselves (see [Stages that move on by themselves](#stages-that-move-on-by-themselves)) |
| **Speed** | How fast the scene plays, 0.10x to 2.00x. Sounds keep their pitch. Right-click for as made. It goes back to as made when you close the game |
| **-1** / **+1** | Pauses, and goes one frame back or on (a thirtieth of a second). Hold it down to go on. Once a pack has gone round, back from its start goes to its end |
| **Hide everyone's gear** | Everything the cast wear and carry leaves the picture; pressed again, or when the scene ends, it all comes back. See [Outfits](Outfits#everyone-at-once) |
| **Exact alignment** | On, everyone stands and moves exactly as the animation has them (see [Exact alignment](#exact-alignment)). Off, as made |
| **Loop smoothly** | On, this pack goes round and round until you stop it, its end running straight on into its start (see [Loop smoothly](#loop-smoothly)). Off, as made |
| **At the end** | See [At the end](#at-the-end) |
| **Faces** | **As the scene says**, **Softer** or **Gentle**, with a slider for how strong. See [Your choice of faces](Expressions#your-choice-of-faces) |
| **MMD camera directs the view** | Only for a pack with an MMD camera. On, the camera films the scene; off, you fly the free camera yourself. The same switch as in Settings. See [MMD motions and cameras](MMD-Motions-and-Cameras) |
| **Camera shots direct the view** | Only for a pack with placed shots. On, they film the scene; off, you fly the free camera yourself. The same switch as in Settings. See [Cameras and shots](Cameras-and-Shots) |
| **Correct MMD camera** | Only for a pack with an MMD camera. For a dance whose camera films too low or too high. Off, as made, nothing is corrected. Nothing is written into the pack |
| **This pack** / **All packs** | Whose that choice is. **All packs**: what every pack shares, the same as in Settings. **This pack**: the switch, Auto and the offset are kept for this pack alone, in `bin64\FAPS\Library.json`; choosing **All packs** again forgets them. Both are greyed while that file cannot be read (another program has it open, or it is blocked): every pack follows Settings until it can. "Not saved yet" under them means the file cannot be written just now (it is open elsewhere, or read-only): your choice holds until you close the game, and saving is tried again |
| **Auto** | Shown with the switch on. Works the correction out from the dance and whoever is cast: the floor the dance really stands on, and the chest matched to the character's. If a pack looks worse with it, untick it and use the offset alone |
| **Offset** | Shown with the switch on. Moves the camera, and what it looks at, straight up or down by -60 to +60 cm, on top of Auto or without it, while the scene plays. For a dance made on a taller or shorter model than usual. Right-click for none |
| **Auto: ...** | What Auto found for this cast, for example "Auto: chest matched, floor +4 cm". Until this pack plays it says it is worked out when it does; then "measuring the cast" until the character it films has been measured. "Nobody to film in this camera's role" means the role the camera is laid over has nobody cast in it. It is worked out again a moment after you cast someone else or edit the pack; until then it reads "measuring the cast", never what was found for someone before. See [MMD motions and cameras](MMD-Motions-and-Cameras#when-it-films-too-low-or-too-high) |
| **View** | **Free camera**, or **First person** through one of the roles: the scene through that character's own eyes. Your own role is marked **(you)**; a role with nobody cast can't be chosen. The same choice as the **Camera** key (Num .) steps through, and as in Settings. Needs the free camera; where that is unavailable on your game version the roles can't be chosen, and the tip says why. While first person has the view, the two switches above it (MMD camera, camera shots) wait their turn. See [First person](Cameras-and-Shots#first-person) |
| **Head tracking** / **Level horizon**, **Recentre** | Shown while first person is chosen. Head tracking: the view turns, nods and tilts as the head does. Level horizon: the horizon stays level. **Recentre** looks straight ahead again. The rest of first person's settings are in [Settings](Settings#first-person) |
| **Hide the game's HUD while you film** | The same tick as in Settings, where you choose what else it takes out of the picture: the line of camera keys, the Next button, F.A.P.S's notes. See [Hiding the HUD](Cameras-and-Shots#hiding-the-hud) |
| **Right now: ...** | What is hidden, muted or changed just now, for example "Right now: everyone's gear hidden, speed 0.50x". No line, nothing is. It is in the F.A.P.S window; here only when that one is closed |

**How it plays** and **Camera** fold away with a click on their bar. None of these choices is ever written into a pack.

### Stages that move on by themselves

Some packs wait at a stage until you press **Next**. With **Moves on** they don't have to:

- **After so many times round**: 1 to 50. A stage that holds its last moment moves on once it gets there.
- **After so many seconds**: 1 to 600. A stage made to finish its round does that first.

After the last stage the scene ends, or starts again if it loops. The button and the **Next** key still work, and if you
also set rounds or seconds for every Skyrim pack in [Advanced settings](Advanced-Settings#animation), whichever comes
first counts. It is for every pack you play from
F.A.P.S's windows, and remembered; packs that other mods play keep waiting.

### Exact alignment

F.A.P.S bends everyone a little so that bodies of any size meet: holds keep hands on wrists, hands reach the partner
they touch, partners stand near enough for it, and arms and legs are kept out of the body. **Exact alignment** leaves
all of that out, so you see the animation as it was made. For partners whose sizes match the animation's, or a pack
that already looks right by itself.

- The pack's [holds](Holds) let go, and nobody is a [simulated body](Simulated-Skeleton).
- Your settings for all of it stay as you have them, and count again the moment you turn this off.
- What stays: the scene's one shared scale, everyone's marks, SexLab's own offsets, **Feet meet the floor** (it has a
  switch of its own in [Advanced settings](Advanced-Settings)), and holds another mod adds while the scene plays.
- Turned on or off while a scene plays, everyone goes over to the new pose in half a second.
- A pack that relies on its holds (someone lifted, or carried) goes back to its bare animation, which may look odd.

It is for every pack, and remembered. It can have a key of its own: **Exact**, among
[the keys](Settings#keys), which has none until you give it one. Pressed with every window closed, a line at the top of
the screen says which way it went.

### Loop smoothly

The pack goes round until you press Stop, whatever its own **At the end** says (that is greyed meanwhile).

- Nobody pauses or drops back to the game's own pose at the join. Where the animation ends in another pose than it starts
  in, everyone moves on from one to the other over up to a second or so, at about the pace of the animation itself.
- Holds, expressions and carried objects that reach the pack's end and also begin at its start stay on.
- If the music runs on for up to three seconds after the movement, the last pose is held until the pack goes round.
  Someone whose own part ends earlier than that goes back to the game until the next round, as without this.
- Someone who walks off, more than about two metres from where they began, is put back there as each round starts.
  They keep moving as they do, so it looks like a cut in a film rather than a slide across the floor.
- Stages that loop until **Next** join up the same way, and after the last stage the pack starts at the first again.
- Sounds, cameras and screen effects start again with each round, as they do in a pack that loops by itself.
- Turned on in the pack's last moments, that one join still dips; turned off there, the pack goes round once more. So
  nobody jumps at either.

Kept for this pack with your own files (`bin64\FAPS\Library.json`), never in the pack: the pack you share is as it
was. **Loop packs smoothly** in [Settings](Settings) is the same for every pack; a pack you set here differently keeps
its own. Packs that other mods play end as they always have.

### At the end

What happens when the pack reaches its end. Kept with the pack. Greyed while **Loop smoothly** is on.

| Choice | What happens |
| --- | --- |
| **Go back to the start** | Everyone returns to where they started. The cast stays held at the scene's place until you press Stop, so Play replays it there |
| **Stay where it ends** | Everyone F.A.P.S can move stands where the animation leaves them. The player goes back to where they stood |
| **Loop** | It plays again from the start until you stop it. Everyone starts afresh each time; for no break at the join, use **Loop smoothly** |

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
