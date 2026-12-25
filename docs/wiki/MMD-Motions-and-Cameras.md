# MMD motions and cameras

*Simple at the top, every detail below.*

F.A.P.S imports MikuMikuDance files: dance and motion files (`.vmd`), poses (`.vpd`), the face keys inside them, MMD
cameras, and the song a dance comes with. No MMD model is needed or used. F.A.P.S poses a standard MMD skeleton itself and fits that to the game's
characters, as it does with any FBX.

## The short version

1. **Play > Import animation** and pick the dance's `.vmd`. A face file, a camera file and the song in the same folder
   come with it by themselves (see [Importing](#importing) for when they do not).
2. The dance becomes a character's animation. Mouth and blink keys become blocks on that character's **face** lane. A
   camera goes on the Studio's **Camera** lane. The song starts with the dance's first frame and keeps the time, so the
   dance stays with it frame by frame.
3. To let the camera film the scene, turn on **Settings > Free camera while a scene plays** and **MMD cameras direct
   the free camera** (the Play window has the same switch as **MMD camera directs the view**). Then press Play.

That is all most dances need. The rest of this page is for when you want to know what happens on the way.

## What comes across

| In the MMD file | In F.A.P.S |
| --- | --- |
| Bone keys: センター, グルーブ, 上半身, 首, 頭, shoulders, arms, hands, fingers, legs | The character's animation |
| 全ての親 (the mother bone) | Moves and turns everything, as in MMD |
| Leg IK and toe IK (足ＩＫ, つま先ＩＫ), and their on/off switches | Solved the way MMD solves them: the feet go where the IK puts them, the knees only bend forward |
| Shoulder P (肩P) | Raises the shoulder without turning the arm |
| The waist (腰) | Turns the body above the legs; the legs keep their own way, as a model's waist cancel (腰キャンセル) keeps them |
| Adjustment bones (頭調整, 首調整, センター調整, 腕捩調整 ...) | Added to the bone they adjust, turn and move |
| Grips (手握り, and 親指握 to 小指握, or 人握り and the like) | Curl the fingers: a hand's grip every finger but the thumb, a finger's grip that finger |
| Arm and wrist twist bones (腕捩, 手捩) | Twist the arm about its own length only, as the model's twist bones do |
| Deform bones (足D, ひざD, 足首D) | Read when the motion keys those rather than the usual ones |
| English bone names (`center`, `upper body`, `left arm` ...) | Read as well as Japanese ones |
| Mouth morphs あ い う え お | **mouth open** face blocks |
| まばたき (blink) | **eyes closed** |
| にこり (smile) and 笑い (eye smile) | **happy**, on the brows and on the eyes |
| 怒り | **anger**, on the brows alone |
| にやり | **smug**, on the mouth alone |
| Camera keys | A camera on the **Camera** lane |
| A `.vpd` pose | A single pose: a short clip you can stretch to hold it as long as you like |
| A pose or motion of only some parts (a hand pose, a head turn, arms) | An overlay: laid over the character's other animation, it moves only those parts |

The face blocks use the game's own expressions, so a song's lip sync becomes the mouth opening and closing in time,
not each vowel's shape. The blocks follow each morph's own curve: MMD moves a morph in straight lines between its keys,
and so do the blocks, so a half-closed blink stays half closed and every syllable opens as far as it did in MMD. A long
song's lip sync lets its smallest wobbles go when it would otherwise need more blocks than a pack holds (1,500).

## What does not come across

- **The model.** Hair, skirts, accessories and the model's own extra bones belong to the MMD model, not the motion.
- **Physics.** MMD's hair and cloth physics run on the model; the game's own cloth does its own thing.
- **Props.** A motion made for a prop (a book, a microphone stand, a stage) moves no humanoid and is refused with "The
  file has no keys for a humanoid's bones."
- **Lights, shadows and accessories** keyed in the VMD.
- **Winks, eyebrows and other morphs** beyond the ones in the table, and a hand's spread (手拡散).
- **Sets.** A dance made on a set (sitting on a bed, stepping down from a stage) has no one floor, and F.A.P.S plays
  everything on flat ground: a knee may go through the floor where the set had a step. Play such scenes on flat ground,
  and nudge the clip's **Height** in the Studio if you like.

## Importing

Everything works from the usual places: **Play > Import animation**, the Studio's **+ Animation**, and the
`bin64\FAPS\Drop animations here` folder.

**A dance with its face, camera and music files.** MMD dances often come as a motion, a face file, a camera file and
the song (a `.wav`, sometimes an `.mp3`), usually in one folder with props and other bits.

- **Pick only the dance** in **Import animation**, and F.A.P.S looks in its folder for the rest: if there is exactly one
  camera file there, exactly one file of faces and exactly one song, they come with it, and the window says which.
  (The Studio's **+ Animation** adds only the files you pick.) With two cameras (one "for smaller models", say), two
  face files or two songs (the song and its instrumental), it cannot tell which belongs, so it takes none of that kind:
  pick the one you want together with the dance.
- **Pick them together** and those are used: **Import animation** takes music files as well as animations. F.A.P.S
  reads them all first, then puts a face-only or camera-only file, and a song, with the dance from the same folder (or
  with the first dance, if none shares its folder). If F.A.P.S asks **Together, in sync** or **Separately**, either
  answer keeps them together: face, camera and music files are not characters of their own.
- **The drop folder** reads each folder's files together, so a dance's folder dropped in whole makes one pack with its
  camera, faces and song.

A file that keys every bone at rest beside its lip sync (a mouth file saved from a full model) moves no one, so it is
taken as a face file.

**A face or camera file on its own.** From the Studio's **+ Animation**, a face-only `.vmd` adds its face blocks to the
selected character at the playhead, and a camera `.vmd` adds a camera on the Camera lane. From **Import animation**
alone they have no character to go with, so the window says so.

**Hand poses and other overlays.** A `.vpd` or `.vmd` that keys only some parts of a body - fingers, hands, arms, the
neck and head - and nothing of the trunk (centre, hips, spine, legs) is an **overlay**: as in MMD, where a hand pose is
loaded onto a model that is already dancing, it moves only the parts it keys and the rest of the body carries on with
whatever else the character plays. Put one over a dance with the Studio's **+ Animation** (select the character, put
the playhead where the pose should begin): it lies over the dance for its length, fading in and out over its own
blends, and the Studio draws it as a slimmer block along the bottom of the character's row. Each part takes the pose's
bend at its joint, so a fist made with MMD's resting arm curls the fingers of a hand raised anywhere, and anything
hanging from a part the overlay moves goes with it. On its own, with nothing under it, an overlay plays as a whole
body in MMD's standing pose.

Picked together with a dance in **Import animation** (one model's motion split over files: a body file and a head file,
say), an overlay lies over the dance from its folder instead of becoming a character of its own.

**Duets.** MMD keeps each character in a file of its own. Import the files together and choose **Together, in sync**:
each file becomes a character, and they stay where the files put them. Dancers from one folder (a duet's `E1.vmd` and
`E2.vmd`) make a pack named after that folder.

**The music, in time with the frames.** MMD starts a dance's music on frame 0, and so does F.A.P.S: the song goes on the
Studio's **Sound** lane at the very start, with **Keeps the time** on. The song then leads: the dance, its faces and its
camera follow it frame by frame (30 to the second, as MMD counts them) however the game's own frame rate runs, and a
stutter never leaves them behind. MMD stops playing at the dance's last frame, music and all, so a song longer than the
dance (the whole track behind a short dance) ends with the dance; draw its block out in the Studio to hear the rest.
If a dance's notes say its song starts some frames later or earlier, select the song
in the Studio and set its **Offset** in frames: above 0 starts the song that many frames after the dance's first frame,
below 0 starts that far into the song. If sound comes late through your speakers, **Settings > Audio offset** corrects
it for every pack.

**Names.** MMD files are mostly named in Japanese, and F.A.P.S shows those names in Japanese, as it does Chinese and
Korean, with Windows' own fonts for them. Names often arrive garbled: a zip that does not mark its names as Unicode,
unpacked on a Windows set to a Western language, turns 右手グー into ëEÄΦâOü[. F.A.P.S reads such a name back as the
Japanese it was, for the pack, the clip and what the window says. A name that only happens to have accents in it
(Château, Señora) is left as it is.

## Size and units

MMD units are taken as 8 cm, the common choice. An MMD dancer's leg is then about 77 cm, and F.A.P.S fits that to
each character's own legs as it does for any animation, so a tall character and a short one both dance the same
steps.

## The free camera, directed by MMD

### Turning it on

| Where | Switch |
| --- | --- |
| [Settings](Settings) | **Free camera while a scene plays** (needed), then **MMD cameras direct the free camera** |
| The Play window, under **Camera** | **MMD camera directs the view**: the same switch, shown when the chosen pack has a camera |

While a camera block on the Camera lane is playing, the camera follows it. Move the mouse or press a movement key and it
is yours; leave it still for three seconds (**Settings > Camera comes back after**) and the MMD camera takes it back.
Outside its block, or with the switch off, you fly the free camera yourself as usual.

### How it is laid over the character

- **Whoever the shot is of.** A camera made for several dancers films now one, now another. F.A.P.S lays each shot over
  the dancer it is of (whoever is nearest the middle of MMD's own picture), so a portrait of the fifth dancer is framed
  on your fifth character, whatever their height, and it moves over smoothly when the camera pans from one to the next.
  That goes for dancers imported together, who are where the camera's author saw them. A camera over dancers imported
  one at a time films one character (**Frames** in the Studio): the one dancing the motion it was made for.
- **On their body, not just in their space.** Every moment, F.A.P.S knows where the MMD dancer's hips, chest and head
  were in the camera's space, and where the character's are. Whatever the shot looks at is carried from the dancer's
  body onto theirs: a close-up on the face stays on their face, a full shot stays on their hips, whatever their
  proportions, wherever they stand and whichever way they face. A point away from the body keeps its distance from
  them in their own proportions.
- **Size.** The camera stands as far off as the character's size asks: further for a tall one, nearer for a small one.
- **The lens.** MMD cameras zoom, and the game zooms with them: field of view, tilt, roll, distance and place are all the
  camera file's own, frame by frame, so a shot looks as it does in MMD. The game's own field of view (or the one you gave
  it with a setting or another mod) is back as soon as the camera lets go: when the scene stops, when you take the camera
  yourself, or when a placed shot takes over. Nothing of the game's settings is changed.
- **With the game's lens instead.** Turn off **Settings > MMD cameras use their own lens** and the game's field of view
  stays; the camera moves nearer or further along its view, keeping what it looks at the same size in the frame. F.A.P.S
  does the same by itself where it cannot reach the game's lens, after a game update say; the line under the switch then
  says why, and **Settings > Game's field of view** can be set by hand.
- **Distance.** **Distance** on the camera block (0.25x to 4x) moves every shot of that block nearer or further.
- **Cuts.** Keys one frame apart are a cut, as in MMD: the view jumps instead of sweeping.
- **Close-ups.** With MMD's own lens there is no least distance: a portrait comes as close as it was made to. The camera is
  only kept out of heads, so one that MMD has inside a head stands just outside it. This needs **Settings > Keep characters
  drawn when the camera is close** on and working. Without it the game makes a character vanish when the camera comes
  within about 0.8 m of their head, so the camera then keeps about a metre away, backing straight out along its view. It
  keeps that distance through the game's lens too, as it has to go nearer than it was made to there.
- **The floor.** The camera never goes below the ground the scene stands on.

### When it films too low or too high

Some dances film lower on the characters than their authors meant: faces sit at the top of the frame, or out of it.
**Correct MMD camera** is for those. It is off unless you turn it on.

| Where | What is there |
| --- | --- |
| The Play window, under **MMD camera directs the view** | **Correct MMD camera**, **This pack** or **All packs**, and with it on: **Auto**, **Offset**, and a line saying what Auto found |
| [Settings](Settings) | **Correct MMD cameras** with its **Auto** and **Offset**: what every pack has unless you gave it its own |

**Auto** works the correction out while the scene plays, from the dance and from whoever is cast. It does two things:

- **The floor.** F.A.P.S counts each dance's heights from where its body rests. A dance whose toes dip under MMD's
  ground rests lower than MMD's ground is, and the camera took one floor for every dance, so it filmed such a dance
  too low by as much. Auto finds each dance's own floor from the height its feet stand at.
- **The chest.** One of the camera's landmarks, the upper chest joint, sits at the armpits on an MMD body and in the
  middle of the chest on the game's bodies. Everything between a dancer's chest and head was spread down the
  character's longer chest, and a shot of a second dancer beside the first was pulled down with it. Auto puts that
  landmark as far up the character's spine, hips to head, as it is up the dancer's.

The line under it says what it found, for example "Auto: chest matched, floor +4 cm". The numbers are for the cast you
have.

**Offset** moves the camera, and what it looks at, straight up or down, from -60 to +60 cm: on top of Auto, or without
it. Nothing turns, nothing moves sideways and the lens stays as it is. Change it while the scene plays and watch.

**This pack** keeps the switch, Auto and the offset for the chosen pack alone; **All packs** goes back to what every
pack shares, the same three as in Settings.

What Auto cannot tell, and no file says:

- **Which model the camera was made on.** MMD models come in many heights, and a camera file names none. A camera made
  on a taller or shorter model than usual aims that much above or below the faces it was made for.
- **A dance moved as a whole.** A dance whose whole model was raised or lowered on its stage, feet and all, looks to
  F.A.P.S like one standing on MMD's ground.

Both are what the offset is for. And Auto changes how shots are carried on to the body, so a pack can come out worse
with it. Measured outside the game, one did: a duet whose second dancer stands on a set and is filmed across the
first. For such a pack choose **This pack**, untick Auto and use the offset alone.

Nothing of this is written into a pack. What you choose is kept with your own files: in `Settings.ini` for every pack,
and in `bin64\FAPS\Library.json` for a pack given its own (see [Settings files](Settings-Files#other-files)). Turn the
switch off and the camera films as it did before.

The camera still keeps clear of heads and of the ground. Where a shot was already being backed away from a head, an
offset leaves it backed away, so there it moves a little differently along its own view.

### Good to know

- The camera keeps time with the scene, speed changes and sections included. A section that loops replays the camera
  with it, the same as the animation.
- MMD cameras are kept whole under the pack's `cameras` folder and travel inside exported `.fapspack` files, so a
  shared pack films itself for whoever plays it.
- An orthographic MMD camera (MMD's "perspective off") is filmed from further off through a longer lens, which comes close
  to it. The game has no picture without perspective.
- A camera more than 40 m off comes nearer behind a wider lens, with the same picture of whoever it films: the game only
  draws the world around where you are.

## Settings

| Setting | Range (default) | INI key under `[Settings]` |
| --- | --- | --- |
| **MMD cameras direct the free camera** | on/off (off) | `MmdCamera` |
| **MMD cameras use their own lens** | on/off (on) | `MmdCameraLens` |
| **Game's field of view** (only where it can't be read) | 20 to 120 degrees (45) | `GameFieldOfView` |
| **Correct MMD cameras** | on/off (off) | `MmdCameraCorrect` |
| **Auto** (under it) | on/off (on) | `MmdCameraAuto` |
| **Offset** (under it) | -60 to +60 cm (0) | `MmdCameraOffset` |

Other mods can read and change these through the SDK as `Settings.MmdCamera`, `Settings.GameFieldOfView`,
`Settings.MmdCameraLens`, `Settings.MmdCameraCorrect`, `Settings.MmdCameraAuto` and `Settings.MmdCameraOffset` (see
[SDK reference](SDK-Reference#settings)). They are what every pack shares; a pack's own, chosen with **This pack** in
the Play window, is in `Library.json` and is not a setting.

## When an import fails

| Message | What it means |
| --- | --- |
| "This VMD moves a camera, not a body. Add it to a pack in the Studio, where it can direct the free camera." | A camera file on its own. Use the Studio's **+ Animation**, or import it together with its dance |
| "This VMD only has face keys. Import it together with its dance, or add it to a character in the Studio." | A face file on its own. As above |
| "The file has no keys for a humanoid's bones." | A prop's or a stage's motion. There is no one in it to play |
| "The file does not have a recognised VMD header." / "...VPD header." | Not an MMD file, or a damaged one |
| "The MMD file is truncated." and the other "truncated" or "incomplete" messages | The file was cut short, often by a failed download |

## Behind the scenes

*For the curious and for mod authors.*

- F.A.P.S keeps a standard MMD skeleton, its rest pose measured from twelve of MMD's own models, and poses it frame by
  frame from the VMD: forward kinematics, then leg and toe IK. The posed skeleton goes through the same importer as an
  FBX, so fitting, contacts, the floor and holds treat an MMD dance exactly as they treat any other animation.
- Bone keys are sampled with each key's own interpolation curves, at MMD's 30 frames a second. A camera stores its
  curves in another order from a bone's; both are read as MMD writes them.
- The legs are solved as MMD's IK leaves them: the knee only hinges forward, as much as the goal's distance needs, and
  the hip turns the leg onto the goal by the shortest way from where its own keys put it.
- The camera's landmarks are the ground under the hips, the hips, the chest and the head, carried along the body's
  chain from one to the next. Not the neck: skeletons put that joint at different heights up the neck.
- With **Correct MMD camera** and **Auto**, the ground is each dance's own (MMD's ground is where a planted foot's
  ankle stands 10 cm above it, and the height the ankles most often stand at says where that is), and the chest
  landmark's place on the character is the same share of the way from hips to head as on the MMD body. Measured on
  the installed dances, matching the chest did as well as leaving it out and a little better on a dance of six, and
  it keeps a landmark between hips and head, so a bent back is still followed.
- Position keys only move the bones a model can move (全ての親, センター, グルーブ, and the IK controls). Keys that would
  stretch a limb are ignored, as MMD ignores them.
- A leg follows its IK when the motion keys the IK, or when nothing keys the leg itself, and while the IK switch is on.
- Text files (`.vpd`) may be Shift-JIS or UTF-8.
