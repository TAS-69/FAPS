/* FAPS SDK 4 - Framework for Animation and Posing Systems. Zero-Clause BSD.
 *
 * Plays packs, presses their triggers and adds actions to their timelines, from another mod in the same Crimson Desert
 * process. Resolve Faps_GetApi from the loaded FAPS.asi; there is nothing to link.
 *
 * The three plain exports at the end do the common things without the table, for scripts and other languages.
 *
 * SDK 2 (FAPS 1.0) adds, at the end of the table: every setting by name, holds and face expressions added to the scene
 * while it plays, the scene's holds, sections and simulated bodies, body spots and faces by name, listeners that choose
 * their events and hear holds begin and end. Faps_GetApi(1) still answers with the same table: a mod built against SDK 1
 * reads only its first part. Check `size` before using a call of a later SDK.
 *
 * SDK 3 (FAPS 1.0.2) adds the camera: who has the view and where it is, cuts to a pack's placed shots, rigs of your own
 * that stand anywhere and follow or look at anyone, a shot made from the view now, and events when the view changes
 * hands, a shot begins and an MMD camera cuts. And carried objects: whatever the game hangs on a character's carrying
 * bones (a sheathed sword, a shield, what a hand holds) put on a hand or any part of them or of someone else.
 * Faps_GetApi(1) and (2) answer with the same table.
 *
 * SDK 4 (FAPS 1.0.4) adds scenes that leave the player to the game and walk along with their cast, a hold whose
 * holder is a character outside the scene (the player taking someone's hand, their arm reaching too), the scene's
 * speed, whether F.A.P.S would cast a character, where a character stands, a short step for an NPC walking along, and
 * a listener called once a frame. Faps_GetApi(1), (2) and (3) answer with the same table. */
#ifndef FAPS_H
#define FAPS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FAPS_VERSION 4u
#define FAPS_CALL __cdecl

/* Called on the game's thread. `actor` is the character (null if they have left), `undo` is 0 to do it and 1 to put it
 * back when the scene ends. Strings are UTF-8 and valid only during the call. */
typedef void (FAPS_CALL *FapsAction)(void* user, void* actor, const char* value, const char* extra, int undo);

/* Strings are UTF-8, empty when there is nothing to name, and cut short rather than overrun. */
typedef struct FapsState {
    uint32_t size;
    int32_t open, playing, finished;
    int32_t waiting;                          /* a section waits for its trigger */
    int32_t pending;                          /* it was triggered and the loop is playing out */
    int32_t section;                          /* -1 without sections */
    double time, duration;
    char pack_id[64], pack_name[128];
    char section_name[64];
    char button[64];                          /* the label its author gave the trigger, such as "Go on" */
} FapsState;

enum {
    FAPS_EVENT_OPENED = 1,    /* a scene began */
    FAPS_EVENT_SECTION = 2,   /* it entered another section */
    FAPS_EVENT_WAITING = 3,   /* the section now waits for its trigger: show your own button */
    FAPS_EVENT_TRIGGERED = 4, /* the trigger was pressed, by anyone: hide it again */
    FAPS_EVENT_FINISHED = 5,  /* it played to its end */
    FAPS_EVENT_CLOSED = 6,    /* it was stopped or replaced */
    /* SDK 2, only to listeners added with add_event_listener that chose them. */
    FAPS_EVENT_HOLD_BEGAN = 7,  /* a hold took hold; detail: the hold's number (its pack's from 1) or added id */
    FAPS_EVENT_HOLD_ENDED = 8,  /* a hold let go; detail as above */
    FAPS_EVENT_CUT = 9,         /* a role's animation cut away and its body started again from it; detail: role from 1 */
    FAPS_EVENT_STUCK = 10,      /* a role's holds could not close and its body started again; detail: role from 1 */
    /* SDK 3, likewise. */
    FAPS_EVENT_CAMERA = 11,     /* the view changed hands; detail: who has it now (FAPS_CAMERA_*) */
    FAPS_EVENT_SHOT = 12,       /* a placed shot began (the timeline's, or a cut to one); detail: the shot from 1 */
    FAPS_EVENT_CAMERA_CUT = 13  /* the pack's MMD camera cut to another of its shots; detail: the MMD frame (30 a second) */
};
/* Called on the game's thread, with nothing of FAPS held: any function here may be called from it. */
typedef void (FAPS_CALL *FapsListener)(void* user, uint32_t event, const FapsState* state);
/* SDK 2: the same with the event's detail (see the events). */
typedef void (FAPS_CALL *FapsEventListener)(void* user, uint32_t event, uint32_t detail, const FapsState* state);
#define FAPS_EVENT_BIT(event) (1u << (event))

