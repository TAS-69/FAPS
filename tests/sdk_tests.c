/* The SDK as another mod sees it: plain C against faps.h, loading the built FAPS.asi outside the game (where it stays
 * idle), so the table, its size and the plain exports are checked without the game. Outside the game the SDK answers no
 * one unless FAPS_SDK_OUTSIDE_GAME_FOR_TESTS=1, which run_sdk_tests.cmd sets. sdk_tests.exe <FAPS.asi> */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "../sdk/include/faps.h"

static int failures;
static void check(int ok, const char* what) {
    if (ok) return;
    ++failures;
    printf("FAILED: %s\n", what);
}

static void FAPS_CALL heard(void* user, uint32_t event, const FapsState* state) { (void)user; (void)event; (void)state; }
static void FAPS_CALL heardEvent(void* user, uint32_t event, uint32_t detail, const FapsState* state) { (void)user; (void)event; (void)detail; (void)state; }
static int FAPS_CALL handle(void* user, void* actor, const char* action, const char* value, const char* extra, int undo) {
    (void)user; (void)actor; (void)action; (void)value; (void)extra; (void)undo;
    return 1;
}

int wmain(int argc, wchar_t** argv) {
    HMODULE faps;
    Faps_GetApi_t get;
    const FapsApi* api;
    FapsState state = {0};
    Faps_Trigger_t trigger;
    if (argc < 2) return 2;
    faps = LoadLibraryW(argv[1]);
    check(faps != NULL, "FAPS.asi loads");
    if (!faps) return 1;
    get = (Faps_GetApi_t)(void*)GetProcAddress(faps, "Faps_GetApi");
    trigger = (Faps_Trigger_t)(void*)GetProcAddress(faps, "Faps_Trigger");
    check(get && trigger && GetProcAddress(faps, "Faps_TriggerNamed") && GetProcAddress(faps, "Faps_IsWaiting"), "the exports are there");
    if (!get) return 1;
    api = get(FAPS_VERSION);
    check(api && api->size == sizeof(FapsApi) && api->version == FAPS_VERSION, "the table matches this header");
    check(get(FAPS_VERSION + 1) == NULL && get(0) == NULL, "another version is refused");
    check(get(1) == api, "a mod built against SDK 1 gets the same table");
    if (!api) return 1;
    state.size = sizeof state;
    check(api->get_state(&state) && !state.open, "nothing plays");
    check(!api->trigger() && !trigger(), "there is nothing to trigger");
    check(api->add_listener(heard, NULL) && !api->add_listener(heard, NULL) && api->remove_listener(heard, NULL), "listeners");
    check(api->register_handler("outfit.wear", handle, NULL) && api->unregister_handler("outfit.wear", handle, NULL), "handlers");
    check(api->show_prompt("sdk test", 0) && api->show_prompt("sdk test", 1), "the prompt");
    check(api->show_window(FAPS_WINDOW_PLAY, 1) && !api->show_window(9, 1), "windows");
    check(!api->play_pack("no such pack", NULL, 0) && api->get_pack_json("no such pack", NULL, 0) == 0, "an unknown pack is refused");
    check(api->player() == NULL, "no player outside the game");
    /* SDK 2 */
    {
        FapsSettingInfo info = {0};
        FapsHoldInfo hold = {0};
        FapsBodyState body = {0};
        double value = 0., speed = 0.;
        char name[64] = {0};
        char text[1024] = {0};
        uint32_t i, found = 0;
        check(api->setting_count() > 40, "every setting is listed");
        info.size = sizeof info;
        for (i = 0; i < api->setting_count(); ++i)
            if (api->setting_info(i, &info) && strcmp(info.key, "Simulation.RangeKnees") == 0 && info.kind == FAPS_SETTING_NUMBER && info.fallback == 1.) found = 1;
        check(found, "an advanced setting is there by its key, with its range and default");
        check(api->get_setting("Simulation.Speed", &speed) && speed > 0., "a setting is read by key");
        check(api->set_setting("Simulation.Speed", 1.5, 0) && api->get_setting("Simulation.Speed", &value) && value == 1.5, "a setting is changed by key");
        check(api->set_setting("Simulation.Speed", 99., 0) && api->get_setting("Simulation.Speed", &value) && value == 4., "a setting keeps to its range");
        check(api->set_setting("Simulation.Speed", speed, 0), "and is put back");
        check(!api->set_setting("Simulation.NoSuchThing", 1., 0) && !api->get_setting("Nothing", &value), "an unknown setting is refused");
        check(api->spot_count() > 20 && api->spot_name(0, name, sizeof name) && name[0] && !api->spot_name(1000, name, sizeof name), "body spots by name");
        check(api->face_count() >= 18 && api->face_name(0, name, sizeof name) && strcmp(name, "mouth open") == 0, "faces by name");
        check(!api->add_hold(0, "r_hand", 1, "l_wrist", .3f, 0.f, 1.f) && !api->release_hold(1, 0.f) && api->hold_count() == 0, "no holds without a scene");
        check(!api->add_expression(0, "happy", 1.f, .3f, 2.f, .3f, 0) && api->clear_expressions(-1, 0.f) == 0, "no faces without a scene");
        check(api->section_count() == 0 && !api->go_to_section("Intro"), "no sections without a scene");
        body.size = sizeof body;
        check(!api->body_state(0, &body), "no bodies without a scene");
        hold.size = sizeof hold;
        check(!api->hold_info(0, &hold), "no hold to describe");
        check(api->add_event_listener(heardEvent, NULL, FAPS_EVENT_BIT(FAPS_EVENT_HOLD_BEGAN) | FAPS_EVENT_BIT(FAPS_EVENT_HOLD_ENDED)) &&
                  api->add_event_listener(heardEvent, NULL, FAPS_EVENT_BIT(FAPS_EVENT_CUT)) && api->remove_event_listener(heardEvent, NULL) &&
                  !api->remove_event_listener(heardEvent, NULL),
              "event listeners choose their events");
        check(api->compatibility(text, sizeof text) > 1 && strstr(text, "Two Reasons") != NULL, "optional mods are described");
        /* A body with calves (SDK 2), and the same call from a mod built with SDK 1's shorter FapsBody. */
        {
            FapsBody full = {0}, back = {0};
            struct { uint32_t size; float chest, waist, hips, thighs, arms; } old = {0};
            full.size = sizeof full;
            full.chest = 1.2f, full.waist = 1.f, full.hips = 1.1f, full.thighs = 1.15f, full.arms = 1.f, full.calves = 1.25f;
            back.size = sizeof back;
            check(api->set_body("sdk test body", &full) && api->get_body("sdk test body", &back) && back.calves == 1.25f && back.thighs == 1.15f &&
                      back.size == sizeof back,
                  "a body's calves are set and read");
            old.size = sizeof old;
            check(api->get_body("sdk test body", (FapsBody*)&old) && old.size == sizeof old && old.thighs == 1.15f, "SDK 1's shorter body is read");
            old.thighs = 1.3f;
            check(api->set_body("sdk test body", (const FapsBody*)&old) && api->get_body("sdk test body", &back) && back.thighs == 1.3f &&
                      back.calves == 1.25f,
                  "SDK 1's shorter body is written, calves left as they were");
            full.calves = 1.f, full.chest = full.hips = full.thighs = 1.f;
            api->set_body("sdk test body", &full);
        }
    }
    /* SDK 3: the camera. */
    {
        FapsCameraState camera;
        FapsCameraRig rig;
        double value = 0.;
        memset(&camera, 0, sizeof camera);
        memset(&rig, 0, sizeof rig);
        check(get(2) == api, "a mod built against SDK 2 gets the same table");
        camera.size = sizeof camera;
        check(!api->camera_state(&camera) && camera.who == FAPS_CAMERA_GAME && !camera.live && camera.size == sizeof camera,
              "the game has its own camera without a scene");
        check(!api->cut_to_shot("Close-up", 0.f), "there is no shot to cut to without a scene");
        rig.size = sizeof rig;
        rig.eye.offset[1] = 2.f;
        rig.target.spot = "head";
        check(api->set_camera(&rig) && api->release_camera(0.f), "a rig is taken and let go");
        rig.size = 4;
        check(!api->set_camera(&rig), "a rig of an unknown size is refused");
        check(!api->add_shot_here("Here", 0.f, 4.f), "no shot is placed without a scene");
        check(api->get_setting("Settings.PackShots", &value) && value == 1. && api->get_setting("Settings.CameraTakeBack", &value) && value == 3.,
              "the camera's settings are there");
    }
    /* SDK 3: carried objects. */
    {
        char name[64] = {0};
        const float move[3] = {0.f, .1f, 0.f};
        check(api->carry_count() >= 10 && api->carry_name(0, name, sizeof name) && strcmp(name, "r_grip") == 0 &&
                  !api->carry_name(1000, name, sizeof name),
              "the carrying bones by id");
        check(!api->attach_object(0, "back_r", 0, "r_grip", move, NULL, .3f, 0.f) && !api->release_object(1, 0.f) && api->release_objects(0.f) == 0,
              "no objects are carried without a scene");
        check(!api->move_object(1, move, NULL, 1.f), "no object to move without a scene");
    }
    /* SDK 3: screen effects. */
    {
        char name[64] = {0};
        FapsScreenEffect fade;
        memset(&fade, 0, sizeof fade);
        fade.size = sizeof fade;
        fade.kind = "fade";
        fade.amount = 1.f;
        fade.fade_in = fade.fade_out = .5f;
        check(api->screen_effect_count() == 12 && api->screen_effect_name(0, name, sizeof name) && strcmp(name, "fade") == 0 &&
                  !api->screen_effect_name(99, name, sizeof name),
              "the kinds of screen effect by id");
        check(!api->add_screen_effect(&fade, 2.f) && !api->add_screen_effect(NULL, 2.f) && !api->remove_screen_effect(1, 0.f) &&
                  api->clear_screen_effects(0.f) == 0,
              "no screen effects without a scene");
    }
    printf(failures ? "%d SDK checks failed\n" : "SDK checks passed\n", failures);
    return failures ? 1 : 0;
}
