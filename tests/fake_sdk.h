#pragma once

#include <cstdint>

// What tests/outsiders_tests.cpp hands the stand-in mod (tests/fake_packpatcher.cpp) as "F.A.P.S's SDK": its own
// functions, each running as F.A.P.S's SDK calls do, so what F.A.P.S saves for the mod is the mod's doing.
struct FakeSdk {
    const void* (*getApi)(std::uint32_t version);
    int (*setPackJson)(int index);               // the test's pack "IV <index>", rewritten the way the mod wants it
    const char* (*textFor)(int index);           // that pack's text as the mod wants it, for writing it itself
    int (*setSetting)(const char* key, double value);
};