/* One pack of the library. */
typedef struct FapsPackInfo {
    uint32_t size;
    char id[64], name[128], author[64];
    uint32_t roles, clips, sounds, sections, locks;
    double duration;
} FapsPackInfo;

typedef struct FapsCharacter {
    void* actor;
    uint32_t key;               /* the game's key for who they are */
    char name[64], id[96];      /* readable, and the game's own name */
    float distance;
    int32_t player;
} FapsCharacter;

/* 1 is the game's. `calves` is SDK 2's: a struct of SDK 1's size (without it) is still read and written. */
typedef struct FapsBody { uint32_t size; float chest, waist, hips, thighs, arms; float calves; } FapsBody;

typedef struct FapsActionInfo {
    char id[64], label[64], group[32];
    int32_t available;
} FapsActionInfo;

enum { FAPS_PART_BODY, FAPS_PART_OUTFIT, FAPS_PART_UNDERWEAR, FAPS_PART_GEAR, FAPS_PART_OTHER };
typedef struct FapsPart { char name[64]; int32_t visible, group; } FapsPart;

enum { FAPS_WINDOW_MAIN, FAPS_WINDOW_PLAY, FAPS_WINDOW_STUDIO, FAPS_WINDOW_SETTINGS };

/* SDK 2 */
enum { FAPS_SETTING_SWITCH = 0, FAPS_SETTING_NUMBER = 1 };
/* One setting. Keys: "Settings.<key>" for the window's own (InterfaceSize, Volume, AudioOffset, Partners, HoldPlayer,
 * FreeCamera, HideGameHud, ShowCameraHint, FadeWhilePlaying, FadeOpacity, MmdCamera, GameFieldOfView, PackShots,
 * ScreenEffects, CameraTakeBack, CastReach, BlockGameInput) and "Simulation.<key>" for holds, bodies and everything
 * under Advanced ([Simulation] in bin64\FAPS\Settings.ini, over the shipped FAPS.ini).
 * From 1.0.6, also "Settings.<key>" for first person - FirstPerson, FirstPersonRole (0 the player's own role, or a
 * role's number), FirstPersonHeadTracking, FirstPersonTurnWithHead, FirstPersonEyeUp, FirstPersonEyeForward and
 * FirstPersonEyeSide (centimetres), FirstPersonSensitivity, FirstPersonInvertY, FirstPersonLookYaw and
 * FirstPersonLookPitch (degrees), FirstPersonSmoothing (seconds), FirstPersonAboveFloor, FirstPersonFloorMargin
 * (centimetres), FirstPersonHideHeadgear, FirstPersonHideHead - and KeepCloseCharacters. They are listed after every
 * setting that was there before, in the group "First person"; an older F.A.P.S answers 0 for them.
 * ExactAlignment (everyone as the animation has them, whoever plays the scene; holds added through this interface
 * stay) and LoopPacks (packs the player plays from F.A.P.S's own windows go round until stopped; never a scene a mod
 * plays) are from 1.0.6 too, in the group "Settings". So are AutoNext (stages move on by themselves in scenes
 * the player plays: 0 with Next as ever, 1 after AutoNextLaps times round, 2 after AutoNextSeconds), HudHidesGame,
 * HudHidesNext and HudHidesNotes (what HideGameHud takes out of the picture: the game's HUD, 1 as made, the Next
 * button and what F.A.P.S says over the picture, 0 as made; ShowCameraHint at 0 is the line of camera keys, and none of
 * them counts with HideGameHud at 0), KeysPage (F.A.P.S's keys in its first window: 0 only when the emergency key
 * opened it, 1 shown, 2 hidden), FreeCameraSpeed and FreeCameraSensitivity (1 as made), MmdCameraCorrect (MMD cameras
 * corrected), MmdCameraAuto (worked out from the dance and the cast), MmdCameraOffset (centimetres, -60 to 60) and
 * MmdCameraLens (MMD cameras film through their own field of view, shot by shot; GameFieldOfView counts only where the
 * game's own can't be read); and
 * Simulation.FaceChoice (0 faces as the scene says, 1 softer, 2 gentle) with Simulation.FaceGentle (how strong those
 * two are, 0.1 to 1). */
