// F.A.P.S's windows as a player has them - the real menu, Play window, Studio and Settings over ui_preview.cpp's pretend
// game - and what comes in between: an import that is done while something is typed, dragged or asked, a file that cannot
// be written, a damaged one, and somebody else at the address of a character cast.
#include "../ui/library_panel.h"
#include "../ui/cast_panel.h"
#define wmain previewMain
#include "ui_preview.cpp"
#undef wmain

#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

namespace {
namespace fs = std::filesystem;
using ui::studio;

int failures = 0, passed = 0;
void check(bool good, const std::string& what) {
    std::printf("  %s %s\n", good ? "ok  " : "FAIL", what.c_str());
    (good ? passed : failures)++;
}

// What can be pressed, by its label and window, as it was last drawn.
struct Thing {
    ImGuiID id;
    ImRect box, seen;
    ImGuiWindow* window;
    std::string label;
};
std::vector<Thing> things;
std::map<ImGuiID, std::size_t> thingAt;
}
void ImGuiTestEngineHook_ItemAdd(ImGuiContext* g, ImGuiID id, const ImRect& bb, const ImGuiLastItemData*) {
    if (!id || !g->CurrentWindow || g->CurrentWindow->SkipItems) return;
    ImRect seen = bb;
    seen.ClipWithFull(g->CurrentWindow->ClipRect);
    thingAt[id] = things.size();
    things.push_back({id, bb, seen, g->CurrentWindow, {}});
}
void ImGuiTestEngineHook_ItemInfo(ImGuiContext*, ImGuiID id, const char* label, ImGuiItemStatusFlags) {
    if (const auto had = thingAt.find(id); had != thingAt.end()) things[had->second].label = label ? label : "";
}
void ImGuiTestEngineHook_Log(ImGuiContext*, const char*, ...) {}
const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext*, ImGuiID) { return nullptr; }

namespace {
constexpr int width = 1920, height = 1080;
void frame() {
    if (ml::gui::FontsNeedRebuild()) {
        ml::gui::RebuildFonts();
        unsigned char* pixels = nullptr;
        int w = 0, h = 0;
        ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
    }
    things.clear();
    thingAt.clear();
    ImGui::NewFrame();
    ml::gui::PollToggle();
    ml::gui::Render();
    ImGui::Render();
}
void frames(int count) { for (int i = 0; i < count; ++i) frame(); }
// Everything written in the windows, in one frame.
std::string words() {
    things.clear();
    thingAt.clear();
    ImGui::NewFrame();
    ml::gui::PollToggle();
    ImGui::LogToBuffer(0);
    ml::gui::Render();
    std::string text = GImGui->LogBuffer.c_str();
    ImGui::LogFinish();
    ImGui::Render();
    return text;
}
bool says(const std::string& what) { return words().find(what) != std::string::npos; }

ImGuiWindow* rootOf(ImGuiWindow* w) {
    while (w && w->ParentWindow && (w->Flags & ImGuiWindowFlags_ChildWindow)) w = w->ParentWindow;
    return w;
}
// A thing of that label in the window (or popup) whose name has `in`.
// By its label, or what the label ends with for one whose words are not the same everywhere ("###languages").
const Thing* thing(const char* in, const std::string& label) {
    const auto ends = [&](const std::string& whole) {
        return label.rfind("###", 0) == 0 && whole.size() >= label.size() && whole.compare(whole.size() - label.size(), label.size(), label) == 0;
    };
    for (const auto& t : things)
        if ((std::strstr(t.window->Name, in) || std::strstr(rootOf(t.window)->Name, in)) && (t.label == label || t.label.rfind(label + "###", 0) == 0 || ends(t.label)) && t.seen.GetWidth() > 2.f && t.seen.GetHeight() > 2.f)
            return &t;
    return nullptr;
}
ImGuiIO& io() { return ImGui::GetIO(); }
void move(ImVec2 at) {
    io().AddMousePosEvent(at.x, at.y);
    frames(2);
}
void glide(ImVec2 a, ImVec2 b) {
    for (int i = 1; i <= 10; ++i) move({a.x + (b.x - a.x) * i / 10.f, a.y + (b.y - a.y) * i / 10.f});
}
void button(bool down) {
    io().AddMouseButtonEvent(0, down);
    frames(3);
}
void click(ImVec2 at) {
    move(at);
    button(true);
    button(false);
}
void away() { move({float(width) - 3.f, float(height) - 3.f}); }
bool press(const char* in, const std::string& label) {
    frames(24);  // no double click with the last one
    const auto* t = thing(in, label);
    if (!t) {
        std::printf("       no \"%s\" in %s\n", label.c_str(), in);
        ++failures;
        return false;
    }
    if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
        ImGui::FocusWindow(rootOf(t->window));
        frames(2);
        t = thing(in, label);
    }
    if (!t) return false;
    click({(std::min)(t->seen.GetCenter().x, t->seen.Min.x + 40.f), t->seen.GetCenter().y});
    return true;
}
void type(const char* text) {
    io().AddInputCharactersUTF8(text);
    frames(3);
}
void key(ImGuiKey k, bool ctrl = false) {
    if (ctrl) io().AddKeyEvent(ImGuiMod_Ctrl, true);
    frames(1);
    io().AddKeyEvent(k, true);
    frames(2);
    io().AddKeyEvent(k, false);
    if (ctrl) io().AddKeyEvent(ImGuiMod_Ctrl, false);
    frames(2);
}
// Text into one of the Studio's fields, in place of what it holds. Still being typed after it.
void typeInto(const char* field, const char* text) {
    if (!press("faps-studio", field)) return;
    key(ImGuiKey_A, true);
    type(text);
}
ImGuiWindow* popup() { return GImGui->OpenPopupStack.Size ? GImGui->OpenPopupStack.back().Window : nullptr; }
void shutPopups() {
    if (GImGui->OpenPopupStack.Size) ImGui::ClosePopupToLevel(0, false);
    away();
    frames(20);
}

