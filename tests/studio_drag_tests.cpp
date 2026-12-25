// The Studio's timeline dragged with Dear ImGui's own mouse, in the window ui_preview.cpp draws without the game: every
// lane, Undo and Redo, snapping, Alt, a right-click, frames, beats, the playhead, and what must not change a pack.
// studio_drag_tests.exe <output folder> drags
// studio_drag_tests.exe <output folder> packs <bin64>   opens, clicks and drags out and back everything in the packs of
//                                                       <bin64>\FAPS\Packs (give it copies) and compares them after,
//                                                       then edits each every way and undoes it, unless "look" follows
// FAPS_DRAG_SCALE (75 to 200) and FAPS_PREVIEW_SIZE="w,h" set the interface's size and the display's.
#include "../core/edits.h"
#include "../ui/library_panel.h"
#define wmain previewMain
#include "ui_preview.cpp"
#undef wmain

#include <chrono>
#include <functional>
#include <map>
#include <thread>

// ---- The timeline dragged, by Dear ImGui's own mouse ------------------------------------------------------------------
namespace {
struct Place { ImRect box; int frame; };
std::map<ImGuiID, Place> places;
int failures = 0, passed = 0;
void check(bool good, const std::string& what) {
    std::printf("  %s %s\n", good ? "ok  " : "FAIL", what.c_str());
    (good ? passed : failures)++;
}
bool near_(double a, double b, double by = 6e-5) { return std::fabs(a - b) <= by; }
}
void ImGuiTestEngineHook_ItemAdd(ImGuiContext*, ImGuiID id, const ImRect& bb, const ImGuiLastItemData*) { if (id) places[id] = {bb, ImGui::GetFrameCount()}; }
void ImGuiTestEngineHook_ItemInfo(ImGuiContext*, ImGuiID, const char*, ImGuiItemStatusFlags) {}
void ImGuiTestEngineHook_Log(ImGuiContext*, const char*, ...) {}
const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext*, ImGuiID) { return nullptr; }

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 2;
    const std::filesystem::path out(argv[1]);
    const std::wstring mode = argv[2];  // drags or packs
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // what was checked last still shows if it falls over
    std::error_code ignored;
    std::filesystem::create_directories(out, ignored);
    const auto bin = mode == L"packs" ? std::filesystem::path(argv[3]) : out / L"bin64";
    if (mode != L"packs") {
        std::filesystem::remove_all(bin, ignored);
        std::filesystem::create_directories(bin / L"FAPS" / L"Packs", ignored);
    }
    std::filesystem::remove(config::own(), ignored);
    // The Studio over most of the screen, so every lane is on show.
    std::filesystem::create_directories(config::folder() / L"FAPS", ignored);
    config::write(L"Studio", L"X", L"100");
    config::write(L"Studio", L"Y", L"200");
    config::write(L"Studio", L"Width", L"9800");
    config::write(L"Studio", L"Height", L"9600");
    ui::configure(bin);
    std::filesystem::path made;
    if (mode != L"packs") {
        auto made_ = library::newPack("Drag check");
        made = made_.folder;
        auto& p = made_.pack;
        p.roles = {{"Lead"}, {"Partner", 0, -.9f, 180}};
        const auto clip = [&](int role, const char* name, float start, float length, float in, float speed) {
            Clip c;
            c.role = role;
            c.motion = "m.motion";
            c.name = name;
            c.start = start;
            c.length = length;
            c.in = in;
            c.speed = speed;
            p.clips.push_back(c);
        };
        clip(0, "Invitation", 0.f, 7.f, 0.f, 1.f);
        clip(0, "Turning", 8.3333f, 4.1234f, 1.5f, 2.f);
        clip(1, "Bow", 4.f, 6.f, 0.f, 1.f);
        clip(1, "Over it", 6.f, 6.f, 0.f, 1.f);      // overlaps the one before
        clip(0, "Far off", 60.f, 3.f, 0.f, 1.f);
        p.sounds = {{"waltz.wav", "Waltz in A", 2.2345f, 10.f, .5f, 1, false, false, true}, {"step.wav", "Step", 14.f, .5f, 0, .6f}};
        p.cameras.push_back({"song.vmd", "Camera", 0, 1.f, 5.f, .25f, 1.f});
        Shot shot;
        shot.name = "Close";
        shot.start = 9.f;
        shot.length = 4.f;
        p.shots = {shot};
        p.events = {{0, 6.1234f, -1, "part.hide", "Cloak", "", "Cloak off", true}, {1, 0, 1, "part.hide", "Cloak", "", "By button", true}};
        Lock hands;
        hands.start = 8.f;
        hands.length = 5.f;
        p.locks = {hands};
        Expression smile;
        smile.role = 1;
        smile.face = "happy";
        smile.start = 2.f;
        smile.length = 6.f;
        p.expressions = {smile};
        Attachment sword;
        sword.start = 3.f;
        sword.length = 4.f;
        p.attachments = {sword};
        Effect fade;
        fade.start = 10.f;
        fade.length = 3.f;
        p.effects = {fade};
        p.sections = {{"First", 0, 8}, {"Second", 8, 16, Section::Mode::loop, "Play {next}", true}, {"Third", 16, 24, Section::Mode::hold, "Leave", false}};
        p.sections[1].curve = Section::presets()[3].keys;
        std::string error;
        p.tidy();
        savePack(made, p, error);
    }
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    int width = 1920, height = 1080;
    if (const char* size = std::getenv("FAPS_PREVIEW_SIZE")) std::sscanf(size, "%d,%d", &width, &height);
    io.DisplaySize = {float(width), float(height)};
    io.DeltaTime = 1.f / 60.f;
    io.IniFilename = nullptr;
    ml::gui::InitStyle(1.f);
    ml::gui::SetDisplayHeight(float(height));
    GImGui->TestEngineHookItems = true;
    if (ml::gui::FontsNeedRebuild()) ml::gui::RebuildFonts();
    unsigned char* font = nullptr;
    int fw = 0, fh = 0;
    io.Fonts->GetTexDataAsRGBA32(&font, &fw, &fh);
    auto& s = ui::studio();
    int conflicts = 0;
    const auto frames = [&](int count) {
        for (int i = 0; i < count; ++i) {
            if (ml::gui::FontsNeedRebuild()) {
                ml::gui::RebuildFonts();
                io.Fonts->GetTexDataAsRGBA32(&font, &fw, &fh);
            }
            ImGui::NewFrame();
            ml::gui::PollToggle();
            ml::gui::Render();
            ImGui::Render();
            if (GImGui->DebugDrawIdConflicts != 0) ++conflicts;
        }
    };
    const auto shot = [&](const std::wstring& name) {
        std::vector<float> image(std::size_t(width) * height * 3);
        for (std::size_t i = 0; i < image.size(); i += 3) {
            image[i] = .23f;
            image[i + 1] = .27f;
            image[i + 2] = .25f;
        }
        draw(ImGui::GetDrawData(), image, width, height, font, fw, fh);
        save(out / name, image, width, height);
    };
    ui::showPanel(true);
    if (const char* scale = std::getenv("FAPS_DRAG_SCALE")) ui::setUiSetting("InterfaceSize", static_cast<float>(std::atof(scale)));
    frames(4);
    s.playOpen = false;
    s.studioOpen = true;
    ui::timelineOpensAt = 60.;  // the drags here are by pixels, sixty to a second
    s.refresh();
    if (mode != L"packs") s.choose(made);
    frames(8);
    const auto windowOf = [&](const char* name) -> ImGuiWindow* {
        for (auto* w : GImGui->Windows) if (w->Active && std::strstr(w->Name, name) && std::strstr(w->Name, "faps-studio")) return w;
        return nullptr;
    };
    const auto idIn = [&](int key, const char* name) {
        const auto* w = windowOf("lanes");
        ImGuiID seed = w ? w->ID : 0;
        if (key >= 0) seed = ImHashData(&key, sizeof key, seed);
        return ImHashStr(name, 0, seed);
    };
    const auto boxOf = [&](ImGuiID id) {
        const auto found = places.find(id);
        return found != places.end() && found->second.frame >= ImGui::GetFrameCount() - 1 ? found->second.box : ImRect(-1, -1, -1, -1);
    };
    const auto field = [&](const char* name, const char* window = "controls") {
        const auto* w = windowOf(window);
        return boxOf(ImHashStr(name, 0, w ? w->ID : 0));
    };
    const auto studioField = [&](const char* name) {
        for (auto* w : GImGui->Windows) if (w->Active && std::strcmp(w->Name, "###faps-studio") == 0) return boxOf(ImHashStr(name, 0, w->ID));
        for (auto* w : GImGui->Windows)
            if (w->Active && std::strstr(w->Name, "###faps-studio") && !w->ParentWindow) return boxOf(ImHashStr(name, 0, w->ID));
        return ImRect(-1, -1, -1, -1);
    };
    const auto move = [&](float x, float y) {
        io.AddMousePosEvent(x, y);
        frames(2);
    };
    const auto glide = [&](ImVec2 a, ImVec2 b, int steps = 12) {
        for (int i = 1; i <= steps; ++i) {
            io.AddMousePosEvent(a.x + (b.x - a.x) * i / steps, a.y + (b.y - a.y) * i / steps);
            frames(1);
        }
        frames(1);
    };
    const auto press = [&](ImVec2 at) {
        move(at.x, at.y);
        io.AddMouseButtonEvent(0, true);
        frames(2);
    };
    const auto release = [&] {
        io.AddMouseButtonEvent(0, false);
        frames(3);
    };
    const auto away = [&] { move(5.f, 5.f); };
    const auto alt = [&](bool down) {
        io.AddKeyEvent(ImGuiMod_Alt, down);
        frames(1);
    };
    const auto fileText = [&] {
        std::ifstream in(s.chosen / L"pack.json", std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    };
    const auto text = [&] { return packText(s.draft); };
    const float k = s.scale;
    std::printf("interface scale %.3f\n", k);

    if (mode == L"packs") {
        // Every pack here opened, looked over, clicked all over, and everything on its lanes dragged out and back: its text,
        // and its file to the byte, before and after.
        now = {};
        io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;  // as the game's renderer has it
        int grips = 0, gripsMoved = 0, lanesChanged = 0, looked = 0;
        int grouped = 0, rippled = 0, edits = 0;
        std::size_t most = 0, boxed = 0;
        int packs = 0, clicked = 0, dragged = 0, fields = 0, blocksMoved = 0, unlike = 0, changedPacks = 0;
        const auto items = s.items;
        for (const auto& item : items) {
            const auto json = item.folder / L"pack.json";
            const auto read = [&] {
                std::ifstream in(json, std::ios::binary);
                return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            };
            const auto stamp = std::filesystem::last_write_time(json);
            const std::string bytes = read(), before = packText(item.pack);
            if (before != bytes) ++unlike;  // written by hand or by an older version: opening it still must not rewrite it
            places.clear();
            s.choose(item.folder);
            frames(6);
            ++packs;
            std::string wrong;
            const auto same = [&](const std::string& after) {
                if (!wrong.empty()) return;
                if (packText(s.draft) != before) wrong = after + ": the pack is different";
                else if (!s.undo.empty() || !s.redo.empty()) wrong = after + ": a step of Undo";
                else if (s.dirty) wrong = after + ": something to write";
            };
            same("opened");
            auto* lanes = windowOf("lanes");
            if (!lanes) { check(false, item.folder.filename().u8string() + ": no lanes"); continue; }
            struct Kind_ { int base; const char* name; std::size_t count; };
            const auto& p = s.draft;
            const std::vector<Kind_> kinds{{2000, "clip", p.clips.size()}, {10000, "face", p.expressions.size()}, {4000, "sound", p.sounds.size()}, {7000, "camera", p.cameras.size()},
                                           {7500, "shot", p.shots.size()}, {6000, "event", p.events.size()}, {9000, "object", p.attachments.size()}, {9500, "effect", p.effects.size()},
                                           {8000, "lock", p.locks.size()}, {0, "join", p.sections.size()}, {0, "name", p.sections.size()}, {1000, "role", p.roles.size()}};
            for (const auto& kind : kinds)
                for (std::size_t i = 0; i < (std::min)(kind.count, std::size_t(6)); ++i) {
                    const auto id = idIn(kind.base + static_cast<int>(i), kind.name);
                    auto b = boxOf(id);
                    if (b.Min.x < 0.f) continue;
                    if (b.Min.y < lanes->InnerClipRect.Min.y || b.Max.y > lanes->InnerClipRect.Max.y) {
                        ImGui::SetScrollY(lanes, (std::max)(0.f, lanes->Scroll.y + b.GetCenter().y - lanes->InnerClipRect.GetCenter().y));
                        frames(3);
                        b = boxOf(id);
                    }
                    const std::string what = std::string(kind.name) + " " + std::to_string(i);
                    // Clicked.
                    press(b.GetCenter());
                    release();
                    ++clicked;
                    same(what + " clicked");
                    if (std::strcmp(kind.name, "name") == 0) {  // which names it: nothing typed, and clicked away
                        press(boxOf(idIn(-1, "ruler")).GetCenter());
                        release();
                        same(what + " looked at");
                        continue;
                    }
                    if (std::strcmp(kind.name, "role") == 0) continue;
                    // Every number of its controls clicked, and dragged out and back.
                    if (i < 2) {
                        frames(3);
                        const auto* controls = windowOf("controls");
                        std::vector<ImRect> numbers;
                        for (const auto* label : {"##Starts", "##Lasts", "##From", "##Blend in", "##out", "##Loop blend", "##Fade in", "##Fade out",
                                                  "##Ends", "##At", "##Offset", "##Gap", "##Glide", "##Lag", "##Side", "##Forward", "##Turn", "##Lift", "##Size"}) {
                            const auto f = boxOf(ImHashStr(label, 0, controls ? controls->ID : 0));
                            if (f.Min.x > 0.f && controls && controls->InnerClipRect.Contains(f)) numbers.push_back(f);
                        }
                        for (const auto& f : numbers) {
                            const auto at = f.GetCenter();
                            frames(24);
                            press(at);
                            glide(at, {at.x + 23.f, at.y}, 5);
                            glide({at.x + 23.f, at.y}, at, 5);
                            release();
                            ++fields;
                            same(what + ", a number of its dragged out and back at " + std::to_string(int(f.Min.x - controls->Pos.x)) + "," + std::to_string(int(f.Min.y - controls->Pos.y)));
                            if (!wrong.empty()) break;
                        }
                    }
                    // Dragged out and back: whole, and by each end.
                    b = boxOf(id);
                    for (const float x : {b.GetCenter().x, b.Min.x + 2.f, b.Max.x - 3.f}) {
                        // Taken inside the strip at the view's edge that scrolls it: 24 pixels at 100%.
                        const auto view = boxOf(idIn(-1, "ruler"));
                        const ImVec2 at{std::floor((std::min)(x, view.Max.x - 30.f * k)), std::floor(b.GetCenter().y)};
                        // Out towards the middle: past the view's edge it scrolls, and the same place is not where it was.
                        const auto r = boxOf(idIn(-1, "ruler"));
                        const float by = at.x > r.GetCenter().x ? -77.f : 77.f;
                        press(at);
                        glide(at, {at.x + by, at.y}, 6);
                        if (packText(s.draft) != before) ++blocksMoved;
                        glide({at.x + by, at.y}, at, 6);
                        release();
                        ++dragged;
                        same(what + " dragged out and back at " + std::to_string(int(at.x)));
                    }
                    // By each of the handles it has while it is the one selected, and to the other characters' lanes.
                    for (const char* grip : {"blendin", "blendout", "loopblend", "slip", "stretch"}) {
                        const auto g = boxOf(idIn(kind.base + static_cast<int>(i), grip));
                        // Not from the strip at the view's edge, either: back in it the view would move on.
                        if (g.Min.x < 0.f || g.GetCenter().x > boxOf(idIn(-1, "ruler")).Max.x - 30.f * k) continue;
                        const ImVec2 at{std::floor(g.GetCenter().x), std::floor(g.GetCenter().y)};
                        const float by = at.x > boxOf(idIn(-1, "ruler")).GetCenter().x ? -41.f : 41.f;
                        press(at);
                        glide(at, {at.x + by, at.y}, 6);
                        if (packText(s.draft) != before) ++gripsMoved;
                        glide({at.x + by, at.y}, at, 6);
                        release();
                        ++grips;
                        same(what + ", its handle " + grip + " dragged out and back at " + std::to_string(int(at.x)));
                    }
                    if ((std::strcmp(kind.name, "clip") == 0 || std::strcmp(kind.name, "face") == 0) && p.roles.size() > 1) {
                        b = boxOf(id);
                        const auto to = boxOf(idIn(1000 + static_cast<int>(p.roles.size()) - 1, "role"));
                        const ImVec2 at{std::floor((std::min)(b.GetCenter().x, boxOf(idIn(-1, "ruler")).Max.x - 30.f * k)), std::floor(b.GetCenter().y)};
                        if (b.Min.x > 0.f && to.Min.x > 0.f && to.GetCenter().y < lanes->InnerClipRect.Max.y - 20.f * k && to.GetCenter().y > lanes->InnerClipRect.Min.y + 60.f * k) {
                            press(at);
                            glide(at, {at.x, to.GetCenter().y}, 6);
                            if (packText(s.draft) != before) ++lanesChanged;
                            glide({at.x, to.GetCenter().y}, at, 6);
                            release();
                            same(what + " taken to another character's lane and back");
                        }
                    }
                    if (!wrong.empty()) break;
                }
            // The view zoomed, moved and fitted every way there is, and the playhead from the ruler and the keyboard.
            {
                const auto r = boxOf(idIn(-1, "ruler")), strip = boxOf(idIn(-1, "overview"));
                const ImVec2 middle{std::floor(r.GetCenter().x), std::floor(r.Max.y + 40.f * k)};
                move(middle.x, middle.y);
                for (const float notch : {1.f, 1.f, 1.f, -1.f, -1.f, 1.f, 1.f}) {
                    io.AddMouseWheelEvent(0, notch);
                    frames(4);
                    ++looked;
                }
                io.AddKeyEvent(ImGuiMod_Shift, true);
                io.AddMouseWheelEvent(0, -2);
                frames(6);
                io.AddKeyEvent(ImGuiMod_Shift, false);
                io.AddMouseWheelEvent(1, 0);
                frames(6);
                io.AddMouseButtonEvent(2, true);
                frames(2);
                glide(middle, {middle.x - 160.f, middle.y - 20.f}, 5);
                io.AddMouseButtonEvent(2, false);
                frames(3);
                same("the view zoomed and moved by the mouse");
                for (const float at : {.2f, .5f, .9f}) {
                    const ImVec2 on{strip.Min.x + (strip.Max.x - strip.Min.x) * at, strip.GetCenter().y};
                    press(on);
                    glide(on, {on.x + 50.f, on.y}, 5);
                    release();
                    ++looked;
                }
                same("the view moved by the overview");
                for (const char* what : {"Everything", "This stage", "The selection"}) {
                    press(field("Fit", "lanes").GetCenter());
                    release();
                    ImGuiWindow* popup = nullptr;
                    for (auto* w : GImGui->Windows) if (w->Active && std::strstr(w->Name, "##Popup")) popup = w;
                    if (popup) {
                        press(boxOf(ImHashStr(what, 0, popup->ID)).GetCenter());
                        release();
                        frames(20);
                        ++looked;
                    }
                    away();
                    if (GImGui->OpenPopupStack.Size) press({5.f, 5.f}), release();
                }
                now.open = true;
                now.duration = p.duration();
                press({r.GetCenter().x, r.Max.y - 4.f * k});
                glide({r.GetCenter().x, r.Max.y - 4.f * k}, {r.GetCenter().x + 90.f, r.Max.y - 4.f * k}, 5);
                release();
                for (const auto key : {ImGuiKey_RightArrow, ImGuiKey_DownArrow, ImGuiKey_DownArrow, ImGuiKey_UpArrow, ImGuiKey_LeftArrow}) {
                    io.AddKeyEvent(key, true);
                    frames(2);
                    io.AddKeyEvent(key, false);
                    frames(2);
                    ++looked;
                }
                now = {};
                same("the playhead moved");
            }
            // Several at once: clicked and boxed with Shift, moved out and back, with and without all that follows them, and
            // so each stage's end; and copied.
            const auto shift = [&](bool down) {
                io.AddKeyEvent(ImGuiMod_Shift, down);
                frames(1);
            };
            const auto fit = [&] {
                press(field("Fit", "lanes").GetCenter());
                release();
                for (auto* w : GImGui->Windows)
                    if (w->Active && std::strstr(w->Name, "##Popup")) {
                        press(boxOf(ImHashStr("Everything", 0, w->ID)).GetCenter());
                        release();
                        break;
                    }
                frames(30);
                away();
            };
            const auto inView = [&](int key, const char* name) {
                const auto b = boxOf(idIn(key, name));
                return b.Min.x > 0.f && b.Min.y > lanes->InnerClipRect.Min.y + 37.f * k && b.Max.y < lanes->InnerClipRect.Max.y ? b : ImRect(-1, -1, -1, -1);
            };
            fit();
            ImGui::SetScrollY(lanes, 0.f);
            frames(3);
            std::vector<ImVec2> several;
            for (const auto& kind : kinds) {
                if (kind.base < 2000) continue;
                for (std::size_t i = 0, taken = 0; i < kind.count && i < 40 && taken < 2; ++i) {
                    const auto b = inView(kind.base + static_cast<int>(i), kind.name);
                    if (b.Min.x < 0.f) continue;
                    const ImVec2 at{std::floor(b.GetCenter().x), std::floor(b.GetCenter().y)};
                    // Under another one there: that is what would be clicked.
                    move(at.x, at.y);
                    if (GImGui->HoveredId != idIn(kind.base + static_cast<int>(i), kind.name)) continue;
                    several.push_back(at);
                    ++taken;
                }
            }
            shift(true);
            for (const auto& at : several) {
                press(at);
                release();
            }
            shift(false);
            same("several selected");
            most = (std::max)(most, ui::selectedInStudio().size());
            const auto outAndBack = [&](ImVec2 at, bool all, const char* what) {
                if (!wrong.empty()) return;
                const float by = at.x > boxOf(idIn(-1, "ruler")).GetCenter().x ? -57.f : 57.f;
                if (all) shift(true);
                press(at);
                glide(at, {at.x + by, at.y}, 6);
                if (packText(s.draft) != before) ++(all ? rippled : grouped);
                glide({at.x + by, at.y}, at, 6);
                release();
                if (all) shift(false);
                same(what);
            };
            for (const auto& at : several) {
                if (ui::selectedInStudio().size() < 2) break;
                outAndBack(at, false, "several dragged out and back");
                outAndBack(at, true, "several and all that follows them dragged out and back");
            }
            for (std::size_t i = 0; i < (std::min)(p.sections.size(), std::size_t(12)); ++i) {
                const auto b = inView(static_cast<int>(i), "join");
                const ImVec2 at{std::floor(b.GetCenter().x), std::floor(b.GetCenter().y)};
                if (b.Min.x < 0.f || at.x > boxOf(idIn(-1, "ruler")).Max.x - 30.f * k) continue;
                outAndBack(at, false, "a stage's end and what touches it dragged out and back");
                outAndBack(at, true, "a stage's end and all after it dragged out and back");
            }
            {
                // From the first free place on the lanes, over all of them.
                const auto r = boxOf(idIn(-1, "ruler"));
                for (float y = lanes->InnerClipRect.Max.y - 20.f * k; y > r.Max.y + 20.f * k && ui::selectedInStudio().size() <= several.size(); y -= 9.f * k) {
                    move(r.Max.x - 40.f * k, y);
                    if (GImGui->HoveredId != idIn(-1, "empty")) continue;
                    shift(true);
                    press({r.Max.x - 40.f * k, y});
                    glide({r.Max.x - 40.f * k, y}, {r.Min.x + 40.f * k, r.Max.y + 30.f * k}, 8);
                    release();
                    shift(false);
                    boxed = (std::max)(boxed, ui::selectedInStudio().size());
                    break;
                }
                same("a box drawn over everything");
            }
            const auto ctrl = [&](ImGuiKey key) {
                io.AddKeyEvent(ImGuiMod_Ctrl, true);
                io.AddKeyEvent(key, true);
                frames(1);
                io.AddKeyEvent(key, false);
                io.AddKeyEvent(ImGuiMod_Ctrl, false);
                frames(3);
            };
            if (!ui::selectedInStudio().empty()) ctrl(ImGuiKey_C);
            same("copied");
            away();
            frames(60);  // longer than the file waits to be written
            same("left alone");
            if (wrong.empty() && read() != bytes) wrong = "the file is different";
            if (wrong.empty() && std::filesystem::last_write_time(json) != stamp) wrong = "the file was written again";
            if (!wrong.empty()) {
                ++changedPacks;
                std::printf("  FAIL %s: %s\n", item.folder.filename().u8string().c_str(), wrong.c_str());
                ++failures;
                continue;
            }
            if (argc > 4 && std::wstring(argv[4]) == L"look") continue;
            // And now really changed, every way there is: each leaves a pack the format allows, which is written out for the
            // readers of this version and of older ones, and Undo brings back the one there was.
            int written = 0;
            const auto edited = [&](const std::string& what) {
                if (packText(s.draft) == before) return;
                ++edits;
                auto tidied = s.draft;
                tidied.tidy();
                Pack read;
                std::string error;
                const auto now_ = packText(s.draft);
                if (packText(tidied) != now_) wrong = what + ": the pack was not tidy";
                if (!readPackText(now_, read, error) || packText(read) != now_) wrong = what + ": it does not read back as it was " + error;
                if (s.undo.size() != 1) wrong = what + ": " + std::to_string(s.undo.size()) + " steps of Undo";
                std::filesystem::create_directories(out / L"edited", ignored);
                std::ofstream(out / L"edited" / (std::to_string(packs) + "_" + std::to_string(written++) + ".json"), std::ios::binary) << now_;
                while (!s.undo.empty()) ctrl(ImGuiKey_Z);
                s.redo.clear();
                if (packText(s.draft) != before) wrong = what + ": Undo does not bring it back";
            };
            now.open = true;
            now.duration = p.duration();
            now.time = p.duration() * .4;
            const auto again = [&] {  // Undo forgets a selection whose places have changed
                shift(true);
                for (const auto& at : several) {
                    press(at);
                    release();
                }
                shift(false);
                away();
            };
            const auto one_ = [&](const char* what, const std::function<void()>& edit) {
                if (!wrong.empty()) return;
                press(boxOf(idIn(1000, "role")).GetCenter());
                release();
                again();
                edit();
                edited(what);
            };
            const auto key = [&](ImGuiKey which) {
                io.AddKeyEvent(which, true);
                frames(2);
                io.AddKeyEvent(which, false);
                frames(3);
            };
            one_("pasted", [&] { ctrl(ImGuiKey_V); });
            one_("duplicated", [&] { ctrl(ImGuiKey_J); });
            one_("split", [&] { ctrl(ImGuiKey_K); });
            one_("nudged", [&] { key(ImGuiKey_RightArrow); });
            one_("deleted", [&] { key(ImGuiKey_Delete); });
            for (const auto& at : several) {
                one_("moved with all that follows", [&] {
                    shift(true);
                    press(at);
                    glide(at, {at.x + (at.x > boxOf(idIn(-1, "ruler")).GetCenter().x ? -43.f : 43.f), at.y}, 6);
                    release();
                    shift(false);
                });
                one_("moved together", [&] {
                    press(at);
                    glide(at, {at.x + (at.x > boxOf(idIn(-1, "ruler")).GetCenter().x ? -43.f : 43.f), at.y}, 6);
                    release();
                });
            }
            for (std::size_t i = 0; i < (std::min)(p.sections.size(), std::size_t(6)); ++i)
                for (const bool all : {false, true})
                    one_("a stage's end moved", [&] {
                        const auto b = inView(static_cast<int>(i), "join");
                        if (b.Min.x < 0.f) return;
                        const ImVec2 at{std::floor(b.GetCenter().x), std::floor(b.GetCenter().y)};
                        if (all) shift(true);
                        press(at);
                        glide(at, {at.x + (at.x > boxOf(idIn(-1, "ruler")).GetCenter().x ? -33.f : 33.f), at.y}, 6);
                        release();
                        if (all) shift(false);
                    });
            now = {};
            if (!wrong.empty()) {
                ++changedPacks;
                std::printf("  FAIL %s: %s\n", item.folder.filename().u8string().c_str(), wrong.c_str());
                ++failures;
            }
        }
        s.choose({});
        std::printf("%d packs: %d things clicked, %d numbers dragged out and back, %d drags of blocks out and back (%d of them had moved something on the way); %d packs changed\n", packs, clicked,
                    fields, dragged, blocksMoved, changedPacks);
        std::printf("%d handles dragged out and back (%d had changed something on the way), %d blocks taken to another lane and back, %d looks about\n", grips, gripsMoved, lanesChanged, looked);
        std::printf("up to %zu selected by hand and %zu by a box; %d drags of several out and back, and %d with all that follows; then %d edits, each undone\n", most, boxed, grouped, rippled, edits);
        std::printf("(%d of them hold text F.A.P.S would write differently now; they were left as they are)\n", unlike);
        return failures ? 1 : 0;
    }
    auto& d = s.draft;
    const auto ruler = [&] { return boxOf(idIn(-1, "ruler")); };
    const auto xAt = [&](double seconds) { return ruler().Min.x + (static_cast<float>(seconds) * 60.f + 16.f) * k; };  // as a pack opens, before any zoom or scroll
    // An item of the lanes, scrolled up or down to first where they do not all fit.
    const auto box = [&](int key, const char* name) {
        auto* w = windowOf("lanes");
        auto b = boxOf(idIn(key, name));
        // The overview and the ruler lie over the top of them.
        const float top = std::strcmp(name, "ruler") == 0 ? 0.f : 37.f * k;
        if (w && b.Min.x > 0.f && (b.Min.y < w->InnerClipRect.Min.y + top || b.Max.y > w->InnerClipRect.Max.y)) {
            ImGui::SetScrollY(w, (std::max)(0.f, w->Scroll.y + b.GetCenter().y - w->InnerClipRect.GetCenter().y));
            frames(3);
            b = boxOf(idIn(key, name));
        }
        return b;
    };
    const auto middle = [&](int key, const char* name) { const auto b = box(key, name); return ImVec2{std::floor((b.Min.x + b.Max.x) * .5f), std::floor((b.Min.y + b.Max.y) * .5f)}; };
    const auto px = [&](float at100) { return std::round(at100 * k); };  // whole pixels, as a mouse goes
    const auto dragBy = [&](ImVec2 from, float dx, bool letGo = true) {
        from = {std::floor(from.x), std::floor(from.y)};
        dx = std::round(dx);
        press(from);
        glide(from, {from.x + dx, from.y});
        if (letGo) {
            release();
            away();
        }
    };
    const auto ctrl = [&](ImGuiKey key) {
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        io.AddKeyEvent(key, true);
        frames(1);
        io.AddKeyEvent(key, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        frames(3);
    };
    const auto undoAll = [&] {
        while (!s.undo.empty()) s.back(false);
        s.redo.clear();
        frames(60);  // and written
    };
    const std::string asMade = text();
    const std::string fileMade = fileText();
    // By its place in the draft: Undo puts another draft there.
    using At = std::function<float*()>;
    struct Thing { int key; const char* id; const char* what; At start, length; };
    #define AT(x) [&d] { return &d.x; }
    const std::vector<Thing> things{{2000, "clip", "a clip", AT(clips[0].start), AT(clips[0].length)}, {2001, "clip", "a sped-up clip", AT(clips[1].start), AT(clips[1].length)},
                                    {10000, "face", "an expression", AT(expressions[0].start), AT(expressions[0].length)}, {4000, "sound", "a sound", AT(sounds[0].start), AT(sounds[0].length)},
                                    {7000, "camera", "an MMD camera", AT(cameras[0].start), AT(cameras[0].length)}, {7500, "shot", "a shot", AT(shots[0].start), AT(shots[0].length)},
                                    {6000, "event", "an action", AT(events[0].time), At()}, {9000, "object", "an object", AT(attachments[0].start), AT(attachments[0].length)},
                                    {9500, "effect", "an effect", AT(effects[0].start), AT(effects[0].length)}, {8000, "lock", "a lock", AT(locks[0].start), AT(locks[0].length)}};
    for (const auto& t : things) check(box(t.key, t.id).Min.x > 0.f, std::string(t.what) + " is on show");
    check(fileMade == asMade, "the file says what the window has");

    std::printf("---- The faults ----\n");
    // a. Redo and a click.
    dragBy(middle(2001, "clip"), 120.f * k);
    check(s.undo.size() == 1 && text() != asMade, "a drag is one step of Undo");
    ctrl(ImGuiKey_Z);
    check(text() == asMade && s.redo.size() == 1, "Ctrl+Z takes it back");
    for (const auto& t : things) {
        press(middle(t.key, t.id));
        release();
    }
    away();
    check(s.redo.size() == 1, "a click on a block of every lane leaves Redo alone");
    check(s.undo.empty(), "and makes no step of Undo");
    // A click on a number.
    press(middle(2001, "clip"));
    release();
    frames(3);
    {
        const auto at = field("##Starts");
        check(at.Min.x > 0.f, "the Starts field is on show");
        press({at.GetCenter().x, at.GetCenter().y});
        release();
        away();
        check(s.redo.size() == 1 && s.undo.empty() && text() == asMade, "a click on a number leaves Redo alone, and the number");
    }
    ctrl(ImGuiKey_Y);
    check(text() != asMade && s.redo.empty() && s.undo.size() == 1, "Ctrl+Y brings the drag back");
    undoAll();
    // b. An action's right end.
    {
        const auto b = box(6000, "event");
        dragBy({b.Max.x - 3.f, b.GetCenter().y}, 120.f * k);
        check(d.events[0].time > 7.5f, "an action is dragged by its right end too");
        undoAll();
    }
    // c. Of two blocks that overlap, each can be clicked and dragged where they do.
    {
        const float first = d.clips[2].start, second = d.clips[3].start;
        const auto one = box(2002, "clip"), other = box(2003, "clip");
        check(one.Max.y <= other.Min.y || other.Max.y <= one.Min.y, "blocks that overlap are on rows of their own");
        dragBy({xAt(8.), other.GetCenter().y}, 90.f * k);
        check(d.clips[3].start > second + 1.f && d.clips[2].start == first, "where two blocks overlap, one can be dragged");
        undoAll();
        dragBy({xAt(8.), one.GetCenter().y}, 90.f * k);
        check(d.clips[2].start > first + 1.f && d.clips[3].start == second, "and so can the other");
        undoAll();
    }
    // d, e. Zoomed and scrolled in the middle of a drag.
    {
        const auto at = middle(8000, "lock");
        const float was = d.locks[0].start, right = xAt(20.);
        press(at);
        glide(at, {at.x + 60.f * k, at.y});
        const auto b = box(8000, "lock");
        const float inBlock = (at.x + 60.f * k - b.Min.x);
        io.AddMouseWheelEvent(0, 2);
        frames(3);
        const auto after = box(8000, "lock");
        const double perSecond = (after.Max.x - after.Min.x) / d.locks[0].length, was_ = (b.Max.x - b.Min.x) / d.locks[0].length;
        check(perSecond > was_ * 1.1 && std::fabs((at.x + 60.f * k - after.Min.x) / perSecond - inBlock / was_) < .06, "zoomed in mid-drag, the block stays under the pointer");
        check(std::fabs(d.locks[0].start - was - 1.f) < .06f, "and where it was in the scene");
        io.AddMouseWheelEvent(0, -2);
        frames(2);
        // Along, till where it began is out of sight.
        io.AddKeyEvent(ImGuiMod_Shift, true);
        for (int i = 0; i < 30; ++i) {
            io.AddMouseWheelEvent(0, -1);
            frames(1);
        }
        io.AddKeyEvent(ImGuiMod_Shift, false);
        frames(2);
        glide({at.x + 60.f * k, at.y}, {right, at.y});
        check(d.locks[0].start > was + 14.f, "scrolled in mid-drag, it is still held");
        release();
        away();
        check(s.undo.size() == 1, "all of it one step");
        undoAll();
        // Back to the start of the timeline.
        move(right, at.y);
        io.AddKeyEvent(ImGuiMod_Shift, true);
        for (int i = 0; i < 80; ++i) {
            io.AddMouseWheelEvent(0, 1);
            frames(1);
        }
        io.AddKeyEvent(ImGuiMod_Shift, false);
        frames(2);
        away();
    }
    // At the edge the view moves on.
    {
        const auto at = middle(4001, "sound");
        const auto r = ruler();
        press(at);
        glide(at, {r.Max.x - 4.f * k, at.y});
        frames(90);
        check(d.sounds[1].start > (r.Max.x - r.Min.x) / (60.f * k) + 2.f, "held at the edge, a block goes on past what was in view");
        const float far_ = d.sounds[1].start;
        glide({r.Max.x - 4.f * k, at.y}, {r.Min.x + 3.f * k, at.y});
        frames(200);
        check(d.sounds[1].start < 1.f && far_ > 10.f, "and back at the other edge, to the start");
        release();
        away();
        undoAll();
    }
    // h. The join, past the next stage and back.
    {
        const auto at = middle(0, "join");
        press(at);
        glide(at, {at.x + 600.f * k, at.y}, 40);
        glide({at.x + 600.f * k, at.y}, at, 40);
        check(near_(d.sections[0].end, 8., .02) && near_(d.sections[1].end, 16.) && near_(d.sections[2].end, 24.), "a join dragged past the next stage and back has pushed nothing for good");
        release();
        away();
        check(text() == asMade, "put back by hand, the pack is what it was");
        undoAll();
        // The same with the Ends number.
        press(at);
        release();
        const auto ends = field("##Ends").GetCenter();
        press(ends);
        glide(ends, {ends.x + 1200.f, ends.y}, 60);
        const float out_ = d.sections[0].end;
        glide({ends.x + 1200.f, ends.y}, ends, 60);
        check(out_ > 16.5f && near_(d.sections[1].end, 16.) && near_(d.sections[2].end, 24.), "nor does the Ends number, dragged past it and back (it went to " + std::to_string(out_) + ")");
        release();
        away();
        undoAll();
    }
    // i. A sound as short by dragging as by its number.
    {
        const auto b = box(4001, "sound");
        dragBy({b.Max.x - 3.f, b.GetCenter().y}, -200.f * k);
        check(near_(d.sounds[1].length, .02), "a sound can be dragged as short as its number goes (" + std::to_string(d.sounds[1].length) + ")");
        undoAll();
    }
    // j, k. Held still for two seconds in the middle of a drag.
    {
        const auto at = middle(8000, "lock");
        dragBy(at, 100.f * k, false);
        const int edits = stage::edits;
        const auto held_ = fileText();
        frames(130);
        check(fileText() == held_, "the file is not written in the middle of a drag");
        check(stage::edits == edits, "nor is the scene told of changes there are none of");
        release();
        frames(70);
        check(fileText() == text() && text() != asMade, "it is, once the button is up");
        away();
        undoAll();
        frames(60);
        check(fileText() == fileMade, "undone, the file is as it was, to the byte");
    }
    // Out and back is no step.
    for (const auto& t : things) {
        const auto at = middle(t.key, t.id);
        press(at);
        glide(at, {at.x + 130.f * k, at.y});
        const bool moved = text() != asMade;
        glide({at.x + 130.f * k, at.y}, at);
        release();
        away();
        check(moved && s.undo.empty() && text() == asMade && !s.dirty, std::string("dragged out and back, ") + t.what + " is what it was: no step, nothing to write");
        undoAll();
    }
    // And a click with a hand that is not steady.
    {
        const auto at = middle(2001, "clip");
        press(at);
        glide(at, {at.x + 3.f * k, at.y}, 3);
        release();
        away();
        check(text() == asMade && s.undo.empty(), "a click that strays three pixels moves nothing");
        undoAll();
    }
    std::printf("---- Precision ----\n");
    const auto snapBox = [&] { return studioField("Snap"); };
    const auto toggleSnap = [&] {
        const auto at = snapBox().GetCenter();
        press(at);
        release();
        away();
    };
    check(snapBox().Min.x > 0.f, "the Snap switch is on show");
    toggleSnap();
    check(config::number(L"Studio", L"Snap", 1) == 0, "unticked, it is kept in Settings.ini");
    for (const auto& t : things) {
        const float start = *t.start(), length = t.length ? *t.length() : 0.f;
        dragBy(middle(t.key, t.id), 100.f * k);
        check(near_(*t.start(), std::round((start + px(100) / (60. * k)) * 100.) / 100.) && (!t.length || *t.length() == length) && s.undo.size() == 1,
              std::string(t.what) + " goes just as far as the pointer, on a hundredth (" + std::to_string(*t.start()) + ")");
        undoAll();
        if (!t.length) continue;
        const auto b = box(t.key, t.id);
        dragBy({b.Max.x - 3.f * k, b.GetCenter().y}, 61.f * k);
        check(*t.start() == start && near_(start + *t.length(), std::round((double(start) + length + px(61) / (60. * k)) * 100.) / 100., 1e-4), std::string("by its right end only its length changes (") + std::to_string(*t.length()) + ")");
        undoAll();
        dragBy({b.Min.x + 3.f * k, b.GetCenter().y}, 61.f * k);
        check(near_(*t.start(), std::round((start + px(61) / (60. * k)) * 100.) / 100., 1e-4) && near_(*t.start() + *t.length(), double(start) + length, 1e-4), std::string("by its left its end stays (") + std::to_string(*t.start()) + "+" + std::to_string(*t.length()) + ")");
        undoAll();
    }
    {
        // A clip's motion stays where it is as its start is trimmed: twice as far into the file at double speed.
        const auto b = box(2001, "clip");
        const float in = d.clips[1].in, start = d.clips[1].start;
        dragBy({b.Min.x + 3.f * k, b.GetCenter().y}, 60.f * k);
        check(near_(d.clips[1].in - in, (d.clips[1].start - start) * 2., 1e-3), "a clip's start trimmed: its motion stays put");
        undoAll();
    }
    std::printf("---- Alt ----\n");
    {
        const auto at = middle(8000, "lock");
        const float was = d.locks[0].start;
        alt(true);
        dragBy(at, 200.f * k, false);
        check(near_(d.locks[0].start, was + 20. / 60., 1.1e-3), "with Alt a block goes a tenth as far (" + std::to_string(d.locks[0].start) + ")");
        alt(false);
        glide({at.x + px(200), at.y}, {at.x + px(260), at.y}, 9);  // each step clear of the few pixels that count as none
        check(near_(d.locks[0].start, was + 80. / 60., .012), "let go in mid-drag, it goes on from there at full speed, with no jump (" + std::to_string(d.locks[0].start) + ")");
        release();
        away();
        undoAll();
        // In a number.
        press(at);
        release();
        const auto f = field("##Starts").GetCenter();
        press(f);
        glide(f, {f.x + 100.f, f.y});
        const float plain = d.locks[0].start - was;
        release();
        undoAll();
        alt(true);
        press(f);
        glide(f, {f.x + 100.f, f.y});
        const float fine = d.locks[0].start - was;
        release();
        alt(false);
        away();
        check(plain > .9f && near_(fine, plain * .1, .006), "and a number a tenth as fast as without (" + std::to_string(plain) + ", " + std::to_string(fine) + ")");
        undoAll();
    }
    std::printf("---- Numbers at their limits, and sliders ----\n");
    {
        // Past a limit and back.
        press(middle(8000, "lock"));
        release();
        frames(30);
        const auto f = field("##out").GetCenter();  // blend out, .3 s
        press(f);
        glide(f, {f.x - 80.f, f.y});
        const bool least = d.locks[0].blendOut == 0.f;
        glide({f.x - 80.f, f.y}, {f.x - 10.f, f.y});
        const float near0 = d.locks[0].blendOut;
        glide({f.x - 10.f, f.y}, f);
        release();
        check(least && near_(near0, .2) && text() == asMade && s.undo.empty(), "a number dragged past its limit and back is what it was (" + std::to_string(near0) + " on the way)");
        frames(30);
        // Shift is ten times the speed.
        const auto g_ = field("##Starts").GetCenter();
        io.AddKeyEvent(ImGuiMod_Shift, true);
        press(g_);
        glide(g_, {g_.x + 20.f, g_.y});
        check(near_(d.locks[0].start, 10., 1e-4), "with Shift a number goes ten times as fast (" + std::to_string(d.locks[0].start) + ")");
        release();
        io.AddKeyEvent(ImGuiMod_Shift, false);
        undoAll();
        // A slider's knob pressed and let go: strength, at its most.
        const auto knob = field("##Strength");
        press({knob.Max.x - 8.f * k, knob.GetCenter().y});
        release();
        check(knob.Min.x > 0.f && text() == asMade && s.undo.empty(), "a click on a slider's knob changes nothing");
        press(knob.GetCenter());
        release();
        check(d.locks[0].strength < .6f && s.undo.size() == 1, "elsewhere on it sets it, one step");
        undoAll();
        away();
    }
    std::printf("---- A right-click ----\n");
    for (const auto& t : things) {
        const auto at = middle(t.key, t.id);
        press(at);
        glide(at, {at.x + 90.f * k, at.y});
        const bool moved = text() != asMade;
        io.AddMouseButtonEvent(1, true);
        frames(2);
        const bool back = text() == asMade;
        glide({at.x + 90.f * k, at.y}, {at.x + 200.f * k, at.y});
        io.AddMouseButtonEvent(1, false);
        frames(2);
        const bool stays = text() == asMade;
        release();
        away();
        check(moved && back && stays && s.undo.empty() && !s.dirty, std::string("a right-click puts back ") + t.what + ", till the button is up");
    }
    {
        const auto at = middle(0, "join");
        press(at);
        glide(at, {at.x + 90.f * k, at.y});
        io.AddMouseButtonEvent(1, true);
        frames(2);
        io.AddMouseButtonEvent(1, false);
        release();
        away();
        check(text() == asMade && s.undo.empty(), "and a join");
    }
    std::printf("---- Snapping ----\n");
    toggleSnap();
    check(config::number(L"Studio", L"Snap", 1) == 1, "Snap on again");
    {
        // The lock (8 s) to the clip's odd end (12.4567), 5 pixels short of it.
        const auto at = middle(8000, "lock");
        const double to = double(d.clips[1].start) + d.clips[1].length;
        dragBy(at, static_cast<float>(to - 8.) * 60.f * k - 5.f * k, false);
        check(near_(d.locks[0].start, to, 1e-6), "a block is caught by the edge of one on another lane, to the last digit (" + std::to_string(d.locks[0].start) + ")");
        shot(L"snap.bmp");
        alt(true);
        frames(2);
        alt(false);
        release();
        away();
        undoAll();
        alt(true);
        press(at);
        glide(at, {at.x + 1.f, at.y});
        alt(false);
        release();
        undoAll();
        // Every other kind of thing, to the same edge or the playhead or the start.
        now.open = true;
        now.playing = false;
        now.duration = 24;
        now.time = 19.1234;
        now.packName = s.draft.name;
        now.packId = s.draft.id;
        now.shown = {true, true};
        frames(3);
        for (const auto& t : things) {
            const float start = *t.start();
            dragBy(middle(t.key, t.id), static_cast<float>(19.1234 - start) * 60.f * k + 4.f * k);
            check(near_(*t.start(), 19.1234, 2e-6), std::string("the playhead catches ") + t.what);
            undoAll();
            const auto b = middle(t.key, t.id);
            press(b);
            glide(b, {b.x - (start * 60.f - 1.f) * k, b.y});
            check(*t.start() == 0.f, std::string("and the start does, ") + t.what + " (" + std::to_string(*t.start()) + ")");
            release();
            away();
            undoAll();
        }
        // A join to a block's edge.
        const auto j = middle(0, "join");
        dragBy(j, static_cast<float>(d.clips[1].start - 8.) * 60.f * k - 6.f * k);
        check(near_(d.sections[0].end, d.clips[1].start, 1e-6) && d.sections[1].start == d.sections[0].end, "a join is caught by a block's edge");
        undoAll();
    }
    std::printf("---- The playhead ----\n");
    {
        const auto r = box(-1, "ruler");
        const float y = r.Max.y - 4.f;
        press({xAt(3.), y});
        check(near_(now.time, 3., 1e-3), "a press on the ruler sends the playhead there (" + std::to_string(now.time) + ")");
        glide({xAt(3.), y}, {xAt(8.38), y});
        check(near_(now.time, 8.3333, 1e-5), "dragged, it is caught by a block's edge (" + std::to_string(now.time) + ")");
        const int seeks = stage::seeks;
        frames(20);
        check(stage::seeks == seeks, "held still, the scene is not told again and again");
        glide({xAt(8.38), y}, {xAt(26.), y});
        check(near_(now.time, d.duration(), 1e-4) || now.time <= d.duration() + 1e-4, "and stops at the end (" + std::to_string(now.time) + ")");
        glide({xAt(26.), y}, {xAt(5.02), y});
        io.AddMouseButtonEvent(1, true);
        frames(2);
        io.AddMouseButtonEvent(1, false);
        release();
        check(near_(now.time, 19.1234, 1e-4), "a right-click puts it back (" + std::to_string(now.time) + ")");
        // By its handle, no jump.
        press({xAt(19.1234) + 4.f * k, y});
        check(near_(now.time, 19.1234, 1e-4), "taken by its handle it does not jump");
        release();
        away();
        check(text() == asMade && s.undo.empty() && !s.dirty, "none of it touches the pack");
        // The box.
        const auto f = studioField("##playhead");
        check(f.Min.x > 0.f, "the playhead's number is on show");
        press(f.GetCenter());
        glide(f.GetCenter(), {f.GetCenter().x - 100.f, f.GetCenter().y});
        const double dragged = now.time;
        release();
        check(dragged < 18.3 && dragged > 17.9, "dragged, it moves the playhead (" + std::to_string(dragged) + ")");
        frames(30);
        const auto c_ = f.GetCenter();
        move(c_.x, c_.y);
        for (int i = 0; i < 2; ++i) {
            io.AddMouseButtonEvent(0, true);
            frames(1);
            io.AddMouseButtonEvent(0, false);
            frames(1);
        }
        ctrl(ImGuiKey_A);
        for (const char ch : {'7', '.', '2', '5'}) {
            io.AddInputCharacter(ch);
            frames(1);
        }
        const double typing = now.time;
        io.AddKeyEvent(ImGuiKey_Enter, true);
        frames(2);
        io.AddKeyEvent(ImGuiKey_Enter, false);
        frames(4);
        check(near_(typing, dragged, 1e-3) && near_(now.time, 7.25, 1e-5), "typed, it goes there once Enter is pressed (" + std::to_string(typing) + ", " + std::to_string(now.time) + ")");
        away();
        check(text() == asMade && s.undo.empty() && !s.dirty, "nor does that touch the pack");
    }
    std::printf("---- Frames ----\n");
    {
        const auto combo = studioField("##times").GetCenter();
        const auto pick = [&](int row) {
            press(combo);
            release();
            frames(3);
            const auto b = studioField("##times");
            const float line = ImGui::GetTextLineHeight() + GImGui->Style.ItemSpacing.y;
            ImGuiWindow* list = nullptr;
            for (auto* w : GImGui->Windows) if (w->Active && std::strstr(w->Name, "##Combo")) list = w;
            (void)b;
            if (!list) return false;
            press({list->Pos.x + 30.f, list->Pos.y + list->WindowPadding.y + line * (static_cast<float>(row) + .4f)});
            release();
            away();
            return true;
        };
        check(pick(2) && config::number(L"Studio", L"Frames", 0) == 30, "Frames (30) is chosen, and kept in Settings.ini");
        check(text() == asMade && s.undo.empty(), "which changes nothing in the pack");
        now.open = false;
        frames(2);
        const auto at = middle(8000, "lock");
        dragBy(at, 101.f * k);
        check(near_(d.locks[0].start * 30., std::round(d.locks[0].start * 30.), 1e-4) && d.locks[0].start > 9.5f, "a drag lands on a whole frame (" + std::to_string(d.locks[0].start * 30.) + ")");
        undoAll();
        press(middle(2001, "clip"));
        release();
        const auto f = field("##Starts").GetCenter();
        press(f);
        release();
        check(text() == asMade && s.undo.empty(), "a click on a number between frames leaves it there");
        frames(30);
        press(f);
        glide(f, {f.x + 50.f, f.y});
        check(near_(d.clips[1].start * 30., std::round(d.clips[1].start * 30.), 1e-4) && d.clips[1].start > 8.4f, "dragged, a number goes in whole frames (" + std::to_string(d.clips[1].start * 30.) + ")");
        glide({f.x + 50.f, f.y}, f);
        release();
        away();
        check(text() == asMade && s.undo.empty(), "and back where it began it is the odd time it was");
        shot(L"frames.bmp");
        check(pick(0) && config::number(L"Studio", L"Frames", 0) == 0, "and seconds again");
    }
    std::printf("---- Beats ----\n");
    {
        const auto openBeats = [&] {
            const auto at = studioField("###beats").GetCenter();
            press(at);
            release();
            frames(3);
        };
        openBeats();
        ImGuiWindow* popup = nullptr;
        for (auto* w : GImGui->Windows) if (w->Active && std::strstr(w->Name, "##Popup")) popup = w;
        check(popup != nullptr, "Beats opens its panel");
        if (popup) {
            now.open = now.playing = true;
            now.duration = 24;
            const auto tap = boxOf(ImHashStr("###tap", 0, popup->ID)).GetCenter();
            move(tap.x, tap.y);
            for (int i = 0; i < 9; ++i) {
                now.time = .4 + i * .5 + (i % 2 ? .012 : -.012);  // 120 a minute, by a hand
                io.AddMouseButtonEvent(0, true);
                frames(2);
                io.AddMouseButtonEvent(0, false);
                frames(2);
            }
            shot(L"beats.bmp");
            const auto kept = config::text(L"StudioBeats", std::wstring(s.draft.id.begin(), s.draft.id.end()).c_str());
            float tempo = 0, first = 0;
            int on = 0;
            std::swscanf(kept.c_str(), L"%f %f %d", &tempo, &first, &on);
            check(on == 1 && std::fabs(tempo - 120.f) < 1.f, "tapped along at 120, that is the tempo (" + std::to_string(tempo) + ", first " + std::to_string(first) + ")");
            now.playing = now.open = false;
            move(5.f, 5.f);
            io.AddMouseButtonEvent(0, true);
            frames(2);
            io.AddMouseButtonEvent(0, false);
            frames(4);
            check(text() == asMade && s.undo.empty() && !s.dirty, "none of it is in the pack");
            const double period = 60. / tempo;
            const auto at = middle(8000, "lock");
            dragBy(at, 170.f * k);
            const double beats = (d.locks[0].start - first) / period;
            check(near_(beats, std::round(beats), 1e-3), "a block is caught by a beat (" + std::to_string(d.locks[0].start) + ")");
            undoAll();
        }
        // Off again, or the drags after this would be caught by them.
        openBeats();
        popup = nullptr;
        for (auto* w : GImGui->Windows) if (w->Active && std::strstr(w->Name, "##Popup")) popup = w;
        if (popup) press(boxOf(ImHashStr("Snap to the beats", 0, popup->ID)).GetCenter());
        release();
        press({5.f, 5.f});
        release();
        dragBy(middle(8000, "lock"), 170.f * k);
        check(near_(d.locks[0].start, std::round((8. + px(170) / (60. * k)) * 100.) / 100.), "unticked, it is not (" + std::to_string(d.locks[0].start) + ")");
        undoAll();
        config::remove(L"StudioBeats", std::wstring(s.draft.id.begin(), s.draft.id.end()).c_str());
    }
    std::printf("---- Closed, or another pack, in mid-drag ----\n");
    {
        const auto at = middle(9500, "effect");
        press(at);
        glide(at, {at.x + 100.f * k, at.y});
        const float there = d.effects[0].start;
        s.studioOpen = false;
        frames(10);
        io.AddMouseButtonEvent(0, false);
        frames(3);
        move(700.f, 300.f);
        s.studioOpen = true;
        frames(5);
        check(d.effects[0].start == there && s.undo.size() == 1, "the Studio closed under a drag: it stays where it had come to, one step");
        away();
        undoAll();
        // The window of another program takes the mouse.
        const auto b = middle(9500, "effect");
        press(b);
        glide(b, {b.x + 100.f * k, b.y});
        const float seen = d.effects[0].start;
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        io.AddFocusEvent(false);
        frames(5);
        io.AddFocusEvent(true);
        io.AddMouseButtonEvent(0, false);
        frames(3);
        check(d.effects[0].start == seen && s.undo.size() == 1, "nor does losing the mouse to another window throw it about");
        undoAll();
    }
    std::printf("---- Nudges, the curve, typing ----\n");
    {
        press(middle(0, "join"));
        release();
        away();
        // The second stage has a curve.
        const auto second = middle(1, "join");
        press(second);
        release();
        frames(3);
        check(!d.sections[1].curve.empty(), "the second stage has a curve");
        ImRect curve = field("curve");
        if (curve.Min.x < 0.f) curve = field("##curve");
        check(curve.Min.x > 0.f, "its curve is on show");
        if (curve.Min.x > 0.f) {
            const auto was = d.sections[1].curve;
            const auto same = [&] { return std::equal(was.begin(), was.end(), d.sections[1].curve.begin(), d.sections[1].curve.end(), [](const auto& a, const auto& b) { return a.at == b.at && a.speed == b.speed; }); };
            const std::size_t p = was.size() / 2;
            // Where the point is drawn, by looking for the one the tip's hover rings: work it out from the scale.
            ImVec2 found{-1, -1};
            const float x = curve.Min.x + was[p].at * (curve.Max.x - curve.Min.x);
            for (float y = curve.Min.y + 2.f; y < curve.Max.y && found.x < 0; y += 2.f) {
                press({x, y});
                glide({x, y}, {x + 30.f, y});
                if (!same() && d.sections[1].curve.size() == was.size()) found = {x, y};
                release();
                undoAll();
            }
            check(found.x > 0, "a point of it can be dragged");
            press({found.x + 3.f, found.y + 1.f});
            release();
            check(text() == asMade && s.undo.empty(), "a click on a point does not move it");
            press(found);
            glide(found, {found.x + 40.f, found.y - 20.f});
            const bool moved = !same();
            io.AddMouseButtonEvent(1, true);
            frames(2);
            io.AddMouseButtonEvent(1, false);
            frames(1);
            release();
            check(moved && text() == asMade && s.undo.empty(), "a right-click puts a point back");
            press(found);
            glide(found, {found.x + 40.f, found.y - 20.f});
            release();
            check(s.undo.size() == 1 && !same(), "dragged, it is one step");
            undoAll();
            press(found);
            io.AddMouseButtonEvent(0, false);
            frames(1);
            io.AddMouseButtonEvent(1, true);
            frames(2);
            io.AddMouseButtonEvent(1, false);
            frames(2);
            check(d.sections[1].curve.size() == was.size() - 1 || d.sections[1].curve.empty(), "and on its own a right-click still takes a point away");
            undoAll();
        }
        // A name typed is one step.
        press(middle(8000, "lock"));
        release();
        frames(3);
        const auto label = field("##Label").GetCenter();
        press(label);
        release();
        for (const char ch : {'h', 'a', 'n', 'd', 's'}) {
            io.AddInputCharacter(ch);
            frames(10);
        }
        press(middle(7500, "shot"));
        release();
        away();
        check(d.locks[0].label == "hands" && s.undo.size() == 1, "a name typed is one step (" + std::to_string(s.undo.size()) + ")");
        undoAll();
        check(text() == asMade, "and undone, gone");
    }
    std::printf("---- At the lanes' edge ----\n");
    // The timeline back at its start and at the zoom it opens with.
    const auto home = [&] {
        const auto r = box(-1, "ruler");
        move(r.GetCenter().x, r.Max.y - 2.f);
        io.AddKeyEvent(ImGuiMod_Shift, true);
        for (int i = 0; i < 80; ++i) {
            io.AddMouseWheelEvent(0, 1);
            frames(1);
        }
        io.AddKeyEvent(ImGuiMod_Shift, false);
        frames(2);
        away();
    };
    {
        const float right = ruler().Max.x - 2.f;
        // A join that can go no further: the view waits with it.
        auto at = middle(1, "join");
        press(at);
        glide(at, {right, at.y});
        frames(240);
        const float seen_ = boxOf(idIn(1, "join")).GetCenter().x;
        check(near_(d.sections[1].end, 23.9, 1e-4) && seen_ > ruler().GetCenter().x && seen_ < right + 24.f * k, "held at the edge, a join at its limit stays in view (" + std::to_string(int(right - seen_)) + " px from the pointer)");
        release();
        undoAll();
        home();
        // Nor does it run from something held with Alt, which goes on with the view.
        at = middle(8000, "lock");
        press(at);
        alt(true);
        glide(at, {right, at.y});
        const float seen = boxOf(idIn(8000, "lock")).Min.x, was = d.locks[0].start;
        frames(120);
        const float after = boxOf(idIn(8000, "lock")).Min.x;
        check(std::fabs(after - seen) <= 3.f * k && d.locks[0].start > was + 1.f && d.locks[0].start < was + 5.f,
              "with Alt the view goes on slowly, and the block with it (" + std::to_string(int(after - seen)) + " px along the screen, " + std::to_string(d.locks[0].start - was) + " s)");
        // Alt let go there: still the fine place, till the pointer moves.
        alt(false);
        release();
        check(!near_(d.locks[0].start * 100., std::round(d.locks[0].start * 100.), .02) || near_(d.locks[0].start * 1000., std::round(d.locks[0].start * 1000.), .02), "let go there it stands on a thousandth");
        undoAll();
        home();
        // The playhead at the pack's end.
        now.open = true;
        now.playing = false;
        now.time = 3.;
        frames(2);
        const auto r = box(-1, "ruler");
        press({r.GetCenter().x, r.Max.y - 4.f * k});
        glide({r.GetCenter().x, r.Max.y - 4.f * k}, {right, r.Max.y - 4.f * k});
        frames(420);
        const auto last = boxOf(idIn(2004, "clip"));  // from 60 s to the pack's end
        check(near_(now.time, 63., 1e-3) && last.Min.x > 0.f && std::fabs(last.Max.x - right) < 40.f * k, "nor from the playhead at the pack's end (" + std::to_string(int(right - last.Max.x)) + " px)");
        release();
        now.open = false;
        now.time = 0.;
        home();
        check(text() == asMade && s.undo.empty(), "and the pack is what it was");
    }
    std::printf("---- Alt let go before the button ----\n");
    {
        press(middle(2000, "clip"));
        release();
        frames(30);
        const auto f = field("##Lasts").GetCenter();
        press(f);
        alt(true);
        glide(f, {f.x + 34.f, f.y}, 34);
        const float held = d.clips[0].length;
        alt(false);
        frames(3);
        const float let = d.clips[0].length;
        glide({f.x + 34.f, f.y}, {f.x + 36.f, f.y}, 2);
        const float shaken = d.clips[0].length;
        release();
        check(near_(held, 7.034, 1e-5) && let == held && near_(shaken, held, 2.1e-3) && d.clips[0].length == shaken,
              "a number keeps its fine place too (" + std::to_string(held) + ", then " + std::to_string(let) + ", let go " + std::to_string(d.clips[0].length) + ")");
        undoAll();
        frames(30);
        press(f);
        glide(f, {f.x + 30.f, f.y}, 30);
        const float plain = d.clips[0].length;
        alt(true);
        frames(2);
        const float same = d.clips[0].length;
        glide({f.x + 30.f, f.y}, {f.x + 60.f, f.y}, 30);
        const float fine = d.clips[0].length;
        alt(false);
        glide({f.x + 60.f, f.y}, {f.x + 100.f, f.y}, 40);
        check(near_(plain, 7.3, 1e-5) && same == plain && near_(fine, 7.33, 1e-5) && near_(d.clips[0].length, 7.33 + (40. - 4. * k) * .01, .016),
              "and once the pointer moves on it goes at full speed (" + std::to_string(plain) + ", " + std::to_string(fine) + ", " + std::to_string(d.clips[0].length) + ")");
        release();
        undoAll();
        away();
        // Alt pressed on a block that has just met an edge: it still meets it.
        const auto at = middle(8000, "lock");
        dragBy(at, static_cast<float>(d.clips[1].start - 8.) * 60.f * k + 4.f * k, false);
        const float met = d.locks[0].start;
        alt(true);
        frames(3);
        const float pressed = d.locks[0].start;
        release();
        alt(false);
        away();
        check(met == d.clips[1].start && pressed == met && d.locks[0].start == met, "Alt pressed on a block that meets an edge leaves it there, to the last digit (" + std::to_string(met) + ", " + std::to_string(pressed) + ")");
        undoAll();
    }
    std::printf("---- From the keyboard ----\n");
    for (const auto key : {ImGuiKey_Space, ImGuiKey_Enter}) {
        const auto at = middle(8000, "lock");
        press(at);
        release();
        frames(2);
        GImGui->NavCursorVisible = true;  // as after Tab: it has the keyboard, and shows it
        frames(2);
        const bool lit = GImGui->NavId == idIn(8000, "lock") && io.NavVisible;
        for (int i = 0; i < 12; ++i) {
            if (i == 4) io.AddKeyEvent(key, true);
            if (i == 8) io.AddKeyEvent(key, false);
            io.AddMousePosEvent(at.x + 12.f * k * static_cast<float>(i + 1), at.y);
            frames(1);
        }
        frames(3);
        check(lit, "the block has the keyboard");
        check(text() == asMade && s.undo.empty(), std::string(key == ImGuiKey_Space ? "Space" : "Enter") + " on a block does not take hold of it (" + std::to_string(d.locks[0].start) + ")");
        undoAll();
        press(middle(7500, "shot"));
        release();
        away();
    }
    std::printf("---- Narrow blocks side by side ----\n");
    {
        const Pack kept = s.draft;
        const auto put = [&](std::vector<std::pair<float, float>> times) {
            s.draft = kept;
            for (std::size_t i = 0; i < times.size(); ++i) {
                if (i) s.draft.locks.push_back(kept.locks[0]);
                s.draft.locks[i].start = times[i].first;
                s.draft.locks[i].length = times[i].second;
            }
            s.undo.clear();
            frames(3);
        };
        // What a press at a time, and so many pixels on, takes hold of: which of them, and by which part.
        const auto taken = [&](std::vector<std::pair<float, float>> times, double at, float by) {
            put(times);
            const auto was = s.draft.locks;
            const ImVec2 from{std::floor(xAt(at) + by * k), middle(8000, "lock").y};
            press(from);
            alt(true);
            glide(from, {from.x + 40.f * k, from.y});
            std::string out = "nothing";
            for (std::size_t i = 0; i < was.size(); ++i) {
                const bool start = s.draft.locks[i].start != was[i].start, length = s.draft.locks[i].length != was[i].length;
                if (start || length) out = std::to_string(i) + (start && length ? " start" : length ? " end" : " whole");
            }
            io.AddMouseButtonEvent(1, true);
            frames(2);
            io.AddMouseButtonEvent(1, false);
            release();
            alt(false);
            away();
            return out;
        };
        const auto says = [&](std::vector<std::pair<float, float>> times, double at, float by, const char* wanted, const char* what) {
            const auto got = taken(times, at, by);
            check(got == wanted, std::string(what) + " (" + got + ")");
        };
        const std::vector<std::pair<float, float>> three{{2.f, 3.f}, {5.f, .3f}, {5.3f, 3.f}};
        says(three, 5., -3.f, "0 end", "the end of a block is its own though a narrow one touches it");
        says(three, 5., -7.f, "0 end", "all of its handle");
        says(three, 5., 2.f, "1 start", "the narrow one's start is inside it there");
        says(three, 5.15, 0.f, "1 whole", "its middle still moves it");
        says(three, 5.3, -3.f, "1 end", "its end is inside it too");
        says(three, 5.3, 3.f, "2 start", "and the next one's start is that one's");
        const std::vector<std::pair<float, float>> alone{{2.f, 2.f}, {5.f, .3f}, {7.f, 3.f}};
        says(alone, 5., -4.f, "1 start", "with room about it a narrow one's handles are outside it");
        says(alone, 5.3, 4.f, "1 end", "at both ends");
        says(alone, 5., 2.f, "1 whole", "and all of it moves it");
        const std::vector<std::pair<float, float>> gap{{2.f, 2.9f}, {5.f, .3f}, {7.f, 3.f}};
        says(gap, 5., -3.f, "1 start", "in a gap of six pixels it has the gap");
        says(gap, 4.9, -3.f, "0 end", "and the one before it its own end");
        const std::vector<std::pair<float, float>> sliver{{2.f, 3.f}, {5.f, .1f}, {5.1f, 3.f}};
        says(sliver, 5.05, 0.f, "1 whole", "one too narrow for any handles is moved from anywhere on it");
        s.draft = kept;
        s.undo.clear();
        s.changed();
        frames(70);
        check(text() == asMade && fileText() == fileMade, "and the pack is put back");
    }
    std::printf("---- Many expressions ----\n");
    {
        const Pack kept = s.draft;
        s.draft.expressions.clear();
        s.draft.clips.resize(1);
        s.draft.sounds.clear();
        s.draft.cameras.clear();
        s.draft.shots.clear();
        s.draft.events.clear();
        s.draft.attachments.clear();
        s.draft.effects.clear();
        s.draft.sections.clear();
        const auto lone = s.draft;
        // As a VMD's come: hundreds, a few hundredths to a few tenths of a second apart.
        for (int i = 0; i < 300; ++i) {
            auto x = kept.expressions[0];
            x.start = 1.f + .0733f * static_cast<float>(i);
            x.length = .1111f + .01f * static_cast<float>(i % 7);
            s.draft.expressions.push_back(x);
        }
        s.changed();
        frames(3);
        now.open = false;
        const auto at = middle(8000, "lock");
        press(at);
        glide(at, {at.x + 20.f * k, at.y}, 4);
        int tried = 0, caught = 0;
        for (int i = 0; i < 160; ++i) {
            const float to = std::floor(at.x + 20.f * k) + static_cast<float>(i);
            io.AddMousePosEvent(to, at.y);
            frames(1);
            const double wanted = std::round((8. + (to - at.x) / (60. * k)) * 100.) / 100.;
            ++tried;
            if (!near_(d.locks[0].start, wanted, .0101)) ++caught;
        }
        check(caught * 20 < tried, "among hundreds of expressions a block still goes where the pointer does (" + std::to_string(caught) + " of " + std::to_string(tried) + " places caught)");
        release();
        undoAll();
        // The ruler, a pixel at a time.
        now.open = true;
        now.time = 0.;
        frames(2);
        const auto r = box(-1, "ruler");
        const float y = r.Max.y - 4.f * k, from = std::floor(xAt(9.2));  // clear of what the clip and the lock catch
        press({from, y});
        glide({from, y}, {from + 10.f, y}, 10);
        int stuck = 0;
        double last = now.time, leap = 0.;
        for (int i = 11; i < 150; ++i) {
            io.AddMousePosEvent(from + static_cast<float>(i), y);
            frames(1);
            if (near_(now.time, last, 1e-6)) ++stuck;
            leap = (std::max)(leap, now.time - last);
            last = now.time;
        }
        release();
        check(stuck * 5 < 139 && leap < 3. / (60. * k) + .011, "and the ruler scrubs smoothly (" + std::to_string(stuck) + " of 139 pixels left the scene where it was, the greatest leap " + std::to_string(leap) + " s)");
        now.open = false;
        now.time = 0.;
        // One on its own catches as ever.
        s.draft = lone;
        auto x = kept.expressions[0];
        x.start = 5.1234f;
        x.length = 1.7f;
        s.draft.expressions.push_back(x);
        frames(3);
        const auto b = middle(8000, "lock");
        dragBy(b, static_cast<float>(5.1234 - 8.) * 60.f * k + 5.f * k);
        check(near_(d.locks[0].start, 5.1234, 1e-6), "an expression with room about it catches (" + std::to_string(d.locks[0].start) + ")");
        s.draft = kept;
        s.undo.clear();
        s.redo.clear();
        s.changed();
        frames(70);
        check(text() == asMade && fileText() == fileMade, "and the pack is put back");
    }
    std::printf("---- A window with little room ----\n");
    {
        // So low that the selection's controls take room from the lanes: what is pressed must stay in sight.
        const auto size = io.DisplaySize;
        for (const float tall : {size.y, 760.f * k, 640.f * k}) {
            io.DisplaySize.y = tall;
            frames(6);
            press(middle(1000, "role"));  // whose controls are few
            release();
            away();
            frames(4);
            auto* w = windowOf("lanes");
            ImGui::SetScrollY(w, w->ScrollMax.y);
            frames(4);
            const float before = w->InnerClipRect.Max.y;
            const auto b = boxOf(idIn(8000, "lock"));
            const auto shows = [&] {
                const auto now_ = boxOf(idIn(8000, "lock"));
                const auto* lanes = windowOf("lanes");
                return now_.Min.x > 0.f && now_.Min.y >= lanes->InnerClipRect.Min.y - 1.f && now_.Max.y <= lanes->InnerClipRect.Max.y + 1.f;
            };
            const bool first = shows();
            const ImVec2 at{std::floor(b.GetCenter().x), std::floor(b.GetCenter().y)};
            press(at);
            glide(at, {at.x + 60.f * k, at.y});
            frames(5);
            shot(L"low" + std::to_wstring(int(tall)) + L".bmp");
            const bool held = shows() && windowOf("lanes")->InnerClipRect.Max.y == before;
            release();
            frames(5);
            const float after = windowOf("lanes")->InnerClipRect.Max.y;
            check(first && held && shows() && near_(d.locks[0].start, 9., .02), "a block pressed on the last lane stays in sight, held and after (" + std::to_string(int(tall)) + " px tall, the lanes' edge " +
                                                                                    std::to_string(int(before)) + " then " + std::to_string(int(after)) + (first ? "" : ", not in sight before") + (held ? "" : ", not while held") + ", it starts at " +
                                                                                    std::to_string(d.locks[0].start) + ")");
            undoAll();
        }
        io.DisplaySize = size;
        frames(8);
        away();
    }
    std::printf("---- Another pack comes in ----\n");
    {
        const Pack kept = s.draft;
        auto other = library::newPack("Other pack");
        auto p = kept;
        p.id = other.pack.id;
        p.name = other.pack.name;
        std::string error;
        savePack(other.folder, p, error);
        s.refresh();
        frames(3);
        const auto read = [](const std::filesystem::path& folder) {
            std::ifstream in(folder / L"pack.json", std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        };
        const auto otherMade = read(other.folder);
        const auto type = [&](const char* what) {
            for (const char* c = what; *c; ++c) {
                io.AddInputCharacter(*c);
                frames(1);
            }
        };
        const auto after = [&](const char* what) {
            s.choose(other.folder);  // as when something has finished: not by a click here
            frames(4);
            const ImVec2 at{700.f * k, 5.f};
            move(at.x, at.y);
            io.AddMouseButtonEvent(0, true);
            frames(2);
            release();
            frames(80);
            check(packText(s.draft) == otherMade && read(other.folder) == otherMade && s.undo.empty(), std::string(what) + ": the pack that came in is as it was (its first stage is '" + s.draft.sections[0].name + "')");
            s.choose(made);
            frames(4);
            s.draft = kept;
            s.undo.clear();
            s.redo.clear();
            s.changed();
            frames(70);
        };
        press(middle(0, "name"));
        release();
        type("Kissing");
        after("a stage's name open for typing");
        press(middle(8000, "lock"));
        release();
        frames(3);
        press(field("##Label").GetCenter());
        release();
        type("hands");
        press(middle(0, "join"));
        release();
        away();
        frames(3);
        press(field("##Name").GetCenter());
        release();
        type("Waltz");
        after("a name in the controls");
        press(middle(0, "join"));
        release();
        frames(30);
        {
            const auto f = field("##Ends").GetCenter();
            press(f);
            glide(f, {f.x + 50.f, f.y});
            s.choose(other.folder);
            frames(2);
            glide({f.x + 50.f, f.y}, {f.x + 90.f, f.y});
            release();
            after("a number being dragged");
        }
        std::error_code gone;
        std::filesystem::remove_all(other.folder, gone);
        s.refresh();
        frames(3);
        check(text() == asMade && fileText() == fileMade, "and this one is put back");
    }
    std::printf("---- The free camera, and a right-click ----\n");
    {
        // A scene plays, the free camera is on, and the mouse goes on moving with the right button still down.
        now.open = now.playing = true;
        now.time = 1.;
        now.duration = 24;
        camera::flying = true;
        frames(4);
        const auto turned = [&](const std::function<void()>& what) {
            director::turned = 0.f;
            what();
            return director::turned;
        };
        const auto slide = [&](ImVec2 a, ImVec2 b) {
            for (int i = 1; i <= 10; ++i) {
                ml::input::mouseMoved += (b.x - a.x) / 10.f;
                io.AddMousePosEvent(a.x + (b.x - a.x) * i / 10.f, a.y + (b.y - a.y) * i / 10.f);
                frames(1);
            }
        };
        const auto right = [&](bool down) {
            ml::input::rightDown = down;
            io.AddMouseButtonEvent(1, down);
            frames(1);
        };
        const ImVec2 clear{ruler().GetCenter().x, 60.f * k};
        move(clear.x, clear.y);
        const float free_ = turned([&] {
            right(true);
            slide(clear, {clear.x + 100.f, clear.y});
            right(false);
        });
        check(free_ > 0.f, "the right button held turns the free camera, as ever");
        const auto at = middle(8000, "lock");
        press(at);
        glide(at, {at.x + 90.f * k, at.y});
        const float spent = turned([&] {
            right(true);
            slide({at.x + 90.f * k, at.y}, {at.x + 150.f * k, at.y});
            io.AddMouseButtonEvent(0, false);  // the left one first
            frames(2);
            slide({at.x + 150.f * k, at.y}, {at.x + 190.f * k, at.y});
            right(false);
        });
        check(spent == 0.f && text() == asMade && s.undo.empty(), "the right-click that puts a block back does not, even with the left button up first (" + std::to_string(spent) + ")");
        move(clear.x, clear.y);
        const float again = turned([&] {
            right(true);
            slide(clear, {clear.x + 100.f, clear.y});
            right(false);
        });
        check(again > 0.f, "and the next one does again");
        camera::flying = false;
        now = {};
        frames(4);
        undoAll();
        home();
    }
    std::printf("---- A press beside the blocks ----\n");
    {
        const auto window = [&] { return windowOf("lanes")->Pos; };
        const auto was = window();
        const ImVec2 at{std::floor(xAt(14.5)), middle(8000, "lock").y};
        press(at);
        glide(at, {at.x - 80.f, at.y - 30.f});
        const auto now_ = window();
        const float gone = boxOf(idIn(8000, "lock")).Min.x;
        release();
        check(was.x == now_.x && was.y == now_.y, "a drag on an empty part of the lanes does not move the Studio (" + std::to_string(int(now_.x - was.x)) + "," + std::to_string(int(now_.y - was.y)) + ")");
        check(near_(gone, xAt(8.) - 80.f, 1.) && field("##Ends").Min.x < 0.f, "it takes the view along, pixel for pixel, and selects nothing (" + std::to_string(xAt(8.) - gone) + ")");
        glide({at.x - 80.f, at.y - 30.f}, at);
        press({at.x - 80.f, at.y});
        glide({at.x - 80.f, at.y}, at);
        release();
        press(at);
        release();
        away();
        check(field("##Ends").Min.x > 0.f, "a click there still brings up the stage's controls");
        check(text() == asMade && s.undo.empty(), "and changes nothing");
        // A very narrow stage: its end is taken hold of, not its name.
        const Pack kept = s.draft;
        s.draft.sections[0].end = s.draft.sections[1].start = 2.f;
        s.draft.sections[1].end = s.draft.sections[2].start = 2.2f;
        frames(3);
        const auto join = box(1, "join");
        dragBy({join.Min.x + 2.f * k, join.GetCenter().y}, 120.f * k);
        check(near_(d.sections[1].end, 4.2, .02), "the join of a very narrow stage can be dragged (" + std::to_string(d.sections[1].end) + ")");
        s.draft = kept;
        s.undo.clear();
        s.redo.clear();
        s.changed();
        frames(70);
        check(text() == asMade && fileText() == fileMade, "and the pack is put back");
    }
    std::printf("---- Handles ----\n");
    // Another pack, whose animations, sound and camera are really there.
    std::filesystem::path second;
    {
        auto made_ = library::newPack("Handles check");
        second = made_.folder;
        const auto motion = [&](const wchar_t* name, float seconds, bool over) {
            Motion m;
            m.name = "Test";
            m.frames = static_cast<unsigned>(seconds * 60.f) + 1;
            m.has[sPelvis] = m.has[sLHand] = true;
            m.overlay[sLHand] = over;
            m.turns.assign(std::size_t(m.frames) * 2, Quat{0, 0, 0, 1});
            m.places.assign(std::size_t(m.frames) * sFingers, Vec3{});
            return writeMotion(second / L"motions" / name, m);
        };
        check(motion(L"walk.motion", 4.f, false) && motion(L"hand.motion", 2.f, true), "two motions are written");
        {
            // Four seconds of MMD camera: a header, no bones, no faces, two keys.
            std::string vmd("Vocaloid Motion Data 0002", 25);
            vmd.resize(50);
            const auto number = [&](std::uint32_t value) { vmd.append(reinterpret_cast<const char*>(&value), 4); };
            number(0);
            number(0);
            number(2);
            for (const std::uint32_t frame : {0u, 120u}) {
                number(frame);
                vmd.append(52, '\0');
                number(30);
                vmd.push_back('\0');
            }
            number(0);
            number(0);
            std::filesystem::create_directories(second / L"cameras");
            std::ofstream(second / L"cameras" / L"song.vmd", std::ios::binary) << vmd;
        }
        auto& p = made_.pack;
        p.roles = {{"Lead"}, {"Partner", 0, -.9f, 180}};
        const auto clip = [&](int role, const char* name, const char* file, float start, float length, float in) {
            Clip c;
            c.role = role;
            c.motion = file;
            c.name = name;
            c.start = start;
            c.length = length;
            c.in = in;
            c.blendIn = c.blendOut = .5f;
            p.clips.push_back(c);
        };
        clip(0, "Walk", "walk.motion", 0.f, 4.f, 0.f);
        clip(0, "Turn", "walk.motion", 4.f, 6.f, 1.f);       // meets the one before, and goes round at 7 s
        clip(0, "Wait", "walk.motion", 12.f, 6.f, 0.f);      // after a gap, and its file has run out at 16 s
        clip(0, "Hand", "hand.motion", 1.f, 3.f, 0.f);       // over the walk
        clip(1, "Bow", "walk.motion", 2.f, 4.f, .5f);
        clip(1, "Long", "walk.motion", 5.f, 6.f, 0.f);       // the two cross over
        clip(1, "Inside", "walk.motion", 7.f, 2.f, 0.f);     // wholly under the one before
        clip(1, "Near", "walk.motion", 11.1f, 3.f, 0.f);     // a gap of a tenth
        p.clips[1].loop = true;
        p.clips[1].loopBlend = .3f;
        p.clips[2].loop = false;
        for (const int i : {0, 2, 3, 4, 5, 6, 7}) p.clips[std::size_t(i)].loop = false;
        p.clips[5].loop = true;
        p.sounds = {{"waltz.wav", "Waltz", 1.f, 6.f, 1.f, 1, false, false, true}};
        p.cameras.push_back({"song.vmd", "Camera", 0, 1.f, 5.f, .5f, 1.f});
        Shot close;
        close.name = "Close";
        close.start = 9.f;
        close.length = 4.f;
        close.glide = .5f;
        p.shots = {close};
        Lock hands;
        hands.start = 10.f;
        hands.length = 5.f;
        hands.blendIn = hands.blendOut = .5f;
        p.locks = {hands, hands};
        p.locks[1].start = 12.f;
        Expression smile;
        smile.role = 1;
        smile.face = "happy";
        smile.start = 2.f;
        smile.length = 6.f;
        smile.fadeIn = smile.fadeOut = .5f;
        p.expressions = {smile};
        Attachment sword;
        sword.start = 3.f;
        sword.length = 4.f;
        sword.blendIn = sword.blendOut = .5f;
        p.attachments = {sword};
        Effect fade;
        fade.start = 10.f;
        fade.length = 3.f;
        fade.fadeIn = fade.fadeOut = .5f;
        p.effects = {fade};
        p.sections = {{"First", 0, 8, Section::Mode::loop, "Go on"}, {"Second", 8, 16, Section::Mode::hold, "Leave"}, {"Third", 16, 20}};
        std::string error;
        p.tidy();
        savePack(second, p, error);
        s.refresh();
        s.choose(second);
        now = {};
        frames(8);
    }
    const std::string whole = text();
    const auto secondFile = fileText();
    const auto untouched = [&] { return text() == whole && s.undo.empty() && !s.dirty; };
    const auto grip = [&](int key, const char* name) { return box(key, name); };
    const auto nothing = [&] {
        // A click on the ruler's far end would move the playhead; one over the names selects the pack.
        const auto b = box(8000, "lock");
        press({ruler().Min.x - 60.f * k, b.GetCenter().y});
        release();
        away();
    };
    const auto pick = [&](int key, const char* name) {
        // By a place on it clear of its handles.
        const auto b = box(key, name);
        press({std::floor(b.Min.x + (b.Max.x - b.Min.x) * .4f), std::floor(b.GetCenter().y)});
        release();
        away();
    };
    struct Grip_ { int key; const char* id; const char* grip; const char* what; At value; float by; double wanted; };
    // Dragged 30 pixels, half a second, one way or the other.
    const std::vector<Grip_> gripped{
        {2000, "clip", "blendin", "a clip's blend in", AT(clips[0].blendIn), 30.f, 1.}, {2000, "clip", "blendout", "a clip's blend out", AT(clips[0].blendOut), -30.f, 1.},
        {2004, "clip", "slip", "which part of a clip plays", AT(clips[4].in), 12.f, .3}, {2000, "clip", "stretch", "a clip's speed", AT(clips[0].speed), 60.f, .8},
        {2001, "clip", "loopblend", "a clip's loop blend", AT(clips[1].loopBlend), 30.f, .8}, {4000, "sound", "slip", "which part of a sound plays", AT(sounds[0].in), -30.f, 1.5},
        {7000, "camera", "slip", "which part of a camera's file plays", AT(cameras[0].in), 12.f, .3}, {7500, "shot", "blendin", "a shot's glide", AT(shots[0].glide), 30.f, 1.},
        {8000, "lock", "blendin", "a lock's blend in", AT(locks[0].blendIn), 30.f, 1.}, {8000, "lock", "blendout", "a lock's blend out", AT(locks[0].blendOut), -30.f, 1.},
        {9000, "object", "blendin", "an object's blend in", AT(attachments[0].blendIn), 30.f, 1.}, {9000, "object", "blendout", "an object's blend out", AT(attachments[0].blendOut), -30.f, 1.},
        {9500, "effect", "blendin", "an effect's fade in", AT(effects[0].fadeIn), 30.f, 1.}, {9500, "effect", "blendout", "an effect's fade out", AT(effects[0].fadeOut), -30.f, 1.},
        {10000, "face", "blendin", "an expression's fade in", AT(expressions[0].fadeIn), 30.f, 1.}, {10000, "face", "blendout", "an expression's fade out", AT(expressions[0].fadeOut), -30.f, 1.}};
    if (config::number(L"Studio", L"Snap", 1) != 0) toggleSnap();
    for (const auto& g : gripped) {
        const std::string what = g.what;
        // Out only once its block is the one selected, so the first press on a block always moves or trims it.
        nothing();
        check(grip(g.key, g.grip).Min.x < 0.f, what + ": no handle before its block is selected");
        pick(g.key, g.id);
        check(untouched(), "selecting it changes nothing");
        box(g.key, g.id);
        const auto b = grip(g.key, g.grip);
        const auto body = boxOf(idIn(g.key, g.id));
        check(b.Min.x > 0.f && b.Min.y >= body.Min.y - 1.f && b.Max.y <= body.Max.y + 1.f, "selected, it has its handle, on the block");
        if (b.Min.x < 0.f) continue;
        const ImVec2 at{std::floor(b.GetCenter().x), std::floor(b.GetCenter().y)};
        const float was = *g.value();
        dragBy(at, g.by * k);
        const float now_ = *g.value();
        auto other = s.draft;
        check(near_(now_, g.wanted, .011) && s.undo.size() == 1, what + " is dragged (" + std::to_string(was) + " to " + std::to_string(now_) + "), one step");
        undoAll();
        check(text() == whole, "undone, it is as it was");
        // Only what it says changes: the block stays where it is, and all but a stretched one as long.
        pick(g.key, g.id);
        press(at);
        glide(at, {at.x + g.by * k, at.y});
        shot((std::wstring(L"grip_") + std::to_wstring(&g - gripped.data()) + L".bmp").c_str());
        const auto place = box(g.key, g.id);
        check(near_(place.Min.x, body.Min.x, 1.) && (std::strcmp(g.grip, "stretch") == 0 ? place.Max.x > body.Max.x + 40.f * k : near_(place.Max.x, body.Max.x, 1.)), "the block itself stays");
        io.AddMouseButtonEvent(1, true);
        frames(2);
        io.AddMouseButtonEvent(1, false);
        frames(1);
        check(text() == whole, "a right-click puts it back");
        release();
        press(at);
        glide(at, {at.x + g.by * k, at.y});
        glide({at.x + g.by * k, at.y}, at);
        release();
        away();
        check(untouched(), "and dragged out and back it is what it was, with no step");
        undoAll();
    }
    {
        // Stretched, a clip plays the same part of its file.
        pick(2000, "clip");
        const auto at = grip(2000, "stretch").GetCenter();
        dragBy(at, 240.f * k);
        check(near_(d.clips[0].speed * d.clips[0].length, 4., 2e-3) && near_(d.clips[0].length, 8., .02), "stretched to twice as long a clip plays at half the speed (" + std::to_string(d.clips[0].speed) + "x, " + std::to_string(d.clips[0].length) + " s)");
        undoAll();
        // A blend is no longer than its clip, and no shorter than nothing.
        pick(2000, "clip");
        const auto in = grip(2000, "blendin").GetCenter();
        dragBy(in, 400.f * k);
        check(near_(d.clips[0].blendIn, 4.), "a blend goes no further than the end of its clip (" + std::to_string(d.clips[0].blendIn) + ")");
        undoAll();
        pick(2000, "clip");
        dragBy(in, -100.f * k);
        check(d.clips[0].blendIn == 0.f, "and no nearer than its start");
        const auto still = grip(2000, "blendin");
        check(still.Min.x > 0.f, "from where it can be taken again");
        const float corner = box(2000, "clip").Min.x;
        dragBy(still.GetCenter(), 30.f * k);
        check(near_(d.clips[0].blendIn, .5, .02) && near_(corner, box(2000, "clip").Min.x, .6), "and pulled out (" + std::to_string(d.clips[0].blendIn) + ")");
        undoAll();
        // The ends and the middle go on doing what they did, with the handles out.
        pick(2000, "clip");
        const auto b = box(2000, "clip");
        dragBy({b.Max.x - 3.f * k, b.GetCenter().y}, 30.f * k);
        check(near_(d.clips[0].length, 4.5, .011) && d.clips[0].speed == 1.f && d.clips[0].start == 0.f, "with its handles out a clip is still trimmed by its end (" + std::to_string(d.clips[0].length) + ")");
        undoAll();
        pick(2002, "clip");
        const auto w = box(2002, "clip");
        for (const float share : {.2f, .5f, .7f}) {
            dragBy({w.Min.x + (w.Max.x - w.Min.x) * share, w.GetCenter().y}, 30.f * k);
            check(near_(d.clips[2].start, 12.5, .011) && d.clips[2].length == 6.f, "and moved by the rest of it");
            undoAll();
            pick(2002, "clip");
        }
        // The numbers they set are the numbers below.
        pick(2000, "clip");
        dragBy(grip(2000, "blendin").GetCenter(), 30.f * k);
        const auto f = field("##Blend in");
        check(f.Min.x > 0.f, "the Blend in number is still there");
        frames(30);
        press(f.GetCenter());
        glide(f.GetCenter(), {f.GetCenter().x + 20.f, f.GetCenter().y});
        release();
        check(d.clips[0].blendIn > 1.05f && s.undo.size() == 2, "and goes on from where the handle left it (" + std::to_string(d.clips[0].blendIn) + ")");
        away();
        undoAll();
        toggleSnap();
        // The end of a clip catches where its file comes round.
        const auto turn = box(2001, "clip");
        dragBy({turn.Max.x - 3.f * k, turn.GetCenter().y}, 61.f * k);
        check(near_(d.clips[1].length, 7., 1e-4), "a looped clip's end is caught where its file comes round (" + std::to_string(d.clips[1].length) + ")");
        undoAll();
        const auto wait = box(2002, "clip");
        dragBy({wait.Max.x - 3.f * k, wait.GetCenter().y}, -116.f * k);
        check(near_(d.clips[2].length, 4., 1e-4), "and one that plays once where its file ends (" + std::to_string(d.clips[2].length) + ")");
        undoAll();
    }
    std::printf("---- Another character's lane ----\n");
    {
        const auto down = [&](int key, const char* id, int to, float dx, bool letGo = true) {
            const auto b = box(key, id);
            const ImVec2 at{std::floor(b.Min.x + (b.Max.x - b.Min.x) * .4f), std::floor(b.GetCenter().y)};
            const auto lane_ = box(1000 + to, "role");
            press(at);
            glide(at, {at.x + dx, lane_.GetCenter().y});
            if (letGo) {
                release();
                away();
            }
            return at;
        };
        down(2000, "clip", 1, 6.f * k);
        check(d.clips[0].role == 1 && d.clips[0].start == 0.f && s.undo.size() == 1, "a clip is dragged to the other character, at the time it had (" + std::to_string(d.clips[0].start) + "), one step");
        undoAll();
        check(text() == whole, "undone, it is back");
        down(2002, "clip", 1, 300.f * k);
        check(d.clips[2].role == 1 && near_(d.clips[2].start, 17., .1), "with a new time as well if it goes along too (" + std::to_string(d.clips[2].start) + ")");
        undoAll();
        const auto at = down(2000, "clip", 1, 0.f, false);
        check(d.clips[0].role == 1, "over there, held");
        shot(L"lane.bmp");
        glide({at.x, box(1001, "role").GetCenter().y}, at);
        check(d.clips[0].role == 0, "back over its own");
        release();
        away();
        check(untouched(), "let go there, nothing has changed: no step");
        down(2000, "clip", 1, 40.f * k, false);
        io.AddMouseButtonEvent(1, true);
        frames(2);
        io.AddMouseButtonEvent(1, false);
        release();
        away();
        check(untouched(), "a right-click puts it back in its own lane");
        const auto face_ = box(10000, "face");
        const ImVec2 from{std::floor(face_.GetCenter().x), std::floor(face_.GetCenter().y)};
        press(from);
        glide(from, {from.x, box(1000, "role").GetCenter().y});
        release();
        away();
        check(d.expressions[0].role == 0 && d.expressions[0].start == 2.f && s.undo.size() == 1, "an expression goes to the other character too");
        undoAll();
        const auto wave = middle(4000, "sound");
        press(wave);
        glide(wave, {wave.x + 60.f * k, wave.y - 120.f * k});
        release();
        away();
        check(near_(d.sounds[0].start, 2., .02) && text().size() > 10, "a sound just goes along, wherever the pointer is");
        undoAll();
        // A hand that wavers on its way along.
        const auto b = middle(2000, "clip");
        press(b);
        glide(b, {b.x + 60.f * k, b.y + 12.f * k});
        check(d.clips[0].role == 0, "a hand that wavers on its way along changes no lanes");
        release();
        away();
        undoAll();
    }
    std::printf("---- Blocks under each other ----\n");
    {
        for (const auto& [key, name] : {std::pair<int, const char*>{2004, "Bow"}, {2005, "Long"}, {2006, "Inside"}, {2003, "Hand"}}) {
            const auto b = box(key, "clip");
            press(b.GetCenter());
            release();
            const auto before = d.clips[std::size_t(key - 2000)].start;
            dragBy(box(key, "clip").GetCenter(), 30.f * k);
            check(d.clips[std::size_t(key - 2000)].start != before && s.undo.size() == 1, std::string(name) + " can be clicked and dragged, whatever lies over it");
            undoAll();
        }
        dragBy(middle(8001, "lock"), 60.f * k);
        check(d.locks[1].start > 12.5f && d.locks[0].start == 10.f, "and each of two locks that overlap");
        undoAll();
        away();
        pick(2001, "clip");
        shot(L"rows.bmp");
    }
    std::printf("---- The view ----\n");
    // The seconds a pixel and the second at the left edge, from two joins in view.
    const auto view = [&] {
        std::vector<std::pair<double, double>> at;
        for (int i = 0; i < 3; ++i)
            if (const auto b = boxOf(idIn(i, "join")); b.Min.x > 0.f) at.push_back({s.draft.sections[std::size_t(i)].end, b.GetCenter().x});
        std::pair<double, double> out{0., 0.};
        if (at.size() >= 2) {
            out.first = (at.back().second - at.front().second) / (at.back().first - at.front().first);
            out.second = at.front().first - (at.front().second - ruler().Min.x) / out.first;
        }
        return out;
    };
    const auto start = [&] {
        // As a pack opens: by way of another one, both looked at anew.
        const auto fit = field("Fit", "lanes").GetCenter();
        press(fit);
        release();
        frames(3);
    };
    const auto choose = [&](const char* what) {
        start();
        ImGuiWindow* popup = nullptr;
        for (auto* w : GImGui->Windows) if (w->Active && std::strstr(w->Name, "##Popup")) popup = w;
        if (!popup) return false;
        const auto at = boxOf(ImHashStr(what, 0, popup->ID)).GetCenter();
        press(at);
        release();
        frames(40);
        away();
        return true;
    };
    const auto wide = [&] { return double(ruler().Max.x - ruler().Min.x); };
    {
        check(choose("Everything"), "Fit opens its list");
        auto v = view();
        check(v.first > 0. && v.second <= 0. && v.second + wide() / v.first >= 20. && wide() / v.first < 24., "Everything shows the whole scene (" + std::to_string(v.second) + " to " + std::to_string(v.second + wide() / v.first) + ")");
        shot(L"everything.bmp");
        // About the pointer.
        const auto join = boxOf(idIn(1, "join")).GetCenter();
        move(join.x, join.y + 60.f * k);
        for (int i = 0; i < 4; ++i) {
            io.AddMouseWheelEvent(0, 1);
            frames(2);
        }
        frames(40);
        const auto after = boxOf(idIn(1, "join")).GetCenter();
        const auto b = boxOf(idIn(8001, "lock"));
        check(near_(after.x, join.x, 1.5) && (b.Max.x - b.Min.x) / 5. > v.first * 1.9, "the wheel zooms about the pointer (" + std::to_string(after.x - join.x) + " px off)");
        for (int i = 0; i < 4; ++i) {
            io.AddMouseWheelEvent(0, -1);
            frames(2);
        }
        frames(40);
        const auto out_ = view();
        check(near_(out_.first, v.first, v.first * .01), "and back out");
        press({boxOf(idIn(1, "join")).GetCenter().x, boxOf(idIn(1, "join")).GetCenter().y});
        release();
        away();
        choose("This stage");
        v = view();
        check(v.first > 0. && v.second < 8. && v.second > 7.7 && near_(v.second + wide() / v.first, 16., .3), "This stage shows the selected one (" + std::to_string(v.second) + " to " + std::to_string(v.second + wide() / v.first) + ")");
        choose("Everything");
        pick(9500, "effect");
        choose("The selection");
        const auto e = boxOf(idIn(9500, "effect"));
        check(e.Min.x > ruler().Min.x && e.Min.x < ruler().Min.x + 60.f * k && e.Max.x < ruler().Max.x && e.Max.x > ruler().Max.x - 60.f * k, "The selection shows what is selected, end to end");
        shot(L"selection.bmp");
        choose("Everything");
        // Along: Shift and the wheel, a wheel that goes sideways, the middle button, the empty lanes.
        for (int i = 0; i < 6; ++i) press(field("+##zoom", "lanes").GetCenter()), release();
        frames(40);
        const auto r = ruler();
        const ImVec2 clear{r.GetCenter().x, box(1000, "role").GetCenter().y};  // over the walk, which fills the view
        const auto left = [&] {
            // Read from the scene: what second is at the left edge.
            const float y = ruler().Max.y - 4.f * k;
            now.open = true;
            alt(true);
            press({ruler().Min.x + 30.f * k, y});
            const double at = now.time;
            release();
            alt(false);
            return at;
        };
        now.duration = 20;
        const double at0 = left();
        move(clear.x, clear.y);
        io.AddKeyEvent(ImGuiMod_Shift, true);
        for (int i = 0; i < 3; ++i) io.AddMouseWheelEvent(0, -1), frames(2);
        io.AddKeyEvent(ImGuiMod_Shift, false);
        frames(40);
        const double at1 = left();
        check(at1 > at0 + .1, "Shift and the wheel go along (" + std::to_string(at0) + " to " + std::to_string(at1) + ")");
        move(clear.x, clear.y);
        for (int i = 0; i < 3; ++i) io.AddMouseWheelEvent(1, 0), frames(2);
        frames(40);
        check(near_(left(), at0, .02), "and a wheel that goes sideways, back");
        const ImVec2 on = clear;
        move(on.x, on.y);
        io.AddMouseButtonEvent(2, true);
        frames(2);
        glide(on, {on.x - 200.f * k, on.y});
        io.AddMouseButtonEvent(2, false);
        frames(3);
        const double at2 = left();
        check(at2 > at0 + .1 && untouched(), "the middle button takes the view along from anywhere, a block too, and the block stays (" + std::to_string(at2) + ")");
        const auto stage = [&] {
            // The second one, from end to end.
            choose("Everything");
            press(boxOf(idIn(1, "join")).GetCenter());
            release();
            away();
            choose("This stage");
        };
        // The overview.
        const auto strip = [&] { return boxOf(idIn(-1, "overview")); };
        stage();
        const auto o = strip();
        const auto xOf = [&](double seconds) { return o.Min.x + static_cast<float>(seconds / 20. * (o.Max.x - o.Min.x)); };
        const auto was = view();
        check(o.Min.x > 0.f, "the overview is there");
        press({xOf(12.), o.GetCenter().y});
        glide({xOf(12.), o.GetCenter().y}, {xOf(10.), o.GetCenter().y});
        release();
        frames(3);
        const double a = left();
        press({xOf(10.), o.GetCenter().y});
        glide({xOf(10.), o.GetCenter().y}, {xOf(12.), o.GetCenter().y});
        release();
        away();
        frames(3);
        auto back = view();
        check(near_(a, was.second + 30. * k / was.first - 2., .05) && near_(back.second, was.second, .05) && near_(back.first, was.first, .5), "its box dragged moves the view, and back (" + std::to_string(a) + ")");
        // By its right end, further out.
        const float end = xOf(was.second + wide() / was.first);
        press({end + 2.f * k, o.GetCenter().y});
        glide({end + 2.f * k, o.GetCenter().y}, {end + 2.f * k + (xOf(2.) - xOf(0.)), o.GetCenter().y});
        release();
        away();
        back = view();
        check(back.first < was.first * .9 && near_(back.second, was.second, .05), "by an end it zooms (" + std::to_string(was.first) + " to " + std::to_string(back.first) + ")");
        shot(L"overview.bmp");
        stage();
        press({xOf(2.), o.GetCenter().y});
        release();
        frames(40);
        const double there = left();
        check(there < 1., "a click beside the box goes there (" + std::to_string(there) + ")");
        for (int i = 0; i < 2; ++i) {
            move(xOf(3.), o.GetCenter().y);
            io.AddMouseButtonEvent(0, true);
            frames(1);
            io.AddMouseButtonEvent(0, false);
            frames(1);
        }
        frames(40);
        away();
        v = view();
        check(v.first > 0. && v.second <= 0. && v.second + wide() / v.first >= 20., "a double-click shows everything");
        check(untouched() && fileText() == secondFile, "and none of that touches the pack");
    }
    std::printf("---- The view goes along with the playhead ----\n");
    {
        now.open = now.playing = true;
        now.duration = 20;
        now.time = 1.;
        choose("Everything");
        for (int i = 0; i < 6; ++i) press(field("+##zoom", "lanes").GetCenter()), release();
        frames(40);
        const auto headX = [&] {
            // Where the scene's clock is on the screen: the triangle over it cannot be asked for, so from the view.
            const auto v = view();
            return v;
        };
        (void)headX;
        const auto play = [&](double from, double to) {
            for (double t = from; t < to; t += 1. / 30.) {
                now.time = t;
                frames(1);
            }
        };
        const auto shows = [&](double t) {
            // A place on the ruler sent to and read back would move the clock; the lock and clips tell enough.
            now.playing = false;
            frames(2);
            const float y = ruler().Max.y - 4.f * k;
            const double keep = now.time;
            alt(true);
            press({ruler().Min.x + 12.f * k, y});
            const double first = now.time;
            release();
            press({ruler().Max.x - 12.f * k, y});
            const double last = now.time;
            release();
            alt(false);
            away();
            now.time = keep;
            now.playing = true;
            frames(2);
            return t >= first - .3 && t <= last + .3;
        };
        play(1., 15.);
        frames(30);
        check(shows(15.), "while it plays the view stays with the playhead");
        shot(L"follow.bmp");
        // Moved by hand it stays there.
        now.time = 15.;
        const auto o = boxOf(idIn(-1, "overview"));
        press({o.Min.x + 4.f, o.GetCenter().y});
        release();
        away();
        play(15., 17.);
        check(!shows(17.), "moved away by hand while it plays, it stays where it was put");
        const auto follow = studioField("Follow").GetCenter();
        check(follow.x > 0.f, "the Follow switch is on show");
        now.time = 1.;
        frames(5);
        press(follow);
        release();
        away();
        check(config::number(L"Studio", L"Follow", 1) == 0, "unticked, it is kept in Settings.ini");
        now.time = 1.;
        choose("Everything");
        for (int i = 0; i < 6; ++i) press(field("+##zoom", "lanes").GetCenter()), release();
        frames(40);
        now.time = 0.;
        press({o.Min.x + 4.f, o.GetCenter().y});
        release();
        frames(20);
        play(0., 17.);
        check(!shows(17.), "and the view stays put");
        press(follow);
        release();
        away();
        check(config::number(L"Studio", L"Follow", 1) == 1, "ticked again");
        // The playhead dragged is heard, unless that is turned off.
        {
            const auto sound = studioField("Scrub sound").GetCenter();
            check(sound.x > 0.f, "the Scrub sound switch is on show");
            const auto bar = ruler();
            const auto along = [&] {
                const int heard = stage::scrubs, sought = stage::seeks;
                press({bar.GetCenter().x, bar.Max.y - 4.f * k});
                move(bar.GetCenter().x + 60.f * k, bar.Max.y - 4.f * k);
                release();
                away();
                return std::pair(stage::seeks > sought, stage::scrubs > heard);
            };
            check(along() == std::pair(true, true), "the playhead dragged, moments of the sounds are heard");
            press(sound);
            release();
            away();
            check(config::number(L"Studio", L"ScrubSound", 1) == 0, "unticked, it is kept in Settings.ini");
            check(along() == std::pair(true, false), "and the playhead moves in silence");
            press(sound);
            release();
            away();
            check(config::number(L"Studio", L"ScrubSound", 1) == 1 && along() == std::pair(true, true), "ticked again, they are heard again");
        }
        // The ruler taken hold of while it plays: paused for as long as it is held.
        const auto r = ruler();
        const int plays = stage::plays, pauses = stage::pauses;
        press({r.GetCenter().x, r.Max.y - 4.f * k});
        check(stage::pauses == pauses + 1, "a scene that plays is paused while its playhead is dragged");
        release();
        check(stage::plays == plays + 1, "and plays on from there");
        now.open = now.playing = true;
        play(0., 17.);
        frames(30);
        check(shows(17.), "played to near its end, the view has gone along");
        now.open = now.playing = false;
        now.time = 0.;
        frames(40);
        now.open = true;
        check(shows(0.), "stopped, the view is back at the start with the playhead");
        now = {};
        away();
        choose("Everything");
        check(untouched(), "nor does any of that touch the pack");
        // A press on a block while the view is still on its way moves the block under the pointer, not the pointer.
        const auto clicked = [&](ImVec2 at) {
            io.AddMousePosEvent(at.x, at.y);
            io.AddMouseButtonEvent(0, true);
            frames(8);
            io.AddMouseButtonEvent(0, false);
            frames(3);
        };
        const auto on = [&](int key, const char* name) { return middle(key, name); };
        int moved = 0;
        for (const int wait : {0, 1, 3, 5, 8, 12}) {
            choose("Everything");
            frames(40);
            const auto at = on(2001, "clip");
            move(at.x + 40.f * k, at.y);
            io.AddMouseWheelEvent(0, 2.f);
            frames(1 + wait);
            clicked(on(2001, "clip"));
            moved += !untouched();
            undoAll();
        }
        check(!moved, "a click just after the wheel, while the view zooms, moves nothing (" + std::to_string(moved) + " of 6 did)");
        moved = 0;
        int turned = 0;
        for (const int wait : {0, 1, 2, 4, 6, 9}) {
            choose("Everything");
            for (int i = 0; i < 6; ++i) press(field("+##zoom", "lanes").GetCenter()), release();
            now.open = now.playing = true;
            now.duration = 20;
            now.time = 0.;
            frames(40);
            for (int i = 0; i < 1200; ++i) {
                const float was = places[idIn(2001, "clip")].box.Min.x;
                now.time += 1. / 60.;
                frames(1);
                if (std::fabs(places[idIn(2001, "clip")].box.Min.x - was) > 2.f) {
                    ++turned;
                    break;
                }
            }
            for (int i = 0; i < wait; ++i) now.time += 1. / 60., frames(1);
            const auto r_ = ruler();
            const ImVec2 inView{r_.GetCenter().x, 0.f};
            for (int key : {2000, 2001, 2002, 2003}) {
                const auto b = boxOf(idIn(key, "clip"));
                if (b.Min.x < inView.x - 250.f && b.Max.x > inView.x - 220.f) {
                    clicked({inView.x - 235.f, b.GetCenter().y});
                    break;
                }
            }
            moved += !untouched();
            now = {};
            undoAll();
        }
        check(turned == 6 && !moved, "nor does one as the view turns over after the playhead (" + std::to_string(moved) + " of " + std::to_string(turned) + " did)");
        away();
        choose("Everything");
        check(untouched(), "the pack is what it was");
    }
    std::printf("---- The playhead from the keyboard ----\n");
    {
        now.open = true;
        now.duration = 20;
        now.time = 1.;
        nothing();
        const auto key = [&](ImGuiKey which, ImGuiKey with = ImGuiKey_None) {
            if (with != ImGuiKey_None) io.AddKeyEvent(with, true), frames(1);
            io.AddKeyEvent(which, true);
            frames(1);
            io.AddKeyEvent(which, false);
            frames(1);
            if (with != ImGuiKey_None) io.AddKeyEvent(with, false);
            frames(2);
            return now.time;
        };
        check(near_(key(ImGuiKey_RightArrow), 1.1, 1e-4), "Right is a tenth of a second on (" + std::to_string(now.time) + ")");
        check(near_(key(ImGuiKey_LeftArrow), 1., 1e-4), "Left is one back");
        check(near_(key(ImGuiKey_RightArrow, ImGuiMod_Shift), 2., 1e-4), "with Shift ten");
        check(near_(key(ImGuiKey_LeftArrow, ImGuiMod_Alt), 1.99, 1e-4), "with Alt a tenth of one (" + std::to_string(now.time) + ")");
        check(near_(key(ImGuiKey_LeftArrow), 1.9, 1e-4), "and from between two steps to the nearest that way (" + std::to_string(now.time) + ")");
        check(near_(key(ImGuiKey_DownArrow), 2., 1e-4) && near_(key(ImGuiKey_DownArrow), 3., 1e-4), "Down goes to where the next thing begins or ends (" + std::to_string(now.time) + ")");
        check(near_(key(ImGuiKey_UpArrow), 2., 1e-4), "and Up to the one before");
        check(near_(key(ImGuiKey_DownArrow, ImGuiMod_Shift), d.duration(), 1e-4), "Shift and Down to the end (" + std::to_string(now.time) + ")");
        check(key(ImGuiKey_RightArrow) <= d.duration() + 1e-4, "and no further");
        check(key(ImGuiKey_UpArrow, ImGuiMod_Shift) == 0., "Shift and Up to the start");
        // Held down it goes on.
        io.AddKeyEvent(ImGuiKey_RightArrow, true);
        frames(60);
        io.AddKeyEvent(ImGuiKey_RightArrow, false);
        frames(2);
        const double held = now.time;
        check(held > .8 && near_(held * 10., std::round(held * 10.), 1e-3), "held down it goes on, step by step (" + std::to_string(held) + ")");
        // Not while someone types, nor with a list open, nor with something held.
        pick(8000, "lock");
        const auto label = field("##Label").GetCenter();
        press(label);
        release();
        const double typing = now.time;
        io.AddInputCharacter('h');
        frames(2);
        check(key(ImGuiKey_LeftArrow) == typing && key(ImGuiKey_DownArrow) == typing, "not while a name is typed");
        nothing();
        undoAll();
        start();
        check(key(ImGuiKey_RightArrow) == typing && key(ImGuiKey_DownArrow) == typing, "nor with a list open");
        press({5.f, 5.f});
        release();
        const auto at = middle(8000, "lock");
        press(at);
        check(key(ImGuiKey_RightArrow) == typing, "nor with a block held");
        release();
        // Tab goes from control to control as ever, and the arrows with it.
        io.AddKeyEvent(ImGuiKey_Tab, true);
        frames(1);
        io.AddKeyEvent(ImGuiKey_Tab, false);
        frames(3);
        const bool shown_ = io.NavVisible;
        check(shown_ && key(ImGuiKey_RightArrow) == typing, "after Tab the arrows go from control to control, as ever");
        nothing();
        frames(3);
        check(near_(key(ImGuiKey_RightArrow), typing + .1, 1e-4), "until the mouse is used again (" + std::to_string(typing) + " to " + std::to_string(now.time) + ")");
        now = {};
        frames(3);
        check(untouched(), "none of it touches the pack");
        s.choose(second);
    }
    std::printf("---- What it says ----\n");
    {
        choose("Everything");
        const auto v = view();
        const auto x = [&](double t) { return ruler().Min.x + static_cast<float>((t - v.second) * v.first); };
        const auto says = [&](int key, const char* id, double t, const wchar_t* name, const char* what) {
            const auto b = box(key, id);
            move(x(t), b.GetCenter().y + 3.f);
            frames(60);
            ImGuiWindow* tip_ = nullptr;
            for (auto* w : GImGui->Windows) if (w->Active && !w->Hidden && std::strstr(w->Name, "##Tooltip")) tip_ = w;
            check(tip_ != nullptr, what);
            shot(std::wstring(L"says_") + name + L".bmp");
            away();
        };
        says(2000, "clip", .2, L"in", "a clip's beginning says how it comes in");
        says(2001, "clip", 4.1, L"over", "where a clip takes over it says from which");
        says(2004, "clip", 5.5, L"cross", "where two overlap it says they cross over");
        says(2002, "clip", 17., L"held", "where a file has run out it says so");
        says(2005, "clip", 10.98, L"gap", "a small gap is pointed out");
        says(2001, "clip", 8., L"loop", "and where a stage goes back");
        const auto help = studioField("?").GetCenter();
        move(help.x, help.y);
        frames(60);
        ImGuiWindow* tip_ = nullptr;
        for (auto* w : GImGui->Windows) if (w->Active && !w->Hidden && std::strstr(w->Name, "##Tooltip")) tip_ = w;
        check(tip_ && tip_->Size.x <= io.DisplaySize.x && tip_->Size.y <= io.DisplaySize.y, "the help behind ? fits the screen (" + std::to_string(tip_ ? int(tip_->Size.x) : 0) + " by " + std::to_string(tip_ ? int(tip_->Size.y) : 0) + ")");
        shot(L"help.bmp");
        away();
        check(untouched(), "nor does looking");
    }
    {
        now = {};
        s.choose(made);
        frames(6);
        std::error_code gone;
        std::filesystem::remove_all(second, gone);
        s.refresh();
        frames(3);
        check(text() == asMade && fileText() == fileMade, "the first pack is as it was");
    }
    std::printf("---- Several at once ----\n");
    std::filesystem::path third, fourth;
    {
        const auto motionIn = [&](const std::filesystem::path& folder, const wchar_t* name, float seconds, float turn) {
            Motion m;
            m.name = "Test";
            m.frames = static_cast<unsigned>(seconds * 60.f) + 1;
            m.has[sPelvis] = true;
            m.turns.assign(m.frames, Quat{0, turn, 0, std::sqrt(1.f - turn * turn)});
            m.places.assign(std::size_t(m.frames) * sFingers, Vec3{});
            return writeMotion(folder / L"motions" / name, m);
        };
        auto a = library::newPack("Several check"), b = library::newPack("Goes to check");
        third = a.folder;
        fourth = b.folder;
        // The two have a walk of the same name that is not the same, and one that is.
        check(motionIn(third, L"walk.motion", 8.f, 0.f) && motionIn(third, L"bow.motion", 3.f, 0.f) && motionIn(fourth, L"walk.motion", 8.f, .5f) && motionIn(fourth, L"bow.motion", 3.f, 0.f), "the motions are written");
        const auto clip = [](Pack& p, int role, const char* name, const char* file, float start, float length) {
            Clip c;
            c.role = role;
            c.motion = file;
            c.name = name;
            c.start = start;
            c.length = length;
            p.clips.push_back(c);
        };
        auto& p = a.pack;
        p.roles = {{"Lead"}, {"Partner", 0, -.9f, 180}};
        clip(p, 0, "Walk 1", "walk.motion", 0.f, 8.f);
        clip(p, 0, "Walk 2", "walk.motion", 8.f, 8.f);
        clip(p, 0, "Walk 3", "walk.motion", 16.f, 8.f);
        clip(p, 1, "Bow 1", "bow.motion", 2.f, 3.f);
        clip(p, 1, "Bow 2", "bow.motion", 9.f, 3.f);
        Expression smile;
        smile.role = 1;
        smile.face = "happy";
        smile.start = 9.f;
        smile.length = 2.f;
        p.expressions = {smile};
        p.sounds = {{"step.wav", "Step", 4.f, 1.f, 0, 1, false, false, false}};
        p.events = {{0, 5.f, -1, "part.hide", "Cloak", "", "Cloak off", true}, {1, 0, 1, "part.hide", "Cloak", "", "By button", true}};
        Lock hands;
        hands.start = 6.f;
        hands.length = 2.f;
        p.locks = {hands};
        Effect fade;
        fade.start = 18.f;
        fade.length = 2.f;
        p.effects = {fade};
        p.sections = {{"First", 0, 8}, {"Second", 8, 16, Section::Mode::loop, "Go on"}, {"Third", 16, 24, Section::Mode::hold, "Leave"}};
        std::filesystem::create_directories(third / L"sounds");
        std::ofstream(third / L"sounds" / L"step.wav", std::ios::binary) << "not really a sound";
        std::string error;
        p.tidy();
        savePack(third, p, error);
        auto& q = b.pack;
        q.roles = {{"Him"}, {"Her"}};
        clip(q, 1, "Theirs", "walk.motion", 0.f, 4.f);
        q.tidy();
        savePack(fourth, q, error);
        s.refresh();
        s.choose(third);
        now = {};
        frames(8);
        // The player's own, as most that are worked on here: without the line that says otherwise the controls take the
        // same room whatever is selected, and what is measured on the lanes below stays where it was.
        ui::sayMine({third, fourth}, true);
        frames(4);
        s.undo.clear();
    }
    {
        const std::string made_ = text();
        const std::string file = fileText();
        const auto same = [&] { return text() == made_ && s.undo.empty() && !s.dirty; };
        const auto shift = [&](bool down) {
            io.AddKeyEvent(ImGuiMod_Shift, down);
            frames(1);
        };
        const auto on = [&](int key, const char* name) {
            const auto b = box(key, name);
            return ImVec2{std::floor(b.Min.x + (b.Max.x - b.Min.x) * .5f), std::floor(b.GetCenter().y)};
        };
        const auto tap = [&](int key, const char* name, bool more = false) {
            if (more) shift(true);
            press(on(key, name));
            release();
            if (more) shift(false);
            away();
        };
        const auto count = [&] { return ui::selectedInStudio().size(); };
        const auto is = [&](edits::Kind kind, std::size_t index) { const auto& all = ui::selectedInStudio();
            return std::find(all.begin(), all.end(), edits::Ref{kind, index}) != all.end(); };
        using edits::Kind;
        if (config::number(L"Studio", L"Snap", 1) != 0) toggleSnap();
        choose("Everything");
        const double per = (boxOf(idIn(1, "join")).GetCenter().x - boxOf(idIn(0, "join")).GetCenter().x) / 8.;  // pixels a second
        const auto far_ = [&](double seconds) { return static_cast<float>(std::round(seconds * per)); };
        const auto clicked = [&](const char* what, const char* window = "controls") {
            const auto b = field(what, window);
            if (b.Min.x < 0.f) return false;
            press(b.GetCenter());
            release();
            away();
            return true;
        };

        // Selecting.
        tap(2003, "clip");
        check(count() == 1 && is(Kind::clip, 3), "a click selects a block");
        tap(2004, "clip", true);
        tap(8000, "lock", true);
        check(count() == 3 && is(Kind::clip, 3) && is(Kind::clip, 4) && is(Kind::lock, 0), "clicks with Shift held select others with it, on any lane");
        check(boxOf(idIn(8000, "blendin")).Min.x < 0.f && boxOf(idIn(2003, "stretch")).Min.x < 0.f, "several have no handles out");
        shot(L"several.bmp");
        tap(2004, "clip", true);
        check(count() == 2 && !is(Kind::clip, 4), "one more click with Shift leaves a block out again");
        tap(6001, "event", true);
        check(count() == 3 && is(Kind::event, 1), "an action that waits for a button can be one of them");
        tap(8000, "lock");
        check(count() == 1 && is(Kind::lock, 0), "a plain click on one of them selects it alone");
        tap(1, "name", true);
        check(count() == 1 && ui::selectedInStudio()[0].kind == Kind::section, "a stage is selected by itself");
        press(boxOf(idIn(-1, "ruler")).GetCenter());
        release();
        tap(2003, "clip", true);
        check(count() == 1 && is(Kind::clip, 3), "and a block with Shift takes its place");
        check(same(), "none of it touches the pack");

        // The box.
        const auto boxed = [&](ImVec2 from, ImVec2 to, bool letGo = true) {
            shift(true);
            press(from);
            glide(from, to);
            if (letGo) {
                release();
                shift(false);
                away();
            }
        };
        nothing();
        check(count() == 0, "a click on empty lanes selects nothing");
        const auto xs = [&](double seconds) { return static_cast<float>(boxOf(idIn(0, "join")).GetCenter().x + (seconds - 8.) * per); };
        {
            // From the free place after the second bow on their lane, up to the first character's. Where the lanes do not
            // all fit, the two are brought in first.
            on(2003, "clip");
            const float roleOne = on(2001, "clip").y, roleTwo = on(2003, "clip").y;
            check(on(2001, "clip").y == roleOne, "both characters' lanes are in view");
            const ImVec2 from{xs(13.), roleTwo}, to{xs(8.5), roleOne};
            boxed(from, to, false);
            shot(L"box.bmp");
            check(count() >= 2 && is(Kind::clip, 1) && is(Kind::clip, 4) && !is(Kind::clip, 0) && !is(Kind::clip, 3), "a box drawn with Shift selects what it touches (" + std::to_string(count()) + ")");
            glide(to, {xs(12.5), roleTwo});
            check(count() == 0, "and leaves out what it no longer does");
            glide({xs(12.5), roleTwo}, {xs(8.5), roleTwo});
            release();
            shift(false);
            away();
            check(is(Kind::clip, 4) && !is(Kind::clip, 1), "let go, what is in it stays selected");
            const auto had = count();
            boxed({xs(5.6), roleTwo}, {xs(4.), roleTwo});
            check(count() == had + 1 && is(Kind::clip, 3) && is(Kind::clip, 4), "a second box adds to the first");
            boxed({xs(13.), roleTwo}, {xs(1.), roleOne}, false);
            const bool more = count() > had + 1;
            io.AddMouseButtonEvent(1, true);
            frames(2);
            io.AddMouseButtonEvent(1, false);
            frames(2);
            const bool back = count() == had + 1;
            release();
            shift(false);
            away();
            check(more && back && count() == had + 1, "a right-click puts back what was selected before the box");
            shift(true);
            press({xs(13.), roleTwo});
            release();
            shift(false);
            away();
            check(count() == had + 1, "a click with Shift that hits nothing changes nothing");
            const auto was = view();
            press({xs(13.), roleTwo});
            glide({xs(13.), roleTwo}, {xs(13.) - 60.f, roleTwo});
            release();
            away();
            check(view().second > was.second || near_(view().second, was.second, 1e-3), "dragged without Shift the lanes still move");
            choose("Everything");
            check(same(), "and the pack is as it was");
        }

        // Moved together.
        nothing();
        tap(2003, "clip");
        tap(4000, "sound", true);
        tap(8000, "lock", true);
        {
            const auto at = on(2003, "clip");
            press(at);
            glide(at, {at.x + far_(3.), at.y});
            const float by = d.clips[3].start - 2.f;
            check(by > 2.8f && near_(d.sounds[0].start, 4. + by, 1e-3) && near_(d.locks[0].start, 6. + by, 1e-3) && d.clips[4].start == 9.f && d.events[0].time == 5.f, "one dragged, the others selected go the same way and nothing else does");
            shot(L"group.bmp");
            glide({at.x + far_(3.), at.y}, {at.x - far_(6.), at.y});
            check(d.clips[3].start == 0.f && near_(d.sounds[0].start, 2., 1e-3) && near_(d.locks[0].start, 4., 1e-3), "no further than the first of them can, and they keep their distance");
            glide({at.x - far_(6.), at.y}, at);
            release();
            away();
            check(same() && count() == 3, "out and back is no step, and they stay selected");
            press(at);
            glide(at, {at.x + far_(2.), at.y});
            io.AddMouseButtonEvent(1, true);
            frames(2);
            io.AddMouseButtonEvent(1, false);
            release();
            away();
            check(same() && count() == 3, "a right-click puts all of them back");
            dragBy(at, far_(2.));
            check(s.undo.size() == 1 && text() != made_, "moved together it is one step");
            ctrl(ImGuiKey_Z);
            check(text() == made_ && count() == 3, "and one Ctrl+Z, after which they are selected still");
            s.redo.clear();
            // By a place that is an end of it: a group is not trimmed.
            const auto b = box(2003, "clip");
            dragBy({b.Max.x - 3.f, b.GetCenter().y}, far_(1.));
            check(d.clips[3].length == 3.f && near_(d.clips[3].start, 3., .05), "taken by an end they move as well");
            undoAll();
        }
        // To another character's lanes, together.
        nothing();
        tap(2003, "clip");
        tap(10000, "face", true);
        tap(8000, "lock", true);
        {
            on(2000, "clip");
            const auto at = on(2003, "clip");
            const ImVec2 up{at.x, on(2000, "clip").y};
            press(at);
            glide(at, up);
            check(d.clips[3].role == 0 && d.expressions[0].role == 0 && d.locks[0].role == 0, "they go to another character together, a lock staying whose it is");
            glide(up, at);
            release();
            away();
            check(same(), "and back");
            tap(2000, "clip", true);
            press(on(2003, "clip"));
            glide(at, up);
            check(d.clips[3].role == 1 && d.expressions[0].role == 1, "but not where one of them would be nobody's");
            release();
            away();
            undoAll();
        }

        // Snapping: the one held, or either end of all of them.
        toggleSnap();
        nothing();
        tap(2003, "clip");  // 2 to 5
        tap(8000, "lock", true);   // 6 to 8
        {
            const auto at = on(2003, "clip");
            press(at);
            glide(at, {at.x + far_(8.) - px(4), at.y});  // the lock's end to near 16
            check(near_(d.locks[0].start + d.locks[0].length, 16.) && near_(d.clips[3].start, 10.), "the end of the last of them snaps too (" + std::to_string(d.locks[0].start + d.locks[0].length) + ")");
            release();
            away();
            undoAll();
        }

        // What follows.
        nothing();
        const auto ripple = [&](int key, const char* name, float x, double seconds, bool letGo = true) {
            const auto b = box(key, name);
            const ImVec2 at{std::floor(b.Min.x + (b.Max.x - b.Min.x) * x), std::floor(b.GetCenter().y)};
            shift(true);
            press(x > .9f ? ImVec2{b.Max.x - 3.f, at.y} : at);
            glide(at, {at.x + far_(seconds), at.y});
            if (letGo) {
                release();
                shift(false);
                away();
            }
        };
        toggleSnap();
        {
            const auto at = on(2004, "clip");
            ripple(2004, "clip", .5f, 2., false);
            const float by = d.clips[4].start - 9.f;
            check(by > 1.9f && near_(d.expressions[0].start, 9. + by, 1e-3) && near_(d.sections[1].end, 16. + by, 1e-3) && near_(d.clips[2].start, 16. + by, 1e-3) && near_(d.sections[2].end, 24. + by, 1e-3) &&
                      near_(d.effects[0].start, 18. + by, 1e-3) && near_(d.clips[1].length, 8. + by, 1e-3) && d.clips[1].start == 8.f && d.clips[3].start == 2.f && d.sections[0].end == 8.f,
                  "with Shift all that follows goes along, the stages too (" + std::to_string(by) + ")");
            check(count() == 1 && is(Kind::clip, 4), "and the block dragged is the one selected");
            shot(L"ripple.bmp");
            // Shift let go: only the block itself.
            shift(false);
            glide({at.x + far_(2.), at.y}, {at.x + far_(1.), at.y});
            check(near_(d.sections[1].end, 16.) && near_(d.clips[2].start, 16.) && near_(d.expressions[0].start, 9.) && d.clips[1].length == 8.f && near_(d.clips[4].start, 10., .05), "let go of Shift and move on, and it goes alone");
            shift(true);
            glide({at.x + far_(1.), at.y}, {at.x + far_(1.5), at.y});
            check(near_(d.sections[1].end - 16.f, d.clips[4].start - 9.f, 1e-3), "held again, all of it goes along again");
            glide({at.x + far_(1.5), at.y}, at);
            release();
            shift(false);
            away();
            check(same(), "out and back is what it was");
            ripple(2004, "clip", .5f, 2.);
            check(s.undo.size() == 1 && d.sections[1].end > 17.8f, "one step, with Shift let go after the button");
            undoAll();
            // Shift let go a moment before the button.
            ripple(2004, "clip", .5f, 2., false);
            shift(false);
            release();
            away();
            check(d.sections[1].end > 17.8f, "or a moment before it");
            undoAll();
        }
        {
            ripple(2003, "clip", 1.f, 1.);
            const float by = d.clips[3].length - 3.f;
            check(by > .9f && near_(d.events[0].time, 5. + by, 1e-3) && near_(d.locks[0].start, 6. + by, 1e-3) && near_(d.sections[0].end, 8. + by, 1e-3) && d.sounds[0].start == 4.f && d.clips[3].start == 2.f &&
                      near_(d.clips[0].length, 8. + by, 1e-3) && near_(d.clips[1].start, 8. + by, 1e-3) && d.clips[1].in == 0.f,
                  "a block made longer with Shift pushes on what begins when it is over (" + std::to_string(by) + ")");
            undoAll();
            check(text() == made_, "undone, all of it is back");
        }

        // A stage's end.
        {
            const auto at = on(0, "join");
            press(at);
            glide(at, {at.x + far_(1.), at.y});
            const float by = d.sections[0].end - 8.f;
            check(by > .9f && near_(d.clips[0].length, 8. + by, 1e-3) && near_(d.clips[1].start, 8. + by, 1e-3) && near_(d.clips[1].length, 8. - by, 1e-3) && near_(d.locks[0].start, 6. + by, 1e-3) && d.sections[1].end == 16.f &&
                      d.clips[4].start == 9.f && d.clips[2].start == 16.f,
                  "a stage's end takes along the blocks that begin or end on it, and no others (" + std::to_string(by) + ")");
            shot(L"join.bmp");
            glide({at.x + far_(1.), at.y}, at);
            release();
            away();
            check(same(), "and back");
            shift(true);
            press(at);
            glide(at, {at.x + far_(1.), at.y});
            release();
            shift(false);
            away();
            const float all = d.sections[0].end - 8.f;
            check(all > .9f && near_(d.sections[1].end, 16. + all, 1e-3) && near_(d.sections[2].end, 24. + all, 1e-3) && near_(d.clips[4].start, 9. + all, 1e-3) && near_(d.clips[1].length, 8., 1e-3) && near_(d.effects[0].start, 18. + all, 1e-3) &&
                      s.undo.size() == 1,
                  "with Shift all that comes after it goes along");
            undoAll();
            // By its number, the stage alone.
            press(at);
            release();
            away();
            const auto ends = field("##Ends");
            check(ends.Min.x > 0.f, "its number is still there");
            press(ends.GetCenter());
            glide(ends.GetCenter(), {ends.GetCenter().x + 60.f, ends.GetCenter().y}, 6);
            release();
            away();
            check(d.sections[0].end > 8.3f && d.clips[0].length == 8.f && d.clips[1].start == 8.f, "and moves the stage's end alone");
            undoAll();
        }

        // Deleted together.
        nothing();
        tap(2003, "clip");
        tap(4000, "sound", true);
        tap(6000, "event", true);
        io.AddKeyEvent(ImGuiKey_Delete, true);
        frames(1);
        io.AddKeyEvent(ImGuiKey_Delete, false);
        frames(3);
        check(d.clips.size() == 4 && d.sounds.empty() && d.events.size() == 1 && count() == 0 && s.undo.size() == 1, "Delete takes all of them away, in one step");
        ctrl(ImGuiKey_Z);
        check(text() == made_, "and Undo brings them back");
        undoAll();

        std::printf("---- Copied, pasted, split ----\n");
        now.open = true;
        now.duration = 24;
        now.time = 12.;
        frames(3);
        nothing();
        check(studioField("Paste").Min.x < 0.f || !clicked("Paste") || same(), "with nothing copied there is nothing to paste");
        tap(2003, "clip");
        tap(8000, "lock", true);
        ctrl(ImGuiKey_C);
        check(same(), "copying changes nothing");
        ctrl(ImGuiKey_V);
        check(d.clips.size() == 6 && near_(d.clips[5].start, 12.) && d.clips[5].role == 1 && d.locks.size() == 2 && near_(d.locks[1].start, 16.) && s.undo.size() == 1 && count() == 2 && is(Kind::clip, 5) && is(Kind::lock, 1),
              "pasted, the first of them is at the playhead, and they are what is selected");
        shot(L"pasted.bmp");
        ctrl(ImGuiKey_Z);
        check(text() == made_ && count() == 0, "one step back");
        undoAll();
        tap(2003, "clip");
        ctrl(ImGuiKey_X);
        check(d.clips.size() == 4 && s.undo.size() == 1, "Ctrl+X takes away what it copies");
        undoAll();
        tap(1000, "role");
        ctrl(ImGuiKey_V);
        check(d.clips.size() == 6 && d.clips[5].role == 0, "one character's block goes to the character selected");
        undoAll();
        tap(2003, "clip");
        tap(4000, "sound", true);
        ctrl(ImGuiKey_J);
        check(d.clips.size() == 6 && near_(d.clips[5].start, 5.) && near_(d.sounds[1].start, 7.) && s.undo.size() == 1, "Ctrl+J puts the same again right after them");
        undoAll();
        now.time = 10.;
        frames(2);
        tap(2001, "clip");
        tap(2004, "clip", true);
        ctrl(ImGuiKey_K);
        check(d.clips.size() == 7 && near_(d.clips[1].length, 2.) && near_(d.clips[5].start, 10.) && near_(d.clips[5].in, 2.) && near_(d.clips[5].length, 6.) && near_(d.clips[6].start, 10.) && s.undo.size() == 1 && count() == 2, "Ctrl+K cuts them in two at the playhead");
        shot(L"split.bmp");
        undoAll();
        check(text() == made_, "undone, they are whole");
        check(s.message.find("Loop blend") == std::string::npos, "nothing is said of a Loop blend where none is lost");
        {
            // The second stage goes round, and a clip lasts all through it with a blend of its own.
            const Pack kept_ = s.draft;
            s.draft.clips[1].loopBlend = .4f;
            s.changed();
            tap(2001, "clip");
            ctrl(ImGuiKey_K);
            check(d.clips.size() == 6 && s.message.find("Loop blend") != std::string::npos, "one that loses its Loop blend is cut, and that is said (" + s.message + ")");
            shot(L"split_loop.bmp");
            s.draft = kept_;
            s.message.clear();
            s.changed();
            frames(80);
            s.undo.clear();
            s.redo.clear();
            check(text() == made_, "and all is as it was");
        }
        {
            // A join taken further back than a clip that touches it is long: it stops where that can be no shorter.
            const Pack kept_ = s.draft;
            auto short_ = s.draft.clips[0];
            short_.name = "Turn";
            short_.start = s.draft.clips[0].length = 5.f;
            short_.length = 3.f;
            s.draft.clips.push_back(short_);
            s.changed();
            const std::string before = text();
            nothing();
            s.undo.clear();
            const auto at = on(0, "join");
            press(at);
            glide(at, {at.x - far_(6.), at.y});
            shot(L"says_stops.bmp");
            check(near_(d.sections[0].end, 5.05, 1e-3) && near_(d.clips[5].start, 5.) && near_(arrange::endOf(d.clips[5]), d.sections[0].end) && near_(d.clips[1].start, d.sections[0].end),
                  "a join stops where a clip that goes along can be no shorter, and all three still meet (" + std::to_string(d.sections[0].end) + ")");
            glide({at.x - far_(6.), at.y}, at);
            release();
            away();
            check(text() == before && s.undo.empty(), "and dragged back again nothing has changed");
            s.draft = kept_;
            s.changed();
            frames(80);
            s.undo.clear();
            s.redo.clear();
        }
        now.time = 3.;
        frames(2);
        ctrl(ImGuiKey_K);
        check(same(), "nothing is cut where the playhead is not");
        // The buttons.
        now.time = 10.;
        frames(2);
        tap(2001, "clip");
        const auto within = [&](const char* label) {
            auto* w = windowOf("controls");
            if (w) ImGui::SetScrollY(w, w->ScrollMax.y);
            frames(3);
            return clicked(label);
        };
        check(within("Split") && d.clips.size() == 6, "Split does the same");
        undoAll();
        tap(2003, "clip");
        check(within("Copy") && same(), "so does Copy");
        check(within("Duplicate##blocks") && d.clips.size() == 6, "and Duplicate");
        undoAll();
        {
            const auto paste = studioField("Paste");
            check(paste.Min.x > 0.f, "Paste is on show");
            press(paste.GetCenter());
            release();
            away();
            check(d.clips.size() == 6 && near_(d.clips[5].start, 10.), "and pastes");
            undoAll();
        }
        tap(2003, "clip");
        tap(8000, "lock", true);
        check(within("Delete") && d.clips.size() == 4 && d.locks.empty() && s.undo.size() == 1, "Delete takes them all");
        undoAll();
        // A stage's blocks, and a character's.
        press(on(1, "join"));
        release();
        away();
        check(within("Select its blocks") && count() == 4 && is(Kind::clip, 1) && is(Kind::clip, 4) && is(Kind::face, 0) && is(Kind::event, 1), "a stage selects its blocks (" + std::to_string(count()) + ")");
        shot(L"stage.bmp");
        tap(1001, "role");
        check(within("Select their blocks") && count() == 3 && is(Kind::clip, 3) && is(Kind::clip, 4) && is(Kind::face, 0), "and a character theirs (" + std::to_string(count()) + ")");
        undoAll();
        check(text() == made_, "neither changes the pack");

        // Into another pack, with the files.
        nothing();
        tap(2000, "clip");
        tap(2003, "clip", true);
        tap(4000, "sound", true);
        ctrl(ImGuiKey_C);
        now = {};
        s.choose(fourth);
        frames(8);
        s.undo.clear();
        {
            const std::string there = text();
            now.open = true;
            now.duration = 4;
            now.time = 1.;
            frames(2);
            ctrl(ImGuiKey_V);
            for (int i = 0; i < 200 && d.clips.size() == 1; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                frames(1);
            }
            check(d.clips.size() == 3 && d.clips[1].motion == "walk 2.motion" && d.clips[2].motion == "bow.motion" && d.clips[2].role == 1 && near_(d.clips[1].start, 1.) && near_(d.clips[2].start, 3.) && d.sounds.size() == 1 && s.undo.size() == 1,
                  "pasted into another pack they bring what they play, and take the place of none of its files (" + (d.clips.size() > 1 ? d.clips[1].motion : std::string("not there")) + ")");
            check(std::filesystem::exists(fourth / L"motions" / L"walk 2.motion") && std::filesystem::exists(fourth / L"sounds" / L"step.wav") && !std::filesystem::exists(fourth / L"motions" / L"bow 2.motion"), "the files are there, and none twice");
            std::string error;
            Pack read;
            frames(80);
            check(loadPack(fourth, read, error) && read.clips.size() == 3, "and it reads back");
            undoAll();
            check(text() == there, "undone, the pack is what it was");
            // Opened, and gone again before the files are there.
            ctrl(ImGuiKey_V);
            now = {};
            s.choose(third);
            for (int i = 0; i < 60; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                frames(1);
            }
            check(text() == made_, "with another pack opened meanwhile, nothing is pasted there");
        }

        std::printf("---- The arrow keys ----\n");
        now.open = true;
        now.duration = 24;
        now.time = 12.;
        s.undo.clear();
        frames(3);
        {
            const auto key = [&](ImGuiKey which, ImGuiKey with = ImGuiKey_None, int held = 1) {
                if (with != ImGuiKey_None) io.AddKeyEvent(with, true), frames(1);
                io.AddKeyEvent(which, true);
                frames(held);
                io.AddKeyEvent(which, false);
                frames(1);
                if (with != ImGuiKey_None) io.AddKeyEvent(with, false);
                frames(2);
            };
            nothing();
            tap(2003, "clip");
            tap(8000, "lock", true);
            key(ImGuiKey_RightArrow);
            check(near_(d.clips[3].start, 2.01) && near_(d.locks[0].start, 6.01) && now.time == 12. && s.undo.size() == 1, "Right moves the selected blocks a hundredth of a second (" + std::to_string(d.clips[3].start) + ")");
            key(ImGuiKey_LeftArrow, ImGuiMod_Shift);
            check(near_(d.clips[3].start, 1.91) && s.undo.size() == 2, "Shift and Left ten back (" + std::to_string(d.clips[3].start) + ")");
            key(ImGuiKey_RightArrow, ImGuiMod_Alt);
            check(near_(d.clips[3].start, 1.911), "with Alt a thousandth (" + std::to_string(d.clips[3].start) + ")");
            check(near_(d.locks[0].start - d.clips[3].start, 4.), "and they keep their distance");
            undoAll();
            check(text() == made_, "undone, they are back");
            key(ImGuiKey_RightArrow, ImGuiKey_None, 60);
            check(d.clips[3].start > 2.1f && s.undo.size() == 1, "held down it goes on, and is one step of Undo (" + std::to_string(d.clips[3].start) + ")");
            undoAll();
            key(ImGuiKey_LeftArrow, ImGuiMod_Shift, 200);
            check(d.clips[3].start == 0.f && near_(d.locks[0].start, 4., 1e-3), "to the start of the scene and no further");
            key(ImGuiKey_LeftArrow);
            check(s.undo.size() == 1, "against it, it is no step");
            undoAll();
            key(ImGuiKey_DownArrow);
            check(near_(now.time, 16., 1e-3) && same(), "Down still takes the playhead to the next edge (" + std::to_string(now.time) + ")");
            // The ruler touched last: the playhead's.
            const auto r = ruler();
            press({xs(12.), r.GetCenter().y + 6.f * k});
            release();
            away();
            const double at = now.time;
            key(ImGuiKey_RightArrow);
            check(same() && now.time > at + .01, "after a click on the ruler the arrows move the playhead");
            tap(2003, "clip");
            key(ImGuiKey_RightArrow);
            check(near_(d.clips[3].start, 2.01), "and after one on a block, the block again");
            undoAll();
            nothing();
            const double then = now.time;
            key(ImGuiKey_LeftArrow);
            check(same() && now.time < then, "with nothing selected, the playhead");
            // Not while something is held, nor while a name is typed.
            tap(2003, "clip");
            const auto on_ = on(2003, "clip");
            press(on_);
            key(ImGuiKey_RightArrow);
            check(text() == made_, "not while a block is held");
            release();
            away();
            press(field("##Name").GetCenter());
            release();
            key(ImGuiKey_RightArrow);
            check(text() == made_, "nor while a name is typed");
            nothing();
            undoAll();
            // A group far into the scene, moved by a key held for a long time: placed from where it was each time, for
            // times there are kept no finer than some 0.00003 s, and as many roundings would add up.
            {
                const Pack kept_ = s.draft;
                const float far_[] = {301.2345f, 640.0071f, 1023.9f, 1024.05f};
                s.draft.clips.resize(4);
                for (int i = 0; i < 4; ++i) s.draft.clips[i].start = far_[i], s.draft.clips[i].role = 0;
                s.changed();
                const std::string before = text();
                choose("Everything");
                frames(60);
                tap(1000, "role");
                within("Select their blocks");
                s.undo.clear();
                const auto all = count();
                key(ImGuiKey_RightArrow, ImGuiMod_Alt, 1500);
                double off = 0.;
                for (int i = 1; i < 4; ++i) off = (std::max)(off, std::fabs((double(d.clips[i].start) - d.clips[0].start) - (double(far_[i]) - far_[0])));
                check(all >= 4 && d.clips[0].start > far_[0] + .3f && off < 2e-4 && s.undo.size() == 1,
                      "after hundreds of steps of a held key a group is " + std::to_string(off) + " s out of step at most, " + std::to_string(d.clips[0].start - far_[0]) + " s on");
                undoAll();
                check(text() == before, "and Undo has them back to the last figure");
                s.draft = kept_;
                s.changed();
                frames(80);
                s.undo.clear();
                nothing();
                choose("Everything");
            }
            // The mouse takes hold of a block with the arrow still down: the key stops, and the block is not dropped.
            tap(2003, "clip");
            const auto grip = on(2003, "clip");
            io.AddKeyEvent(ImGuiKey_RightArrow, true);
            frames(30);
            io.AddMousePosEvent(grip.x, grip.y);
            frames(1);
            io.AddMouseButtonEvent(0, true);
            frames(2);
            const float held = d.clips[3].start;
            frames(40);
            check(held > 2.f && d.clips[3].start == held, "a key still held as the mouse takes a block moves it no more");
            glide(grip, {grip.x + 90.f, grip.y});
            check(d.clips[3].start > held + .2f, "and the mouse has it");
            release();
            io.AddKeyEvent(ImGuiKey_RightArrow, false);
            frames(3);
            check(s.undo.size() == 2, "two steps of Undo (" + std::to_string(s.undo.size()) + ")");
            away();
            nothing();
            undoAll();
            check(text() == made_, "and both are taken back");
        }
        // As many as an MMD dance brings: moved together about as smoothly as one of them.
        {
            const Pack kept_ = s.draft;
            io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;  // as the game's renderer has it
            for (int i = 0; i < 2000; ++i) {
                auto x = kept_.expressions[0];
                x.role = 1;
                x.start = .01f * static_cast<float>(i);
                x.length = .1f;
                s.draft.expressions.push_back(x);
            }
            s.changed();
            frames(3);
            const auto timed = [&](bool all) {
                const auto at = on(2003, "clip");
                if (all) shift(true);
                press(at);
                glide(at, {at.x + 20.f, at.y}, 4);
                const auto from = std::chrono::steady_clock::now();
                for (int i = 0; i < 40; ++i) {
                    io.AddMousePosEvent(at.x + 20.f + static_cast<float>(i), at.y);
                    frames(1);
                }
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count() / 40.;
                release();
                if (all) shift(false);
                away();
                undoAll();
                return ms;
            };
            tap(2003, "clip");
            const double alone = timed(false);
            const double following = timed(true);
            tap(1001, "role");
            within("Select their blocks");
            const auto many = count();
            const double together = timed(false);
            check(many >= 2003 && together < alone * 2. + 4. && following < alone * 2. + 4.,
                  std::to_string(many) + " blocks move together in " + std::to_string(together) + " ms a frame, one with all that follows in " + std::to_string(following) + ", one alone in " + std::to_string(alone));
            nothing();
            s.draft = kept_;
            s.undo.clear();
            s.redo.clear();
            s.changed();
            frames(80);
            s.undo.clear();
            io.BackendFlags &= ~ImGuiBackendFlags_RendererHasVtxOffset;
        }
        now = {};
        frames(3);
        check(text() == made_, "at the end the pack is what it was");
        frames(80);
        check(fileText() == file, "and its file, to the byte");
        s.choose(made);
        frames(6);
        std::error_code gone;
        std::filesystem::remove_all(third, gone);
        std::filesystem::remove_all(fourth, gone);
        s.refresh();
        choose("Everything");
        choose("This stage");
        frames(3);
        check(text() == asMade && fileText() == fileMade, "the first pack is as it was too");
    }
    std::printf("---- Tags, and who may play a part ----\n");
    {
        auto made_ = library::newPack("Rules check");
        const auto fifth = made_.folder;
        {
            auto& p = made_.pack;
            p.roles = {{"Lead"}, {"Partner", 0, -.9f, 180}};
            p.roles[1].sex = "female";
            Expression smile;
            smile.face = "happy";
            p.expressions = {smile};
            p.tags = {"Slow dance", "doggy style"};
            std::string error;
            p.tidy();
            savePack(fifth, p, error);
        }
        s.refresh();
        s.choose(fifth);
        now = {};
        frames(8);
        const std::string was = text();
        const auto controls = [&] { return windowOf("controls"); };
        const auto scrolledTo = [&](ImGuiID id) {
            auto b = boxOf(id);
            auto* w = controls();
            if (w && b.Min.x > 0.f && !w->InnerClipRect.Contains(b)) {
                ImGui::SetScrollY(w, (std::max)(0.f, w->Scroll.y + b.GetCenter().y - w->InnerClipRect.GetCenter().y));
                frames(3);
                b = boxOf(id);
            }
            return b;
        };
        const auto chipId = [&](int i, const char* id, const char* part) { return ImHashStr(part, 0, ImHashStr(id, 0, ImHashData(&i, sizeof i, controls()->ID))); };
        const auto pressId = [&](ImGuiID id) {
            const auto b = scrolledTo(id);
            if (b.Min.x < 0.f) return false;
            press(b.GetCenter());
            release();
            away();
            return true;
        };
        const auto named = [&](const char* name) { return ImHashStr(name, 0, controls()->ID); };
        const auto type = [&](const char* name, const char* words, bool enter) {
            if (!pressId(named(name))) return false;
            frames(2);
            ctrl(ImGuiKey_A);  // over what is there from before
            io.AddInputCharactersUTF8(words);
            frames(3);
            if (enter) {
                io.AddKeyEvent(ImGuiKey_Enter, true);
                frames(2);
                io.AddKeyEvent(ImGuiKey_Enter, false);
                frames(3);
            }
            return true;
        };
        const auto popup = [&]() -> ImGuiWindow* {
            for (auto* w : GImGui->Windows) if (w->Active && std::strstr(w->Name, "##Combo_")) return w;
            return nullptr;
        };
        // One of a list's entries: by its place, and what it says.
        const auto listed = [&](const char* list, int i, const char* entry, bool inside = true) {
            if (!pressId(named(list))) return false;
            frames(3);
            const auto* w = popup();
            const auto id = w ? ImHashStr(entry, 0, inside ? ImHashData(&i, sizeof i, w->ID) : w->ID) : 0;
            const auto b = boxOf(id);
            if (b.Min.x > 0.f) {
                press(b.GetCenter());
                release();
            }
            frames(2);
            if (popup()) {  // a list with ticks in it stays open
                press({5.f, 5.f});
                release();
            }
            away();
            return b.Min.x > 0.f;
        };
        const auto on = [&](int key, const char* name) { return boxOf(idIn(key, name)).GetCenter(); };
        // A question put over everything else.
        const auto asked = [&]() -> ImGuiWindow* {
            for (auto* w : GImGui->Windows) if (w->Active && std::strstr(w->Name, "##Popup_")) return w;
            return nullptr;
        };
        const auto answer = [&](const char* button) {
            const auto* w = asked();
            const auto b = w ? boxOf(ImHashStr(button, 0, w->ID)) : ImRect(-1, -1, -1, -1);
            if (b.Min.x < 0.f) return false;
            press(b.GetCenter());
            release();
            away();
            frames(3);
            return true;
        };
        const auto shelved = [&](const char* what) { return ui::panelShelf() && shelf::has(*ui::panelShelf(), ui::packKey({s.chosen, s.draft}), what); };
        const auto onShelf = [&](bool hidden) {
            const auto list = hidden ? tags::hiddenOf(*ui::panelShelf(), ui::packKey({s.chosen, s.draft})) : tags::ownOf(*ui::panelShelf(), ui::packKey({s.chosen, s.draft}));
            std::string all;
            for (const auto& one : list) all += "[" + one + "]";
            return all;
        };

        // Tags on a pack that is not known to be the player's: theirs alone, and nothing written into it.
        check(ui::packFrom(s.chosen) != cast::From::player, "a pack found in the folder is not marked as the player's");
        {
            frames(80);
            const std::string itsFile = fileText();
            check(type("##addtag", "Mine now, slow DANCE", true) && text() == was && s.undo.empty() && onShelf(false) == "[Mine now]", "a tag typed there stays with the player, and the pack is as it was (" + onShelf(false) + ")");
            shot(L"tags_notmine.bmp");
            check(boxOf(chipId(0, "own", "cross")).Min.x > 0.f, "it is shown among them, with a cross");
            check(type("##addtag", "mine NOW", true) && onShelf(false) == "[Mine now]", "and is not taken twice");
            check(pressId(chipId(0, "tag", "cross")) && text() == was && onShelf(true) != "", "the author's is hidden by its cross, and still in the pack (" + onShelf(true) + ")");
            shot(L"tags_hidden.bmp");
            check(boxOf(chipId(0, "tag", "cross")).Min.x < 0.f && pressId(chipId(0, "tag", "label")) && onShelf(true).empty(), "and a click on it has it back");
            check(pressId(chipId(1, "tag", "cross")) && !onShelf(true).empty() && type("##addtag", "Doggystyle", true) && onShelf(true).empty() && onShelf(false) == "[Mine now]", "so does typing it again");
            check(type("##addtag", " , ,", true) && onShelf(false) == "[Mine now]", "commas alone are no tag");
            shot(L"tags_commas.bmp");
            check(pressId(chipId(0, "own", "cross")) && onShelf(false).empty(), "its cross takes the player's off");
            frames(80);
            check(text() == was && s.undo.empty() && fileText() == itsFile, "through all of it the pack and its file are as they were, to the byte");
        }
        // Asked before it is said to be the player's.
        check(pressId(named("This pack is mine")) && ui::packFrom(s.chosen) != cast::From::player && asked(), "whose it is, is asked first");
        shot(L"mine_asked.bmp");
        check(answer("Cancel") && ui::packFrom(s.chosen) != cast::From::player && !asked(), "Cancel leaves it as it is");
        check(pressId(named("This pack is mine")) && answer("It is mine") && ui::packFrom(s.chosen) == cast::From::player, "said so, it is");
        check(text() == was, "which is not written into the pack");

        // Tags on the player's own.
        check(boxOf(chipId(0, "tag", "cross")).Min.x > 0.f && boxOf(chipId(1, "tag", "cross")).Min.x > 0.f, "each of the pack's own tags has a cross");
        {
            int worked = 0, crosses = 0;
            for (int i = 0; i < 12; ++i) {
                worked += boxOf(chipId(i, "worked", "label")).Min.x > 0.f;
                crosses += boxOf(chipId(i, "worked", "cross")).Min.x > 0.f;
            }
            check(worked >= 2 && !crosses, "those F.A.P.S works out are shown, without one (" + std::to_string(worked) + ")");
        }
        shot(L"tags.bmp");
        check(type("##addtag", "Close, doggystyle, slow DANCE, Faces", true) && d.tags.size() == 3 && d.tags[2] == "Close" && s.undo.size() == 1, "typed with commas they are added, but none that is there already, however it is spelt, nor one F.A.P.S gives");
        ctrl(ImGuiKey_Z);
        check(text() == was, "one step back");
        s.redo.clear();
        check(type("##addtag", "Second, bj", false), "typing");
        shot(L"suggested.bmp");
        check(pressId(chipId(0, "suggested", "label")) && d.tags.size() == 4 && d.tags[2] == "Second" && d.tags[3] == "Blowjob", "a tag suggested is added with those typed before it (" + (d.tags.empty() ? std::string() : d.tags.back()) + ")");
        undoAll();
        {
            const std::string longOne = "A tag as long as a line of a letter" + std::string(120, 'x');
            check(type("##addtag", longOne.c_str(), true) && d.tags.size() == 3 && d.tags[2] == longOne, "a long one is kept whole");
            const auto label = scrolledTo(chipId(2, "tag", "label"));
            check(label.Max.x - label.Min.x < 300.f * k && label.Min.x > 0.f, "and cut only as it is drawn (" + std::to_string(int(label.Max.x - label.Min.x)) + " px)");
            shot(L"longtag.bmp");
            undoAll();
        }
        check(pressId(chipId(0, "tag", "cross")) && d.tags.size() == 1 && d.tags[0] == "doggy style" && s.undo.size() == 1, "its cross takes one off");
        undoAll();
        check(text() == was, "and nothing else of the pack has changed");
        check(pressId(named("This pack is not mine")) && ui::packFrom(s.chosen) != cast::From::player, "it can be said not to be theirs after all");

        // Who may play a part.
        press(middle(1001, "role"));
        release();
        away();
        const auto key = ui::packKey({s.chosen, s.draft});
        const auto kept = [&] { return shelved("cast.rules"); };
        shot(L"rule_notmine.bmp");
        check(listed("##Who may play it", 1, "The player only") && text() == was && s.undo.empty() && kept(), "a rule on it stays with the player, and the pack is as it was");
        check(scrolledTo(named("Lock this for people who download the pack")).Min.x < 0.f, "and there is nothing to lock");
        shot(L"rule_shelf.bmp");
        check(pressId(named("Back to the author's")) && !kept(), "back to the author's takes it off again");
        check(listed("##Men or women", 2, "Women only") && kept(), "another");
        ctrl(ImGuiKey_Z);
        check(kept(), "Undo leaves it, as it says there");
        check(pressId(named("This pack is mine")) && answer("It is mine") && ui::packFrom(s.chosen) == cast::From::player && d.roles[1].rule.sex == "female" && !kept(), "said to be the player's own, the rule goes into it");
        frames(4);
        {
            Pack read;
            std::string error;
            check(loadPack(fifth, read, error) && read.roles.size() == 2 && read.roles[1].rule.sex == "female", "and into its file");
        }
        undoAll();
        check(d.roles[1].rule.sex.empty(), "which Undo takes back");
        frames(80);
        s.undo.clear();
        const std::string mine = text();
        check(listed("##Who may play it", 2, "Anyone but the player") && d.roles[1].rule.who == RoleRule::Who::notPlayer && s.undo.size() == 1, "one set now is in the pack, one step");
        check(pressId(named("Lock this for people who download the pack")) && d.roles[1].rule.locked, "and can be locked");
        shot(L"rule_mine.bmp");
        check(listed("##Body", 0, "A woman's build", false) && d.roles[1].rule.bodies == std::vector<std::string>{"phw"}, "by build");
        check(listed("##Men or women", 1, "Men only") && d.roles[1].rule.sex.empty(), "one nobody could meet is not taken: no man has a woman's build");
        shot(L"rule_refused.bmp");
        check(d.roles[1].sex == "female", "whose part it is, the author still says apart from it");
        undoAll();
        check(text() == mine, "and Undo takes all of it back");
        // By name.
        check(listed("##Who may play it", 3, "Characters I name") && text() == mine && s.undo.empty(), "nobody named yet, it asks nothing");
        shot(L"rule_named.bmp");
        const auto everyone = nearList;
        const auto nearNow = [&](std::vector<Character> list) {
            nearList = std::move(list);
            s.nearby = nearList;
            frames(3);
        };
        nearList.push_back({4, 4, "Tom", "NHM_Child_Tom_1", 1.f, false});
        nearNow(nearList);
        {
            check(pressId(named("##near")), "there is a list of who is near");
            frames(3);
            shot(L"rule_near.bmp");
            const auto* w = popup();
            bool child = false;
            int shown = 0;
            for (int i = 0; w && i < 8; ++i) {
                const auto seed = ImHashData(&i, sizeof i, w->ID);
                for (const char* who : {"Player", "Kliff", "Modesty Witch Store", "Inn keeper"}) shown += boxOf(ImHashStr(who, 0, seed)).Min.x > 0.f;
                child |= boxOf(ImHashStr("Tom", 0, seed)).Min.x > 0.f;
            }
            check(shown >= 2 && !child, "without a child in it (" + std::to_string(shown) + " shown)");
            press({5.f, 5.f});
            release();
            away();
        }
        check(listed("##near", 1, "Modesty Witch Store") && d.roles[1].rule.who == RoleRule::Who::named && d.roles[1].rule.people.size() == 1 && d.roles[1].rule.people[0].id == "NHW_Unique_Modesty_Witch_Store", "one of them is named");
        check(type("##or the game's name for them", "nhm_inn", true) && d.roles[1].rule.people.size() == 2 && d.roles[1].rule.people[1].key == 3, "another typed by the game's name, whom it knows as somebody near");
        check(type("##or the game's name for them", "NHW_Lyselia_Unique", true) && d.roles[1].rule.people.size() == 3 && d.roles[1].rule.people[2].id == "NHW_Lyselia_Unique", "and somebody who is not");
        shot(L"rule_people.bmp");
        check(type("##or the game's name for them", "NHM_Child_Tom_1", true) && d.roles[1].rule.people.size() == 3, "a child cannot be named");
        shot(L"rule_child.bmp");
        {
            // Those whose names do not say that they are children, whom only the game's measure tells, near and far.
            stage::castableAs = {{5, 0}, {6, 0}, {7, -1}, {8, 0}};
            auto more = nearList;
            more.push_back({5, 5, "Oliver", "NHM_Hernand_Oliver_01", 3.f, false});
            more.push_back({6, 6, "Far Oliver", "NHM_Hernand_Oliver_02", 30.f, false});
            more.push_back({7, 7, "Someone new", "NHM_Hernand_New_01", 30.f, false});
            nearNow(more);
            const auto listedNow = [&] {
                std::string all;
                pressId(named("##near"));
                frames(110);
                const auto* w = popup();
                for (const char* who : {"Player", "Kliff", "Modesty Witch Store", "Inn keeper", "Tom", "Oliver", "Far Oliver", "Someone new"})
                    for (int i = 0; w && i < 10; ++i)
                        if (boxOf(ImHashStr(who, 0, ImHashData(&i, sizeof i, w->ID))).Min.x > 0.f) all += "[" + std::string(who) + "]";
                return all;
            };
            const auto there = listedNow();
            check(there.find("Oliver") == there.npos && there.find("Tom") == there.npos && there.find("Someone new") == there.npos && !there.empty(), "nobody is offered who is not known to be grown: " + there);
            shot(L"rule_near_unseen.bmp");
            press({5.f, 5.f});
            release();
            away();
            for (const char* name : {"NHM_Hernand_Oliver_01", "Oliver", "nhm_hernand_oliver_02", "Tom", "NHM_Hernand_New_01", "Someone new"})
                check(type("##or the game's name for them", name, true) && d.roles[1].rule.people.size() == 3 && text().find(name) == std::string::npos, std::string("nor is ") + name + " named by typing it");
            shot(L"rule_unseen.bmp");
            stage::castableAs[7] = 1;
            frames(3);
            check(type("##or the game's name for them", "NHM_Hernand_New_01", true) && d.roles[1].rule.people.size() == 4 && d.roles[1].rule.people[3].key == 7, "once the game has shown that they are grown, they can be");
            ctrl(ImGuiKey_Z);
            check(type("##or the game's name for them", "Player", true) && d.roles[1].rule.people.size() == 3, "\"Player\" is nobody's name");
            shot(L"rule_player.bmp");
            stage::castableAs.clear();
        }
        {
            // Two of one name, and one who is there twice.
            nearNow({everyone[0], {2, 20, "Guard", "NHM_Hernand_Guard_01", 2.f, false}, {3, 30, "Guard", "NHM_Hernand_Guard_02", 3.f, false}, {4, 40, "Farmer", "NHM_Farmer", 4.f, false}, {5, 40, "Farmer", "NHM_Farmer", 5.f, false}});
            const auto names = [&] {
                std::string all;
                for (const auto& p : d.roles[1].rule.people) all += "[" + p.id + "]";
                return all;
            };
            const std::string had = names();
            check(type("##or the game's name for them", "Guard", true) && names() == had, "one of two of the same name is not guessed at");
            shot(L"rule_guards.bmp");
            check(type("##or the game's name for them", "Farmer", true) && names() == had + "[NHM_Farmer]", "the same character twice is one");
            ctrl(ImGuiKey_Z);
            pressId(named("##near"));
            frames(4);
            const auto* w = popup();
            int farmers = 0;
            for (int i = 0; w && i < 10; ++i) farmers += boxOf(ImHashStr("Farmer", 0, ImHashData(&i, sizeof i, w->ID))).Min.x > 0.f;
            check(farmers == 1, "and is in the list once");
            shot(L"rule_near_guards.bmp");
            press({5.f, 5.f});
            release();
            away();
            check(listed("##near", 1, "Guard (NHM_Hernand_Guard_01)") && listed("##near", 1, "Guard (NHM_Hernand_Guard_02)") && names() == had + "[NHM_Hernand_Guard_01][NHM_Hernand_Guard_02]", "the two are told apart, and each can be picked: " + names());
            shot(L"rule_both_guards.bmp");
            ctrl(ImGuiKey_Z);
            ctrl(ImGuiKey_Z);
            check(names() == had, "undone");
            nearNow(everyone);
        }
        check(pressId(chipId(0, "named", "cross")) && d.roles[1].rule.people.size() == 2, "a cross takes one off the list");
        {
            Pack read;
            std::string error;
            check(readPackText(text(), read, error) && packText(read) == text(), "and all of it reads back as it is");
        }
        undoAll();
        check(text() == mine, "undone, the pack is as it was");
        check(boxOf(named("##near")).Min.x < 0.f && boxOf(named("##Who may play it")).Min.x > 0.f, "and the list of names is gone with the rule it was for");
        // Picked, and then something else undone: what it was about is past.
        check(listed("##Who may play it", 1, "The player only") && listed("##Who may play it", 3, "Characters I name") && boxOf(named("##near")).Min.x > 0.f, "names are asked for");
        ctrl(ImGuiKey_Z);
        frames(2);
        check(d.roles[1].rule.who == RoleRule::Who::player && boxOf(named("##near")).Min.x < 0.f, "and not when Undo has The player only back");
        undoAll();
        // A lock goes with the last thing it locked, and is kept from one kind of rule to the next.
        check(listed("##Who may play it", 1, "The player only") && pressId(named("Lock this for people who download the pack")) && d.roles[1].rule.locked, "locked");
        check(listed("##Who may play it", 3, "Characters I name") && !d.roles[1].rule.locked && type("##or the game's name for them", "NHM_Inn", true) && d.roles[1].rule.locked && d.roles[1].rule.people.size() == 1, "still, once somebody is named");
        check(listed("##Who may play it", 0, "Anyone") && !d.roles[1].rule.locked, "asked nothing, it has no lock left behind");
        check(listed("##Men or women", 1, "Men only") && !d.roles[1].rule.locked, "nor has the next rule");
        undoAll();
        {
            check(listed("##Who may play it", 3, "Characters I name") && pressId(named("Add##named")) && text() == mine && s.undo.empty(), "nothing typed, nobody is added");
            listed("##Who may play it", 0, "Anyone");
            undoAll();
        }
        // What is said below the last control on show comes into view, once.
        {
            s.choose(made);
            frames(4);
            const auto size = io.DisplaySize;
            io.DisplaySize = {960.f * k, 520.f * k};  // little room, as a large interface leaves
            s.choose(fifth);
            frames(12);
            // The field at the very bottom of what shows.
            scrolledTo(named("##addtag"));
            auto* w = controls();
            ImGui::SetScrollY(w, (std::max)(0.f, w->Scroll.y + boxOf(named("##addtag")).Max.y + 4.f * k - w->InnerClipRect.Max.y));
            frames(3);
            const float before = w->Scroll.y, bottom = boxOf(named("##addtag")).Max.y;
            type("##addtag", "bj", false);
            frames(6);
            const auto word = boxOf(chipId(0, "suggested", "label"));
            check(word.Min.y > w->InnerRect.Min.y - 1.f && word.Max.y < w->InnerRect.Max.y + 1.f, "a tag suggested is in view (" + std::to_string(int(word.Max.y)) + " of " + std::to_string(int(w->InnerRect.Max.y)) + ", the field above it " + std::to_string(int(bottom)) + ", scrolled from " + std::to_string(int(before)) + " to " + std::to_string(int(w->Scroll.y)) + ")");
            ImGui::SetScrollY(w, 0.f);
            frames(5);
            check(w->Scroll.y == 0.f, "and scrolled away it stays away");
            pressId(named("##addtag"));
            ctrl(ImGuiKey_A);
            io.AddKeyEvent(ImGuiKey_Backspace, true);
            frames(1);
            io.AddKeyEvent(ImGuiKey_Backspace, false);
            frames(2);
            check(text() == mine && s.undo.empty(), "and nothing is added");
            // What is said of it likewise.
            scrolledTo(named("##addtag"));
            ImGui::SetScrollY(w, (std::max)(0.f, w->Scroll.y + boxOf(named("##addtag")).Max.y + 4.f * k - w->InnerClipRect.Max.y));
            frames(3);
            const float low = w->Scroll.y;
            type("##addtag", "slow dance", true);
            frames(6);
            shot(L"tag_said.bmp");
            check(w->Scroll.y > low || w->ScrollMax.y <= low, "nor does a refusal stay out of sight (scrolled from " + std::to_string(int(low)) + " to " + std::to_string(int(w->Scroll.y)) + " of " + std::to_string(int(w->ScrollMax.y)) + ")");
            io.DisplaySize = size;
            s.choose(made);
            frames(4);
            s.choose(fifth);
            frames(8);
            press(middle(1001, "role"));
            release();
            away();
        }
        // Someone else's, and locked.
        listed("##Who may play it", 1, "The player only");
        pressId(named("Lock this for people who download the pack"));
        frames(80);
        ui::sayMine({s.chosen}, false);
        frames(4);
        shot(L"rule_locked.bmp");
        check(ui::packFrom(s.chosen) != cast::From::player && d.roles[1].rule.locked && scrolledTo(named("##Who may play it")).Min.x < 0.f, "locked by its author, there is nothing to choose");
        check(scrolledTo(named("This pack is mine")).Min.x > 0.f, "but whose it is can be said");
        undoAll();
        s.choose(made);
        frames(6);
        // The player's own rule for a part of somebody else's pack stays with that part.
        std::filesystem::path sixth, seventh, eighth;
        {
            const auto of = [&](const char* name, const char* author) {
                auto m = library::newPack(name);
                m.pack.author = author;
                m.pack.roles = {{"Lead"}, {"Partner", 0, -.9f, 180}, {"Third", .9f, 0, 90}};
                Expression smile;
                smile.face = "happy";
                m.pack.expressions = {smile};
                std::string error;
                m.pack.tidy();
                savePack(m.folder, m.pack, error);
                return m.folder;
            };
            const auto go = [&](const std::filesystem::path& folder) {
                s.choose(folder);
                now = {};
                frames(8);
            };
            const auto rules = [&] {
                std::string all;
                for (const auto& part : cast::partsFor(cast::partsOf(d), ui::packKey({s.chosen, s.draft}), *ui::panelShelf(), ui::packFrom(s.chosen)))
                    all += part.rule.who == RoleRule::Who::player ? "P" : part.rule.who == RoleRule::Who::notPlayer ? "N" : "-";
                return all;
            };
            sixth = of("Parts check", "Zed");
            seventh = of("Signed one", "Mira");
            eighth = of("Signed two", "Mira");
            s.refresh();
            go(sixth);
            press(middle(1000, "role"));
            release();
            listed("##Who may play it", 1, "The player only");
            press(middle(1002, "role"));
            release();
            listed("##Who may play it", 2, "Anyone but the player");
            check(rules() == "P-N", "two parts of somebody else's pack have a rule of the player's own (" + rules() + ")");
            press(middle(1000, "role"));
            release();
            check(pressId(named("Delete")) && d.roles.size() == 2 && rules() == "-N", "the first part deleted, its rule passes to no other, and the last keeps its own (" + rules() + ")");
            ctrl(ImGuiKey_Z);
            check(d.roles.size() == 3 && rules() == "P-N", "Undo has the part back, and its rule with it (" + rules() + ")");
            ctrl(ImGuiKey_Y);
            check(d.roles.size() == 2 && rules() == "-N", "Redo takes both away (" + rules() + ")");
            ctrl(ImGuiKey_Z);
            check(rules() == "P-N", "and Undo again");
            press(middle(1001, "role"));
            release();
            check(pressId(named("Delete")) && rules() == "PN", "the one in the middle deleted (" + rules() + ")");
            undoAll();
            check(rules() == "P-N", "and back");
            // Others signed with the same name count as the player's too, and that is said before.
            go(seventh);
            press(middle(1000, "role"));
            release();
            const auto theirs = [&](const std::filesystem::path& folder) { return ui::packFrom(folder) != cast::From::player; };
            check(theirs(seventh) && theirs(eighth) && pressId(named("This pack is mine")) && asked(), "a signed pack is asked about");
            shot(L"mine_signed.bmp");
            check(theirs(seventh) && theirs(eighth), "and neither is the player's yet");
            check(answer("It is mine") && !theirs(seventh), "said so, it is");
            go(made);
            check(!asked(), "nothing is asked of another pack");
        }
        // One made with the New button is the player's from the start.
        {
            const auto had = s.items.size();
            press(studioField("New").GetCenter());
            release();
            away();
            frames(8);
            const auto fresh = s.chosen;
            check(s.items.size() == had + 1 && fresh != made && ui::packFrom(fresh) == cast::From::player, "a pack made with New is the player's own");
            press(middle(1000, "role"));
            release();
            check(listed("##Who may play it", 1, "The player only") && d.roles[0].rule.who == RoleRule::Who::player && !shelved("cast.rules"), "and a rule on it goes into it");
            frames(80);
            s.choose(made);
            frames(6);
            for (const auto& folder : {fresh, sixth, seventh, eighth}) {
                std::error_code gone;
                std::filesystem::remove_all(folder, gone);
            }
        }
        std::error_code gone;
        std::filesystem::remove_all(fifth, gone);
        s.refresh();
        frames(3);
        check(text() == asMade && fileText() == fileMade, "the first pack is as it was");
    }
    std::printf("---- Item IDs ----\n");
    {
        conflicts = 0;
        const auto* w = windowOf("lanes");
        for (float y = w->Pos.y + 3.f; y < w->Pos.y + w->Size.y; y += 9.f)
            for (float x = w->Pos.x + 3.f; x < w->Pos.x + w->Size.x; x += 15.f) {
                io.AddMousePosEvent(x, y);
                frames(1);
            }
        check(conflicts == 0, "no two items on the lanes share an ID");
        check(text() == asMade && s.undo.empty() && !s.dirty, "and the pointer going over all of it changed nothing");
    }
    check(fileText() == fileMade || (frames(80), fileText() == fileMade), "at the end the file is what it was at the start, to the byte");
    std::printf("%d passed, %d FAILED\n", passed, failures);
    return failures ? 1 : 0;
}