typedef struct FapsSettingInfo {
    uint32_t size;
    char key[64], label[64], group[48];
    int32_t kind;                 /* FAPS_SETTING_SWITCH (0 or 1) or FAPS_SETTING_NUMBER */
    double low, high, fallback, value;
} FapsSettingInfo;

/* A hold of the scene now: its pack's, numbered from 1, or one added with add_hold, by its id. */
typedef struct FapsHoldInfo {
    uint32_t size;
    uint32_t id;
    int32_t added;                /* 1 for one added with add_hold */
    uint32_t holder_role, held_role;
    char holder_spot[32], held_spot[32], label[64];
    float share;                  /* how far it is on, 0 to 1 */
    float gap;                    /* metres between the parts' surfaces now; NaN while it is not holding */
} FapsHoldInfo;

/* A role's simulated body now. */
typedef struct FapsBodyState {
    uint32_t size;
    int32_t simulated, leads, held;
    float support;                /* how much of its weight the floor carries, 0 to 1 */
    float drift;                  /* metres its furthest joint is from its animation */
    float hips_offset;            /* metres its hips are from its animation's */
} FapsBodyState;

/* SDK 3: who has the view while a scene plays with the free camera. */
enum {
    FAPS_CAMERA_GAME = 0,   /* the game's own camera: no scene, or the free camera is off */
    FAPS_CAMERA_USER = 1,   /* the player flies it (mouse, WASD); a director takes it back once it is left still */
    FAPS_CAMERA_MMD = 2,    /* the pack's MMD camera */
    FAPS_CAMERA_SHOT = 3,   /* a placed shot of the pack */
    FAPS_CAMERA_MOD = 4,    /* a mod's rig (set_camera) */
    FAPS_CAMERA_POV = 5     /* first person: a role's own eyes, riding their head (Settings.FirstPerson); the player's own
                               choice, so it goes ahead of a rig, a shot and the MMD camera. From F.A.P.S 1.0.6 */
};
typedef struct FapsCameraState {
    uint32_t size;
    int32_t live;                 /* a scene plays and FAPS has the view */
    int32_t who;                  /* FAPS_CAMERA_* */
    int32_t shot;                 /* the placed shot showing, from 1; 0 for none */
    int32_t waiting;              /* while the player has it: who takes it back (FAPS_CAMERA_*), 0 for no one */
    float take_back_in;           /* and in how many seconds, if they leave it still */
    float mmd_frame;              /* the MMD camera's frame while it directs, 30 a second */
    float eye[3], forward[3], up[3];  /* the view now: the game's world, metres; unit vectors */
    char shot_name[64], mmd_camera[64];
} FapsCameraState;

/* A point a rig stands at or looks at: on a character - any actor, in the scene or not - at a body spot (spot_name,
 * or "feet" for where they stand), `offset` metres to their left, up and back; or, with a null actor, fixed in the
 * world at `offset`. Spots of characters outside the scene are taken from where they stand, at a person's heights. */
