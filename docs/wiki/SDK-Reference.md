# SDK reference

*Every call, structure and constant in `faps.h` (SDK 4, F.A.P.S 1.0.4). Start with the
[quick start](SDK-Quick-Start) if you have not yet.*

Calls marked **SDK 2** need F.A.P.S 1.0, **SDK 3** F.A.P.S 1.0.2 and **SDK 4** F.A.P.S 1.0.4: check
`api->size > offsetof(FapsApi, the_call)` first.
All calls use `__cdecl` (`FAPS_CALL`).

Contents: [Getting the table](#getting-the-table) · [Structures](#structures) · [Callbacks](#callbacks) ·
[Actions](#actions) · [Scenes and triggers](#scenes-and-triggers) · [Listeners](#listeners) ·
[Library and packs](#library-and-packs) · [Playback](#playback) · [Windows](#windows) · [Characters](#characters) ·
[Outfits](#outfits) · [Settings](#settings) · [Spots and faces](#spots-and-faces) · [Holds (live)](#holds-live) ·
[Faces (live)](#faces-live) · [Sections](#sections) · [Simulated bodies](#simulated-bodies) ·
[Compatibility](#compatibility) · [Camera](#camera) · [Carried objects](#carried-objects) · [Screen effects](#screen-effects) ·
[Walking along (SDK 4)](#walking-along-sdk-4) · [Plain exports](#plain-exports)

## Getting the table

```c
#define FAPS_VERSION 4u
typedef const FapsApi* (FAPS_CALL *Faps_GetApi_t)(uint32_t version);
```

`Faps_GetApi(version)`, exported by `FAPS.asi`, returns the table for any `version` from 1 to F.A.P.S's own, or null.
`api->size` is the size of the table F.A.P.S has; `api->version` its SDK version.

## Structures

Set `size` to `sizeof` before passing any structure with one.

### FapsState

The scene now.

| Field | Meaning |
| --- | --- |
| `open` | A scene is open (playing or paused) |
| `playing` | It is playing |
| `finished` | It played to its end |
| `waiting` | A section waits for its trigger |
| `pending` | It was triggered and a loop is playing out |
| `section` | The section's index, -1 without sections |
| `time`, `duration` | Seconds |
| `pack_id[64]`, `pack_name[128]` | The pack |
| `section_name[64]` | The section playing |
| `button[64]` | The wording of the trigger's button, such as "Go on" |

### FapsPackInfo

`id[64]`, `name[128]`, `author[64]`; `roles`, `clips`, `sounds`, `sections`, `locks` (counts); `duration` (seconds).

### FapsCharacter

| Field | Meaning |
| --- | --- |
| `actor` | The character, for every call that takes one |
| `key` | The game's key for who they are |
| `name[64]` | Readable name |
| `id[96]` | The game's own name for them: what bodies are remembered by |
| `distance` | Metres from the player |
| `player` | 1 for the player |

### FapsBody

`chest`, `waist`, `hips`, `thighs`, `arms`, and (**SDK 2**) `calves`: how full a body is beyond its skeleton, 1 being the
game's own (the Body panel's 60% to 180% are 0.6 to 1.8). A structure of SDK 1's size, without `calves`, is still read and
written.

### FapsActionInfo

`id[64]`, `label[64]`, `group[32]`, `available` (0 when it cannot run now, for example its mod is not loaded).

### FapsPart

`name[64]` (the game's part name), `visible`, `group`: `FAPS_PART_BODY`, `FAPS_PART_OUTFIT`, `FAPS_PART_UNDERWEAR`,
`FAPS_PART_GEAR` or `FAPS_PART_OTHER`.

### FapsSettingInfo (SDK 2)

| Field | Meaning |
| --- | --- |
| `key[64]` | `Settings.<key>` or `Simulation.<key>` |
| `label[64]` | As the Settings window names it |
| `group[48]` | "Settings", "Holds and bodies", "Advanced: rotation limits", "Advanced: solver", "Advanced: buffers and thresholds", "Advanced: easing and blending", "Advanced: fitting", "Advanced: faces", and from F.A.P.S 1.0.6 "First person" |
| `kind` | `FAPS_SETTING_SWITCH` (0 or 1) or `FAPS_SETTING_NUMBER` |
| `low`, `high` | Its range |
| `fallback` | Its value as made |
| `value` | Its value now |

### FapsHoldInfo (SDK 2)

| Field | Meaning |
| --- | --- |
| `id` | The pack's holds from 1, or an added hold's id |
| `added` | 1 for a hold added with `add_hold` |
| `holder_role`, `held_role` | Roles, from 0 |
| `holder_spot[32]`, `held_spot[32]` | [Spot ids](Holds#the-32-spots) |
| `label[64]` | Its label |
| `share` | How far it is on, 0 to 1 |
| `gap` | Metres between the parts' surfaces now; NaN while it is not holding |

### FapsBodyState (SDK 2)

| Field | Meaning |
| --- | --- |
| `simulated` | The role's body is simulated now (held, holding or let go and settling) |
| `leads` | It holds and is not held |
| `held` | Something holds it |
| `support` | How much of its weight the floor carries, 0 to 1 |
| `drift` | Metres its furthest joint is from its animation |
| `hips_offset` | Metres its hips are from its animation's |

## Callbacks

All callbacks are called on the game's thread, with nothing of F.A.P.S held.

```c
typedef void (FAPS_CALL *FapsAction)(void* user, void* actor, const char* value, const char* extra, int undo);
typedef void (FAPS_CALL *FapsListener)(void* user, uint32_t event, const FapsState* state);
typedef void (FAPS_CALL *FapsEventListener)(void* user, uint32_t event, uint32_t detail, const FapsState* state);
typedef int  (FAPS_CALL *FapsHandler)(void* user, void* actor, const char* action, const char* value,
                                      const char* extra, int undo);
```

- **FapsAction**: `actor` is the character (null if they have left); `undo` is 0 to do it and 1 to put it back when the
  scene ends.
- **FapsHandler**: return nonzero when you took the action; zero lets F.A.P.S ask the next one.

## Actions

| Call | |
| --- | --- |
| `int register_action(id, label, group, value_label, callback, user)` | Offers an action pack authors can choose by its label. `id` is yours and permanent, such as `"mymod.lights"`; the prefixes `part.` and `hexappeal.` are taken. `value_label` names the value it takes, or is empty for none. 1 on success |
| `int unregister_action(id)` | Takes it away |

## Scenes and triggers

| Call | |
| --- | --- |
| `int play_pack(id_or_name, actors, count)` | Plays a pack of the library. `actors` gives one character per role, in order; null or a short list leaves the rest empty. 1 when it starts. Someone who may not be cast (see `castable`, under SDK 4) is left out here as everywhere, and their role is empty; someone F.A.P.S hasn't measured yet is waited for, up to 12 seconds, and nothing is done with them till then |
| `int trigger(void)` | Presses the trigger the scene waits for, exactly as the button and key do. 1 when something was waiting |
| `int trigger_named(section_or_button)` | The same, only when the waiting section has this name or button wording, in any case |
| `void stop(void)` | Stops the scene |
| `int get_state(FapsState*)` | The scene now. Set `size` first |
| `void* player(void)` | The player character |
| `int show_prompt(owner, shown)` | `shown` 0 hides F.A.P.S's own on-screen trigger button while your mod shows one; `owner` is any name of yours. The key and windows keep working. Show it again (1) when you no longer offer yours |

## Listeners

| Call | |
| --- | --- |
| `int add_listener(callback, user)` | Hears the scene's six events (OPENED to CLOSED). The same callback and user together are one listener |
| `int remove_listener(callback, user)` | |
| `int add_event_listener(callback, user, mask)` | **SDK 2.** Hears the events chosen in `mask` (`FAPS_EVENT_BIT(event)` ORed together), with each one's detail. Adding the same callback and user again changes its choice |
| `int remove_event_listener(callback, user)` | **SDK 2** |

Up to 64 listeners of each kind. See [SDK events](SDK-Events).

## Library and packs

| Call | |
| --- | --- |
| `uint32_t pack_count(void)` | How many packs |
| `int pack_info(index, FapsPackInfo*)` | One pack. Set `size` first |
| `uint32_t get_pack_json(pack, buffer, capacity)` | The whole pack as JSON, in the [pack.json format](Packs#the-packjson-format). Returns the length it needs, with its ending zero, and copies it when `capacity` is enough; 0 when there is no such pack |
| `int set_pack_json(pack, json)` | Replaces a pack with JSON of the same form; its id stays. The Studio shows it unless it has unsaved edits there |
| `int new_pack(name, id_out, capacity)` | A new empty pack; its id is written to `id_out` when given |
| `int duplicate_pack(pack, id_out, capacity)` | A copy |
| `int remove_pack(pack)` | Moved to `bin64\FAPS\Removed` |
| `int import_files(paths, count, together, id_out, capacity)` | Imports animation files (UTF-8 paths). `together` 1: one pack, one character per file. **Blocks; your own thread** |
| `int install_pack(fapspack_path, id_out, capacity)` | Installs a `.fapspack`. **Blocks** |
| `int export_pack(pack, fapspack_path)` | Exports one. **Blocks** |
| `int add_animation(pack, path, role, at_seconds)` | Adds an animation file to a pack, on a role, at a time. **Blocks** |
| `int add_game_clip(pack, archive_path, role, at_seconds)` | Adds one of the game's own animations by its archive path. **Blocks**. Returns 0 when refused; `FAPS.log` says why, once per clip: `[sdk] YourMod.asi's add_game_clip(<path>) was refused: <reason>` (so do `add_animation` and `add_sound`) |
| `int add_sound(pack, path, at_seconds)` | Adds a sound. **Blocks** |
| `int find_holds(pack)` | Locks the holds a pack's animations already have, as the Studio's Find holds does. Returns how many were added |

## Playback

| Call | |
| --- | --- |
| `int open_pack(pack, actors, count)` | Opens a pack ready to play, not playing |
| `void pause(void)`, `void resume(void)` | |
| `void seek(seconds)` | Jumps to a moment |
| `int set_cast(role, actor)` | Changes who plays a role, also while the scene plays. Who may be cast is as for `play_pack` |

## Windows

| Call | |
| --- | --- |
| `int show_window(window, shown)` | `FAPS_WINDOW_MAIN`, `_PLAY`, `_STUDIO` or `_SETTINGS` |
| `int window_shown(window)` | |
| `int choose_pack(pack)` | The pack Play and the Studio show |

## Characters

| Call | |
| --- | --- |
| `uint32_t nearby(metres, FapsCharacter* out, capacity)` | Characters within `metres` of the player, the player first. Returns how many there are; fills up to `capacity` |
| `int get_body(character, FapsBody*)` | A character's [Body](Bodies) values, by `FapsCharacter.id`. Set `size` first |
| `int set_body(character, const FapsBody*)` | Sets and remembers them |

## Outfits

| Call | |
| --- | --- |
| `uint32_t actions(FapsActionInfo* out, capacity)` | Every action timelines offer: `outfit.hide`, `outfit.underwear`, `outfit.gear`, `outfit.all`, `outfit.wear`, `part.hide`, `part.show`, Hex Appeal's and other mods' |
| `int run_action(action, actor, value, extra)` | Does one at once, outside any scene, on the game's next frame. What takes something off a person or changes what they wear is never done to someone who may not be cast (`castable`): 0 then. For someone F.A.P.S hasn't measured yet it answers 1 and waits, up to 10 seconds, until it knows |
| `uint32_t parts(actor, FapsPart* out, capacity)` | What a character wears and carries, by the game's part names |
| `int register_handler(action, handler, user)` | Your mod's own way of doing an outfit action (your transmog, your item hider). F.A.P.S asks handlers first, then Hex Appeal for its witches, then does it itself |
| `int unregister_handler(action, handler, user)` | |

See [Actions](Actions) for each action's value. `outfit.all` (from F.A.P.S 1.0.6), and the player's
**Hide everyone's gear**, ask your handler for `outfit.hide`, `outfit.underwear` and `outfit.gear` in turn, never for
`outfit.all` itself.

## Settings

| Call | |
| --- | --- |
| `void set_volume(zero_to_one)` | |
| `void set_audio_offset(milliseconds)` | |
| `void set_partner_contacts(on)` | Hands reach partners |
| `uint32_t setting_count(void)` | **SDK 2.** Every switch and slider |
| `int setting_info(index, FapsSettingInfo*)` | **SDK 2.** One of them. Set `size` first |
| `int get_setting(key, double* value)` | **SDK 2.** By key |
| `int set_setting(key, value, save)` | **SDK 2.** Applies at once, to a scene playing too; kept to its range. For `Simulation.` keys, `save` 1 keeps it in the player's `bin64\FAPS\Settings.ini` and 0 lasts until the game closes. `Settings.` keys are always saved, as the window saves them |
| `int reset_settings(group, save)` | **SDK 2.** Puts a group ("Holds and bodies", "Advanced: rotation limits"...) or, with null or "", every simulation setting back as made |

Keys: `Settings.InterfaceSize` (75 to 200), `Settings.Volume` (0 to 100), `Settings.AudioOffset` (-250 to 250 ms),
`Settings.Partners`, `Settings.HoldPlayer`, `Settings.FreeCamera`, `Settings.HideGameHud`, `Settings.ShowCameraHint`,
`Settings.MmdCamera`, `Settings.PackShots`, `Settings.ScreenEffects`, `Settings.BlockGameInput` (F.A.P.S's open windows
keep the game from the mouse and keys), `Settings.FadeWhilePlaying` (0 or 1), `Settings.CastReach` (how far the cast lists
reach, 10 to 200 m), `Settings.FadeOpacity` (5 to 100), `Settings.GameFieldOfView` (20 to 120),
`Settings.CameraTakeBack` (0 to 30 seconds, 0 never), exact alignment and looping, the MMD cameras', first person's and the
close-character switch (all below), and `Simulation.<key>` for every key in [Settings](Settings#holds-and-bodies) and
[Advanced settings](Advanced-Settings). Please use `save` 0 for simulation changes your mod makes for its own scenes,
and leave the window's own settings to the player, so their choices are kept.

From F.A.P.S 1.0.6, these are keys too. They come after every setting that was listed before (so a
setting's number in `setting_info` is still what it was): `Simulation.FaceChoice` and `Simulation.FaceGentle` in the
group "Advanced: faces", then stages moving on, what the HUD switch hides, where F.A.P.S's keys show, the free camera's two, exact alignment, looping and the
MMD cameras' four in the group "Settings", then first person's in the group "First person", then the close-character switch in "Settings". An older F.A.P.S answers
0 for them.

| Key | Range (default) | |
| --- | --- | --- |
| `Simulation.FaceChoice` | 0 to 2 (0) | How a scene's expressions show: 0 as it says, 1 softer, 2 gentle (see [Your choice of faces](Expressions#your-choice-of-faces)) |
| `Simulation.FaceGentle` | 0.1 to 1 (0.5) | How strong 1 and 2 are |
| `Settings.AutoNext` | 0 to 2 (0) | Stages that wait for their button move on by themselves in packs the player plays: 0 never, 1 after `AutoNextLaps` times round, 2 after `AutoNextSeconds`. Scenes your mod plays keep waiting |
| `Settings.AutoNextLaps`, `Settings.AutoNextSeconds` | 1 to 50 (3), 1 to 600 (15) | |
| `Settings.HudHidesGame`, `Settings.HudHidesNext`, `Settings.HudHidesNotes` | 0 or 1 (1, 0, 0) | What `Settings.HideGameHud` takes out of the picture while it is 1: the game's HUD, the Next button, F.A.P.S's notes. The line of camera keys goes with `Settings.ShowCameraHint` at 0. While `Settings.HideGameHud` is 0, all of it shows |
| `Settings.KeysPage` | 0 to 2 (0) | F.A.P.S's keys in its first window: 0 shown only when the emergency key opened it, 1 shown, 2 hidden |
| `Settings.FreeCameraSpeed`, `Settings.FreeCameraSensitivity` | 0.25 to 4 (1), 0.1 to 5 (1) | The free camera's |
| `Settings.ExactAlignment` | 0 or 1 (0) | Everyone moves exactly as the animation has them: the pack's holds, hands reaching partners and keeping limbs out of the body are off (see [Exact alignment](Play-Window#exact-alignment)). It counts for the scenes your mod plays too. Holds you add with `add_hold` or `hold_character` still hold |
| `Settings.LoopPacks` | 0 or 1 (0) | Packs the player plays from F.A.P.S's own windows go round smoothly until stopped, unless the player gave a pack its own. Scenes your mod plays never do: they end, and you are told, as always |
| `Settings.MmdCameraCorrect` | 0 or 1 (0) | MMD cameras are corrected, for those that film too low or too high (see [When it films too low or too high](MMD-Motions-and-Cameras#when-it-films-too-low-or-too-high)). This and the next two are what every pack shares: a pack the player gave its own in the Play window keeps that, and no setting tells of it |
| `Settings.MmdCameraAuto` | 0 or 1 (1) | The correction is worked out from the dance and the cast; 0 leaves the offset alone |
| `Settings.MmdCameraOffset` | -60 to 60 cm (0) | The camera, and what it looks at, raised or lowered by that much |
| `Settings.MmdCameraLens` | 0 or 1 (1) | MMD cameras film through their own field of view, shot by shot, and the game's is back when they let go. 0: the game's stays, and they move nearer or further instead. `Settings.GameFieldOfView` counts only where the game's own can't be read |
| `Settings.FirstPerson` | 0 or 1 (0) | First person is asked for. It has the view while a scene plays with the free camera and its role has someone in it |
| `Settings.FirstPersonRole` | 0 to 16 (0) | Whose eyes: 0 the role the player is cast in (the first role cast when they are not in the scene), or a role's number from 1 |
| `Settings.FirstPersonHeadTracking` | 0 or 1 (1) | 1 head tracking, 0 a level horizon |
| `Settings.FirstPersonTurnWithHead` | 0 or 1 (1) | Level horizon: the view turns round with the character |
| `Settings.FirstPersonEyeUp`, `Settings.FirstPersonEyeForward`, `Settings.FirstPersonEyeSide` | -100 to 100 cm (0) | Where the eye sits from the character's own eyes, in the head's own directions |
| `Settings.FirstPersonSensitivity` | 0 to 10 (1) | The mouse's |
| `Settings.FirstPersonInvertY` | 0 or 1 (0) | |
| `Settings.FirstPersonLookYaw` | 0 to 180 degrees (90) | How far the look may turn from the head's straight ahead |
| `Settings.FirstPersonLookPitch` | 0 to 90 degrees (60) | |
| `Settings.FirstPersonSmoothing` | 0 to 0.5 seconds (0) | |
| `Settings.FirstPersonAboveFloor` | 0 or 1 (1) | |
| `Settings.FirstPersonFloorMargin` | 0 to 100 cm (5) | |
| `Settings.FirstPersonHideHeadgear` | 0 or 1 (1) | The viewer's own headgear is hidden while first person has the view |
| `Settings.FirstPersonHideHead` | 0 or 1 (0) | A trial: their head, hair and face too |
| `Settings.KeepCloseCharacters` | 0 or 1 (1) | Asks the game not to hide characters the free camera comes close to (see [Close characters](Cameras-and-Shots#close-characters)) |

## Spots and faces

**SDK 2.** Each copies the name into `out` and returns 1; 0 past the end.

| Call | |
| --- | --- |
| `uint32_t spot_count(void)`, `int spot_name(index, out, capacity)` | The [32 body spots](Holds#the-32-spots) by id: `"r_hand"`, `"l_ankle"`, `"chest"`... |
| `uint32_t face_count(void)`, `int face_name(index, out, capacity)` | The [18 faces](Expressions#the-faces): `"happy"`, `"mouth open"`... |

## Holds (live)

**SDK 2.** Holds added to the scene playing, between its roles.

| Call | |
| --- | --- |
| `uint32_t add_hold(holder_role, holder_spot, held_role, held_spot, blend_in, seconds, strength)` | The holder's spot (a hand, or any part) holds the held one's, coming in over `blend_in` seconds, for `seconds` (0 or less: till released), as firmly as `strength` (0 to 1). The holder leads, as in the Studio. Returns the hold's id, 0 when it could not be added |
| `int release_hold(id, blend_out)` | Lets one go over `blend_out` seconds |
| `int release_holds(blend_out)` | Every hold added; returns how many |
| `uint32_t hold_count(void)` | Every hold of the scene now, the pack's too |
| `int hold_info(index, FapsHoldInfo*)` | One of them. Set `size` first |

## Faces (live)

**SDK 2.**

| Call | |
| --- | --- |
| `uint32_t add_expression(role, face, strength, fade_in, seconds, fade_out, play)` | A face of `face_name`'s on a role, at `strength` (0 to 1), fading in and out over those seconds, for `seconds` (0 or less: till removed), playing its own motion when `play`. Returns its id, 0 when it could not be added |
| `int remove_expression(id, fade_out)` | |
| `int clear_expressions(role, fade_out)` | A role's, or -1 for everyone's; returns how many |

## Sections

**SDK 2.**

| Call | |
| --- | --- |
| `uint32_t section_count(void)` | The scene's sections |
| `int section_name(index, out, capacity)` | |
| `int go_to_section(name)` | Jumps to one by its name or its button's wording |

## Simulated bodies

**SDK 2.** `int body_state(role, FapsBodyState*)`: a role's simulated body now. Set `size` first.

## Compatibility

**SDK 2.** `uint32_t compatibility(out, capacity)`: the optional mods F.A.P.S works with, as text, one per line ("Two Reasons
body physics: loaded - it springs from the pose FAPS gives each character, holds and all."). Returns the length it needs
with its ending zero, and copies it when `capacity` is enough.

## Camera

**SDK 3.** While a scene plays with the free camera (`Settings.FreeCamera`), F.A.P.S has the view and gives it to
whoever directs it: the player (moving or looking), a mod's rig, a placed shot, or the pack's MMD camera, in that order.
See [Cameras and shots](Cameras-and-Shots). The player always comes first, so your rig waits while they fly and takes
the view back once they leave it still (`Settings.CameraTakeBack`).

From F.A.P.S 1.0.6 the player may also watch in first person, through a role's own eyes
(`Settings.FirstPerson`). That is their own choice, so it goes ahead of everything: while it has the view `who` is
`FAPS_CAMERA_POV` (5), `FAPS_EVENT_CAMERA` carries 5, and a rig, a cut or a shot waits until they leave it. A mod that
switches on `who` should take 5 as it takes `FAPS_CAMERA_USER`: the view is the player's. Every other value, and
everything the calls below return, is as it was.

| Call | |
| --- | --- |
| `int camera_state(FapsCameraState*)` | Who has the view and where it is. 1 while a scene plays with the free camera; 0 otherwise (`who` is then `FAPS_CAMERA_GAME`). Set `size` first |
| `int set_camera(const FapsCameraRig*)` | Directs the view with your rig until `release_camera`, ahead of the pack's shots and MMD camera. Call it again to move it. Set by `size`. 1 when taken. A rig set before a scene opens directs it from its start |
| `int release_camera(glide)` | Ends your rig and any cut; the view glides back over `glide` seconds |
| `int cut_to_shot(name_or_number, seconds)` | Shows a placed shot of the pack playing - by name or number from 1, a cue or not - for `seconds` (0 or less: its own length). 1 when there is such a shot |
| `int add_shot_here(name, at_seconds, length)` | Adds a placed shot to the pack playing, standing where the view is now and looking at whoever is in front of it, as the Studio's + Shot does. Returns its number, 0 if none. It is in the pack from the next time the pack opens |

```c
enum { FAPS_CAMERA_GAME = 0, FAPS_CAMERA_USER = 1, FAPS_CAMERA_MMD = 2, FAPS_CAMERA_SHOT = 3, FAPS_CAMERA_MOD = 4,
       FAPS_CAMERA_POV = 5 };  /* 5: first person, from 1.0.6 */
typedef struct FapsCameraState {
    uint32_t size;
    int32_t live;                 /* a scene plays and F.A.P.S has the view */
    int32_t who;                  /* FAPS_CAMERA_* */
    int32_t shot;                 /* the placed shot showing, from 1; 0 for none */
    int32_t waiting;              /* while the player has it: who takes it back, 0 for no one */
    float take_back_in;           /* and in how many seconds, if they leave it still */
    float mmd_frame;              /* the MMD camera's frame while it directs, 30 a second */
    float eye[3], forward[3], up[3];  /* the view now: the game's world, metres; unit vectors */
    char shot_name[64], mmd_camera[64];
} FapsCameraState;
typedef struct FapsCameraPoint {
    void* actor;                  /* any character, in the scene or not; null: fixed in the world at `offset` */
    const char* spot;             /* a body spot (spot_name) or "feet"; null or "" is "feet" */
    float offset[3];              /* metres to their left, up and back; the world position when fixed */
} FapsCameraPoint;
typedef struct FapsCameraRig {
    uint32_t size;
    FapsCameraPoint eye, target;  /* where it stands, and what it looks at */
    float glide;                  /* seconds it glides over from the view before; 0 cuts */
    float lag;                    /* seconds it trails what it follows; 0 keeps exactly with it */
} FapsCameraRig;
```

A point on a character in the scene sits on their body as the scene poses it. A character outside the scene (the
player when not cast, a passer-by) has their spots taken from where they stand and the way they face, at a person's
heights. A rig keeps about a metre from faces (the game hides characters nearer than 0.8 m; 0.3 m while
`Settings.KeepCloseCharacters` is on and seen to work) and stays above the scene's ground. The events `FAPS_EVENT_CAMERA`, `FAPS_EVENT_SHOT` and `FAPS_EVENT_CAMERA_CUT`
tell you when the view changes hands, a shot begins and an MMD camera cuts ([SDK events](SDK-Events)).

The [actions](Actions) `camera.shot` and `camera.free` do the same as `cut_to_shot` and `release_camera` from a pack's
timeline or a stage's trigger.

## Carried objects

**SDK 3.** Whatever the game hangs on a character's carrying bones - a sheathed sword, a shield, what a hand holds - put
somewhere else while the scene plays. See [Carried objects](Carried-Objects).

| Call | |
| --- | --- |
| `uint32_t attach_object(carrier_role, object, holder_role, to, move, turn, blend_in, seconds)` | Role `carrier_role`'s carrying bone `object` (`carry_name`) put on role `holder_role`'s `to` - a carrying bone of theirs (a hand's `"r_grip"` holds it as the game holds a drawn weapon) or a body spot (`spot_name`) - `move` metres and `turn` degrees (yaw, pitch, roll) from it in that part's own axes (null for none), coming in over `blend_in` seconds, for `seconds` (0 or less: till released). Returns its id, 0 when it could not be added |
| `int release_object(id, blend_out)` | Lets one go back to where it hangs over `blend_out` seconds |
| `int release_objects(blend_out)` | Every one added; returns how many |
| `int move_object(id, move, turn, size)` | Puts one added elsewhere on its part: `move` metres and `turn` degrees from it as in `attach_object` (null for none), drawn at `size` (1 as the game draws it, 0.1 to 5) |
| `uint32_t carry_count(void)`, `int carry_name(index, out, capacity)` | The carrying bones by id: `"r_grip"`, `"l_grip"`, `"back_r"`, `"back_l"`, `"hip_l"`, `"hip_r"`... |

A pack's own carried objects are its `attachments` ([pack.json](Packs#the-packjson-format)).

## Screen effects

**SDK 3.** Fades, flashes, colour, blur and focus over the game's picture while a scene plays, beyond the pack's own.
See [Screen effects](Screen-Effects). **Settings > Screen effects** off turns them all off.

```c
typedef struct FapsScreenEffect {
    uint32_t size;        /* sizeof(FapsScreenEffect) */
    const char* kind;     /* "fade", "saturation", "hue", "tint", "exposure", "contrast", "warmth", "blur", "focus",
                             "aberration", "vignette" or "bars" */
    float amount;         /* as the kind takes it */
    float colour[3];      /* a fade's or a tint's colour, 0 to 1 */
    uint32_t role;        /* a focus: on whom */
    const char* spot;     /* and which part (spot_name); null for the head */
    float radius;         /* and how many metres around it stay sharp; 0 for 0.3 */
    float fade_in, fade_out;
} FapsScreenEffect;
```

| Call | |
| --- | --- |
| `uint32_t add_screen_effect(effect, seconds)` | From now for `seconds` (0 or less: till removed), fading in and out as `effect` says. Amounts are as in [Screen effects](Screen-Effects#the-effects): a fade or tint 0 to 1, saturation and contrast times, hue degrees, exposure stops, warmth -1 to 1, blur and focus percent of the screen, bars a share of its height each. Returns its id, 0 when it could not be added |
| `int remove_screen_effect(id, fade_out)` | Fades one out over `fade_out` seconds |
| `int clear_screen_effects(fade_out)` | Every one added; returns how many |
| `uint32_t screen_effect_count(void)`, `int screen_effect_name(index, out, capacity)` | The kinds by id |

A flash of white from a mod:

```c
FapsScreenEffect flash = {sizeof flash, "fade", 1.f, {1.f, 1.f, 1.f}, 0, NULL, 0.f, .05f, .35f};
api->add_screen_effect(&flash, .4f);
```

A pack's own screen effects are its `effects` ([pack.json](Packs#the-packjson-format)).

## Walking along (SDK 4)

**SDK 4** (F.A.P.S 1.0.4). Scenes for a mod that wants F.A.P.S's bodies and holds while the player just
plays the game: the player keeps their keys, mouse, camera and HUD, the scene's characters are drawn where the game
has them, and the player can hold a hand from outside the scene. Made for the Hold Hands example (take an NPC's hand
from the interaction prompt and walk off together), and open to anyone.

```c
enum { FAPS_PLAY_PLAYER_FREE = 1u, FAPS_PLAY_WALK_ALONG = 2u };
typedef struct FapsPlayOptions { uint32_t size; uint32_t flags; } FapsPlayOptions;
enum { FAPS_HOLD_REACH = 1u };
#define FAPS_OUTSIDE 0xFFFFFFFFu
typedef void (FAPS_CALL *FapsFrame)(void* user, float seconds);
```

| Call | |
| --- | --- |
| `int play_pack_ex(pack, actors, count, const FapsPlayOptions*)` | As `play_pack`, with options (null is `play_pack`). `FAPS_PLAY_PLAYER_FREE`: the scene never takes the player, whatever HoldPlayer and FreeCamera say, and its trigger prompt doesn't show (the trigger key still works). `FAPS_PLAY_WALK_ALONG`: each role is drawn where the game has its character, facing their way; nobody is moved to a mark or back at the end; every clip plays in place; the ending is a stay. NPCs' own AI is held while they're cast, as always |
| `int set_rate(double rate)` | How fast the scene plays from now, on top of everything it says itself: 0.1 to 4, 1 as authored. 0 with no scene. It never jumps: call it every frame if you like |
| `uint32_t hold_character(role, spot, actor, actor_spot, blend_in, seconds, strength, flags)` | A hold whose holder is outside the scene: `actor` (the player, say) at `actor_spot` holds the role's `spot`, read each frame from the game's own pose of them. The role's arm reaches; its body stays where its animation has it, but for a small tug when the arm can't reach. `FAPS_HOLD_REACH`: the holder's arm reaches too, to half way, posed alone over the game's own pose of the rest of them. Returns its id (`release_hold`, `hold_info` with `holder_role` `FAPS_OUTSIDE`), 0 when it can't be: a child on either side, someone cast in the scene, unknown spots, no scene |
| `int castable(void* actor)` | Whether F.A.P.S would cast them: 1 yes; 0 never (a child by the game's files, their id or their body; somebody a child's height of whom nothing says they are grown; not a person; the player; gone); -1 not known yet: someone the game's files don't have (a character another mod makes up as the game runs) has to be drawn and measured first, so ask again in a moment, or for some ten seconds if they are very small. Everyone else is known at once. Cheap, cached. Never 1 for a child. The answer is for who is there now: the game gives the address of someone gone to the next character it brings in, so ask before each scene |
| `int character_place(void* actor, float place[3], float* yaw)` | Where the game has a character: world metres, y up, and the way they face (radians, facing (-sin, 0, -cos)); `yaw` may be null. 0 when it can't be read. Game thread |
| `int step_character(void* actor, const float place[3], float yaw)` | A short step for an NPC cast in a walk-along scene: to `place` (its height is ignored; the game's gravity keeps them on stairs and slopes), facing `yaw`, at most 0.6 m from where the game has them, once a frame, only if the game drew them a moment ago. 0 when refused. Game thread: call it from a frame listener |
| `int add_frame_listener(FapsFrame, void* user)` | Called once a frame on the game's thread, before anyone is posed, with `seconds` since the last call. Anything of the SDK may be called from it. The same callback and user are one listener; 16 at most |
| `int remove_frame_listener(FapsFrame, void* user)` | |

Holds and faces added while a scene plays (`add_hold`, `hold_character`, `add_expression`) keep their time in real
seconds while the scene runs: a stage going round or a speed set with `set_rate` neither cuts nor stretches them.

For testing in game, `[Debug] StepNpcs=0` in `Settings.ini` refuses every `step_character`.

## Plain exports

```c
typedef int (FAPS_CALL *Faps_Trigger_t)(void);
typedef int (FAPS_CALL *Faps_TriggerNamed_t)(const char* section_or_button);
typedef int (FAPS_CALL *Faps_IsWaiting_t)(void);
```

Exported by name from `FAPS.asi`, for scripts and other languages. See [quick start](SDK-Quick-Start#plain-exports).
