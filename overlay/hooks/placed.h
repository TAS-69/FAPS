#pragma once

// Told when the overlay has placed a hook, so the mod can notice another mod hooking the same function after it.
namespace ml::hooks {
// `detour` is the overlay's own function the call leads to.
inline void (*g_hookPlaced)(const char* name, const void* address, const void* detour) = nullptr;
inline void NoteHookPlaced(const char* name, const void* address, const void* detour) {
    if (g_hookPlaced) g_hookPlaced(name, address, detour);
}
}