typedef struct FapsCameraPoint {
    void* actor;
    const char* spot;
    float offset[3];
} FapsCameraPoint;
/* SDK 3: a screen effect over the game's picture (add_screen_effect). Set size to sizeof(FapsScreenEffect). */
typedef struct FapsScreenEffect {
    uint32_t size;
    const char* kind;     /* "fade", "saturation", "hue", "tint", "exposure", "contrast", "warmth", "blur", "focus",
                             "aberration", "vignette" or "bars" (screen_effect_name) */
    float amount;         /* as the kind takes it: a fade or tint 0 to 1, saturation and contrast times, hue degrees,
                             exposure stops, warmth -1 to 1, blur and focus a share of the screen in percent, bars a share
                             of the screen's height each */
    float colour[3];      /* a fade's or a tint's colour: red, green, blue, 0 to 1 */
    uint32_t role;        /* a focus: on whom */
    const char* spot;     /* and on which part (spot_name); null for the head */
    float radius;         /* and how many metres around it stay sharp; 0 for 0.3 */
    float fade_in, fade_out;
} FapsScreenEffect;

typedef struct FapsCameraRig {
    uint32_t size;
    FapsCameraPoint eye, target;
    float glide;                  /* seconds it glides over from the view before; 0 cuts */
    float lag;                    /* seconds it trails what it follows; 0 keeps exactly with it */
} FapsCameraRig;

/* Your way of doing an outfit action; see register_handler. Called on the game's thread. */
typedef int (FAPS_CALL *FapsHandler)(void* user, void* actor, const char* action, const char* value, const char* extra, int undo);

/* SDK 4: how play_pack_ex plays a pack. */
enum {
    FAPS_PLAY_PLAYER_FREE = 1u,  /* the scene never takes the player: keys, mouse, camera and HUD stay the game's, and no
                                    F.A.P.S trigger prompt shows - whatever HoldPlayer and FreeCamera say */
    FAPS_PLAY_WALK_ALONG = 2u    /* each role is drawn where the game has its character now, facing their way: no marks,
                                    nobody moved at the start or taken back at the end, clips' steady travel taken out */
};
typedef struct FapsPlayOptions { uint32_t size; uint32_t flags; } FapsPlayOptions;
/* SDK 4: hold_character's flags. REACH: the outside character's arm reaches too - F.A.P.S poses that arm alone over the
 * game's own animation, and the two hands meet between them. */
enum { FAPS_HOLD_REACH = 1u };
#define FAPS_OUTSIDE 0xFFFFFFFFu  /* FapsHoldInfo.holder_role of a hold_character hold */
/* SDK 4: called on the game's thread once a frame, before F.A.P.S poses anyone; `seconds` since the last. */
typedef void (FAPS_CALL *FapsFrame)(void* user, float seconds);

