# Changelog

Release numbers only move when a release is published (1.0.0, 1.0.1 ... 1.0.9, 1.1.0). Local test builds carry their own
dev number and say "dev" in `FAPS.log`, so the two never get mixed up.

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
