/* FAPS SDK 2 - Framework for Animation and Posing Systems. Zero-Clause BSD.
 *
 * Plays packs, presses their triggers and adds actions to their timelines, from another mod in the same Crimson Desert
 * process. Resolve Faps_GetApi from the loaded FAPS.asi; there is nothing to link.
 *
 * The three plain exports at the end do the common things without the table, for scripts and other languages.
 *
 * SDK 2 (FAPS 1.0) adds, at the end of the table: every setting by name, holds and face expressions added to the scene
 * while it plays, the scene's holds, sections and simulated bodies, body spots and faces by name, listeners that choose
 * their events and hear holds begin and end. Faps_GetApi(1) still answers with the same table: a mod built against SDK 1
 * reads only its first part. Check `size` before using a call of a later SDK. */
#ifndef FAPS_H
#define FAPS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FAPS_VERSION 2u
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
    FAPS_EVENT_STUCK = 10       /* a role's holds could not close and its body started again; detail: role from 1 */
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
 * FreeCamera, FadeWhilePlaying, FadeOpacity) and "Simulation.<key>" for holds, bodies and everything under Advanced
 * ([Simulation] in bin64\FAPS\Settings.ini, over the shipped FAPS.ini). */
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

/* Your way of doing an outfit action; see register_handler. Called on the game's thread. */
typedef int (FAPS_CALL *FapsHandler)(void* user, void* actor, const char* action, const char* value, const char* extra, int undo);

typedef struct FapsApi {
    uint32_t size, version;

    /* An action pack authors can choose by its label. `id` is yours and permanent, such as "mymod.lights"; the prefixes
     * "part." and "hexappeal." are taken. `value_label` names the value it takes, or is empty for none. 1 on success. */
    int (FAPS_CALL *register_action)(const char* id, const char* label, const char* group, const char* value_label,
                                     FapsAction callback, void* user);
    int (FAPS_CALL *unregister_action)(const char* id);

    /* Plays a pack of the library by its id or name. `actors` gives one character for each role, in order; null or a
     * short list leaves the rest empty. Any thread. 1 when it starts. */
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
    int (FAPS_CALL *set_cast)(uint32_t role, void* actor);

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
     * "outfit.wear", "part.hide", "part.show", Hex Appeal's, and other mods'. run_action does one at once, outside any
     * scene, on the game's next frame. */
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
