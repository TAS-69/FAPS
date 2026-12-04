/* FAPS SDK 2 example: holds and faces added to the scene while it plays, settings by name, and the events that say
 * when a hold takes hold and lets go. Zero-Clause BSD. Build into your own ASI; call example_start() once FAPS is loaded
 * and a two-role scene is open (play_pack, or the player's own choice in Play). */
#include <windows.h>
#include <stdio.h>
#include <stddef.h>

#include "../include/faps.h"

static const FapsApi* faps;
static uint32_t wrist;

static void FAPS_CALL heard(void* user, uint32_t event, uint32_t detail, const FapsState* state) {
    (void)user;
    (void)state;
    if (event == FAPS_EVENT_HOLD_BEGAN && detail == wrist) {
        /* The hand has her wrist: she looks worried, for three seconds, fading in and out. */
        faps->add_expression(1, "worry", .8f, .4f, 3.f, .6f, 0);
    }
    if (event == FAPS_EVENT_HOLD_ENDED && detail == wrist) wrist = 0;
}

/* 1 when it started. */
int example_start(void) {
    HMODULE module = GetModuleHandleW(L"FAPS.asi");
    Faps_GetApi_t get = module ? (Faps_GetApi_t)(void*)GetProcAddress(module, "Faps_GetApi") : NULL;
    double speed = 0.;
    faps = get ? get(FAPS_VERSION) : NULL;
    /* An older FAPS answers with a shorter table: check before using SDK 2. */
    if (!faps || faps->size <= offsetof(FapsApi, compatibility)) return 0;

    faps->add_event_listener(heard, NULL, FAPS_EVENT_BIT(FAPS_EVENT_HOLD_BEGAN) | FAPS_EVENT_BIT(FAPS_EVENT_HOLD_ENDED));

    /* Bodies respond a little faster for this scene; not saved to the player's settings. */
    if (faps->get_setting("Simulation.Speed", &speed)) faps->set_setting("Simulation.Speed", speed * 1.25, 0);

    /* Role 0's right hand takes role 1's left wrist, coming in over half a second, until released. */
    wrist = faps->add_hold(0, "r_hand", 1, "l_wrist", .5f, 0.f, 1.f);
    return wrist != 0;
}

/* Lets go over a third of a second, and takes every face this example added off. */
void example_stop(void) {
    if (!faps) return;
    if (wrist) faps->release_hold(wrist, .33f);
    faps->clear_expressions(-1, .5f);
    faps->remove_event_listener(heard, NULL);
}

/* Every setting FAPS has, as a list for your own menu. */
void example_list_settings(void) {
    FapsSettingInfo info;
    uint32_t i;
    if (!faps) return;
    for (i = 0; i < faps->setting_count(); ++i) {
        info.size = sizeof info;
        if (!faps->setting_info(i, &info)) continue;
        printf("%-34s %-40s %s %g (%g to %g, as made %g)\n", info.key, info.label, info.kind == FAPS_SETTING_SWITCH ? "switch" : "number",
               info.value, info.low, info.high, info.fallback);
    }
}
