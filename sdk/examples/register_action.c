/* Offers "Dim the lights" to FAPS timelines. Compile into your own mod and call offer_action() once it is loaded,
 * outside DllMain; call it again later if FAPS was not loaded yet. */
#include <windows.h>

#include "../include/faps.h"

static void FAPS_CALL dim_lights(void* user, void* actor, const char* value, const char* extra, int undo) {
    (void)user;
    (void)actor;
    (void)extra;
    /* Your own code: `value` is what the pack's author typed. */
    if (undo) OutputDebugStringA("lights back\n");
    else OutputDebugStringA(value);
}

int offer_action(void) {
    HMODULE module = GetModuleHandleW(L"FAPS.asi");
    Faps_GetApi_t get = module ? (Faps_GetApi_t)(void*)GetProcAddress(module, "Faps_GetApi") : 0;
    const FapsApi* api = get ? get(FAPS_VERSION) : 0;
    if (!api || api->size < sizeof(FapsApi)) return 0;
    return api->register_action("example.lights", "Dim the lights", "Example", "Brightness", dim_lights, 0);
}