fs::path home() { return config::folder() / L"FAPS"; }
std::string slurp(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
void spit(const fs::path& file, const std::string& text) {
    std::error_code ignored;
    fs::create_directories(file.parent_path(), ignored);
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
}
Pack packOf(const std::string& id, const std::string& name, int people, const std::string& about = {}) {
    Pack p;
    p.id = id;
    p.name = name;
    p.author = "Ann";
    p.about = about;
    p.roles.clear();
    for (int r = 0; r < people; ++r) {
        Role role;
        role.name = r ? "Partner " + std::to_string(r) : "Lead";
        p.roles.push_back(role);
        Clip clip;
        clip.role = r;
        clip.motion = "m" + std::to_string(r) + ".motion";
        clip.name = "Clip " + std::to_string(r);
        clip.start = 1.f;
        clip.length = 7.f;
        p.clips.push_back(clip);
    }
    p.tidy();
    return p;
}
fs::path put(const wchar_t* folder, const Pack& pack) {
    const auto where = home() / L"Packs" / folder;
    std::string why;
    if (!savePack(where, pack, why)) std::printf("%s\n", why.c_str());
    for (const auto& clip : pack.clips) spit(where / L"motions" / fs::u8path(clip.motion), "x");
    return where;
}
Pack inFile(const fs::path& folder) {
    Pack p;
    std::string why;
    if (!loadPack(folder, p, why)) p.name = "(" + why + ")";
    return p;
}
void readOnly(const fs::path& folder, bool on) { SetFileAttributesW((folder / L"pack.json").c_str(), on ? FILE_ATTRIBUTE_READONLY : FILE_ATTRIBUTE_NORMAL); }

// A job that is done when it is told to be.
struct Gate {
    std::mutex lock;
    std::condition_variable moved;
    bool open = false;
    void wait() {
        std::unique_lock guard(lock);
        moved.wait(guard, [&] { return open; });
    }
    void go() {
        {
            std::lock_guard guard(lock);
            open = true;
        }
        moved.notify_all();
        for (int i = 0; i < 2000 && studio().busy(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            frame();
        }
        frames(3);
        std::lock_guard guard(lock);
        open = false;
    }
} gate;
void startImport() {
    studio().start("Importing", [] {
        gate.wait();
        auto made = library::newPack("Fresh import");
        made.pack.roles = {{"Solo"}, {"Other"}};
        made.pack.tidy();
        std::string why;
        savePack(made.folder, made.pack, why);
        return made;
    });
    frames(3);
}
// Waits until something is so, a frame at a time.
bool within(int milliseconds, const std::function<bool()>& so) {
    for (int waited = 0; waited < milliseconds; waited += 5) {
        if (so()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        frame();
    }
    return so();
}

fs::path alpha, beta;
const Pack alphaMade = packOf("a", "Alpha", 2), betaMade = packOf("b", "Beta", 2);
// Alpha and Beta as made, Alpha on show, both windows open and nothing under way.
void afresh() {
    auto& s = studio();
    shutPopups();
    now = {};
    nearList = {{1, 1, "Player", "Kliff", 0, true}, {2, 2, "Modesty", "NHW_Unique_Modesty", 2.4f, false}, {3, 3, "Inn keeper", "NHM_Inn", 5.f, false}};
    stage::castableAs.clear();
    s.nearby = nearbyCharacters(60.f);
    s.choose({});
    frames(2);
    std::error_code ignored;
    fs::remove_all(home() / L"Packs", ignored);
    alpha = put(L"Alpha", alphaMade);
    beta = put(L"Beta", betaMade);
    s.message.clear();
    s.refresh();
    s.choose(alpha);
    s.playOpen = s.studioOpen = true;
    s.mainOpen = s.settingsOpen = false;
    away();
    frames(6);
}

// ---- What is typed, asked and dragged belongs to the pack it was for -------------------------------------------------

void jobsThatFinish() {
    auto& s = studio();
    std::printf("---- An import that is done while the player is at something ----\n");
    for (const auto* opens : {"Who may take part", "Saved casts", "Remove"}) {
        afresh();
        startImport();
        press("faps-play", opens);
        check(popup() != nullptr, std::string(opens) + " is open");
        gate.go();
        check(s.chosen != alpha && s.draft.name == "Fresh import" && !popup(), "the pack that came in is on show, and what was asked of the one before is asked of nobody");
        check(fs::exists(alpha) && fs::exists(s.chosen), "both packs are still in the library");
    }
    // The question still does what it says for the pack it is about.
    afresh();
    press("faps-play", "Remove");
    press("##Popup", "Remove it");
    frames(4);
    check(s.chosen.empty() && !fs::exists(alpha) && fs::exists(beta), "Remove it takes the pack it named out of the library");

    for (const auto* field : {"##Pack name", "##Author", "##Version", "##About", "##Buttons say"}) {
        afresh();
        startImport();
        typeInto(field, "Typed");
        gate.go();
        const auto made = s.chosen;
        type(" on");
        key(ImGuiKey_Enter);
        s.save();
        const auto is = inFile(made);
        check(made != alpha && is.name == "Fresh import" && is.author.empty() && is.version == "1.0" && is.about.empty() && is.button == "Next stage",
              std::string(field) + ": what was typed for one pack goes into no other");
        const auto was = inFile(alpha);
        check(was.name == "Typed" || was.author == "Typed" || was.version == "Typed" || was.about == "Typed" || was.button == "Typed", "and is in the one it was for");
    }

    // An export of one pack, while another is looked at, or changed.
    const auto exportOf = [&](const fs::path& folder, const Pack& pack) {
        s.start("Exporting", [folder, pack] {
            gate.wait();
            library::Result r;
            const auto target = home() / L"Exports" / L"x.fapspack";
            std::error_code ignored;
            fs::create_directories(target.parent_path(), ignored);
            if (exportPack(folder, pack, target, r.error)) {
                r.folder = folder;
                r.pack = pack;
                r.only = true;
                r.note = "Saved to X";
            }
            return r;
        });
        frames(3);
    };
    afresh();
    exportOf(alpha, s.draft);
    s.choose(beta);
    frames(3);
    gate.go();
    check(s.chosen == beta && s.message == "Saved to X", "an export that is done says where it is, and leaves the pack on show");
    afresh();
    exportOf(alpha, s.draft);
    s.remember();
    s.draft.clips.erase(s.draft.clips.begin());
    s.changed();
    gate.go();
    check(s.draft.clips.size() == 1 && s.undo.size() == 1, "a clip deleted while the pack was exported stays deleted, and is one step to undo");

    // A sound added: what the job added, and nothing it only found there.
    afresh();
    s.start("Adding", [item = library::Item{s.chosen, s.draft}]() mutable {
        gate.wait();
        library::Result r;
        Sound sound;
        sound.file = "new.wav";
        sound.name = "New";
        sound.length = 1.f;
        item.pack.sounds.push_back(sound);
        savePack(item.folder, item.pack, r.error);
        r.folder = item.folder;
        r.pack = item.pack;
        return r;
    });
    frames(3);
    s.remember();
    s.draft.clips.erase(s.draft.clips.begin());
    s.draft.roles.pop_back();
    s.changed();
    gate.go();
    check(s.draft.sounds.size() == 1 && s.draft.clips.size() == 1 && s.draft.roles.size() == 1, "a sound added is there, and the clip and the part deleted meanwhile are not back");

    // The pack a job was for removed meanwhile.
    afresh();
    s.start("Adding", [item = library::Item{s.chosen, s.draft}] {
        gate.wait();
        library::Result r;
        r.folder = item.folder;
        r.pack = item.pack;
        return r;
    });
    frames(3);
    std::string why;
    s.choose({});
    library::removePack(alpha, why);
    s.refresh();
    gate.go();
    check(s.chosen.empty() && !s.message.empty() && s.messageBad && !fs::exists(alpha), "a job for a pack that was removed meanwhile says so, and shows no empty one");
}

void installedOver() {
    auto& s = studio();
    std::printf("---- A new version installed over the pack that is being edited ----\n");
    auto update = packOf("a", "Alpha", 3, "The new version");
    const auto file = config::folder() / L"Alpha 2.fapspack";
    std::string why;
    const auto install = [&] {
        s.start("Installing", [file] {
            library::Result r;
            r.folder = installPack(file, library::packsFolder(), r.error);
            loadPack(r.folder, r.pack, r.error);
            gate.wait();
            r.whole = true;
            return r;
        });
        frames(3);
        within(2000, [&] { return inFile(alpha).about == "The new version"; });
    };
    const auto build = [&] {
        const auto from = config::folder() / L"tmp";
        for (const auto& clip : update.clips) spit(from / L"motions" / fs::u8path(clip.motion), "y");
        if (!exportPack(from, update, file, why)) std::printf("%s\n", why.c_str());
    };
    build();
    afresh();
    install();
    typeInto("##About", "Typed while it installs");
    key(ImGuiKey_Enter);
    s.save();
    gate.go();
    frames(3);
    if (inFile(alpha).about != "The new version" || s.draft.about != "The new version")
        std::printf("       the file says \"%s\" (%zu parts), the draft \"%s\"; F.A.P.S says \"%s\"; %s\n", inFile(alpha).about.c_str(), inFile(alpha).roles.size(), s.draft.about.c_str(), s.message.c_str(), s.chosen == alpha ? "chosen" : "not chosen");
    check(inFile(alpha).about == "The new version" && inFile(alpha).roles.size() == 3 && s.draft.about == "The new version" && s.chosen == alpha,
          "the version installed is what the library has, whatever was typed meanwhile");
    afresh();
    typeInto("##About", "Edited, then another pack");
    key(ImGuiKey_Enter);
    s.choose(beta);
    frames(2);
    install();
    gate.go();
    if (inFile(alpha).about != "The new version") std::printf("       it says \"%s\"; F.A.P.S says \"%s\"\n", inFile(alpha).about.c_str(), s.message.c_str());
    check(inFile(alpha).about == "The new version", "nor does what another pack was edited to come back over it");

    // A block held just then.
    afresh();
    frames(20);
    const auto* clip = thing("lanes", "clip");
    check(clip != nullptr, "a clip is on the lanes");
    if (clip) {
        const auto at = clip->seen.GetCenter();
        move(at);
        button(true);
        glide(at, {at.x + 60.f, at.y});
        check(s.draft.clips[0].start != 1.f || s.draft.clips[1].start != 1.f, "a clip is dragged");
        install();
        gate.go();
        glide({at.x + 60.f, at.y}, {at.x + 120.f, at.y});
        button(false);
        away();
        frames(4);
        check(s.draft.about == "The new version" && s.draft.clips[0].start == 1.f && s.draft.clips[1].start == 1.f, "the drag moves nothing in the version that came in");
        check(s.undo.empty(), "and Undo has nothing of the one before");
    }
}

// ---- Files that cannot be written, or were damaged -----------------------------------------------------------------------

void files() {
    auto& s = studio();
    std::printf("---- A pack whose file cannot be written ----\n");
    afresh();
    const auto betaText = slurp(beta / L"pack.json");
    const auto betaTime = fs::last_write_time(beta / L"pack.json");
    readOnly(alpha, true);
    typeInto("##About", "Edited while it is read-only");
    key(ImGuiKey_Enter);
    s.save();
    frames(2);
    check(says("Not saved yet: \"Alpha\""), "it is said, by the pack's name");
    s.say("Something else.");
    frames(80);
    check(s.message == "Something else.", "and leaves the line for other things alone");
    for (const bool first : {false, true}) {
        s.mainOpen = first;
        s.say("Copied 1 block.");
        frames(4);
        const bool shown = says("Copied 1 block.");
        s.messageFor = 1000.;
        frames(3);
        check(shown && s.message.empty(), first ? "the first window lets go of a note that has been read" : "and so does the Studio by itself");
    }
    s.mainOpen = false;
    s.say("Something else.");
    frames(2);
    s.choose(beta);
    frames(80);
    check(says("Not saved yet: \"Alpha\"") && !s.dirty && s.draft.about.empty(), "with another pack on show it is said still, and that one is not taken for changed");
    check(slurp(beta / L"pack.json") == betaText && fs::last_write_time(beta / L"pack.json") == betaTime, "nor written");
    within(1500, [] { return false; });  // tried once more, and not again for two seconds
    typeInto("##About", "Beta's own");
    key(ImGuiKey_Enter);
    away();
    frames(70);
    check(inFile(beta).about == "Beta's own", "what is changed in that one meanwhile is saved as soon as ever");
    s.refresh();
    s.choose(alpha);
    frames(3);
    check(s.draft.about == "Edited while it is read-only", "the edit is there when the pack is looked at again");
    s.choose(beta);
    frames(3);
    readOnly(alpha, false);
    check(within(9000, [&] { return inFile(alpha).about == "Edited while it is read-only"; }), "once the file can be written it is, by itself");
    frames(2);
    check(!says("Not saved yet"), "and nothing is said any more");
    // The same with the pack still on show, and with one that is removed or replaced meanwhile.
    s.choose(alpha);
    readOnly(alpha, true);
    typeInto("##About", "Once more");
    key(ImGuiKey_Enter);
    s.save();
    readOnly(alpha, false);
    check(within(9000, [&] { return inFile(alpha).about == "Once more"; }) && !says("Not saved yet"), "so is the pack on show");
    readOnly(alpha, true);
    typeInto("##About", "And gone");
    key(ImGuiKey_Enter);
    s.choose(beta);
    frames(2);
    readOnly(alpha, false);
    std::string why;
    library::removePack(alpha, why);
    s.refresh();
    within(1500, [] { return false; });
    check(!fs::exists(alpha) && !says("Not saved yet"), "one that was removed is not written back into the library");

    std::printf("---- Library.json and Folders.json damaged ----\n");
    afresh();
    s.studioOpen = false;
    frames(3);
    const auto both = words();
    const auto told = [](const std::string& all, const char* name) { return all.find(std::string(name) + " (bin64\\FAPS) was damaged") != std::string::npos; };
    check(told(both, "Folders.json") && told(both, "Library.json"), "the Play window says so of both, for as long as nobody has seen to it");
    s.say("Something else.");
    frames(200);
    check(told(words(), "Folders.json") && told(words(), "Library.json") && s.message == "Something else.", "whatever else there is to say");
    s.playOpen = false;
    s.mainOpen = true;
    frames(3);
    check(told(words(), "Folders.json") && told(words(), "Library.json"), "the first window too");
    press("###faps", "Got it");
    frames(2);
    check(!told(words(), "Folders.json") && told(words(), "Library.json"), "Got it puts the first of them away");
    press("###faps", "Got it");
    s.playOpen = true;
    s.mainOpen = false;
    frames(3);
    check(!told(words(), "Folders.json") && !told(words(), "Library.json"), "and then the other, in every window");
}

// ---- The Studio's own ----------------------------------------------------------------------------------------------------

void studioTools() {
    auto& s = studio();
    std::printf("---- Undo, Duplicate and the player's own keys ----\n");
    afresh();
    typeInto("##About", "First words");
    press("faps-studio", "Undo");
    frames(4);
    check(s.draft.about.empty(), "Undo takes back what is being typed, though it is the first thing done");
    afresh();
    typeInto("##About", "My last words");
    press("faps-studio", "Duplicate");
    within(3000, [&] { return !s.busy(); });
    frames(3);
    check(s.chosen != alpha && s.draft.name == "Alpha copy" && s.draft.about == "My last words", "a copy made right after typing has what was typed");
    check(inFile(alpha).about == "My last words", "and so has the pack");

    // Z given to Exact alignment: Ctrl+Z is that, and not Undo as well.
    const auto ctrl = [&](int code, ImGuiKey k) {
        heldKeys = {VK_CONTROL};
        io().AddKeyEvent(ImGuiMod_Ctrl, true);
        frames(2);
        heldKeys.push_back(code);
        io().AddKeyEvent(k, true);
        frames(2);
        heldKeys.clear();
        io().AddKeyEvent(k, false);
        io().AddKeyEvent(ImGuiMod_Ctrl, false);
        frames(3);
    };
    const auto afterAnEdit = [&] {
        afresh();
        typeInto("##About", "One edit");
        key(ImGuiKey_Enter);
        press("faps-studio", "|<");
        away();
    };
    inFront = true;
    afterAnEdit();
    ctrl('Z', ImGuiKey_Z);
    check(s.draft.about.empty(), "Ctrl+Z undoes");
    ctrl('Y', ImGuiKey_Y);
    check(s.draft.about == "One edit", "Ctrl+Y does it again");
    config::writeTo(config::own(), L"Keys", L"Exact", L"90");
    ui::configure(config::folder());
    afterAnEdit();
    const bool exact = stage::exactTold;
    ctrl('Z', ImGuiKey_Z);
    check(stage::exactTold != exact && s.draft.about == "One edit", "with Z given to Exact alignment it is that, and undoes nothing beside it");
    ctrl('Z', ImGuiKey_Z);
    config::removeFrom(config::own(), L"Keys", L"Exact");
    ui::configure(config::folder());
    inFront = false;
}

void keysLeftOut() {
    auto& s = studio();
    std::printf("---- Keys Settings.ini has that cannot be F.A.P.S's ----\n");
    afresh();
    s.playOpen = s.studioOpen = false;
    s.mainOpen = true;
    frames(3);
    check(!says("can't be a F.A.P.S key any more"), "nothing is said of keys that are fine");
    config::writeTo(config::own(), L"Keys", L"Next", L"32");
    config::writeTo(config::own(), L"Keys", L"Play", L"9");
    config::writeTo(config::own(), L"Keys", L"Scene", L"116");
    ui::configure(config::folder());
    frames(2);
    const auto all = words();
    const auto has = [&](const char* what) { return all.find(what) != std::string::npos; };
    check(has("Next was Space, which can't be a F.A.P.S key any more: Space raises") && has("It is Num + now"), "the first window says which key an action had, why it cannot have it, and what it has now");
    check(has("Play was Tab") && has("It is Num * now"), "for each of them");
    check(!has("Scene was"), "and says nothing of one that is as the player set it");
    s.mainOpen = false;
    s.playOpen = true;
    frames(3);
    s.playOpen = false;
    s.mainOpen = true;
    frames(3);
    check(!says("can't be a F.A.P.S key any more"), "once: with that window opened again it is not there");
    ui::configure(config::folder());
    frames(2);
    std::wstring left;
    check(!says("can't be a F.A.P.S key any more") && !config::textIn(config::own(), L"Keys", L"Next", left) && config::textIn(config::own(), L"Keys", L"Scene", left),
          "nor at the next start: they are out of Settings.ini, and the key that is one is still in it");
    config::removeFrom(config::own(), L"Keys", L"Scene");
    ui::configure(config::folder());
}

// The keys' page of the first window: put away unless the emergency key opened F.A.P.S, and as the player chose before both.
void keysPage() {
    auto& s = studio();
    std::printf("---- The keys' page ----\n");
    afresh();
    const auto shown = [] { return says("Click a key, then press the one you want."); };
    const auto closeAll = [&] {
        s.mainOpen = s.playOpen = s.studioOpen = s.settingsOpen = false;
        frames(3);
    };
    // The emergency key on, as on a new install, and everything put away: F11 pressed.
    const auto rescued = [&] {
        closeAll();
        config::remove(L"Keys", L"EmergencyRetired");
        ui::configure(config::folder());
        frames(2);
        inFront = true;
        heldKeys = {VK_F11};
        frames(3);
        heldKeys.clear();
        frames(12);
        inFront = false;
    };
    const auto kept = [] {
        std::wstring text;
        return config::textIn(config::own(), L"Settings", L"KeysPage", text) ? text : std::wstring();
    };
    config::remove(L"Settings", L"KeysPage");
    ui::configure(config::folder());
    closeAll();
    s.mainOpen = true;
    frames(3);
    check(!shown() && thing("###faps", "Controls"), "opened any other way the window has their button, and not the keys");
    s.settingsOpen = true;
    frames(3);
    check(!says("Default keys") && thing("###faps-settings", "Controls..."), "nor are they in Settings, which says where they are");
    rescued();
    check(s.mainOpen && !s.settingsOpen && shown() && says("its emergency key. Click Menu's key below"), "opened with the emergency key it shows them, and says what to do");
    check(kept().empty(), "which is nobody's choice, and is not kept as one");
    closeAll();
    s.mainOpen = true;
    frames(3);
    check(!shown(), "opened again without it they are away again");

    check(press("###faps", "Controls") && shown() && kept() == L"1", "the button shows them");
    closeAll();
    ui::configure(config::folder());
    s.mainOpen = true;
    frames(3);
    check(shown(), "and they stay, at the next start too");
    check(press("###faps", "Controls") && !shown() && kept() == L"2", "clicked again it puts them away");
    rescued();
    check(s.mainOpen && !shown() && thing("###faps", "Controls"), "and away they stay, even when the emergency key opens F.A.P.S");
    check(press("###faps", "Controls") && shown() && says("its emergency key. Click Menu's key below"), "one click from there");
    // Put away while a key was waited for: nothing waits any more, and the next key pressed sets nothing.
    check(press("###faps", "Num Enter") && says("Esc cancels"), "a key waited for");
    check(press("###faps", "Controls") && !shown(), "and the keys put away");
    inFront = true;
    heldKeys = {VK_F8};
    frames(3);
    heldKeys.clear();
    frames(3);
    inFront = false;
    std::wstring left;
    check(!config::textIn(config::own(), L"Keys", L"Menu", left), "gives up waiting for it");
    // From Settings, where they used to be.
    s.settingsOpen = true;
    frames(3);
    check(press("###faps-settings", "Controls...") && shown() && kept() == L"1", "Settings' own button shows them too");
    // Right-click: back to showing them for the emergency key alone.
    closeAll();
    s.mainOpen = true;
    frames(12);
    if (const auto* t = thing("###faps", "Controls")) {
        move({t->seen.Min.x + 10.f, t->seen.GetCenter().y});
        io().AddMouseButtonEvent(1, true);
        frames(3);
        io().AddMouseButtonEvent(1, false);
        frames(3);
    }
    away();
    check(!shown() && kept().empty(), "a right-click leaves it to the emergency key again");
    config::remove(L"Keys", L"EmergencyRetired");
    ui::configure(config::folder());
    closeAll();
}

// What is new, in the first window where the keys are: one or the other, each by its own button.
void whatsNew() {
    auto& s = studio();
    std::printf("---- What's new ----\n");
    afresh();
    const auto news = [] { return says("Hide everyone's gear: one button"); };
    const auto keys = [] { return says("Click a key, then press the one you want."); };
    const auto closeAll = [&] {
        s.mainOpen = s.playOpen = s.studioOpen = s.settingsOpen = false;
        frames(3);
    };
    config::remove(L"Settings", L"KeysPage");
    ui::configure(config::folder());
    closeAll();
    s.mainOpen = true;
    frames(3);
    check(!news() && !keys(), "away until it is asked for");
    check(press("###faps", "What's new") && news(), "its button shows it, in the window itself");
    check(!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) && !thing("###faps", "Close"), "with no window and no Close button of its own");
    // A name with full stops in it goes to the next line whole; between two sentences a line may still end.
    {
        auto* font = ImGui::GetIO().Fonts->Fonts[0];
        const auto ends = [&](const char* text, const char* room) {
            const float size = 20.f, wide = font->CalcTextSizeA(size, FLT_MAX, 0.f, room).x + 1.f;
            const char* at = font->CalcWordWrapPositionA(size / font->FontSize, text, text + std::strlen(text), wide);
            return std::string(text, at);
        };
        check(ends("what it hides, F.A.P.S's keys", "what it hides, F.A.") == "what it hides,", "F.A.P.S is not split at a line's end");
        check(ends("see bin64/Library.json there", "see bin64/Library.") == "see", "nor is a file's name");
        check(ends("One. Two and three", "One. Tw") == "One.", "a line still ends after a sentence");
    }
    closeAll();
    s.mainOpen = true;
    frames(3);
    check(news(), "it stays while the windows are put away and opened again");
    check(press("###faps", "Controls") && keys() && !news(), "the keys take its place");
    check(press("###faps", "What's new") && news() && !keys(), "and it takes theirs");
    check(press("###faps", "What's new") && !news() && keys(), "put away, the keys the player had shown are back");
    check(press("###faps", "What's new") && news() && press("###faps", "Controls") && press("###faps", "Controls") && !news() && !keys(), "both put away, neither is there");
    // The emergency key is for the keys: they show, whatever stood in their place.
    config::remove(L"Settings", L"KeysPage");
    config::remove(L"Keys", L"EmergencyRetired");
    ui::configure(config::folder());
    frames(2);
    check(press("###faps", "What's new") && news(), "shown once more");
    closeAll();
    inFront = true;
    heldKeys = {VK_F11};
    frames(3);
    heldKeys.clear();
    frames(12);
    inFront = false;
    check(keys() && !news(), "opened with the emergency key, the window has the keys instead");
    config::remove(L"Keys", L"EmergencyRetired");
    ui::configure(config::folder());
    closeAll();
}

// The languages, in the same place: gone as soon as one is chosen.
void languageList() {
    auto& s = studio();
    std::printf("---- The language button ----\n");
    afresh();
    const auto closeAll = [&] {
        s.mainOpen = s.playOpen = s.studioOpen = s.settingsOpen = false;
        frames(3);
    };
    const auto list = [] { return thing("###faps", "###language-auto") != nullptr; };
    const auto news = [] { return says("Hide everyone's gear: one button"); };
    const auto keys = [] { return says("Click a key, then press the one you want."); };
    config::remove(L"Settings", L"KeysPage");
    ui::configure(config::folder());
    language::choose("auto");
    closeAll();
    s.mainOpen = true;
    frames(3);
    check(thing("###faps", "###languages") && !list(), "the button is there, and the list is away");
    check(press("###faps", "###languages") && list() && !news() && !keys(), "a click shows the languages");
    check(press("###faps", "###languages") && !list(), "and another puts them away");
    check(press("###faps", "What's new") && news() && press("###faps", "###languages") && list() && !news(), "they take the place of what is new");
    check(press("###faps", "What's new") && news() && !list(), "and give it back");
    check(press("###faps", "Controls") && keys() && press("###faps", "###languages") && list() && !keys(), "and the keys'");
    for (const std::string code : {"de", "zh-Hans", "fr", "en"}) {
        if (!list()) press("###faps", "###languages");
        const bool chosen = press("###faps", "###language-" + code);
        frames(8);
        check(chosen && language::setting() == code && lang::inUse() == code && !list(), (code + ": one click chooses it, and the list is gone").c_str());
    }
    check(keys(), "the keys the player had shown are back");
    std::wstring kept;
    check(config::textIn(config::own(), L"Settings", L"Language", kept) && kept == L"en", "what was chosen is kept, over Automatic");
    check(press("###faps", "###languages") && press("###faps", "###language-auto") && !list() && language::setting() == "auto", "and Automatic is one of them");
    frames(8);
    check(press("###faps", "###languages") && list() && press("###faps", "Controls") && !list() && keys(), "Controls takes its place as well");

    // The second click of a double click is not for what lies there once the list is gone: a key's button, in the same place.
    const auto twice = [&](ImVec2 at) {
        frames(40);
        move(at);
        for (const bool down : {true, false, true, false}) {
            io().AddMouseButtonEvent(0, down);
            frames(5);
        }
        frames(8);
    };
    // Settings' own list: Dear ImGui tells the tests no label of a closed one.
    const auto inSettings = [] {
        frames(24);
        const auto at = std::find_if(things.begin(), things.end(), [](const Thing& t) { return t.id == ImHashStr("###language", 0, t.window->ID); });
        if (at == things.end()) return false;
        click({at->seen.Min.x + 40.f, at->seen.GetCenter().y});
        frames(12);
        return popup() != nullptr;
    };
    for (const std::string code : {"auto", "en", "de", "fr", "zh-Hans"}) {
        if (!list()) press("###faps", "###languages");
        frames(2);
        const auto* row = thing("###faps", "###language-" + code);
        if (!row) {
            check(false, code + " is in the list");
            continue;
        }
        const ImVec2 at{row->seen.Min.x + 60.f, row->seen.GetCenter().y};
        twice(at);
        const bool over = std::any_of(things.begin(), things.end(), [&](const Thing& t) { return t.label.find("###key") != std::string::npos && t.seen.Contains(at); });
        check(over && language::setting() == code && !list() && !says(TR("Esc cancels")), code + ": a double click chooses it, and the key's button that is there then waits for no key");
    }
    frames(40);
    check(press("###faps", "###key1") && says(TR("Esc cancels")) && press("###faps", "###key1") && !says(TR("Esc cancels")), "a click of its own is still for the button");
    // The same list in Settings, which lies over the sliders under it.
    s.mainOpen = false;
    s.settingsOpen = true;
    language::choose("en");
    const auto before = slurp(config::own());
    language::choose("auto");
    frames(3);
    if (inSettings()) {
        if (const auto* row = thing("##Combo", "###en")) twice({row->seen.Min.x + 60.f, row->seen.GetCenter().y});
        else check(false, "English is in the list");
        check(language::setting() == "en" && !popup() && slurp(config::own()) == before, "nor does one in Settings' list move a slider under it");
    } else check(false, "Settings has its list");
    language::choose("auto");
    // Interface size takes what the mouse set once it is let go, and is written down.
    frames(24);
    if (const auto* slider = thing("###faps-settings", "Interface size")) {
        const auto box = slider->box;
        const ImVec2 from{box.Min.x + 60.f, box.GetCenter().y}, to{box.Min.x + 126.f, box.GetCenter().y};
        move(from);
        button(true);
        glide(from, to);
        float shown = 0.f, kept = 0.f;
        ui::uiSetting("InterfaceSize", shown);
        check(std::fabs(shown - 100.f) < .5f, "the windows keep their size while the slider is dragged");
        button(false);
        frames(6);
        ui::uiSetting("InterfaceSize", kept);
        const auto text = slurp(config::own());
        check(kept > 130.f && kept < 190.f && std::fabs(s.scale - kept / 100.f) < .01f && text.find("InterfaceSize=" + std::to_string(std::lround(kept))) != std::string::npos,
              "Interface size: " + std::to_string(std::lround(kept)) + " % once it is let go, and kept");
        ui::setUiSetting("InterfaceSize", 100.f);
        frames(8);
    } else check(false, "Settings has the interface's size");
    s.settingsOpen = false;
    s.mainOpen = true;

    // At every size the whole list is in sight once it is opened, on the first start's window as well, which is taller; and a
    // double click on the button, which the list may slide under the pointer, chooses none.
    config::write(L"Settings", L"KeysPage", L"2");
    for (const bool first : {false, true}) {
        config::write(L"Settings", L"Welcome", first ? L"1" : L"0");
        ui::configure(config::folder());
        for (const int size : {100, 125, 150, 175, 200}) {
            ui::setUiSetting("InterfaceSize", static_cast<float>(size));
            frames(8);
            auto* window = ImGui::FindWindowByName("###faps");
            ImGui::SetWindowPos(window, {24.f * s.scale, 24.f * s.scale});
            // What scrolls is its rows, in a part of their own under the logo.
            for (auto* part : GImGui->Windows)
                if (part->ParentWindow == window && part->Active && std::strstr(part->Name, "/rows_")) {
                    window = part;
                    break;
                }
            const auto open = [&](bool doubly) {
                ImGui::SetScrollY(window, window->ScrollMax.y);
                away();
                const auto* button_ = thing("###faps", "###languages");
                if (!button_) return;
                const ImVec2 at{button_->seen.Min.x + 20.f * s.scale, button_->seen.GetCenter().y};
                if (doubly) twice(at);
                else {
                    frames(40);
                    click(at);
                    frames(8);
                }
            };
            open(false);
            int whole = 0;
            for (const auto& t : things) whole += t.label.find("###language-") != std::string::npos && t.seen.GetHeight() > t.box.GetHeight() - .5f && t.box.Max.y < window->InnerRect.Max.y + .5f;
            const std::string at_ = std::to_string(size) + (first ? " %, with the welcome" : " %");
            check(whole == 5, at_ + ": " + std::to_string(whole) + " of the 5 are in sight");
            const auto* flag = thing("###faps", "###languages");
            check(!flag || flag->seen.GetWidth() > flag->box.GetWidth() - .5f, "and their button is whole, scroll bar or not (" + std::to_string(flag ? flag->box.GetWidth() - flag->seen.GetWidth() : 0.f) + " cut off)");
            open(false);
            check(!list(), "the button puts them away");
            open(true);
            check(list() && language::setting() == "auto" && !s.playOpen && !s.studioOpen && !s.settingsOpen, "and a double click on it opens them, and chooses none");
            // Chosen by one, with the window scrolled: whatever slides down from above is not pressed either.
            const bool scrolls = window->ScrollMax.y > 0.f;
            if (const auto* row = thing("###faps", "###language-en")) twice({row->seen.Min.x + 60.f * s.scale, row->seen.GetCenter().y});
            check(language::setting() == "en" && !list() && !keys() && !news() && !s.playOpen && !s.studioOpen && !s.settingsOpen && says("Welcome to F.A.P.S") == first,
                  std::string("one on a language presses nothing else") + (scrolls ? ", though the window scrolls" : ""));
            language::choose("auto");
        }
    }
    config::write(L"Settings", L"Welcome", L"0");
    ui::setUiSetting("InterfaceSize", 100.f);
    ui::configure(config::folder());
    frames(8);
    ImGui::SetWindowPos("###faps", {1250.f, 20.f});

    // A player's own language whose name has letters no font here draws: the one in use has all of its own, and stays.
    const auto theirs = [](const wchar_t* file, const char* name) { spit(home() / L"Languages" / file, std::string("msgid \"\"\nmsgstr \"X-Language-Name: ") + name + "\\n\"\n\nmsgid \"Play\"\nmsgstr \"" + name + "\"\n"); };
    theirs(L"th.po", "\xE0\xB9\x84\xE0\xB8\x97\xE0\xB8\xA2");
    theirs(L"vi.po", "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t");
    language::readAgain();
    for (const std::string code : {"de", "fr"}) {
        language::choose(code);
        frames(8);
        s.message.clear();
        if (!list()) press("###faps", "###languages");
        frames(12);
        const auto all = words();
        check(list() && lang::inUse() == code && s.message.empty(), code + " stays in use with a name in the list that has no letters here");
        check(all.find("Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t") != std::string::npos && all.find("\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87") != std::string::npos, "and the names that have them are drawn with them");
        press("###faps", "###languages");
        s.settingsOpen = true;
        frames(3);
        check(inSettings() && lang::inUse() == code && s.message.empty(), "nor does the list in Settings put it out of use");
        shutPopups();
        s.settingsOpen = false;
        frames(3);
    }
    language::choose("th");
    frames(12);
    check(lang::english() && language::setting() == "th" && s.message.find("no font on this computer") != std::string::npos, "that language itself is not used, and F.A.P.S says why");
    s.message.clear();
    fs::remove_all(home() / L"Languages");
    language::choose("auto");
    language::readAgain();
    config::remove(L"Settings", L"KeysPage");
    ui::configure(config::folder());
    closeAll();
}

// The mouse wheel while the player's own camera flies.
void wheelSpeed() {
    auto& s = studio();
    std::printf("---- The wheel and the free camera ----\n");
    afresh();
    const auto pace = [] {
        float value = 0.f;
        ui::uiSetting("FreeCameraSpeed", value);
        return value;
    };
    const auto kept = [] {
        std::wstring text;
        return config::textIn(config::own(), L"Settings", L"FreeCameraSpeed", text) ? text : std::wstring();
    };
    const auto turn = [&](float notches) {
        for (int i = 0; i < std::abs(static_cast<int>(notches)); ++i) {
            io().AddMouseWheelEvent(0.f, notches > 0.f ? 1.f : -1.f);
            frames(1);
        }
    };
    const auto near_ = [](float a, float b) { return std::fabs(a - b) < .002f; };
    ui::setUiSetting("FreeCameraSpeed", 1.f);
    config::remove(L"Settings", L"FreeCameraSpeed");
    s.mainOpen = s.playOpen = s.studioOpen = s.settingsOpen = false;
    now.open = now.playing = true;
    camera::flying = inFront = true;
    director::told = {};
    director::told.who = director::Who::user;
    away();
    frames(4);
    turn(4);
    check(near_(pace(), 2.f) && near_(flown.pace, 2.f), "four notches up: twice as fast, and the camera is told");
    check(director::took, "a notch counts as the player's hand on the camera");
    frames(1);
    check(!director::took, "and nothing more does once it rests");
    check(says("Free camera speed: 2.00x"), "it says how fast");
    check(kept().empty(), "nothing is written while the wheel may still turn");
    check(within(2500, [&] { return !kept().empty(); }), "once it has rested it is kept");
    ui::configure(config::folder());
    frames(2);
    check(near_(pace(), 2.f), "and is there at the next start");
    turn(20);
    check(near_(pace(), 4.f), "four times as fast at most");
    turn(-40);
    check(near_(pace(), .25f), "a quarter at least");
    ui::setUiSetting("FreeCameraSpeed", 1.1f);
    turn(-1);
    check(near_(pace(), 1.f), "on the way past it stops at 1x");
    // Whose camera doesn't fly: a shot, an MMD camera, another mod's, and a character's own eyes.
    bool stayed = true;
    for (const auto who : {director::Who::shot, director::Who::mmd, director::Who::mod, director::Who::pov}) {
        director::told.who = who;
        turn(2);
        stayed &= near_(pace(), 1.f) && !director::took;
    }
    check(stayed, "with a shot, an MMD camera, another mod or someone's eyes filming it does nothing");
    director::told.who = director::Who::user;
    inFront = false;
    turn(2);
    check(near_(pace(), 1.f), "nor with another program in front");
    inFront = true;
    // With a window open: the window's where the pointer is over it, the camera's where it is not.
    s.settingsOpen = true;
    frames(20);
    auto* settings = ImGui::FindWindowByName("###faps-settings");
    if (settings) move({settings->Pos.x + settings->Size.x * .5f, settings->Pos.y + settings->Size.y * .5f});
    turn(-2);
    check(settings && near_(pace(), 1.f), "over a window it is that window's");
    away();
    turn(4);
    check(near_(pace(), 2.f) && says("Free camera speed: 2.00x"), "beside it, the camera's again, and it says so with the window open too");
    // With F.A.P.S's notes hidden the speed changes and nothing is written over the picture.
    s.settingsOpen = false;
    ui::setUiSetting("HudHidesNotes", 1.f);
    frames(3);
    turn(-4);
    check(near_(pace(), 1.f) && !says("Free camera speed"), "with F.A.P.S's notes hidden it says nothing");
    ui::setUiSetting("HudHidesNotes", 0.f);
    camera::flying = inFront = false;
    turn(4);
    check(near_(pace(), 1.f), "and with the game's own camera the wheel is the game's");
    director::told = {};
    now = {};
    within(1500, [] { return false; });
    config::remove(L"Settings", L"FreeCameraSpeed");
    ui::configure(config::folder());
}

// FAPS.ini as it is shipped: it is read before anything is set in game, so a value in it that isn't what F.A.P.S is made
// with would quietly be everybody's.
void shippedSettings() {
    std::printf("---- The settings as shipped ----\n");
    const auto text = slurp(L"FAPS.ini");
    check(!text.empty(), "(FAPS.ini is read)");
    // No FAPS.ini lies in the tests' folder, so without a line of its own in Settings.ini a setting is as made.
    config::remove(L"Settings", L"FadeWhilePlaying");
    ui::configure(config::folder());
    int looked = 0;
    std::string wrong;
    std::istringstream lines(text);
    for (std::string line, section; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line.front() == '[') section = line;
        const auto equals = line.find('=');
        if (section != "[Settings]" || line.empty() || line.front() == ';' || equals == std::string::npos) continue;
        float made = 0.f;
        const auto key = line.substr(0, equals);
        if (!ui::uiSetting(key.c_str(), made)) continue;
        if (key == "AudioOffset") made += 1000.f;  // kept a second up, so that it is never below nothing
        ++looked;
        if (std::fabs(std::strtof(line.c_str() + equals + 1, nullptr) - made) > 1e-4f) wrong += " " + line + " (made " + std::to_string(made) + ")";
    }
    check(looked > 25 && wrong.empty(), "each of its " + std::to_string(looked) + " settings is as F.A.P.S is made:" + (wrong.empty() ? " yes" : wrong));
    config::write(L"Settings", L"FadeWhilePlaying", L"0");
    ui::configure(config::folder());
}

// ---- The cast ----------------------------------------------------------------------------------------------------------------

void casting() {
    auto& s = studio();
    std::printf("---- Somebody else at the address of a character cast ----\n");
    const auto look = [&] {
        s.nearby = nearbyCharacters(60.f);
        s.fillCast();
    };
    const Character stranger{2, 77, "Tenant", "NHW_Tenant", 2.4f, false}, herAgain{5, 2, "Modesty", "NHW_Unique_Modesty", 2.4f, false};
    for (const bool chosen : {false, true}) {
        const std::string how = chosen ? "chosen by hand: " : "filled in: ";
        afresh();
        look();
        check(s.cast.size() == 2 && s.cast[0] == 1 && s.cast[1] == 2 && s.castKey[1] == 2, how + "Modesty has the second part");
        s.picked[1] = chosen;
        nearList = {nearList[0], stranger};
        stage::castableAs = {{2, -1}};
        look();
        check(s.cast[1] != 2, how + "somebody not measured yet at her address does not have it");
        stage::castableAs = {{2, 0}};
        look();
        check(s.cast[1] != 2, "nor when they turn out to be a child");
        for (int i = 0; i < 3; ++i) look();
        check(s.cast[1] != 2, "nor later");
        // She is back, as a new actor of whom nothing is known yet: she was measured, and has her part.
        nearList = {nearList[0], stranger, herAgain};
        stage::castableAs = {{2, 0}, {5, -1}};
        look();
        check(s.cast[1] == 5, how + "Modesty has it again when she is back, another actor");
    }
    // Under a scene: the scene lets go of whoever is there, and the window does not show them in the part.
    afresh();
    look();
    now.open = true;
    now.cast = 2;
    frames(2);
    nearList = {nearList[0], stranger, {3, 3, "Inn keeper", "NHM_Inn", 5.f, false}};
    look();
    check(s.cast[1] == 0, "under a scene the part is empty, and nobody else is put in it");
    now = {};

    // The first character taken out of the pack in the Studio: whoever was chosen for the next part keeps it.
    afresh();
    look();
    s.picked[1] = true;
    press("lanes", "role");
    press("faps-studio", "Delete");
    look();
    check(s.draft.roles.size() == 1 && s.draft.roles[0].name == "Partner 1" && s.cast == std::vector<std::uintptr_t>{2} && s.castKey[0] == 2 && s.picked[0],
          "with the first character taken out of the pack, Modesty still has the part she was chosen for");

    std::printf("---- A part's long name ----\n");
    afresh();
    s.studioOpen = false;
    s.draft.roles[1].name = "The one who opens the door at the very beginning";
    frames(3);
    const auto all = words();
    check(all.find("The one who") != std::string::npos && all.find("at the very beginning") == std::string::npos, "is cut to its column in the Play window, not drawn on under the list of names");
    check(all.find("Lead") != std::string::npos, "a short one is whole");

    std::printf("---- A list left open as every window is put away ----\n");
    afresh();
    look();
    s.studioOpen = false;
    frames(24);
    // (Dear ImGui tells the tests no label of a closed list: it is right of its part's name.)
    const auto openWho = [&] {
        frames(24);
        const ImGuiWindow* in = nullptr;
        for (const auto& t : things)
            if (t.label == "Play" && std::strstr(rootOf(t.window)->Name, "faps-play")) in = t.window;
        const auto at = std::find_if(things.begin(), things.end(), [&](const Thing& t) {
            ImGuiID part = in ? in->ID : 0;
            const int second = 1;
            for (const ImGuiID under : {ImHashData(&second, sizeof second, part)})
                if (t.id == ImHashStr("##who", 0, under)) return true;
            return false;
        });
        if (at == things.end()) return false;
        click({at->seen.Min.x + 40.f, at->seen.GetCenter().y});
        frames(6);
        return popup() != nullptr;
    };
    check(openWho() && says("Inn keeper"), "the list of who may have a part is open");
    ui::showPanel(false);
    frames(6);
    nearList = {nearList[0], {7, 7, "Somebody new", "NHW_New", 3.f, false}};
    look();
    ui::showPanel(true);
    s.playOpen = true;
    frames(2);
    check(!popup() && !says("Inn keeper"), "it is not open when they are back, with the people of the place left");
    check(openWho() && says("Somebody new") && !says("Inn keeper"), "opened again it has those who are there now");
    shutPopups();

    std::printf("---- Two people of one name ----\n");
    afresh();
    nearList = {nearList[0], {41, 41, "Beggar", "NHM_Beggar", 4.f, false}, {42, 41, "Beggar", "NHM_Beggar", 5.f, false}, {43, 43, "Miller", "NHM_Miller", 6.f, false}};
    look();
    frames(24);
    check(openWho() && says("Beggar  (") && says("Beggar (2)  (") && !says("Miller (2)"), "the second of the same name has a number, and nobody else has");
    // The first goes further off than the second, and out of the lists for a moment: each keeps what they were called.
    nearList = {nearList[0], {42, 41, "Beggar", "NHM_Beggar", 3.f, false}, {41, 41, "Beggar", "NHM_Beggar", 9.f, false}, {43, 43, "Miller", "NHM_Miller", 6.f, false}};
    look();
    frames(3);
    check(says("Beggar  (9") && says("Beggar (2)  (3"), "walking about, they keep it");
    // A third, after the first has gone: the game has that one as another actor.
    nearList = {nearList[0], {42, 41, "Beggar", "NHM_Beggar", 3.f, false}, {44, 41, "Beggar", "NHM_Beggar", 9.f, false}, {43, 43, "Miller", "NHM_Miller", 6.f, false}};
    look();
    frames(3);
    check(says("Beggar  (9") && says("Beggar (2)  (3") && !says("Beggar (3)"), "whoever comes after one has gone takes the free name");
    shutPopups();
    // The game draws somebody as another actor, and has the old one in its lists yet: the part follows her, and she is not a
    // second of her name for it.
    afresh();
    nearList = {nearList[0], {51, 51, "Mira", "NHW_Unique_Mira", 3.f, false}, {52, 52, "Miller", "NHM_Miller", 4.f, false}};
    look();
    s.cast[1] = s.castKey[1] = 51;
    s.picked[1] = true;
    look();
    nearList.push_back({53, 51, "Mira", "NHW_Unique_Mira", 3.f, false});
    look();  // the old one was drawn a moment ago
    undrawn = {51};
    look();
    frames(6);
    check(s.cast[1] == 53 && says("Mira") && !says("Mira (2)"), "brought back as another actor she has her part still, and her name");
    nearList = {nearList[0], nearList[2], nearList[3]};
    look();
    frames(6);
    check(s.cast[1] == 53 && says("Mira") && !says("Mira (2)"), "and with the old one gone too");
    undrawn.clear();

    std::printf("---- Somebody leaves while the list is open ----\n");
    afresh();
    nearList = {nearList[0], {21, 21, "Baker", "NHM_Baker", 4.f, false}, {22, 22, "Smith", "NHM_Smith", 5.f, false}, {23, 23, "Miller", "NHM_Miller", 6.f, false}};
    look();
    frames(24);
    const auto everyone = nearList;
    const auto rowOf = [&](const char* name) -> const Thing* {
        for (const auto& t : things)
            if (popup() && t.window == popup() && t.label.rfind(name, 0) == 0) return &t;
        return nullptr;
    };
    const auto heightOf = [&](const char* name) { const auto* t = rowOf(name); return t ? t->seen.Min.y : -1.f; };
    check(openWho() && rowOf("Baker") && rowOf("Smith") && rowOf("Miller"), "three people near are in the list");
    const float smithAt = heightOf("Smith"), millerAt = heightOf("Miller");
    nearList = {everyone[0], everyone[1], everyone[3]};
    look();
    frames(3);
    check(rowOf("Smith") && !says("(gone)") && heightOf("Miller") == millerAt, "one lost for a moment keeps his row as it was, and the names below stay put");
    check(within(2500, [&] { return says("Smith  (gone)"); }) && heightOf("Miller") == millerAt, "lost for longer it says that he is gone, in the same place");
    // Back, as another actor of the game's.
    nearList = {everyone[0], everyone[1], everyone[3], {32, 22, "Smith", "NHM_Smith", 5.f, false}};
    look();
    frames(3);
    check(!says("(gone)") && heightOf("Smith") == smithAt && heightOf("Miller") == millerAt, "back before his row went, he has it again");
    nearList = {everyone[0], everyone[1], everyone[3]};
    look();
    frames(3);
    // The pointer rests on the name below his: nothing moves under it.
    move({rowOf("Miller")->seen.Min.x + 30.f, rowOf("Miller")->seen.GetCenter().y});
    check(!within(5000, [&] { return !rowOf("Smith") || heightOf("Miller") != millerAt; }), "while the pointer is on a name below, his row stays");
    // Nor with the button down on it, nor on a name above: opened upwards, those move.
    move({rowOf("Miller")->seen.Min.x + 30.f, rowOf("Miller")->seen.GetCenter().y});
    button(true);
    frames(3);
    check(!within(1500, [&] { return !rowOf("Smith") || heightOf("Miller") != millerAt; }), "nor with the mouse button down on it");
    move({rowOf("Baker")->seen.Min.x + 30.f, rowOf("Baker")->seen.GetCenter().y});
    button(false);
    check(popup() && !within(1500, [&] { return !rowOf("Smith"); }), "nor on a name above");
    move({rowOf("Miller")->seen.Min.x + 30.f, -50.f});
    check(within(1000, [&] { return !rowOf("Smith") && rowOf("Miller") && heightOf("Miller") < millerAt; }), "with the pointer off the list his row is taken away");
    shutPopups();
}
}

