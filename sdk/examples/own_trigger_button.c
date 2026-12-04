/* A mod with its own "next" button for FAPS scenes. Call connect_faps() once FAPS is loaded, outside DllMain; then call
 * press_next() from your own key, menu or button. */
#include <windows.h>

#include "../include/faps.h"

static const FapsApi* faps;
static volatile LONG button_shown;

static void FAPS_CALL heard(void* user, uint32_t event, const FapsState* state) {
    (void)user;
    if (event == FAPS_EVENT_WAITING) {
        OutputDebugStringA(state->button); /* the text for your button */
        InterlockedExchange(&button_shown, 1);
    } else if (event == FAPS_EVENT_TRIGGERED || event == FAPS_EVENT_FINISHED || event == FAPS_EVENT_CLOSED) {
        InterlockedExchange(&button_shown, 0);
    }
}

int connect_faps(void) {
    HMODULE module = GetModuleHandleW(L"FAPS.asi");
    Faps_GetApi_t get = module ? (Faps_GetApi_t)(void*)GetProcAddress(module, "Faps_GetApi") : 0;
    faps = get ? get(FAPS_VERSION) : 0;
    if (!faps || faps->size < sizeof(FapsApi)) return 0;
    faps->show_prompt("example", 0); /* ours replaces FAPS's on-screen button */
    return faps->add_listener(heard, 0);
}

int press_next(void) {
    return faps && button_shown ? faps->trigger() : 0;
}