typedef struct FapsApi {
    uint32_t size, version;

    /* An action pack authors can choose by its label. `id` is yours and permanent, such as "mymod.lights"; the prefixes
     * "part." and "hexappeal." are taken. `value_label` names the value it takes, or is empty for none. 1 on success. */
    int (FAPS_CALL *register_action)(const char* id, const char* label, const char* group, const char* value_label,
                                     FapsAction callback, void* user);
    int (FAPS_CALL *unregister_action)(const char* id);

    /* Plays a pack of the library by its id or name. `actors` gives one character for each role, in order; null or a
     * short list leaves the rest empty. Any thread. 1 when it starts. Someone who may not be cast (`castable`) is left
     * out here as everywhere, their role empty; someone F.A.P.S has not measured yet is waited for, up to 12 seconds, and
     * nothing is done with them till then. */
    int (FAPS_CALL *play_pack)(const char* id_or_name, void* const* actors, uint32_t count);

    /* Presses the trigger the scene waits for, exactly as the on-screen button and key do. Any thread. 1 when something
     * was waiting. */
    int (FAPS_CALL *trigger)(void);
    /* The same, but only when the waiting section has this name or button label, in any case. 0 otherwise. */
    int (FAPS_CALL *trigger_named)(const char* section_or_button);
    void (FAPS_CALL *stop)(void);

    /* Set state->size first. */
    int (FAPS_CALL *get_state)(FapsState* state);
    void* (FAPS_CALL *player)(void);

    /* Tells you what happens to the scene. The same callback and user together are one listener. 1 on success. */
    int (FAPS_CALL *add_listener)(FapsListener callback, void* user);
    int (FAPS_CALL *remove_listener)(FapsListener callback, void* user);

    /* Hides FAPS's own on-screen trigger button while your mod shows one; `owner` is any name of yours. Its key and
     * panels keep working. Show it again when you no longer offer yours. */
    int (FAPS_CALL *show_prompt)(const char* owner, int shown);
    /* ---- Below: the rest of FAPS. Every call may come from any thread unless it says otherwise. ---- */

    /* Library. Packs are named by their id, or by their name when no id matches. */
    uint32_t (FAPS_CALL *pack_count)(void);
    int (FAPS_CALL *pack_info)(uint32_t index, FapsPackInfo* info);            /* set info->size first */
    /* The whole pack as JSON, the format of pack.json: roles, clips, sounds, actions, sections, locks. Returns the length
     * it needs with its ending zero, and copies it when `capacity` is enough; 0 when there is no such pack. */
    uint32_t (FAPS_CALL *get_pack_json)(const char* pack, char* buffer, uint32_t capacity);
    /* Replaces a pack with JSON of the same form; its id stays. Studio shows it unless it has unsaved edits there. */
    int (FAPS_CALL *set_pack_json)(const char* pack, const char* json);
    /* New packs and copies. The new id is written to `id_out` when given. */
    int (FAPS_CALL *new_pack)(const char* name, char* id_out, uint32_t capacity);
    int (FAPS_CALL *duplicate_pack)(const char* pack, char* id_out, uint32_t capacity);
    int (FAPS_CALL *remove_pack)(const char* pack);                            /* moved to bin64\FAPS\Removed */
    /* Reading files blocks while it works; call these from a thread of your own, never the game's. UTF-8 paths. */
    int (FAPS_CALL *import_files)(const char* const* paths, uint32_t count, int together, char* id_out, uint32_t capacity);
    int (FAPS_CALL *install_pack)(const char* fapspack_path, char* id_out, uint32_t capacity);
    int (FAPS_CALL *export_pack)(const char* pack, const char* fapspack_path);
    int (FAPS_CALL *add_animation)(const char* pack, const char* path, int32_t role, float at_seconds);
    int (FAPS_CALL *add_game_clip)(const char* pack, const char* archive_path, int32_t role, float at_seconds);
    int (FAPS_CALL *add_sound)(const char* pack, const char* path, float at_seconds);
    /* Locks the holds a pack's animations already have, as Studio's Find holds does. Returns how many were added. */
    int (FAPS_CALL *find_holds)(const char* pack);

    /* Playback. */
    int (FAPS_CALL *open_pack)(const char* pack, void* const* actors, uint32_t count);  /* ready, not playing */
    void (FAPS_CALL *pause)(void);
    void (FAPS_CALL *resume)(void);
    void (FAPS_CALL *seek)(double seconds);
    int (FAPS_CALL *set_cast)(uint32_t role, void* actor);                    /* who may be cast: as for play_pack */

    /* Windows: FAPS_WINDOW_MAIN, _PLAY, _STUDIO or _SETTINGS. */
    int (FAPS_CALL *show_window)(uint32_t window, int shown);
    int (FAPS_CALL *window_shown)(uint32_t window);
    int (FAPS_CALL *choose_pack)(const char* pack);                           /* the pack Play and Studio show */

    /* Characters within `metres` of the player, the player first. Returns how many there are; fills up to `capacity`. */
    uint32_t (FAPS_CALL *nearby)(float metres, FapsCharacter* out, uint32_t capacity);
    /* How full a body is beyond its skeleton, remembered for each character by the game's name for them (FapsCharacter.id). */
    int (FAPS_CALL *get_body)(const char* character, FapsBody* body);
    int (FAPS_CALL *set_body)(const char* character, const FapsBody* body);

    /* Outfits. Actions are those a pack's timeline offers: "outfit.hide", "outfit.underwear", "outfit.gear",
     * "outfit.all" (those three in turn and the rest, from 1.0.6), "outfit.wear", "part.hide", "part.show", Hex
     * Appeal's, and other mods'. run_action does one at once, outside any scene, on the game's next frame. What takes
     * something off a person or changes what they wear is never done to someone who may not be cast (`castable`): 0
     * then. For someone not measured yet it is 1 and waits, up to 10 seconds, until F.A.P.S knows. */
    uint32_t (FAPS_CALL *actions)(FapsActionInfo* out, uint32_t capacity);
    int (FAPS_CALL *run_action)(const char* action, void* actor, const char* value, const char* extra);
    /* What a character wears and carries, by the game's part names. Returns how many; fills up to `capacity`. */
    uint32_t (FAPS_CALL *parts)(void* actor, FapsPart* out, uint32_t capacity);
    /* Your mod's own way of doing an outfit action - its transmog, its item hider. FAPS asks handlers first, then Hex
     * Appeal for its witches, then does it itself. Return nonzero from the handler when you took it. */
    int (FAPS_CALL *register_handler)(const char* action, FapsHandler handler, void* user);
    int (FAPS_CALL *unregister_handler)(const char* action, FapsHandler handler, void* user);

    /* Settings, as the Settings window has them. */
    void (FAPS_CALL *set_volume)(float zero_to_one);
    void (FAPS_CALL *set_audio_offset)(float milliseconds);
    void (FAPS_CALL *set_partner_contacts)(int on);

    /* ---- SDK 2 (FAPS 1.0). Check size first: offsetof(FapsApi, the_call) < api->size. ---- */

    /* Every switch and slider FAPS has, by key (see FapsSettingInfo). set_setting applies at once - to a scene playing
     * too - and with `save` keeps it in bin64\FAPS\Settings.ini. reset_settings puts a group ("Holds and bodies",
     * "Advanced: rotation limits"...) or, with null or "", every simulation setting back as made. 1 on success. */
    uint32_t (FAPS_CALL *setting_count)(void);
    int (FAPS_CALL *setting_info)(uint32_t index, FapsSettingInfo* info);      /* set info->size first */
    int (FAPS_CALL *get_setting)(const char* key, double* value);
    int (FAPS_CALL *set_setting)(const char* key, double value, int save);
    int (FAPS_CALL *reset_settings)(const char* group, int save);

    /* Body spots by id ("r_hand", "l_ankle", "chest"...) and the faces expressions use ("happy", "mouth open"...).
     * Each copies the name into `out` and returns 1; 0 past the end. */
    uint32_t (FAPS_CALL *spot_count)(void);
    int (FAPS_CALL *spot_name)(uint32_t index, char* out, uint32_t capacity);
    uint32_t (FAPS_CALL *face_count)(void);
    int (FAPS_CALL *face_name)(uint32_t index, char* out, uint32_t capacity);

    /* Holds added to the scene playing, between its roles (from 0): the holder's spot (a hand, or any part) holds the
     * held one's, coming in over `blend_in` seconds, for `seconds` (0 or less: till released), as firmly as `strength`
     * (0 to 1). The holder leads, as in Studio. Returns the hold's id, 0 when it could not be added. */
    uint32_t (FAPS_CALL *add_hold)(uint32_t holder_role, const char* holder_spot, uint32_t held_role, const char* held_spot,
                                   float blend_in, float seconds, float strength);
    int (FAPS_CALL *release_hold)(uint32_t id, float blend_out);
    int (FAPS_CALL *release_holds)(float blend_out);                          /* every hold added; returns how many */
    uint32_t (FAPS_CALL *hold_count)(void);
    int (FAPS_CALL *hold_info)(uint32_t index, FapsHoldInfo* info);           /* set info->size first */

    /* Face expressions added to the scene playing, on a role: a face of face_name's, at `strength` (0 to 1), fading in
     * and out over those seconds, for `seconds` (0 or less: till removed), playing its own motion when `play`. Returns
     * its id, 0 when it could not be added. clear_expressions takes a role, or -1 for everyone's; returns how many. */
    uint32_t (FAPS_CALL *add_expression)(uint32_t role, const char* face, float strength, float fade_in, float seconds,
                                         float fade_out, int play);
    int (FAPS_CALL *remove_expression)(uint32_t id, float fade_out);
    int (FAPS_CALL *clear_expressions)(int32_t role, float fade_out);

    /* The scene's sections by name, and going to one by its name or its button's wording. */
    uint32_t (FAPS_CALL *section_count)(void);
    int (FAPS_CALL *section_name)(uint32_t index, char* out, uint32_t capacity);
    int (FAPS_CALL *go_to_section)(const char* name);

    /* A role's simulated body now. Set state->size first. */
    int (FAPS_CALL *body_state)(uint32_t role, FapsBodyState* state);

    /* Listeners that choose their events: `mask` of FAPS_EVENT_BIT(event). Adding the same callback and user again
     * changes its choice. 1 on success. */
    int (FAPS_CALL *add_event_listener)(FapsEventListener callback, void* user, uint32_t mask);
    int (FAPS_CALL *remove_event_listener)(FapsEventListener callback, void* user);

    /* Optional mods FAPS works with, as text, one per line ("Two Reasons body physics: loaded, follows FAPS's poses").
     * Returns the length it needs with its ending zero; copies it when `capacity` is enough. */
    uint32_t (FAPS_CALL *compatibility)(char* out, uint32_t capacity);

    /* ---- SDK 3 (FAPS 1.0.2). Check size first. ---- */

    /* The camera: who has the view and where it is. Set state->size first. 1 while a scene plays with the free camera
     * (Settings.FreeCamera), 0 otherwise (the state still says FAPS_CAMERA_GAME). */
    int (FAPS_CALL *camera_state)(FapsCameraState* state);
    /* Directs the view with your rig until release_camera, ahead of the pack's own shots and MMD camera. The player
     * moving or looking still takes it, and it comes back once they leave it still (Settings.CameraTakeBack). Call it
     * again to move the rig; set rig->size first. 1 when taken. */
    int (FAPS_CALL *set_camera)(const FapsCameraRig* rig);
    /* Ends your rig and any cut; the view glides back to the pack's camera, or stays for the player, over `glide`. */
    int (FAPS_CALL *release_camera)(float glide);
    /* Cuts to a placed shot of the pack playing - by its name or its number from 1, a cue or not - for `seconds` (0 or
     * less: its own length), whatever the timeline shows. 1 when there is such a shot. */
    int (FAPS_CALL *cut_to_shot)(const char* name_or_number, float seconds);
    /* Adds a placed shot to the pack playing, standing where the view is now and looking at whoever is in front of it,
     * at `at_seconds` on its timeline for `length` seconds (as Studio's + Shot). Returns the shot's number, 0 if none. */
    int (FAPS_CALL *add_shot_here)(const char* name, float at_seconds, float length);

    /* Objects carried, in the scene playing: whatever the game hangs on role `carrier_role`'s carrying bone `object`
     * (carry_name: "back_r", "hip_l", "r_grip"...) put on role `holder_role`'s `to` - a carrying bone of theirs (a hand's
     * "r_grip" holds it as the game holds a drawn weapon) or a body spot (spot_name) - `move` metres and `turn` degrees
     * (yaw, pitch, roll) from it in that part's own axes (null for none), coming in over `blend_in` seconds, for `seconds`
     * (0 or less: till released). Returns its id, 0 when it could not be added. */
    uint32_t (FAPS_CALL *attach_object)(uint32_t carrier_role, const char* object, uint32_t holder_role, const char* to,
                                        const float* move, const float* turn, float blend_in, float seconds);
    int (FAPS_CALL *release_object)(uint32_t id, float blend_out);
    int (FAPS_CALL *release_objects)(float blend_out);                        /* every one added; returns how many */
    /* The carrying bones by id ("r_grip", "back_r"...). Copies the id into `out` and returns 1; 0 past the end. */
    uint32_t (FAPS_CALL *carry_count)(void);
    int (FAPS_CALL *carry_name)(uint32_t index, char* out, uint32_t capacity);
    /* Puts an object added with attach_object elsewhere on its part: `move` metres and `turn` degrees (yaw, pitch, roll)
     * from it in the part's own axes (null for none), drawn at `size` (1 as the game draws it, 0.1 to 5). 1 when moved. */
    int (FAPS_CALL *move_object)(uint32_t id, const float* move, const float* turn, float size);

    /* Screen effects over the game's picture while a scene plays, beyond its pack's (Settings.ScreenEffects turns them
     * all off): from now for `seconds` (0 or less: till removed), fading in and out as the effect says. Returns its
     * id, 0 when it could not be added. */
    uint32_t (FAPS_CALL *add_screen_effect)(const FapsScreenEffect* effect, float seconds);
    int (FAPS_CALL *remove_screen_effect)(uint32_t id, float fade_out);
    int (FAPS_CALL *clear_screen_effects)(float fade_out);               /* every one added; returns how many */
    /* The kinds by id ("fade", "saturation"...). Copies the id into `out` and returns 1; 0 past the end. */
    uint32_t (FAPS_CALL *screen_effect_count)(void);
    int (FAPS_CALL *screen_effect_name)(uint32_t index, char* out, uint32_t capacity);

    /* ---- SDK 4. Check size first. ---- */

    /* play_pack with options (null: as play_pack). 1 when it starts. */
    int (FAPS_CALL *play_pack_ex)(const char* pack, void* const* actors, uint32_t count, const FapsPlayOptions* options);
    /* How fast the scene playing plays from now, times everything it says itself (0.1 to 4; 1 as authored). 0 with no
     * scene. No jump blend: call it every frame if you like. Holds and faces added while it plays keep real seconds. */
    int (FAPS_CALL *set_rate)(double rate);
    /* A hold whose holder is outside the scene: `actor` (the player, say) at `actor_spot` holds the role's `spot`, read
     * each frame from where the game last posed them. FAPS_HOLD_REACH: their arm reaches as well. Returns the hold's id
     * for release_hold and hold_info (holder_role FAPS_OUTSIDE), 0 when it could not be added (a child either side,
     * someone cast in the scene, unknown spots, no scene). */
    uint32_t (FAPS_CALL *hold_character)(uint32_t role, const char* spot, void* actor, const char* actor_spot,
                                         float blend_in, float seconds, float strength, uint32_t flags);
    /* Whether F.A.P.S would cast this character: 1 yes; 0 never (a child by id or legs, not a person, the player,
     * gone); -1 not known yet: someone who is not one of the game's own people (another mod's character, a later
     * update's) has to be drawn and measured first, so ask again. Everybody else is known at once. Cheap. Never 1 for
     * a child. The answer is for who is there now: the game gives the address of someone gone to the next it brings in,
     * so ask before each scene. */
    int (FAPS_CALL *castable)(void* actor);
    /* Where the game has a character: world metres, y up; yaw in radians, facing (-sin, 0, -cos). `yaw` may be null.
     * 0 when it can't be read. Game thread; from another the place may be torn. */
    int (FAPS_CALL *character_place)(void* actor, float place[3], float* yaw);
    /* A short step (at most 0.6 m) for an NPC cast in a FAPS_PLAY_WALK_ALONG scene, facing `yaw`; the height is left
     * to the game's gravity. 0 when refused (too far, not cast, not drawn just now, twice in a frame). Game thread,
     * from a frame listener. */
    int (FAPS_CALL *step_character)(void* actor, const float place[3], float yaw);
    /* Called once a frame on the game's thread, before anyone is posed. The same callback and user are one listener;
     * 16 at most. */
    int (FAPS_CALL *add_frame_listener)(FapsFrame callback, void* user);
    int (FAPS_CALL *remove_frame_listener)(FapsFrame callback, void* user);
} FapsApi;

typedef const FapsApi* (FAPS_CALL *Faps_GetApi_t)(uint32_t version);

/* Plain exports. */
typedef int (FAPS_CALL *Faps_Trigger_t)(void);
typedef int (FAPS_CALL *Faps_TriggerNamed_t)(const char* section_or_button);
typedef int (FAPS_CALL *Faps_IsWaiting_t)(void);

#ifdef __cplusplus
}
#endif
#endif
