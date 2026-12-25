# Changelog

Release numbers only move when a release is published (1.0.0, 1.0.1 ... 1.0.9, 1.1.0). Local test builds carry their own
dev number and say "dev" in `FAPS.log`, so the two never get mixed up.

## 1.0.6 - Through their eyes (2026-12-25)

The big one: first person, MMD cameras that film the way MMD does, a Studio timeline you can do nearly everything on by
hand, Skyrim scenes with their sounds, and a Play window that finds things for you. Your packs, folders and settings
carry straight over, and with the new switches left as they come, your scenes play as they did, MMD cameras and the
fixes below aside.

### Before you update
- Tested in game on Crimson Desert 2.07.03 (Steam, game build 6b2386b5), beside Hex Appeal 1.2.2, Instant Surgery Remake
  1.0.4 and Witching Hour 2.0.04.
- Changed your keys in `FAPS.ini` (DMM's Config)? The update puts that file back as shipped, so set them once more, in
  game this time. They stay from then on. Keys in `FAPS\Settings.ini` are kept.
- What you imported before stays as it was made then. Import a Skyrim scene once more to get its sounds, and a Blender FBX
  that came in reversed to have it right. Each arrives as a new pack beside the old one.
- A Skyrim pack made with its sounds needs 1.0.6: 1.0.5 won't open it. Worth a word to whoever you share one with.
- An MMD dance's camera may look different from 1.0.5: it now films through its own field of view. **Settings > MMD
  cameras use their own lens** puts that back.
- The numpad's **.** is F.A.P.S's now, while a scene plays with the free camera: it changes whose eyes you look through.
- Mods built with an older SDK keep working. It is still SDK 4, with a few more settings to ask for.
- My Hold Hands example (not maintained) still doesn't find its wheel prompt on the game's December updates.

### First person
- You can watch a scene through a character's own eyes. While it plays with the free camera, **Num .** steps from the
  free camera to your own eyes, then each other role's in turn, then back to the free camera. It's a new key,
  **Camera**, changed with **Controls** in the first window like the others; **View** in the Play window is the same
  choice by mouse. (With Num Lock off that key is Delete and does nothing here. Num Lock on, or give Camera another
  key.)
- The camera sits in the head and rides it as the game draws it, so it is right whatever moves the character: the
  game's own clips, imported FBX and glTF, MMD dances, Skyrim scenes, you or anyone else cast, simulated skeleton on or
  off. No per-format corrections, because there is nothing to correct: it is the same head bone either way.
- **Head tracking** turns, nods and tilts the view exactly as the head does. **Level horizon** keeps the horizon level
  while the eye still rides the head, and turns round with the character unless you untick **Turn with the head**. The
  mouse looks round from there; **Recentre**, or a middle click with every window closed, looks straight ahead again.
- Taking the view, changing whose eyes and changing mode all glide. A scrub, a stage going round or **Next stage** cuts
  with the scene and keeps your look. The eye never goes under the floor. If the character you are looking through
  leaves the scene, the view stays put and is yours to fly; cast someone in the role and first person picks up again.
- **Settings > First person** has the rest, all live while a scene plays: Eye up, forward and side in centimetres
  (dragged, a millimetre a step), mouse sensitivity, Invert Y, how far you may look left, right, up and down,
  smoothing, and the floor margin.
- The eye is put where the head was last drawn, a frame before the picture you see it in. Still or moving gently,
  that is the same place; in a fast move your own body can sit a centimetre or so ahead of the eye. If the game stops
  drawing the character you are looking through, the view carries on from the scene's own pose of their head.
- Your own helmet, hat, mask, hood or glasses step out of the picture while you look through someone's eyes, and are
  back the moment you leave, after a crash too. They're found by the game's names for them, so an oddly named one may
  be missed. **Hide your own head too** is a trial for when your own face or hair still gets in the way.
- **Close characters.** The game hides anyone its camera comes within about 0.8 m of, which is hard luck for an eye
  inside a head. While F.A.P.S's camera has the view it asks the game not to, so you can film right up to a face. That
  is **Settings > Keep characters drawn when the camera is close**, on unless you turn it off, and the line under it
  says how it went, should a game update ever change that. Placed shots and other mods' cameras may come as near as
  0.3 m to a head now rather than a metre.
- Leaving first person takes you back to the view you had before it, rather than leaving the camera inside a head.
- You can look round with the free camera and in first person when the game is streamed (Moonlight, Parsec, remote
  desktop) or played with a tablet. The mouse was only heard there with a F.A.P.S window open.
- Windows that fade while a scene plays stay for as long as it takes to read a tip, and the mouse wheel brings them back.
- The game's HUD steps aside in first person exactly as it does for the free camera.
- Settings has grown, so it is never taller than the screen now: what doesn't fit scrolls in a part of its own,
  under the heading.
- The Camera key does nothing where there is no view of F.A.P.S's to change: no scene, the free camera off, or a game
  version where the free camera is unavailable (Settings says so, under **Camera:** and under First person).
- For mods: while the player is in first person the camera's `who` is `FAPS_CAMERA_POV` (5), ahead of a mod's rig, and
  `FAPS_EVENT_CAMERA` carries 5. The new settings are `Settings.FirstPerson...` and `Settings.KeepCloseCharacters`,
  listed after every setting that was there before, so nothing an existing mod asks for answers differently.

### MMD cameras film as they do in MMD
- An MMD camera zooms, tilts and rolls, and sets its field of view shot by shot. The game now films through that same
  field of view, frame by frame, so a shot looks as it does in MMD. Before, the game's own stayed and the camera moved
  nearer to make up for it, which put long-lens portraits far too close.
- The game's own field of view, or the one you set, is back as soon as the MMD camera lets go: when the scene stops, when
  you take the camera yourself (it eases over), or when a placed shot takes over. None of the game's settings change.
- A camera made for several dancers lays each shot over the dancer it is of. It used to go by the first one alone, so a
  portrait of the fifth was framed by where the first stood and how tall they were. In Roly Poly the dancer in the shot is
  now where MMD's own picture has them, whoever you cast.
- There is no least distance for a close-up any more: it comes as near as it was made to, and is only kept out of heads.
  That needs **Keep characters drawn when the camera is close** on and working. Without it the game makes people vanish
  at 0.8 m, so the camera keeps its metre as before.
- **Settings > MMD cameras use their own lens** turns it off, for small rooms say: then the game's field of view stays and
  the camera moves instead, as before. F.A.P.S does that by itself where a game update has moved the lens, and says so.
- F.A.P.S reads the game's field of view now, so **Game's field of view** is only there for when it can't.
- For mods: `Settings.MmdCameraLens`, after the correction's three.

### MMD cameras that film too low
- Some MMD dances film lower on the characters than their authors meant: faces at the top of the frame, or out of it.
  **Correct MMD camera** is for those: in the Play window under **MMD camera directs the view**, and in Settings. It
  is off unless you turn it on.
- **Auto** works the correction out while the scene plays, from the dance and whoever is cast. It takes the floor the
  dance really stands on, where the camera used to take one floor for every dance. It matches the chest landmark, which
  sits at the armpits on an MMD body and in the middle of the chest on the game's: left unmatched, that stretched
  everything between chest and head downwards. A line under it says what it found: "Auto: chest matched, floor +4 cm".
- **Offset** moves the camera, and what it looks at, straight up or down by up to 60 cm, on top of Auto or without it,
  while the scene plays. MMD models come in many heights and a camera file doesn't say which one it was made on, so
  that part no Auto can know. The offset is yours for it.
- **This pack** keeps the switch, Auto and the offset for one pack alone; **All packs** is what every pack shares.
  Nothing is written into any pack: your choices live in `Settings.ini` and, for a pack's own, in a new file beside
  your folders, `bin64\FAPS\Library.json`. That file is never written over unread: if another program has it open,
  **This pack** is greyed until it can be read, and a write that could not go through is tried again, with "Not saved
  yet" in the window meanwhile. One caught half written by another program gets a second and a half to be finished.
- `Folders.json` is kept with the same care. Before, if another program had it open just as F.A.P.S asked for it, your
  folders looked empty, and the next one you made was written over all of them.
- If a pack looks worse with Auto (it changes how shots are carried on to the body, so it can), untick Auto for that
  pack and use the offset alone.
- For mods: `Settings.MmdCameraCorrect`, `Settings.MmdCameraAuto` and `Settings.MmdCameraOffset`, listed after every
  setting 1.0.5 has, so those keep their numbers.

### Finding packs, and who may play in them
- The Play window sorts by name, length, number of people, kind, author, date added, last played or most played, either
  way round, with your favourites first if you like.
- Filters combine: tags you want and tags you don't, favourites, number of people, length, and packs that fit whoever is
  near. What you asked for stands under the search box with how many packs it leaves, and one button clears it. A filter
  you left on whose last pack is gone is left out instead of emptying the list.
- Give packs favourites and tags of your own, one pack or many at once, and hide an author's tags you don't want to see.
  It all stays in `Library.json`; no pack is changed.
- A pack can keep a part for someone: the player, a man, a woman, a build, or characters by name, and its author can lock
  that. On a pack that isn't locked you can set your own rule, for you alone, and go back to the author's. On a pack you
  say is yours, your rules go into the pack.
- The list of people says why someone may not take a part, and an open part says why it is open.
- Keep a cast by name and put everyone back with a click another day. If someone isn't near, their part waits for them,
  and for nobody else of the same name.
- Two people near with the same name are told apart: the second has a number behind it, in the list and in a part's box.
- Everybody near can be chosen at once, wherever they stand and whether or not you have looked at them: F.A.P.S knows the
  game's own people by who they are, those of later updates too. Only a character another mod makes up has to have been in
  view once, and F.A.P.S looks at those in passing, before you ever open the list.
- Everyone of whatever build can be cast: dwarves (Grimtok too), and a witch or a companion you've made smaller with
  another mod's sliders, by you and by other mods.
- Someone who leaves in the middle of a scene leaves their part open. It no longer goes to whoever the game puts in their
  place, for whom nobody asked.
- People no longer drop out of the list for a moment while they walk about, and a name keeps its place while the list is
  open, so the one you're about to click is the one you get.
- Somebody who hasn't moved since the game loaded them is in the list too. A shopkeeper standing in her hut as you
  arrived by fast travel used to be missing from it until she took a step.
- **Fill in** gives every part nobody has yet to the nearest person who may take it, up to 75 m away. By itself F.A.P.S
  still only takes people within 12 m, so nobody across the square is roped in without your say.
- A partner who is busy sitting on a cart or asleep at a table no longer keeps everyone waiting while the game gets them
  up (seven seconds, for one of them). The scene starts after about a second, with them in it.
- In a group dance everyone starts on one spot and dances metres away from it, and the game draws people by where it
  thinks they stand, so dancers could vanish when that spot was out of the picture. Everyone but the first now stands in
  the middle of where their part takes them. What you see of the dance is the same, only with all of the dancers in it.
  Someone whose part starts later still waits where it starts, and nobody slides into place as the scene begins.
- Somebody who leaves while the list is open reads "gone" for a few seconds before they go from it, rather than
  vanishing from under your pointer. If the game brings them back meanwhile, they get their old place.
- Townspeople who wander off in the middle of a scene are held again, and brought back to their mark if they got away.
- Somebody the game can't bring to the scene at all (a guard on his post across town, say) no longer holds everyone up for
  twelve seconds. After five the scene starts without waiting.
- A name too long for its box is shown whole when you point at it.
- Mounts, machines, ships and other things that aren't people no longer turn up in the list. A riding bear is a bear.
- Harpies can be cast like anyone else, and a part can be kept for one (**a harpy's build**). So it is for any race a
  later update brings with a body of its own: it turns up in the list of builds by itself.
- A library of a thousand packs no longer slows the window down: only the rows in sight are drawn.
- With no filter, rule or tag of your own, the list and your folders are exactly as they were, and so is who is cast among
  people you have had in view.
- A pack you import is shown even where your filters would hide it: they are cleared then, as the search already was.
- Enter now accepts the name of a new folder; it needed the button before.
- If `Library.json` or `Folders.json` is found damaged, F.A.P.S's windows say so, and where the old file went, until you
  press **Got it**. Before, a damaged `Folders.json` just looked like no folders at all.
- A part with a long name no longer runs on behind the drop-down beside it. Rest the pointer on it for all of it.

### The Play window, tidier and handier
- **Stage**: a list of the scene's stages to go straight to, and **Back** for the one before.
- **Moves on**: stages that wait for their button can move on by themselves, after so many times round or so many
  seconds, in any pack you play. Even one with a single stage.
- **Speed**: from a tenth to twice as fast, with sounds keeping their pitch. **-1** and **+1** pause and go a frame at a
  time. Back to normal every time you start the game, so nobody dances in slow motion for a week.
- **Hide the game's HUD while you film** is in the Play window as well as in Settings, one tick in two places. In Settings
  you now choose what it hides: the game's HUD, the line of camera keys (which had a switch of its own), the Next button,
  F.A.P.S's notes. Tick all four, close the windows, and there is nothing left on the screen but the scene. The keys still
  work. It can have a key: **HUD**.
- A line beginning **Right now:** says what is hidden, muted or changed, for when you wonder why everyone is naked.
- The mouse wheel sets how fast the free camera flies, from a quarter to four times as fast. Over one of F.A.P.S's windows
  the wheel scrolls as ever. **Free camera speed** and **Mouse sensitivity** are in Settings too.
- On a new install, F.A.P.S says hello the first time it opens and names its keys, as they are set now. **What's new**
  and **Wiki / guides** are at the bottom of its first window: the first unfolds a list right there, sorted into what is
  new, changed and fixed, and puts it away again; the second opens the wiki in your own browser. F.A.P.S itself never
  goes online.
- At a large interface size on a small screen, F.A.P.S's windows no longer open past its edge.
- When a window has more in it than fits, its rows scroll inside its frame, with a bar beside them, and its title stays
  where it is. They used to run on over the frame's lower edge.

### Loop smoothly
- A new tick in the Play window, **Loop smoothly**: the pack goes round and round until you stop it, and its end runs
  straight on into its start. No pause, no dip back to the game's own pose. Holds, expressions and carried objects that
  reach over the join stay on, and held bodies aren't dropped and picked up again.
- It works for packs of one clip, packs with stages, duets and MMD dances with their cameras. It is kept for each pack
  with your own files, never in the pack; **Loop packs smoothly** in Settings is for all of them.
- Someone who walks off starts each round back where they began, like a cut in a film. Nobody slides home across the
  floor.
- Off as made, and packs end as they always have. So do packs that other mods play.

### Exact alignment
- A new tick in the Play window, **Exact alignment**: everyone stands and moves exactly as the animation has them. Holds
  let go, hands don't reach, nobody is moved closer, and arms and legs aren't kept out of the body. For when the
  animator got it right and F.A.P.S is being too helpful. Off as made; your other settings stay as they are, and count
  again when it goes off.
- It turns on and off in the middle of a scene without a jolt, and can have a key: **Exact**, under **Controls** in the
  first window, which has none until you give it one.

### Everyone's gear, hidden in one go
- A new button in the Play window, **Hide everyone's gear**: outfits, underwear, weapons and whatever else the cast wear
  or carry leave the picture at once. Never their bodies. Pressed again, or when the scene ends in whatever way, it all
  comes back. For one character, their **Outfit** window has **Hide everything** and **Show everything**. It can have a
  key: **Gear**, under **Controls** in the first window, which has none until you give it one.
- What a scene hid goes back to what the game last wanted, not to how it was when the scene began. A sword sheathed or a
  lantern put away meanwhile isn't drawn again by the scene ending, and what was hidden before stays hidden.
- F.A.P.S forgets what it hid on someone once they have left the world, so a newcomer never gets "their" clothes back.
- For pack makers: a new action, **Hide everything worn** (`outfit.all`). F.A.P.S 1.0.5 skips it.

### Faces, as strong as you like
- **Faces** in the Play window and in Settings. **As the scene says** is how it has always been. **Softer** plays the
  scene's expressions less strongly. **Gentle** does too, and gives a mild face to whoever the scene gives none. A slider
  sets how strong. Singing, shut eyes and blinks stay as they are, or eyes would hang half closed.

### The Studio's timeline
- Dragging on the timeline has been rebuilt, and every lane now does it the same way: blocks, their ends, the stages'
  joins and the playhead. What you drag stays under the pointer, zoomed or scrolled in the middle of it or not, and
  holding it at the edge of the lanes moves the view along. Every number is still there to drag or type.
- Narrow blocks can be trimmed as well as moved, even with others right up against them.
- A panel beside the pointer tells you what you're doing while you do it: where the block starts and ends, how long it
  is, how far it has gone and what it has met. No more letting go to find out.
- **Alt** is fine now, not just "no snapping": a tenth of the speed, in thousandths of a second. It's the same in the
  numbers, where **Shift** is still ten times faster. Alt for slower and Shift for faster is how the free camera
  has gone all along, so there's only one rule to remember.
- Changed your mind halfway? **Right-click** before letting go and it's back where it was.
- Blocks catch on the edges of every other block on every lane, the stages' ends, the playhead and the start, and a gold
  line shows on what. **Snap** in the toolbar turns it off. An MMD dance's hundreds of expressions only join in once
  you've zoomed in on them, or nothing would ever go anywhere else.
- The playhead has a number of its own, beside Play: drag it, or type exactly where you want to be.
- Times show in seconds or in frames (24, 30 or 60 a second), everywhere at once. In frames, drags land on whole ones.
  Packs keep seconds either way.
- **Beats**: tap along to the song, or type its tempo, and blocks catch on the beat. It's kept on your computer rather
  than in the pack.
- Redo survives a click. Selecting a block, or clicking into a number, used to count as a change and throw away
  everything you could redo. Now only a change is a change: a drag is one step of Undo, and one put back is none.
- Pushing a stage's join (or its **Ends**) over the stages after it and coming back no longer leaves them squashed.
  Neither does taking any number past its limit and back leave it somewhere else.
- Blocks that overlap get a row each, so nothing hides under anything any more. Actions can be dragged by any part of
  them, a sound can be dragged as short as its number goes (0.02 s), and a click that wobbles a pixel or two moves
  nothing.
- The pack isn't saved in the middle of a drag any more, and a pack you only open, click around in and put back is left
  alone, to the byte.
- An import that finishes and opens its new pack no longer takes what you were doing along with it. A name or a
  description you were typing, a block you were dragging, **Who may take part**, **Saved casts**: all of it stays with the
  pack it was for. So does **Remove**, which asked about one pack and then took away the other.
- What you delete while a pack is exported, or while a sound goes into it, stays deleted. And an export that is done just
  says where the file is: it doesn't bring you back to that pack, or stop the scene you've moved on to.
- A pack whose file can't be written (read-only, or open somewhere else) says so in a line of its own, by name. Your
  changes hold, also while you're at another pack, and are saved as soon as the file lets them.
- What you change in a pack while a newer version of it is still being installed no longer ends up mixed into the new
  one.
- **Undo** works while you're still typing, and **Duplicate** copies what you've just typed.
- Missing a block no longer drags the whole Studio about, and in a small window a block you press stays in sight when
  its controls need more room.
- Click a block and it grows handles: round knobs along its top for how it blends in and out, a gold diamond for its loop
  blend, and at its lower right one for which part of its file plays (the block stays put) and one for how fast (the
  same part, slower or faster). They stay out of the way until a block is selected, and the numbers are all still there.
- Drag a clip or an expression up or down and it goes to another character, at the same time.
- Getting around: the wheel zooms where the pointer is, dragging the empty lanes moves the view, **Fit** shows everything,
  one stage or the selection, and a strip over the ruler has the whole scene on it, with a box to drag about. **Follow**
  keeps the playhead in view while it plays, and goes back to the start with it when you stop. A short pack opens as wide
  as the timeline, not squeezed into a corner of it.
- Scrubbing is smoother: the scene is only moved when the time really changes, and a scene that was playing carries on
  when you let go. You can hear where you are as well: a moment of the pack's sounds plays as you go, or untick **Scrub
  sound** for peace and quiet. The arrow keys work too: Left and Right for a tenth of a second or a frame (**Shift** for
  ten, **Alt** for a tenth), Up and Down for where the next thing begins or ends.
- The timeline now draws what it used to keep to itself: what a blend covers, where a loop goes back to, what a looping
  stage cuts off, where a file has run out and holds, where the scene ends, and the tiny gap between two clips that made
  someone twitch. Rest the pointer on any of it and it tells you, in words.
- Several blocks at once: **Shift** and click, or **Shift** and drag a box over the empty lanes. They move, change
  character and get deleted together, and it's one step of Undo however many there are.
- Hold **Shift** while you drag a block and all that follows goes along, stages included. So a scene can be made longer in
  the middle without moving everything after it by hand, one block at a time, while questioning your life choices.
- A stage's join takes along the blocks that touch it: the animation that filled the stage still fills it. It stops
  before it squashes any of them flat, and tells you which one is in the way. The **Ends** number still moves the join
  alone.
- **Copy**, **Paste**, **Duplicate** and **Split**, as buttons and as Ctrl+C, V, J and K, for one block or a hundred,
  and Ctrl+X to cut. If you've made one of those letters, or Z or Y, a key of F.A.P.S's own, it does only what you gave
  it. Pasting works in another pack too, and brings the animations, sounds and cameras along with it. If a split costs
  you a **Loop blend** it says so, rather than leaving you to find out on the second lap.
- With blocks selected, the Left and Right arrows nudge them: a hundredth of a second or a frame, **Shift** for ten,
  **Alt** for a tenth. Click the ruler and they're the playhead's again.

### For pack makers: tags, and who may play a part
- A pack's tags are edited right in its controls, with suggestions as you type, and each idea only once however people
  spell it. The ones F.A.P.S works out by itself are shown beside them, so there's no need to type "Two people" again.
  In somebody else's pack the tags you add stay with you, and their pack isn't touched.
- A character has **Who may play it**: anyone, the player only, never the player, or characters you name; men, women, or
  a certain build. In your own packs it goes with the pack, and you can lock it for whoever downloads it. In somebody
  else's it stays with you, and their pack isn't touched.
- **This pack is mine** tells F.A.P.S that a pack is your own work. It asks first, and tells you if other packs signed
  with that name come along with it. **This pack is not mine** takes that back. Packs made with **New** are yours from the
  start.

### Skyrim scenes bring their sounds
- Importing a SexLab, SexLab P+ or OStim scene now brings the sounds its framework plays in Skyrim, timed to the
  animation. SexLab scenes get SexLab's squishing, sucking and moans; OStim scenes get OStim's own sounds for their
  actions (SexLab's stand in when OStim's files aren't around); Ballroom Dancing gets its songs.
- The effects start on the animation's beats, the moments the bodies meet, worked out from the motion. Each character
  gets a voice of its own (with OStim's own sounds, its standard one for women or men) and moans at SexLab's pace: quiet
  where the scene says so, muffled with a busy mouth (or silent, where the voice has no such moans, as SexLab's older ones
  don't), milder early on and hotter near the end, and the climax stage starts with the climax. The same scene gets the
  same sounds at every import. The import's note says whose they are and where they came from, and each pack's **About**
  who got which voice.
- F.A.P.S looks in the pack's own folder, the folders around it (so a `SexLab Framework` folder kept beside your packs
  is found), Skyrim's `Data` folder and Mod Organizer 2's mods. Sounds packed in `.bsa` archives are read, and Skyrim's
  `.xwm` and `.fuz` audio is made into WAVs as it goes into the pack. Nothing from SexLab or OStim ships with F.A.P.S.
- OSoundtracks songs (`OSoundtracks_*.ini` with `Sound\OSoundtracks`) play once from the start of their dance and carry
  on over its loops and its speeds, ending with the scene, rather than being cut at the clip and started again every lap.
  A song the ini sets to `loop` repeats for as long as the scene plays. A song kept beside a clip does the same over
  stages that play that clip one after another.
- A character still moaning as the stage changes finishes that moan, and takes a breath, before starting the next. A
  looping stage's moans that would come sooner sit out until their turn comes round again, so its pace after that is
  the same as ever; one that would have to sit out more than 64 laps is left out. Orgasms don't wait, as in SexLab: a
  character's climax can start while its moan from the stage before is still finishing.
- A stage that plays once (a P+ stage with a fixed length, an OStim transition) gets every sound of its one time
  through, a beat or a moan right at its end included.
- OStim's thrusts (and its other sounds that play on each peak) come on every thrust, as OStim plays them, not every
  second or third. A hand on the character's own body gets its sound on the strokes too, and a footjob on the strokes
  of the feet.
- The same sound in many packs takes its room on the disk once: a scene's sounds that another pack already holds go in as
  links to that file (on NTFS drives). Each pack still holds every file it plays, so packs can be removed, moved or
  shared one by one. A whole SexLab pack's scenes take about the room of SexLab's sounds, not hundreds of copies.
- A clip's `SoundPlay` markers find their sound through Skyrim's plugins (the sound records) when no file with that name
  sits beside the clip.
- **+ Sound** in the Studio, the import picker and a clip's `.faps.json` take Skyrim's `.xwm` and `.fuz` too.
- Installing a `.fapspack` over a pack changes only that pack's sounds, never those of packs sharing the same files.
- A plugin or archive too big to make sense (a damaged or deliberately bloated one) is passed over instead of filling
  the game's memory.
- A sound can now play on only some laps of a looping stage (**Every** and **Lap** in the Studio), so a stage's sounds
  can follow a pattern longer than one lap. It can also sit out its stage's first laps (**From lap**), with its pattern
  still counted from the stage's first lap. Packs that use these are saved as format 2, which 1.0.5 won't open.
- OStim scenes that spell `modpack` in lower case (Ballroom Dancing, Open Animations) now show their pack's name.
- Packs you export carry the sounds they took in. Those are SexLab's and OStim's authors' work as much as the scene is
  the animator's, so the usual rule applies: ask first.

### Sounds over loops and stages (every pack)
- Paused and played again, a sound that plays through loops picks up exactly where it was, not where the loop's clock
  has got to.
- When a scene ends, a song's tail that plays through every lap still plays to its end. Anything else still playing
  through the loops (a sound set to **Loop**, or one on a pattern of laps) fades out over a second with the scene.
- The last **Next stage** works at the first press. Now and then it took a second, the stage looping once more.
- Changing a pack while it plays keeps the stage's lap count and a **Next stage** already pressed, so a stage's
  first-lap sounds don't play again.
- Changing a sound's volume, or moving another block, while a scene plays in the Studio no longer stops the song.
- Scrubbing, or starting a scene partway, into a later stage now plays a song laid over several stages from its place
  there. One on a pattern of laps, as imported songs are, doesn't start again on a later stage or lap once it has
  played to its end.
- Sounds decoded for a scene are let go once another takes its place, so memory no longer grows over a long session.
  An MP3 decoded at import only to learn its length is let go straight away, and a Skyrim sound whose file says how
  long it is isn't decoded at import at all.

### Animations exported from Blender
- An animation taken through Blender and exported as FBX could come in with every pose reversed front to back, knees
  and elbows bending the wrong way, or with the whole character turned. Only sometimes, which was the maddening part:
  an FBX of the armature alone carries no rest pose, so it rests in whatever frame was showing when you pressed Export,
  and a kneeling or lying frame (toes behind the hips) had F.A.P.S read the file as mirrored. F.A.P.S now looks through
  the file's own takes for a frame that is a rest pose (standing straight on flat feet, the same on both sides) and
  takes that, and such a file's toes only say which way a character faces when it stands on its feet. The same scene
  exported from its rest frame or with its mesh reads exactly as it did.
- A skeleton that rests upright on bent legs, as some creatures do, keeps that pose: only a rest that is plainly a frame
  of the animation (lopsided, leaning, kneeling or sitting) is looked past. An animal's rest pose leans like one, back
  level, so an animal still wants its mesh, or GLB. Without them most are told by their build (a long neck, long shins)
  and left in the pose the file holds, as before; one built much like a person is stood up like one.
- Two characters in one file, each animated by a take of its own, each get their own rest pose.
- An animation with no such frame no longer needs a rest pose at all: a kneeling loop, a scene that lies down from
  start to end, a single pose, or a dance exported while its first frame was showing (which stands, but is no rest
  pose, and used to turn the whole dance by however far the dancer was turned). A skeleton's shape never changes while
  it moves, so F.A.P.S works the rest pose out from that: arms, legs and hands come in as you posed them, whichever
  frame was showing. A lean, a bow or lying down is kept, and so is a scene that begins with its back turned: the
  character is taken to face the front of its armature (-Y in Blender). What a shape doesn't hold is the curve its
  maker gave the back, so the back, neck and head can sit some degrees off (up to 8 on a Mixamo skeleton), the
  shoulders 10 to 15 and the feet as much where it never stands: export GLB, or select the mesh, to have those exact too.
- A skeleton mirrored against its bone names with no toe bones to show it is told by how its knees fold, when its rest
  pose is worked out this way.
- The import now says when a file had to be read around: no rest pose, a skeleton mirrored against its bone names, a
  scene left Z-up (it is stood up), an animation that never leaves its rest pose, or one that only keys bones outside
  the body. A file that imports cleanly says nothing.
- glTF files whose nodes rest in a pose and have no skin (as game engines write them) get the same care.
- A pole target or helper bone named `knee`, `elbow`, `ankle` or `wrist` no longer takes the calf's, forearm's, foot's
  or hand's place when it comes first in the file: the joint that leads on to the limb's next one has it. This also
  mends animations made on the game's own skeleton and exported as GLB, where the `Bip01 L Ankle` helper stood in for
  the foot.
- A GLB or glTF left Z-up (Blender's **+Y Up** unticked) is stood up, rather than playing flat on the floor with its
  limbs scrambled.
- The guide has a new part, **Exporting from Blender**, with the settings that were measured to work (140 exports of
  one character, read back pose by pose). Short version: GLB, and if it must be FBX, select the mesh too.

### Clips that overlap
- Where one clip took over from another and they overlapped for less than the second one's **Blend in**, the first came
  back for a moment. A clip lying wholly inside another could make the body snap back as it ended, too. Both now blend
  as the Studio draws them.
- Two clips over each other by a hair, 20 thousandths of a second or less, meet: the next takes over by its own **Blend
  in**. Nobody means a crossfade that short, and it looked like the cut it was.

### Women stand straight
- With **Feet meet the floor** on, a standing woman's knees were bent by some 15 degrees and her heels stood 2 cm off the
  floor: her skeleton's toes rest a tenth of a millimetre under it, and F.A.P.S took that for no toes at all. Her legs are
  as straight as the animation's now. Nothing changes for men.

### Outfits after a crash, and Hex Appeal
- What a pack hides in its very last moment comes back as the scene ends, like the rest. It used to stay off until the
  scene was stopped.
- A scene that goes round (looping smoothly, or by its own stages) notes what it changed on someone's outfit once, not
  every round. After a crash mid-scene, a Hex Appeal witch could be given the scene's outfit back instead of her own.
- A Hex Appeal witch could stay undressed after a crash mid-scene, in every session from then on: F.A.P.S asked Hex Appeal
  to dress her before Hex Appeal was ready, and took that for done. It now asks until Hex Appeal has done it. If one of
  yours is still undressed from an earlier crash, show her outfit once in Hex Appeal's Wardrobe. The same goes for a
  scene that had changed her outfit.
- Hex Appeal needs up to a minute after the game has loaded before it can say how its witches are dressed. A scene
  started before that leaves their outfits and options alone now, as there would be nothing to put them back to: an
  option could end up at its default. **Hide everyone's gear** asks again until Hex Appeal is ready.

### Keys set in game
- F.A.P.S's keys are set in game now. The small **Controls** button in the first window shows them and puts them
  away. Click a key, then press the one you want. Esc keeps the old one, right-click puts back F.A.P.S's
  own, and **Default keys** puts them all back. Give an action a key another one has and the two swap, and the window
  says so. The Scene key works on numpad Enter too now.
- The keys are out of the way until you want them, except when the emergency key (below) opens F.A.P.S. Once you have
  shown or hidden them yourself, that is how they stay, whichever key you open F.A.P.S with.
- Keys are kept in `bin64\FAPS\Settings.ini`, which updates leave alone, so an update no longer resets them. A key
  changed by hand in `FAPS.ini` (DMM's Config) is copied there the next time the game starts, unless `Settings.ini`
  already has a key for that action (it's where keys set in game go), and `FAPS.log` says which it took and which it
  didn't. Keys changed in `FAPS.ini` before this update are reset by the update itself, so set them once more in
  F.A.P.S. Without a numpad, F11 gets you there (next point).
- Some keys 1.0.5 took, written into the file by hand, can't be F.A.P.S's any more, because its windows, its camera or
  Windows itself have a use for them: Space, Tab, Enter, Backspace, Esc, the arrows, Delete, W, A, S and D, Alt, Shift,
  Ctrl, Caps Lock, Num Lock, Print Screen, Pause, the Windows keys and the mouse buttons. If you had one of those in
  `Settings.ini`, its action is back on F.A.P.S's own key, and the first window tells you once which, and why.
- No numpad, so no numpad Enter, so no way into the window where the keys are set: that was the catch. So **F11** opens
  F.A.P.S as well, on an install where no key has been set yet, and shows you the keys straight away, with a
  note on what to do. Once you're in the world, a line at the top of the screen says so for a few seconds, every start
  until it's no longer needed.
- F11 is an emergency key, not one more key. The moment you give Menu a key, or open F.A.P.S with Menu's
  own key, it retires: `Settings.ini` remembers, no update brings it back, and F.A.P.S stops reading F11 altogether,
  so a mod with its own menu on F11 has the key to itself. Until then F11 opens both. If one of these keys was already
  set in `Settings.ini`, F11 never comes on at all.
- It goes by Menu's key alone, so setting some other key first doesn't lock you out: F11 stays, since Menu may still
  be on a key you don't have. Put Menu back on a key you didn't press for it (**Default keys**, a right-click, a swap)
  and F11 comes back, and the window says so. Give F11 itself to another action before Menu has a key and it warns
  you. Under the keys, it says how the emergency key stands ("Emergency key: F11, on" or "retired"), with
  **Turn on again** just in case, and `FAPS.log` says the same at every start (a line starting `Keys:`).
- `Emergency` under `[Keys]` in `FAPS.ini` puts it on another key (a key code; 122 is F11), and empty
  or `0` means no emergency key at all.

### F.A.P.S in German, French and Chinese
- F.A.P.S's windows now come in German, French and Simplified Chinese as well as English, and follow the language of the
  game's text by themselves (else Steam's for the game, else Windows'). The button with the flag in the first window,
  beside **Controls**, or **Language** at the top of Settings, changes it at once, no restart needed. The button opens a
  list of them right there, and it closes as soon as you pick one.
- The three were made by machine and read through, not by a native speaker, so the odd line will sound odd. You can
  correct any of them, or add a language of your own, with a file in `bin64\FAPS\Languages`: **Settings > Advanced >
  Translating F.A.P.S** writes one to start from. Updates leave your file alone, and one wrong line in it costs only
  that line.
- `FAPS.log` stays in English, so whoever helps you can read it.

## 1.0.5 - The game moved the furniture (2026-12-10)

### Crimson Desert's 2026-12-10 update (game build 6b196c20)
- Tested in game on the update (Steam) beside Hex Appeal 1.2.1, Instant Surgery Remake 1.0.3 and Two Reasons Remake:
  names, the free camera with the HUD out of the shot, a scene on Damiane with her sword carried, and one on an NPC.
- The update left F.A.P.S standing down ("This game build (6b196c20) is not supported", nothing in the game changed): it
  dropped the class names F.A.P.S found the actor manager, the actor list, the player, everyone else, the character
  control, the scene owner and the camera manager by, and moved the code the character table was found through. F.A.P.S
  now learns each of these from the live game the first time it shows, checking every back-pointer on the way, and says
  so in `FAPS.log` ("Learned the player's class from the live game ..."). The character table is found in the game's
  data by what it holds; the camera manager is the one whose scene node sits where the camera is. A build that still
  has the names is read as before.
- Scenes played but nobody moved: the update moved where a model keeps its palette index and its draw stream, and made
  one of the game's mesh records bigger, so every model read as having no parts. F.A.P.S now reads those four values
  out of the game's own upload code, so a later update that moves them again is followed by itself.
- Carried objects' item update was compiled anew by the update and is found again (it is only routed for the developer
  tools; carried objects themselves never needed it).
- The Hold Hands example (a community example, not maintained) doesn't find its wheel prompt on this game build. F.A.P.S's
  side of it, SDK 4, is unchanged.

## 1.0.4 - Folders, hand in hand, and who changed your packs (2026-12-09)

### Other mods touching F.A.P.S
- When another mod changes F.A.P.S, `FAPS.log` now says so, says who, and says what. If a mod rewrites one of your
  packs or `Settings.ini`, the log names the mod and lists what it changed, field by field, for example: "SomeMod.asi
  wrote Packs\Duet\pack.json at 21:04:12: 1 sound's Loop turned on, 1 clip 10 s -> 120 s (Dance) and ending start ->
  loop". A change made by a program outside the game, or between sessions while the game was closed, is caught too
  (at start and on every library scan) and told the same way, just without a name to point at. F.A.P.S's own saves
  never show up. So if a pack suddenly loops forever, you'll know whether it was me.
- That includes a mod that doesn't touch the files itself but asks F.A.P.S to do it through the SDK. If a mod has
  F.A.P.S save a pack or change a setting for it, the log says that mod did it, through which call, and what changed:
  "SomeMod.asi had F.A.P.S save Packs\Duet\pack.json through the SDK (set_pack_json) at 21:04:12: ...". Only the
  saves you make in F.A.P.S yourself go unremarked.
- The same goes for F.A.P.S itself. If another mod patches F.A.P.S's own code, the log says where and where the patch now
  jumps to (that mod, plus the offset). If another mod hooks a call F.A.P.S hooks too (DXGI's swapchain calls, the
  camera, the HUD, the pose steps, the keyboard and mouse), you get one plain line saying so, whether its hook sits on
  the call itself or lands on F.A.P.S's own hook. Both still run, and that's perfectly normal for mods sharing a call
  (a body physics mod and F.A.P.S both watching the swapchain, say), so it isn't counted as F.A.P.S being patched. Mods
  using the SDK are named once each, with the version they asked for.
- All of it comes together in a short "Other mods touching F.A.P.S" summary in the log, at start and again after the
  first minute, and the same list is in **Settings > Advanced > Other mods touching F.A.P.S**. Release builds keep these
  lines, since they're the first thing to look at when something odd turns up.
- A pack another mod adds to your library is named too. The first time F.A.P.S sees your library it reads it in the
  background, so a big library doesn't slow the game's start.
- To name a mod, F.A.P.S watches which mod in the game writes into its own folder, and nothing else. If you'd rather it
  didn't, turn off **Watch other mods' file writes** in that same list (or set `WatchOtherMods=0`). Changes are still
  told then, just without a name.

### Animation settings for each kind
- New in **Settings > Advanced > Animation**: three groups of settings, one for game and imported clips (FBX, GLB, glTF,
  Studio packs), one for Skyrim (HKX, SexLab, SexLab P+, OStim) and one for MMD. They're saved as `[Anim]`, `[Skyrim]` and
  `[Mmd]`. Left as they are, every pack plays exactly as it did before, and your packs themselves never change. These
  settings are yours.
- Every group has speed (sounds keep their pitch), blend in and out for clips left at the usual 0.25 s, travel (how far
  the hips carry the body across the floor; 0 walks on the spot), floor fit, contacts and clearance, how firmly and
  from how far hands reach partners, and face strength.
- Skyrim also has Next stage by itself after so many times round or so many seconds (0 waits for Next stage, as SexLab
  does), SexLab's actor offsets on or off with their scale, spacing between actors animated together, and a height to
  raise or lower the whole scene.
- MMD also has leg IK, arm twist correction, and how far the centre and groove bones move the body (all three for VMDs
  imported from then on), plus lip sync strength, blinks on or off, and the camera's field of view, its distance, and
  how near any head it may come.
- Every control has a tooltip, right-click puts a slider back, and each group has a **Reset this group** button. Changes
  reach a scene that's already playing when you let go of the slider.

### Library
- The Play window lists your packs by kind in tabs now, under the search bar: All, then FBX, MMD, SexLab and the rest,
  whichever you have. No more scrolling past every MMD dance to get to your SexLab scenes.
- And you can make folders of your own, folders inside folders too, to sort packs however you like. Drag a pack onto a
  folder or right-click it and Move to folder; right-click a folder to rename it, delete it or make one inside it. They
  fold away like the old lists did. Search looks through the tab you have open (All for everything). Your folders are
  kept in `bin64\FAPS\Folders.json`, never in the packs, so nothing you share changes. The Studio's pack list shows
  them too.

### For mods: SDK 4
- New calls at the end of the SDK table, for a mod that wants F.A.P.S's bodies and holds while the player simply plays:
  a scene that leaves the player their keys, mouse, camera and HUD, and draws its characters wherever the game has
  them (`play_pack_ex` with `FAPS_PLAY_PLAYER_FREE` and `FAPS_PLAY_WALK_ALONG`); the scene's speed (`set_rate`); a hold
  whose holder is outside the scene, so the player can take someone's hand while walking on their own, their arm
  reaching back if you like (`hold_character`, `FAPS_HOLD_REACH`); whether F.A.P.S would cast someone at all, the same
  child checks it always runs (`castable`); where a character stands (`character_place`); a short step for an NPC
  walking along (`step_character`); and a listener called once a frame (`add_frame_listener`). It's what my Hold Hands
  example needs. Mods built for SDK 1 to 3 get the same table and see none of it. The SDK download has a fifth example,
  `walk_along.c`: take someone's hand and walk off together in about seventy lines.
- Holds and faces a mod adds while a scene plays now keep real seconds: a stage going round no longer cuts them off
  where it starts over, and a change of speed doesn't stretch their blends.

### Cameras
- While the free camera has the view, the game's own HUD (minimap, quest trackers, prompts, markers) steps out of the
  shot, the way it does at the barber, so the minimap stops photobombing your dances. It's back from the next frame
  when the scene stops or the camera goes back to the game. **Settings > Hide the game's HUD while you film** keeps the
  HUD if you'd rather, and **Game HUD** under it says whether hiding works on your game version. Another mod that hides
  the HUD too goes on doing so alongside: whichever of them hides it, it's hidden.
- **Settings > Show the camera keys at the top** turns off the line at the top of the screen that says who has the
  camera and which keys fly it, for a shot with nothing of F.A.P.S's in it.
- For mods using the SDK: both switches are in the settings list as `Settings.HideGameHud` and
  `Settings.ShowCameraHint`, read and set like the window's others.

### Fixes
- **Interface size** in Settings sprang back to where it was when you let go of the slider with the mouse, which rather
  defeated the point of having one. It stays where you put it now.
- An outfit hidden for more than a few seconds could come back with a piece missing: Damiane got her dress back, but not
  the sleeves. Everything that was hidden is shown again now, however long it was away.
- "Hide weapons" in the Outfit panel hid them for about a second, then the shield was back on Kliff's arm like nothing
  happened. The game puts weapons back by itself, and the panel only hid them once. Anything you hide in the Outfit panel
  now stays hidden until you show it there again, the way a scene's changes always have. There's a **Show weapons**
  button now too.
- The game starts a crash reporter alongside itself, and the ASI loader quietly loads every mod into that too, F.A.P.S
  included. F.A.P.S never did anything there itself, but its SDK still answered, so another mod asking it to make a pack
  from inside the crash reporter got one made in the wrong place. Now F.A.P.S does nothing at all outside the game, and
  its SDK answers nobody there. If you've got a `Packs` or `Removed` folder sitting straight in `bin64` (not in
  `bin64\FAPS`), that's where they came from; they're not used and can go.
- Some 6,300 of the game's own animations wouldn't go into a pack: "Unsupported game clip" or "format not supported".
  Among them the plain adult walks and idles, which made "just walk normally" oddly hard to ask for. Two things
  were wrong. A lot of the game's clips leave out a bit of the header F.A.P.S expected, so it read their bones
  from the wrong place. And the NPC clips move a few twist bones the player's skeleton doesn't have, so F.A.P.S gave up on
  the lot. Both read now; the extra bones are skipped. Clips that still can't play (a bow's string, about 1,600 with a
  layout of their own) say why in the Studio.
- A mod adding a file or game clip through the SDK that F.A.P.S refuses now gets the reason in `FAPS.log`, once per clip:
  `[sdk] HoldHands.asi's add_game_clip(...) was refused: ...`. Before, the call just returned 0 and nobody knew why.
- With Hex Appeal 1.1.8 (and the game's Streamline layer) loaded, the F.A.P.S window could never open: Num Enter did nothing
  and nothing was drawn. Hex Appeal puts its own wrapper round the game's swapchain, and F.A.P.S, seeing Hex Appeal
  loaded, left the swapchain alone and drew through a hook on Hex Appeal's wrapper that no frame ever passed. The
  key that opens the window is listened for there too. F.A.P.S now wraps the swapchain with Hex Appeal loaded as it
  does without it, outside Hex Appeal's wrapper, so each frame reaches F.A.P.S and then Hex Appeal. Behind that it also
  hooks DXGI's own Present under any other mod's wrapper, drawing once a frame whichever way the frame goes out.
  `FAPS.log` says which way the first frame came, and says every 10 seconds if none has come yet. Checked with AMD
  FSR frame generation on; I couldn't try DLSS frame generation on my AMD card. The log no longer claims DLSS just
  because the game loads Streamline: it names the frame generation when it can tell, and lists the libraries when
  it can't.
- A pack made in the Studio and installed from its own export came back as two: a second pack of the same name, with
  the same id, beside the first. The Studio put every pack it made in a folder named "Pack", "Pack 2"...
  whatever the pack was called, so installing its export, which looks for the pack under its own name, added a second
  copy of it beside it; and installing over the pack open in the Studio took the installed clips and sounds into the
  Studio's own copy instead of replacing it. Now a new pack's folder is named after it, installing a
  pack replaces the pack with the same id wherever it is in the library (packs made by an earlier Studio included), and
  a pack installed over the one being edited is read again as it was exported.
- Installing a new version of a pack, saving one or removing one no longer fails because another program (a virus
  scanner, say) has one of its files open for a moment. F.A.P.S waits for it, three seconds at most. Before, an update
  could stop half way, with the old pack left beside some of the new files.
- If your library already holds two copies of a pack you made, remove the one that is wrong (or both) and install its
  `.fapspack` again: from now on it stays one pack.
- In duets, dancers' arms grabbed at each other as the dancers came close, and the dancers were dragged together.
  **Hands reach partners** took every hand that came within about 14 cm of a partner in the animation as touching them,
  so a hand that only came near a partner, or swung past their hand or hip, reached for them, and an arm that came up
  short pulled its dancer in. Now a hand reaches only where it touches its partner in the animation, and for longer
  than an instant. Two dancers placed through each other (two dances imported one at a time and set too close) don't
  reach for each other at all. Hands held in the animation still meet, whatever the arms.
- A duet made of two dances (an MMD duet's E1 and E2) keeps its spacing when you import both files at once and choose
  **Together, in sync**: each dancer stands where the file puts them. Imported one at a time, each dance starts on its
  character's own spot, and the two are only as far apart as you place them.
- When the game rebuilt a posed character's skeleton in the same place in memory mid-scene (a body part reloaded or
  streamed in again), F.A.P.S could go on posing them by the skeleton it had learnt before. It wrote the pose into the
  wrong joints, which garbles the body. With fewer joints in the new skeleton, it also wrote past the end of them, into
  memory that belongs to the game, which can crash it some time later. F.A.P.S now checks, before every write, that a
  character's skeleton is still the one it learnt. It learns a rebuilt skeleton again from the next frame the game
  draws, and it leaves alone any character the game isn't drawing at that moment.
- A scene played again after you travelled sent its cast back to where it was first played. Its place in the world
  stayed where you started it, so anyone who took a part at the new place was moved to the old one, hundreds of metres
  away and outside what the game had loaded, again and again for 12 seconds. NPCs moved that far can come apart (their
  body in one place, the rest of them in another). A scene whose first character is now more than 40 m from where it
  was laid out is laid out again where they stand. And nobody is ever moved more than 80 m to their place.
- NPCs are moved to their places far less often. Every move rewrites a character's body in the game, and two crashes
  at a camp came after an NPC whose move didn't take was moved again and again: one moved 8 times in 12 seconds
  while the game wasn't even drawing them, one 16 times. Now an NPC near the scene whom the game isn't drawing (out of
  the camera's view, or gone into a tent) gets a moment to be drawn where they stand, then is moved once, and not
  again until the game draws them. The scene waits for them before it starts, so nobody pops in partway through. A
  long move is sent once more after 3 seconds instead of every 0.7 seconds, since the game carries it out in its own
  time. And someone already within half a metre of their place isn't moved at all: the pose puts them exactly there
  anyway.
- While a character wears an expression (as in every MMD dance with faces), or is held by a lock, F.A.P.S writes their
  pose into the game's list of skin matrices every frame, for their body and for every part with a skeleton of its
  own (hair, boots, clothing). It wrote each part's joints in order from where its matrices start, assuming room for
  all of them. A part with room for fewer would have had its last joints written over the next part's matrices, or
  past the end of them. F.A.P.S now writes a part only where its matrices have room for every joint, and leaves any
  other part as the game has it (and says so in `FAPS.log`).
- The game could crash during a scene, usually a dance with several people, when the camera moved away from them:
  the free camera flown about, or an MMD camera directing the view. F.A.P.S went on posing NPCs for up to a second
  after the game had stopped drawing them, into wherever their pose had been kept. Away from the camera the game moves
  that, or lets it go, and the pose landed in memory the game was using for something else. It now poses a character
  only while the game is drawing them, and only into the pose they're being drawn with.
- Bringing someone a step or two to their place also rewrites where the game draws them from. F.A.P.S now does that
  only when those records read as that character's (standing where the character does). Otherwise it moves just
  their body, as it does for longer moves.
- A stage change between very different poses (a kiss into all fours) shook the bodies through the blend, up to half
  a metre a frame. Where two poses turn a joint nearly half a turn apart, the blend chose afresh every frame which way
  round to turn it, and as the new stage moved, the choice flipped back and forth. Each blend now picks the way round
  once, where it begins, and keeps it: the same Kiss-to-Doggy change goes from 553 mm a frame of shaking to a steady
  turn. The same goes for the blend after Next stage moves on at once, and for a character turning to face the other
  way between two clips.
- For one frame at a stage change, both characters could pop up in the game's own standing pose and straight back.
  Packs keep their stage times to four decimals, so in a SexLab scene of 0.8333 s stages one stage's clip ended at
  1.6666 s and the next began at 1.6667: in that hair's breadth no clip played, and a frame that landed in it had no
  pose from the scene at all. A gap that small now holds the nearer clip's edge.
- A held limb could shake as its hold let go: a lifted ankle, handed back from the hold to the animation, vibrated by
  up to 2.5 cm a frame for a moment. While a hold comes or goes, the held body's limbs are now damped more, up to half
  as much again at the halfway point. Once a hold is fully on or off, it feels as it did.
- Played again and again without walking off, a scene crept. The bodies placed round you nudge you a little, and a
  dance can carry you along with it (Roly Poly, a metre a play), and the next play was laid out round wherever you'd
  ended up: everyone's marks wandered off, always the same way, over four metres in five plays. A scene is now laid
  out round the same spot as before while you stand within half a metre of where you stood the first time, or within
  30 cm of where the last play left you. Walk off, and it's laid out round where you stand. `FAPS.log` says which.
- Changing **Interface size** grew every window in place, so the main window covered Play and Play slid under
  Settings. A window you haven't dragged now moves to its place at the new size; one you've dragged stays put.
- After a crash, F.A.P.S puts back what the last scene changed (an outfit, hidden parts) once the world is up. It took
  any character being drawn as the sign, and the game loads characters' models in the loading tunnel too, so the
  put-back could run half a minute before the world showed. It now waits until you yourself are drawn and in the
  game's list of characters, not just anyone.

## 1.0.3 - Expressions that fit every face

### Fixes
- Expressions swelled Damiane's face. Every head the game puts on a skeleton has its face bones in places of its own -
  Damiane's up to 13 mm from the shared women's skeleton, her face narrower and smaller - and F.A.P.S put every
  expression on from the skeleton's places, so wherever one went on her face grew: a whole smile or smug face swelled it
  and stretched it wide (lower strengths only shrank the swelling), and a held blink left lumps and a pinched nose.
  Expressions now go on over the face of the head each character wears: F.A.P.S reads the heads from the game's files
  and knows each character's by the face the game draws, ogres' and other faces far off the shared skeleton included. A face no head of the game's fits (a mod's) is taken at the
  size it is drawn.
- MMD faces put whole expressions on. A dance's smirk (にやり) or smiling brows (にこり) became the game's whole smug or happy
  face: brows drawn in, lids narrowed and cheeks pushed up by a centimetre, on top of the smile. In MMD each of those
  morphs moves one part of the face, and a dance often holds one from its first beat to its last, so the dancer wore the
  game's strongest smug face for the whole song. Each morph now takes only its own part of the game's expression and
  leaves the rest of the face to the game: a smirk the smug face's mouth, smiling brows (にこり) the happy face's brows,
  an eye smile (笑い) its eyes, a smiling mouth (ω) its mouth, and angry brows (怒り) the anger face's brows, now at the
  morph's full strength instead of held to 70%. A part fades out across the skin around it rather than stopping at an
  edge: cut off, a smirk's lower face rose against still cheeks and left a lump between the mouth and the ear, so the
  cheeks now share the smile, less the nearer the eyes, and angry brows take the skin above the lids with them.
- A blink held shut squeezed the whole face. The game's eyes-closed clip keys the nose, cheeks and lips at rest beside
  the lids, and F.A.P.S took all of those to the skeleton's rest as well, undoing the face the game draws there. An
  expression now moves only the bones its clip moves, and the rest of the face stays as the game draws it.
- Lip sync over a smile: as far as the mouth is open, the cheeks beside it give way to the open mouth as well, instead of
  being held up by the smile against the open lower face.
- A morph held at one strength comes in as one block on the face lane. A smirk held through a dance was two blocks, each
  100% and as long as the dance, fading across each other: they added up to the smirk, but looked like two smug faces
  stacked, and lowering one of them turned the face into a slow ramp.
- Damiane and Kliff wear their own expressions. The game makes a set of faces for each of them, which move about half as
  far as the ones every other woman and man shares, and F.A.P.S put the shared ones on them. Everyone else keeps the
  faces of their kind.
- Two of the game's face clips carry a broken track: the men's **blink** moves the ears 1.7 m from the head, and
  Damiane's own happy face the front of her neck 16 cm. A face bone a clip moves further than 8 cm is now left where it
  is.

### Studio
- **+ Animation** with an MMD face file or camera file said "The faces were added to the character's face lane" (or
  the camera to the Camera lane), and then saved the pack without them: the Studio took a file's new characters, clips
  and sounds into the pack open in it, but not its faces or camera. It takes those in too now.
- A face block can keep to the **brows**, the **eyes** or the **mouth** (**moving**, beside **looks**), leaving the
  rest of the face to the game, and says so on the lane: **smug (mouth) 100%**. Packs keep it; F.A.P.S 1.0.2 and older
  play such a block on the whole face.
- MMD dances imported with 1.0.2 keep their whole-face blocks. Import the dance again, or set **moving** on its smug,
  happy and anger blocks.

## 1.0.2 - Skyrim, MikuMikuDance, cameras, carried objects and screen effects

### Fixes
- The free camera sometimes never started: the game fills the memory round its own code as the world loads, and by the
  first scene there could be no room left for the camera's hooks ("Camera: the route could not be installed (pose 9,
  scene 9...)" in `FAPS.log`), so shots and MMD cameras filmed nothing either. Room for them is now kept from the title
  screen on, and should there still be none, F.A.P.S tries again every 10 seconds instead of giving up until a restart.
- A stage that loops until **Next stage** snapped its characters back where they stood at every loop: each lap eased
  the body back to the game's own pose (or, for a later stage, to the stage before) as if the stage were being entered
  again, and the bodies' simulation took each lap for a jump in the scene. A lap now carries straight on from its own
  end, as the clip does; entering a stage, finishing the scene and seeking blend and settle as before.
- A scene that reaches its end puts back what its actions changed (the outfit back on, weapons back in place) as it
  ends, not only once it is stopped; played again, its actions run again from the start.
- What a scene changes is also kept on disk (`FAPS\Put back.txt`) for as long as it is in effect, so a game that crashes
  mid-scene has it put back the next time the world is up: outfit parts by character, and Hex Appeal outfits, options
  and hidden outfits or underwear as they were. Stopping a scene, or the game closing, already put everything back.
- Weapons and gear the game puts back on a character by itself (Kliff's tower shield, bow, arrows and quiver,
  Damiane's pistol and shield) flashed on for a moment before the scene hid them again. While a scene holds parts, every
  call the game makes to its own part switch now comes through F.A.P.S first, and a change that goes against a held part
  is left out, so a hidden shield or bow is never drawn at all; `FAPS.log` names each part the game reached for. The
  calls are found by signature, chained after any other mod's, and on a game version where they are not found the
  per-frame check still puts things back.
- Num Enter could stop opening the F.A.P.S panel (Num * and Num - still worked): Windows had numpad Enter marked as held,
  so every press came as a repeat and was ignored. A "repeat" after a pause counts as a press now, and presses are also
  counted in the game window's own message handler.
- Children are never part of a scene: the cast lists leave out characters the game marks as children, and a body too
  small to be an adult's (a human's legs under 0.70 m) is refused whoever chose it, and never posed, held or moved.
  Goblins, dwarves and other smaller peoples are not children for their size; their children are known by their ids. Before, a
  child standing nearby could be cast into an empty part.
- The cast could change by itself between scenes: when an NPC's drawn body had not been seen for a while, the parts
  were handed out again to whoever stood nearest. Parts are handed out again only when a body becomes known or its
  Body panel choice changes.
- A scene's partner could be missing or invisible every second time it was played. The game sometimes brings an NPC
  back as a new actor once a scene lets them go, and the cast kept the old one (no longer drawn) or gave the part to
  whoever stood nearest. A part now follows its character to the actor the game draws for them. A part chosen by hand
  waits for that character; one filled in waits a few seconds before going to someone else. A copy of a character that
  the game has left behind undrawn is never cast.
- Started again within seconds of the last scene, an NPC could be taken back off their mark by the game, out of the
  picture and never drawn. A character moved to their mark is looked at again a moment later and moved again if need
  be.
- A partner moved from far off could join the scene up to 10 seconds late, the player already partway through it: the
  game carries out such a move in its own time. The scene now holds its first moment, sounds too, until everyone moved
  to a mark is drawn there (12 seconds at most), so both start together. Where a character is drawn is now read from
  the place the game draws them, not the record it updates first.
- An MMD camera froze once the dancer it films had finished their dance, though the camera went on: a duet whose two
  dances end apart (Innocently Annoying: 13 s and 21 s) held its last shot for the last eight seconds. The camera now
  goes on filming them, laid over their dance's last moment.
- **Show outfit** in the Outfit panel did nothing after **Hide outfit** ("No parts of that kind were found to show"): it
  skips parts that are not showing, so as not to show what the game or Item Hider keeps hidden, and the parts F.A.P.S had
  just hidden were among them. F.A.P.S now remembers what it hid itself and shows those again; what others hide stays
  hidden. The same in a scene that hides an outfit and shows it again later.
- In the Studio, a click on empty timeline left the selected character's controls up instead of showing the pack's own
  (name, author, version), unless the pack had stages.
- **+ Game clip** refused most of Kliff's animations ("The clip is for a skeleton that is not a character's"): about
  1,400 of his clips, and some of everyone's, don't name their skeleton inside the file, and some have no description
  either. A clip that names no skeleton is now taken for the one its folder belongs to, and every header layout the
  player characters' clips use is read.
- Started again quickly, a partner could stay stuck a step away from their mark: the game puts a move of a metre or two
  back where it still had them. A short move now moves every record of where they stand, so it holds.
- NPCs are no longer moved back to where they stood when a scene ends: they are let go where they are and their AI
  takes them on. Moved back by writing their place, important camp NPCs could come apart - their body taken home, the
  character left standing near the scene with nothing to bump into, gone from the game's lists.
- Moving an NPC to her mark when a scene starts, and home when it ends, now checks that her physics body, scene node
  and transform sync are still the game's own objects before writing their position and turn, and the AI component
  before holding or letting her go. Before, a body the game had just freed still passed (its position reads as before),
  and floats written into freed memory are what the game's allocator tripped over in the crashes seen 16-35 s after a
  scene's start or end. Being looked into further; see `docs/stress-test-0.6.41/NOTES.md`.
- Hiding parts is careful of mods that hide equipment with the game's own data, such as Item Hider: what they hide stays
  hidden, and a scene puts back only what it found showing.
- Swapping two characters' roles in Play while a scene was open (the Studio's included) left the new cast standing: the
  second half of the swap let go of the character the first half had just cast, so they were never drawn for the scene
  again and it waited for them, posing no one, while its actions still ran. A character another role still plays is
  kept now.
- Parts were handed out in the order they sit in the pack, the player first: Kliff, cast first, could end up playing
  the woman's side of a duet whose first part was hers. A pack's parts can now say whose they are (a man's, a woman's,
  or anyone's: **Part for** in the Studio), SexLab, OStim and P+ imports say so from their own files, and older packs are
  read from their parts' and clips' names ("Female 1", "Kiss - her"). The cast list then gives everyone the part made
  for them first, by the body the game actually draws them with, so a mod that gives Kliff a woman's body gives him the
  woman's parts. Where a body mod keeps the old skeleton, **Plays** in a character's Body panel says which parts they
  take, and is remembered. Nobody is left out of a scene for this: with no part made for them, they take any.
- Blender's **Rigify** exports were refused ("No humanoid skeleton was found") when exported with deform bones only, and
  a full-rig export read some of Rigify's control bones instead of its body. Rigify's own names are read now (its trunk,
  `DEF-spine` to `DEF-spine.006`, and its limbs where it hangs them), from its deform bones alone, whichever way it is
  exported.
- With the player set to play the man (**Plays: Men's parts**), the woman's part went to whoever stood nearest, a man
  included, though a woman stood a step further off. Someone who suits no open part now waits while someone close by
  does, and takes what is left after; the player still comes first.
- A character's **Body** or **Outfit** popup could turn into someone else's while open: changing **Plays** hands the
  parts out again, and the popup showed whoever now played that row, sliders and all, under the pointer. A popup now
  stays with the character it was opened for.
- An animation imported while the Play window's search held something else was chosen but missing from the list. The
  search is cleared now when it would hide what was just imported.
- When Hex Appeal turns down an outfit change or option from a scene (no such outfit, its provider not installed),
  `FAPS.log` now says why, in Hex Appeal's own words.
- After a crash mid-scene, what the scene had changed (`FAPS\Put back.txt`) was not put back when the game started
  again, only once the Play window was opened or a scene played: the check that the world is up only ran while F.A.P.S
  was following someone. It runs from the start now, so an outfit and Hex Appeal's hidden outfits come back by
  themselves as the game loads.
- When the game itself faulted inside its part switch or the AI hold F.A.P.S calls, F.A.P.S carried on as if nothing had
  happened, which can leave the game in a bad state that crashes later, somewhere else. Such a fault is now written to
  `FAPS.log` (where it happened), F.A.P.S stops using that call for the rest of the session, and the log asks for a
  restart before playing on.

### Skyrim animations
- Import Skyrim Special Edition animations (`.hkx`) like any other: F.A.P.S reads Havok's spline-compressed and
  uncompressed clips itself, on Skyrim's own skeleton (from Skyrim Special Edition's folder, or beside the clip), fingers
  included, and fits them to each body as it fits any animation. Skyrim LE (32-bit) files are refused with a reason.
- SexLab Animation Loader packs: import a pack's scene list (`SLAnims\json\*.json`) and each scene becomes a pack. Its
  actors are the characters, standing where their clips put them; its stages loop until Next stage; each actor's
  stage offsets move their clip; an open mouth is the mouth-open face. What is not carried over yet (creatures, props,
  strap-ons, the schlong's bend, SexLab's sounds) is named in the import's note.
- Skyrim's bone names (`NPC L UpperArm [LUar]`, two-digit fingers) are recognised in FBX and GLB files too, so clips
  cleaned up in Blender import as well; and skeletons whose spine hangs beside the pelvis, as Skyrim's does, are read
  whole.
- OStim NG scene files become packs: actors as characters, speeds as stages (a transition plays once), and actors off
  their feet or on furniture kept clear of the floor. OStim's actions, furniture and the schlong's bend are named in
  the note.
- A Skyrim scene's stage changes blend over a time that grows with how far the bodies have to go: a quarter of a second
  for a shift of the hands, up to a second for sitting or lying down, instead of every change snapping in a quarter
  second.
- SexLab P+ scene files (`.slsb.json`) become packs, one for each scene for people: stages along their first way on,
  each position's offset, fixed-length stages playing once. With P+ installed over a SexLab pack (its FNIS lists
  renaming every clip), both the P+ file and the pack's own scene list find their clips; a P+ patch on its own says it
  needs the pack it patches.
- A long list of scenes left out of an import is cut to its first few, so the window stays readable.
- Clips whose movement across the ground Havok keeps apart from the bones (a walk's steps, a turn on the spot) now move
  the character as they should, and clips made to be added over another one are laid over Skyrim's rest pose instead
  of being read as a pose of their own.
- Clips in Havok's XML form (Leito's, some of BakaFactory's) read as well as binary ones; clips made for a newer XP32
  Maximum Skeleton play on an older one (the bones it lacks stay still); creatures' clips are refused with a reason; and
  packs' deep folders open past Windows' old 260-character limit. Checked against Leito's, Billyy's, BakaFactory's,
  FunnyBizness's and Open Animations' packs: every SexLab scene's clip is found.

### Play window
- The imported animations are listed by the kind of file they came from - FBX, GLB, glTF, MMD, Skyrim HKX, SexLab,
  SexLab P+, OStim, Studio - each list folding away; a search opens every list with something found. Packs from
  before are under Earlier imports (MMD dances under MMD).

### MikuMikuDance
- Import MMD motions (`.vmd`) and poses (`.vpd`) like any other animation, from Import animation, the Studio's
  + Animation or the drop folder. F.A.P.S poses a standard MMD skeleton itself, leg and toe IK included, so no MMD
  model is needed. Shift-JIS and English bone names are both read.
- MMD lip sync, blinks, smiles, anger and smirks become blocks on the character's face lane that follow each morph's
  own curve, so a half blink stays half and each syllable opens as far as it did in MMD.
- Expressions that overlap now blend as whole faces instead of piling up, and take the face towards their own shape
  instead of adding to the game's own blinks and speech: eyes never close past closed.
- **mouth open** is now the character's own "ah", taken from a line they speak in the game, and moves the whole of the
  mouth's part of the face, lower lip and chin included. It used a shout before, and left the middle of the lower lip
  behind, stuck up against the top of the mouth.
- Face clips' scales are read, so lips and tongue stretch as the game's faces stretch them.
- MMD close-ups keep about a metre from the face, where the game stops fading a character out.
- MMD cameras go on a new Camera lane in the Studio and travel inside packs. With **MMD cameras direct the free
  camera** on, the camera films the scene, each shot laid over the body of the character it follows: close-ups stay on
  their face and full shots on their hips, whatever their proportions. **Game's field of view** keeps MMD's zoom
  framing right through the game's own lens.
- A dance's face file and camera file join it when imported together, and a dance picked alone takes the only
  camera and the only face file beside it. The drop folder reads each folder's files together.
- A dance's music comes with it too: the only song beside a dance picked alone, or the one picked with it (Import
  animation takes music files as well now). The song starts on the dance's first frame, as in MMD, and keeps the time,
  so the dance, its faces and its camera stay with it frame by frame. It ends with the dance, as MMD stops at the
  dance's last frame. A song's **Offset** in the Studio, in MMD frames, moves it for dances whose music starts later or
  earlier.
- Dancers imported together from one folder (a duet's `E1.vmd` and `E2.vmd`) make a pack named after the folder.
- Hand poses and other part-only MMD files lie over the dance: a `.vpd` or `.vmd` that keys only fingers, hands, arms
  or the head moves just those parts over whatever else the character plays, as MMD lays a hand pose over a dance.
  Each part takes the pose's bend at its joint, so a fist made with MMD's resting arm curls the fingers of a hand held
  anywhere. Add one with + Animation over a dance; picked with its dance in Import animation (a body file and a head
  file of one model), it joins that dancer instead of becoming a character. The Studio draws it as a slim block.
- Damaged MMD files are refused with a reason or read into sane values: 4,000 broken copies are checked with every
  build.
- Names in Japanese, Chinese and Korean show in their own script, from Windows' own fonts, and MMD file names that a
  zip garbled into Western letters (ëEÄΦâOü[) are read back as the Japanese they were (右手グー).
- Adjustment bones (頭調整 and the like), hand and finger grips (手握り, 人指握...) and the waist (腰, with its cancel
  for the legs) are followed.
- Props and stage motions are refused rather than played on someone, and a mouth file saved from a full model is
  taken as faces.
- New settings `MmdCamera` and `GameFieldOfView`, also for the SDK as `Settings.MmdCamera` and
  `Settings.GameFieldOfView`.

### Cameras
- Placed camera shots: a new **Shots** row in the Studio, and **+ Shot**, which puts a camera where the free camera
  is, looking at whoever is in front of it. A shot stands at a fixed place in the scene or on a character's body
  part, and looks at a place or a body part, so it can stand still, follow someone, or keep a hand or a face in view
  wherever they go; it cuts or glides in, and trails what it follows by its lag. Shots play from the timeline, or as
  cues when called.
- Camera triggers: the actions **Cut to a camera shot** and **Give the camera back**, for a moment on the timeline or
  a stage's trigger.
- The camera always comes back to you: moving or looking takes it from a shot or an MMD camera, and they take it back,
  gliding, once you have left it still for three seconds (**Camera comes back after** in Settings). A line at the top
  of the screen says who is filming.
- Smoother, steadier flying: speed eases in and out, a long frame no longer drops or throws the camera, and flying
  from a view an MMD camera put far out no longer snaps back.
- Every camera keeps about a metre from faces (the game fades characters out nearer) and stays above the ground.
- New settings `PackShots` (Camera shots direct the free camera) and `CameraTakeBack`.

### Carried objects
- Whatever the game hangs on a character's carrying bones - a sword sheathed on a hip, a shield on the back, what a
  hand holds - can be put somewhere else for a while: in a hand's grip (held as the game holds a drawn weapon), on
  another carrying bone, or on any body spot, of the same character or anyone in the pack, with an offset and turn of
  its own. A sword drawn, a shield taken up, a weapon handed over. New **Objects** row and **+ Object** in the Studio.
- Placed as you see it: **Left**, **Right**, **Up**, **Down**, **Nearer**, **Farther** and **Turn left**, **Tip
  toward**, **Roll right**... move and turn an object as the camera sees it, whichever way its part is turned, held
  to keep going. **Size** draws it bigger or smaller; **Reset** puts it back as the part holds it.
- Blocks of one object that follow one another carry it on from place to place, each from where the last put it.
- The player's sword hangs on **Left hip (the right hand's)** and his shield on **Upper back**: + Object starts with
  the sword.

### Screen effects
- A pack can do things to the whole picture: fade to black or white and back, flash, drain or heighten the colour,
  shift the hue, tint, brighten, darken, add contrast, warm or cool, blur, keep the focus on a part of someone,
  chromatic aberration, a vignette and film bars. New **Effects** row and **+ Effect** (ready-made effects) in the
  Studio. They fade in and out, add up where they overlap, work in SDR and HDR, and leave F.A.P.S's windows as they are.
- New setting `ScreenEffects` (Screen effects) to turn them all off. **Game's field of view** can be set with MMD
  cameras off: a focus uses it to find its part.

### SDK 3
- The camera for other mods: `camera_state` (who has the view and where it is), `set_camera` and `release_camera` (a
  rig of your own that stands anywhere and follows or looks at any character, cast or not), `cut_to_shot`, and
  `add_shot_here`; events `FAPS_EVENT_CAMERA`, `FAPS_EVENT_SHOT` and `FAPS_EVENT_CAMERA_CUT`. New example
  `follow_camera.c`. Mods built with SDK 1 or 2 work as before.
- Carried objects for other mods: `attach_object`, `release_object`, `release_objects`, `move_object`, `carry_count`,
  `carry_name`.
- Screen effects for other mods: `add_screen_effect`, `remove_screen_effect`, `clear_screen_effects`,
  `screen_effect_count`, `screen_effect_name`.

## 1.0.1 - fix

- Playing as Damiane or Oongka, nobody could be cast, or Kliff was taken for the player: the Play window's character
  list was empty and every scene said "Waiting for a character to come into view". The game keeps naming Kliff as its
  player after a switch, and Kliff can be in the world as an NPC meanwhile. F.A.P.S now takes whoever the game marks as
  being played.
- The player in the Play window's character list says whom you are playing: **Player (Kliff)**, **Player (Damiane)** or
  **Player (Oongka)**. Kliff, Damiane and Oongka standing nearby as NPCs are listed by those names too.
- The character lists reached only 25 m, so most of a camp was missing from them. They now reach 60 m, and
  **List characters within** in Settings sets how far (10 to 200 m).
- The **Play** button under a scene's name in the main F.A.P.S window did nothing once the scene had played or been
  paused, and Dear ImGui showed "Programmer error: 2 visible items with conflicting ID": it shared its ID with the
  window's own **Play** row, which took the click. It now plays. The Play window's own Play button was never affected.
- **Block game input while F.A.P.S is open** (Settings, on as made): the game gets no keys, mouse or controller from
  you while F.A.P.S is open, so reaching for a window no longer turns the camera. Close F.A.P.S with its key to play.
  Off, the mouse turns the game's camera away from the windows, as before.

## 1.0.0 - first public release

Everything below is new to anyone who has not been following the test builds, so this is more of a "what is in it"
than a "what changed".

### Playing animations
- Import FBX, GLB and glTF animations into a library that is kept between sessions. Joints are recognised by name, so
  Mixamo, Blender/Rigify, Unreal, Unity, VRM and 3ds Max Biped rigs all work, and a T-pose file lands on the game's
  bent-armed skeletons without anyone ending up in a T-pose.
- Play any animation on the player or anyone within 25 m, several characters at once, with sound kept in sync.
- Bone lengths and scale come from each character as drawn, so presets, sliders and shaping mods are followed.
- Feet stay planted, a lying pose lies on the floor and hands keep touching what they touched in the file.
- Free camera while a scene plays (mouse looks, WASD moves, Space/Ctrl up and down, Shift faster, Alt slower) and the
  player is held still so nobody wanders off mid-dance. Both can be turned off.
- Windows fade while a scene plays, except Play and Pause, and come back when the mouse moves over them.

### Characters
- **Outfit**: hide or show what someone wears and carries, part by part, or the whole outfit, underwear or weapons in
  one click. Scenes put everything back when they end.
- **Body**: chest, waist, hips, thighs, arms and calves for replacement bodies that are fuller without changing the
  skeleton, remembered per character. Bodies reshaped by Instant Surgery (or Hex Appeal through it) are measured as
  they are drawn.

### Studio
- A timeline for building packs: animations, the game's own clips, sounds, actions, sections, holds, expressions and up
  to eight characters. Drag, trim and scrub, with undo, redo and autosave.
- Resizable from any edge, keeps its place and size as a share of the screen, and scales with the interface size.
- Sections that play once, loop until their button is pressed, or hold until it is, with speed curves and custom button
  wording.
- Export a pack as one `.fapspack` file with everything inside, and install other people's.

### Holds and the simulated skeleton
- Holds between 32 spots on each body: a hand on a wrist, palms together, a hand on a hip, a head on a shoulder and so
  on. They fit any pair of bodies, whatever their sizes.
- Holds are solved on F.A.P.S's own simulated skeletons, with joint limits, gravity and the holder leading, and the game's
  skeletons are put in that pose exactly. In testing, held parts stayed within a millimetre or two of each other.
- **Find holds** looks through a pack's animations for hands and feet resting on a partner and locks each one.
- A hold that cannot close within someone's joints keeps the closest pose instead of jittering.

### Settings
- Every switch and slider is in game, under Settings, Holds and bodies, and Advanced (rotation limits, solver, buffers
  and thresholds, easing and blending, fitting, faces), each with a Defaults button.
- Anything changed in game is saved to `bin64\FAPS\Settings.ini`, which updates leave alone. `FAPS.ini` is only the
  shipped defaults now, so DMM replacing it on an update no longer resets your settings.
- Frame-by-frame logging is off by default (it is a testing tool and the log grows quickly).

### For mod authors
- SDK 2 in `SDK\faps.h`: settings by name, holds and face expressions added while a scene plays, sections, simulated
  body state, body spots and faces by name, and event listeners that hear holds begin and end, cuts and stuck holds.
- Mods built against SDK 1 keep working without a rebuild.

### Known limits
- Checked on Crimson Desert 2.06.01 (Steam). On another game build, F.A.P.S checks its addresses first and changes nothing
  if any are missing; the panel and `bin64\FAPS.log` say so.
- The floor is taken as flat ground under the first character; slopes and stairs are not followed yet.
- With **At the end: Go back to the start**, the cast stays held where the scene is until Stop. That is on purpose, but
  it can look like the scene is stuck.
- Please do not dismiss or despawn a character (for example a summoned witch) while they are in a playing scene. Stop
  the scene first.
