// FAPS SDK check: a test ASI that drives FAPS's SDK 2 from inside the game, as another mod would, and writes what it
// got to FAPS-SDK-Check.log beside itself. Numpad . (Decimal, with the game in front and the F.A.P.S windows closed)
// runs every check once - not numpad 0, which Witching Hour takes to dismiss every witch: settings by name,
// spots and faces, then a two-role scene with two characters near the player - holds and faces added live, sections,
// bodies, pausing and seeking, the trigger, letting go - and the events heard throughout. A test tool, not part of FAPS.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <share.h>

#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../../SDK/include/faps.h"

namespace {
const FapsApi* faps = nullptr;
CRITICAL_SECTION lock;
FILE* out = nullptr;
int passed = 0, failed = 0;
std::atomic<std::uint32_t> heard{0};  // FAPS_EVENT_BIT of every event heard since the run began
std::atomic<bool> running{false};

void say(const char* format, ...) {
    char text[2048];
    va_list values;
    va_start(values, format);
    std::vsnprintf(text, sizeof text, format, values);
    va_end(values);
    EnterCriticalSection(&lock);
    if (out) {
        SYSTEMTIME t;
        GetLocalTime(&t);
        std::fprintf(out, "%02d:%02d:%02d.%03d %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, text);
        std::fflush(out);
    }
    LeaveCriticalSection(&lock);
}

void check(bool ok, const char* format, ...) {
    char text[1024];
    va_list values;
    va_start(values, format);
    std::vsnprintf(text, sizeof text, format, values);
    va_end(values);
    ok ? ++passed : ++failed;
    say("%s %s", ok ? "[pass]" : "[FAIL]", text);
}

const char* eventName(std::uint32_t event) {
    static const char* const names[]{"?", "OPENED", "SECTION", "WAITING", "TRIGGERED", "FINISHED", "CLOSED", "HOLD_BEGAN", "HOLD_ENDED", "CUT", "STUCK"};
    return event < std::size(names) ? names[event] : "?";
}

void FAPS_CALL onEvent(void*, std::uint32_t event, std::uint32_t detail, const FapsState* state) {
    heard |= FAPS_EVENT_BIT(event);
    say("[event] %-10s detail %u | t %.2f open %d playing %d waiting %d section %d \"%s\" pack \"%s\"", eventName(event), detail,
        state ? state->time : -1., state ? state->open : -1, state ? state->playing : -1, state ? state->waiting : -1,
        state ? state->section : -2, state ? state->section_name : "", state ? state->pack_name : "");
}

void FAPS_CALL onOldEvent(void*, std::uint32_t event, const FapsState*) { say("[event, SDK 1 listener] %s", eventName(event)); }

FapsState state() {
    FapsState s{};
    s.size = sizeof s;
    faps->get_state(&s);
    return s;
}

double setting(const char* key) {
    double value = NAN;
    faps->get_setting(key, &value);
    return value;
}

void logHolds() {
    for (std::uint32_t i = 0; i < faps->hold_count(); ++i) {
        FapsHoldInfo h{};
        h.size = sizeof h;
        if (!faps->hold_info(i, &h)) continue;
        say("  hold %u%s: role %u's %s holds role %u's %s \"%s\", share %.2f, gap %.1f mm", h.id, h.added ? " (added)" : "", h.holder_role,
            h.holder_spot, h.held_role, h.held_spot, h.label, h.share, std::isnan(h.gap) ? -1.f : h.gap * 1000.f);
    }
}

bool findHold(std::uint32_t id, FapsHoldInfo& found) {
    for (std::uint32_t i = 0; i < faps->hold_count(); ++i) {
        FapsHoldInfo h{};
        h.size = sizeof h;
        if (faps->hold_info(i, &h) && h.id == id) {
            found = h;
            return true;
        }
    }
    return false;
}

void logBodies() {
    for (std::uint32_t role = 0; role < 2; ++role) {
        FapsBodyState b{};
        b.size = sizeof b;
        if (faps->body_state(role, &b))
            say("  role %u: simulated %d, leads %d, held %d, support %.2f, drift %.3f m, hips %.3f m from its animation", role, b.simulated, b.leads,
                b.held, b.support, b.drift, b.hips_offset);
        else say("  role %u: no body", role);
    }
}

// Waits up to `ms` for `ok`, looking every 50 ms.
template<class F>
bool waitFor(int ms, F ok) {
    for (int waited = 0; waited < ms; waited += 50) {
        if (ok()) return true;
        Sleep(50);
    }
    return ok();
}

void run() {
    passed = failed = 0;
    heard = 0;
    say("==== run: FAPS table size %u, version %u (this header: %zu bytes)", faps->size, faps->version, sizeof(FapsApi));
    check(faps->size >= offsetof(FapsApi, compatibility) + sizeof(void*), "the table has SDK 2's calls");

    // Other mods.
    {
        const std::uint32_t need = faps->compatibility(nullptr, 0);
        std::string text(need, '\0');
        faps->compatibility(text.data(), need);
        say("compatibility:\n%s", text.c_str());
        check(need > 1 && text.find("Two Reasons") != std::string::npos, "compatibility describes Two Reasons");
    }

    // Settings by name.
    {
        const std::uint32_t count = faps->setting_count();
        int mismatched = 0, window = 0, advanced = 0;
        for (std::uint32_t i = 0; i < count; ++i) {
            FapsSettingInfo info{};
            info.size = sizeof info;
            if (!faps->setting_info(i, &info)) {
                ++mismatched;
                continue;
            }
            double value = NAN;
            if (!faps->get_setting(info.key, &value) || std::fabs(value - info.value) > 1e-4) ++mismatched;
            if (std::strncmp(info.key, "Settings.", 9) == 0) ++window;
            if (std::strncmp(info.group, "Advanced", 8) == 0) ++advanced;
            say("  %-34s %-44s %-34s %s %g (%g to %g, as made %g)", info.key, info.label, info.group, info.kind == FAPS_SETTING_SWITCH ? "switch" : "number",
                info.value, info.low, info.high, info.fallback);
        }
        check(count > 50, "%u settings listed (%d of the windows, %d advanced)", count, window, advanced);
        check(mismatched == 0, "every setting reads back as listed (%d did not)", mismatched);
        const double speed = setting("Simulation.Speed");
        check(faps->set_setting("Simulation.Speed", 2.5, 0) && setting("Simulation.Speed") == 2.5, "Simulation.Speed set to 2.5 and read back");
        faps->set_setting("Simulation.Speed", speed, 0);
        check(setting("Simulation.Speed") == speed, "and put back to %g", speed);
        check(faps->set_setting("Simulation.RangeKnees", 99., 0) && setting("Simulation.RangeKnees") <= 3., "a number past its range is kept to it (%g)",
              setting("Simulation.RangeKnees"));
        check(faps->reset_settings("Advanced: rotation limits", 0) && setting("Simulation.RangeKnees") == 1., "a group goes back as made");
        check(!faps->set_setting("Simulation.NoSuchThing", 1., 0), "an unknown key is refused");
        const double fade = setting("Settings.FadeOpacity");
        check(faps->set_setting("Settings.FadeOpacity", 35., 0) && setting("Settings.FadeOpacity") == 35., "Settings.FadeOpacity set to 35");
        faps->set_setting("Settings.FadeOpacity", fade, 1);
        check(!std::isnan(setting("Settings.HoldPlayer")), "Settings.HoldPlayer is %g", setting("Settings.HoldPlayer"));
    }

    // Spots and faces by name.
    {
        std::string spots, faces;
        char name[64];
        for (std::uint32_t i = 0; faps->spot_name(i, name, sizeof name); ++i) spots += std::string(i ? ", " : "") + name;
        for (std::uint32_t i = 0; faps->face_name(i, name, sizeof name); ++i) faces += std::string(i ? ", " : "") + name;
        say("spots (%u): %s", faps->spot_count(), spots.c_str());
        say("faces (%u): %s", faps->face_count(), faces.c_str());
        check(spots.find("r_hand") != std::string::npos && spots.find("l_wrist") != std::string::npos, "body spots by name");
        check(faces.find("worry") != std::string::npos && faces.find("happy") != std::string::npos, "faces by name");
    }

    // A scene: two characters near the player, not the player.
    if (state().open) {
        faps->stop();
        Sleep(600);
    }
    // Characters a scene just let go are being put back where they began: asked again for a few seconds, each answer logged.
    FapsCharacter people[24]{};
    std::vector<FapsCharacter> cast;
    std::uint32_t found = 0;
    for (int attempt = 0; attempt < 20 && cast.size() < 2; ++attempt) {
        if (attempt) Sleep(250);
        cast.clear();
        found = faps->nearby(25.f, people, 24);
        std::string names;
        for (std::uint32_t i = 0; i < found && i < 24; ++i) {
            names += std::string(i ? ", " : "") + people[i].name;
            if (!people[i].player && cast.size() < 2) cast.push_back(people[i]);
        }
        say("nearby, try %d: %u - %s", attempt + 1, found, names.c_str());
    }
    say("cast: %s and %s", cast.size() > 0 ? cast[0].name : "-", cast.size() > 1 ? cast[1].name : "-");
    if (cast.size() < 2) {
        check(false, "two characters near the player to cast");
        say("==== %d passed, %d failed", passed, failed);
        return;
    }
    // Their bodies, read and written by the game's name for them, calves too (SDK 2's FapsBody).
    {
        FapsBody body{};
        body.size = sizeof body;
        // Called first: the values printed must be the ones it gave.
        const bool got = faps->get_body(cast[1].id, &body) != 0;
        check(got && body.size == sizeof body && body.chest > 0.f && body.calves > 0.f, "%s's body: chest %.2f thighs %.2f calves %.2f", cast[1].name,
              body.chest, body.thighs, body.calves);
    }
    void* const actors[2]{cast[0].actor, cast[1].actor};
    check(faps->play_pack("Studio test duet", actors, 2) != 0, "play_pack \"Studio test duet\"");
    check(waitFor(4000, [] { return state().playing != 0; }), "the scene plays");
    Sleep(800);
    {
        std::string sections;
        char name[64];
        for (std::uint32_t i = 0; faps->section_name(i, name, sizeof name); ++i) sections += std::string(i ? ", " : "") + name;
        check(faps->section_count() == 4, "%u sections: %s", faps->section_count(), sections.c_str());
    }

    // A hold added live: role 0's right hand takes role 1's left wrist.
    const std::uint32_t wrist = faps->add_hold(0, "r_hand", 1, "l_wrist", .5f, 0.f, 1.f);
    check(wrist != 0, "add_hold r_hand on l_wrist: id %u", wrist);
    check(waitFor(4000, [&] {
              FapsHoldInfo h{};
              return findHold(wrist, h) && h.share > .99f;
          }),
          "the added hold comes fully on");
    Sleep(700);
    logHolds();
    {
        FapsHoldInfo h{};
        const bool held = findHold(wrist, h);
        check(held && !std::isnan(h.gap) && h.gap < .03f, "it holds: %.1f mm between the surfaces", h.gap * 1000.f);
    }
    logBodies();
    {
        FapsBodyState held{};
        held.size = sizeof held;
        check(faps->body_state(1, &held) && held.simulated && held.held, "role 1's body is simulated and held");
    }

    // Faces added live.
    const std::uint32_t worry = faps->add_expression(1, "worry", .8f, .4f, 0.f, .5f, 0);
    const std::uint32_t smile = faps->add_expression(0, "happy", 1.f, .3f, 2.f, .3f, 1);
    check(worry && smile, "add_expression worry %u and happy %u", worry, smile);
    Sleep(1200);
    check(faps->remove_expression(worry, .3f) != 0, "remove_expression");
    check(faps->clear_expressions(-1, .3f) >= 0, "clear_expressions");

    // What is refused.
    check(faps->add_hold(0, "nose", 1, "l_wrist", .3f, 0.f, 1.f) == 0, "an unknown spot is refused");
    check(faps->add_hold(5, "r_hand", 1, "l_wrist", .3f, 0.f, 1.f) == 0, "a role the scene does not have is refused");
    check(faps->release_hold(0xBADu, .2f) == 0, "an unknown hold id is refused");
    check(faps->add_expression(1, "no such face", 1.f, .2f, 1.f, .2f, 0) == 0, "an unknown face is refused");

    // Pausing, seeking, sections.
    faps->pause();
    check(waitFor(1500, [] { return state().playing == 0; }), "pause");
    faps->seek(1.0);
    Sleep(300);
    check(std::fabs(state().time - 1.0) < .3, "seek to 1 s: %.2f", state().time);
    faps->resume();
    check(waitFor(1500, [] { return state().playing != 0; }), "resume");
    // Letting go.
    check(faps->release_hold(wrist, .3f) != 0, "release_hold %u", wrist);
    Sleep(900);
    {
        FapsHoldInfo h{};
        check(!findHold(wrist, h) || h.share < .01f, "it let go");
    }
    const std::uint32_t second = faps->add_hold(1, "l_hand", 0, "r_wrist", .3f, 0.f, 1.f);
    Sleep(900);
    check(second != 0 && faps->release_holds(.3f) >= 1, "add_hold %u, then release_holds", second);
    Sleep(800);
    check(faps->go_to_section("Hold") != 0, "go_to_section Hold");
    check(waitFor(2000, [] { return std::string(state().section_name) == "Hold"; }), "now in \"%s\"", state().section_name);
    check(waitFor(15000, [] { return state().waiting != 0; }), "it waits for its trigger: \"%s\"", state().button);
    check(faps->trigger_named(state().button) != 0, "trigger_named \"%s\"", state().button);

    faps->stop();
    check(waitFor(2000, [] { return state().open == 0; }), "stop");
    Sleep(300);
    const std::uint32_t got = heard.load();
    std::string list;
    for (std::uint32_t e = 1; e <= 10; ++e)
        if (got & FAPS_EVENT_BIT(e)) list += std::string(list.empty() ? "" : ", ") + eventName(e);
    say("events heard: %s", list.c_str());
    for (const std::uint32_t e : {std::uint32_t(FAPS_EVENT_OPENED), std::uint32_t(FAPS_EVENT_SECTION), std::uint32_t(FAPS_EVENT_WAITING),
                                  std::uint32_t(FAPS_EVENT_TRIGGERED), std::uint32_t(FAPS_EVENT_HOLD_BEGAN), std::uint32_t(FAPS_EVENT_HOLD_ENDED),
                                  std::uint32_t(FAPS_EVENT_CLOSED)})
        check((got & FAPS_EVENT_BIT(e)) != 0, "heard %s", eventName(e));
    say("==== %d passed, %d failed", passed, failed);
}

bool gameInFront() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

DWORD WINAPI worker(void* self) {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(static_cast<HMODULE>(self), path, MAX_PATH);
    std::wstring log = path;
    log = log.substr(0, log.find_last_of(L"\\/") + 1) + L"FAPS-SDK-Check.log";
    // Shared, so the log can be read while the game runs.
    out = _wfsopen(log.c_str(), L"w", _SH_DENYNO);
    say("FAPS SDK check loaded; waiting for FAPS.");
    for (int waited = 0; waited < 300000 && !faps; waited += 500) {
        if (const HMODULE module = GetModuleHandleW(L"FAPS.asi"))
            if (const auto get = reinterpret_cast<Faps_GetApi_t>(reinterpret_cast<void*>(GetProcAddress(module, "Faps_GetApi")))) faps = get(FAPS_VERSION);
        if (!faps) Sleep(500);
    }
    if (!faps) {
        say("FAPS.asi with SDK %u was not found; nothing to check.", FAPS_VERSION);
        return 0;
    }
    faps->add_event_listener(onEvent, nullptr, 0xFFFFFFFFu);
    faps->add_listener(onOldEvent, nullptr);
    say("Ready: numpad . (Decimal), with the game in front and the F.A.P.S windows closed, runs every check.");
    bool before = false;
    for (;;) {
        const bool down = (GetAsyncKeyState(VK_DECIMAL) & 0x8000) != 0 && gameInFront();
        if (down && !before && !running.exchange(true)) {
            run();
            running = false;
        }
        before = down;
        Sleep(30);
    }
}
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        InitializeCriticalSection(&lock);
        if (HANDLE thread = CreateThread(nullptr, 0, worker, self, 0, nullptr)) CloseHandle(thread);
    }
    return TRUE;
}