int wmain() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::error_code ignored;
    fs::remove_all(home(), ignored);
    fs::remove(config::folder() / L"FAPS.ini", ignored);
    fs::create_directories(home() / L"Packs", ignored);
    config::write(L"Settings", L"Welcome", L"0");
    config::write(L"Settings", L"FadeWhilePlaying", L"0");
    // The Studio on the left, the others on the right of it.
    config::write(L"Studio", L"X", L"50");
    config::write(L"Studio", L"Y", L"100");
    config::write(L"Studio", L"Width", L"6000");
    config::write(L"Studio", L"Height", L"9600");
    // Both of the player's own files are cut off, as a crash or a full disk leaves them.
    spit(home() / L"Library.json", "{\"format\":1,\n\"packs\":{\n\"a\":{\"library.fav");
    spit(home() / L"Folders.json", "{\"format\":1,\"folders\":[\"Dan");
    ui::configure(config::folder());
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    io().DisplaySize = {float(width), float(height)};
    io().DeltaTime = 1.f / 60.f;
    io().IniFilename = nullptr;
    ml::gui::InitStyle(1.f);
    ml::gui::SetDisplayHeight(float(height));
    GImGui->TestEngineHookItems = true;
    ui::showPanel(true);
    // A file that is not whole may be one another program is at: it is tried a few times before it is taken for damaged.
    within(4000, [] { return !fs::exists(home() / L"Library.json"); });
    for (int i = 0; i < 400; ++i) frame();
    ImGui::SetWindowPos("###faps-play", {1250.f, 20.f});
    ImGui::SetWindowPos("###faps", {1250.f, 20.f});
    ImGui::SetWindowPos("###faps-settings", {1250.f, 20.f});

    files();
    jobsThatFinish();
    installedOver();
    studioTools();
    keysLeftOut();
    keysPage();
    whatsNew();
    languageList();
    wheelSpeed();
    shippedSettings();
    casting();
    std::printf("%d passed, %d FAILED\n", passed, failures);
    return failures ? 1 : 0;
}
