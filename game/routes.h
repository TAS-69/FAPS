#pragma once

#include <cstdint>
#include <string>

// Routes calls the game makes through this mod. A call another mod already routes is chained, never replaced, and
// the functions themselves are left as they are, so other mods' checks of them still pass.
namespace faps {

// Reserves memory beside the game's code while there is some. Call once, at load.
void reserveRoutes();

struct Route {
    std::uintptr_t site = 0;  // absolute address of the call instruction
    void* detour = nullptr;
    void** next = nullptr;    // receives what the site called before
};

// Installs all of them or none, at most 32 in one call. `detail` says why not; `again` is true when trying later may work.
bool installRoutes(Route* routes, std::size_t count, std::string& detail, bool& again);

}
