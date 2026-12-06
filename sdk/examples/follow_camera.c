/* A camera of your own (SDK 3): while a scene plays, the view follows the player from behind and above, looking at their
 * head, and cuts to the pack's shot named "Close-up" whenever a stage waits for its trigger. Zero-Clause BSD.
 *
 * Build it into your own mod; FAPS.asi only has to be loaded. Everything here runs on the game's thread (listeners do). */
#include <windows.h>

#include "../include/faps.h"

static const FapsApi* faps;

static void FAPS_CALL heard(void* user, uint32_t event, uint32_t detail, const FapsState* state) {
    (void)user;
    (void)state;
    if (event == FAPS_EVENT_OPENED) {
        /* Three metres behind the player and a metre and a half above their feet, looking at their head, trailing a
         * little as a person holding the camera would. Their moving or looking still takes it, as always. */
        FapsCameraRig rig;
        ZeroMemory(&rig, sizeof rig);
        rig.size = sizeof rig;
        rig.eye.actor = faps->player();
        rig.eye.spot = "feet";
        rig.eye.offset[1] = 1.5f;  /* up */
        rig.eye.offset[2] = 3.f;   /* back: behind them */
        rig.target.actor = faps->player();
        rig.target.spot = "head";
        rig.glide = 1.f;
        rig.lag = .3f;
        faps->set_camera(&rig);
    } else if (event == FAPS_EVENT_WAITING) {
        /* The pack's own close-up while the button waits; when it has none, nothing changes. */
        faps->cut_to_shot("Close-up", 0.f);
    } else if (event == FAPS_EVENT_SHOT) {
        char line[96];
        wsprintfA(line, "follow_camera: the pack's shot %u began\n", (unsigned)detail);
        OutputDebugStringA(line);
    } else if (event == FAPS_EVENT_CLOSED || event == FAPS_EVENT_FINISHED) {
        faps->release_camera(0.f);
    }
}

/* Call once FAPS.asi is loaded (when your mod starts, or on its first frame). */
int follow_camera_start(void) {
    const HMODULE module = GetModuleHandleW(L"FAPS.asi");
    Faps_GetApi_t get = module ? (Faps_GetApi_t)(void*)GetProcAddress(module, "Faps_GetApi") : NULL;
    faps = get ? get(FAPS_VERSION) : NULL;
    /* An older FAPS answers with a shorter table: the camera calls are past its end. */
    if (!faps || faps->size < sizeof(FapsApi)) return 0;
    return faps->add_event_listener(heard, NULL,
                                    FAPS_EVENT_BIT(FAPS_EVENT_OPENED) | FAPS_EVENT_BIT(FAPS_EVENT_WAITING) | FAPS_EVENT_BIT(FAPS_EVENT_SHOT) |
                                        FAPS_EVENT_BIT(FAPS_EVENT_CLOSED) | FAPS_EVENT_BIT(FAPS_EVENT_FINISHED));
}
