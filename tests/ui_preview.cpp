// Draws the interface without the game into BMP files, to look at and to catch drawing mistakes.
// ui_preview.exe <output folder>
#include "../game/actions.h"
#include "../game/addresses.h"
#include "../game/library.h"
#include "../game/pose.h"
#include "../game/sound.h"
#include "../game/stage.h"
#include "../game/world.h"
#include "../game/wardrobe.h"
#include "../game/camera.h"
#include "../game/director.h"
#include "../overlay/core/state.h"
#include "../overlay/gui/menu.h"
#include "../overlay/hooks/input.h"
#include "../ui/menu.h"
#include "../ui/studio.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <vector>

#include <imgui.h>

using namespace faps;

namespace {
stage::Status now;
}
namespace ml::Log { void Write(const char*, const char*, ...) {} }
namespace ml::input {
void MenuOpened() {}
void MenuClosed() {}
void InputModeChanged() {}
SHORT AsyncKeyRaw(int) { return 0; }
void TakeMouseDelta(float& x, float& y) { x = y = 0.f; }
bool RightButtonDown() { return false; }
unsigned NumpadEnters() { return 0; }
void FeedInput(ImGuiIO&) {}
}
namespace faps {
const Addresses* addresses() { static Addresses a; return &a; }
std::string addressStatus() { return {}; }
std::uintptr_t playerActor() { return 1; }
const char* playableName(std::uint32_t key) { return key == 1 ? "Kliff" : key == 4 ? "Damiane" : key == 6 ? "Oongka" : nullptr; }
std::vector<Character> nearbyCharacters(float) {
    return {{1, 1, "Player", "Kliff", 0, true}, {2, 2, "Modesty Witch Store", "NHW_Unique_Modesty_Witch_Store", 2.4f, false}, {3, 3, "Inn keeper", "NHM_Inn", 5.f, false}};
}
bool ensurePoseRoutes(std::string& s) { s.clear(); return true; }
void askBody(std::uintptr_t) {}
int drawnLately(std::uintptr_t) { return 1; }
std::string whyNotNearby(std::uintptr_t, float) { return {}; }
std::string bodyOf(std::uintptr_t actor) {
    return actor == 1 ? "character/model/1_pc/1_phm/phm_01.pab" : actor == 2 ? "character/model/1_pc/2_phw/phw_01.pab" : std::string();
}
void setFrameTick(void (*)()) {}
namespace watch {
void start() {}
void startDrawn() {}
void startAt(const std::vector<std::uintptr_t>&) {}
std::string status() { return "Not run yet."; }
std::uintptr_t hipItemSync() { return 0; }
std::vector<std::uintptr_t> itemSyncs() { return {}; }
}
namespace objects {
void prepare() {}
std::string status() { return "Item update not routed yet."; }
void logUpdates(std::uintptr_t, int) {}
void liftForAWhile(const std::vector<std::uintptr_t>&, float) {}
}
// The game's HUD (game/hud.h): nothing to hide here.
namespace hud {
void hide(bool) {}
std::string status() { return "ready"; }
}
namespace camera {
void prepare() {}
bool start() { return true; }
void stop() {}
bool active() { return false; }
std::string status() { return {}; }
void fly(const Controls&, float) {}
void aim(const std::array<float, 3>&, const std::array<float, 3>&, const std::array<float, 3>&) {}
}
namespace wardrobe {
const char* groupName(Group g) { return g == Group::outfit ? "Outfit" : g == Group::underwear ? "Underwear" : g == Group::gear ? "Weapons and gear" : g == Group::body ? "Body" : "Other"; }
std::vector<Part> parts(std::uintptr_t) {
    return {{"Cloak", 1, true, Group::outfit}, {"Helm", 2, false, Group::outfit}, {"Upperbody", 3, true, Group::outfit}, {"Lowerbody", 4, true, Group::outfit},
            {"Underwear", 5, true, Group::underwear}, {"MainWeapon_Sword_R", 6, true, Group::gear}, {"Lantern", 7, false, Group::gear}, {"Hair", 8, true, Group::body}};
}
}
namespace stage {
void runNow(const std::string&, std::uintptr_t, const std::string&, const std::string&) {}
// The pack's own motion files, read as the game reads them, so the Studio can tell an overlay from a whole body.
void Motions::folder(const std::filesystem::path& value) {
    folder_ = value;
    loaded_.clear();
}
const Motion* Motions::get(const std::string& name) {
    for (const auto& [known, motion] : loaded_) if (known == name) return motion.get();
    auto motion = readMotion(folder_ / L"motions" / std::filesystem::u8path(name));
    loaded_.emplace_back(name, motion);
    return motion.get();
}
void open(std::shared_ptr<const Pack>, std::shared_ptr<const std::filesystem::path>, std::vector<Cast>, PlayFlags) { now.open = true; }
void edit(std::shared_ptr<const Pack>) {}
void setCast(std::size_t, const Cast&) {}
void play() {}
void pause() {}
void seek(double t) { now.time = t; }
bool trigger(const std::string&) { return false; }
void close() {}
Status status() { return now; }
void setPartnerContacts(bool) {}
void loadTuning() {}
void setTuning(tuning::Group group, tuning::Key key, float value, bool) {
    auto values = tuning::current(group);
    values[key] = value;
    tuning::set(group, values);
}
void resetTuning(tuning::Group group) { tuning::set(group, tuning::Values()); }
void setAudioOffset(float) {}
void setScreenEffects(bool) {}
ScreenLook screenLook() { return {}; }
SimSettings simulation() { return simSettings(); }
void setSimulation(const SimSettings& s, bool) { simSettings() = s; }
std::vector<SettingInfo> simulationSettings() {
    // A few of each group, as the stage's table has them.
    auto& s = simSettings();
    return {{"On", "Simulated skeletons", "Holds and bodies", true, 0, 1, 1, s.on ? 1.f : 0.f},
            {"RangeKnees", "Knees", "Advanced: rotation limits", false, .1f, 3.f, 1.f, s.rangeKnees},
            {"RangeHips", "Hips", "Advanced: rotation limits", false, .1f, 3.f, 1.f, s.rangeHips},
            {"Rounds", "Rounds a frame", "Advanced: solver", false, 1.f, 20.f, 6.f, s.rounds},
            {"CutDistance", "A cut: joints jumping", "Advanced: buffers and thresholds", false, .1f, 2.f, .35f, s.cutDistance},
            {"HoldEase", "Holds come and go", "Advanced: easing and blending", false, 0.f, 4.f, 1.f, s.holdEase},
            {"JumpBlend", "After a jump, blend over", "Advanced: easing and blending", false, 0.f, 2.f, .3f, s.jumpBlend},
            {"FitFloor", "Feet meet the floor", "Advanced: fitting", true, 0, 1, 1, s.fitFloor ? 1.f : 0.f},
            {"FaceStrength", "Expression strength", "Advanced: faces", false, 0.f, 2.f, 1.f, s.faceStrength}};
}
bool setSimulationSetting(const std::string&, float, bool) { return true; }
void resetSimulation(const std::string&, bool) {}
void tick() {}
void prepareRigs(const std::filesystem::path&) {}
bool rigsReady(std::string& s) { s.clear(); return true; }
std::vector<std::string> findGameClips(const std::string&, std::size_t) { return {}; }
std::shared_ptr<const Motion> loadGameClip(const std::string&, std::string&) { return {}; }
bool hasCameras() { return false; }
bool cameraView(float, CameraView&) { return false; }
}
namespace actions {
std::vector<Info> list() { return {{"part.hide", "Hide an outfit part", "Outfit", "Part", "Cloak", "", "", {}, true, ""}, {"hexappeal.outfit", "Change outfit", "Hex Appeal", "Outfit", "", "Who", "", {"Lyselia", "Elowen", "All of them"}, true, ""}}; }
}
namespace sound {
void prepare(const std::filesystem::path&) {}
State state(const std::filesystem::path&, std::string*) { return State::ready; }
double length(const std::filesystem::path&) { return 24; }
const float* peaks(const std::filesystem::path&, std::size_t& count) {
    static std::vector<float> p;
    if (p.empty()) for (int i = 0; i < 600; ++i) p.push_back(.25f + .7f * std::abs(std::sin(i * .31f) * std::sin(i * .043f)));
    count = p.size();
    return p.data();
}
void setMaster(float) {}
bool isSoundFile(const std::filesystem::path& path) { return _wcsicmp(path.extension().c_str(), L".wav") == 0; }
}
namespace stage {
int shotNow() { return -1; }
int findShot(const std::string&) { return -1; }
bool shotView(int, CameraView&) { return false; }
bool shotOf(int, Shot&) { return false; }
bool rigView(const RigPoint&, const RigPoint&, CameraView&) { return false; }
bool shotFromView(const std::array<float, 3>&, const std::array<float, 3>&, Shot&) { return false; }
void note(std::uint32_t, std::uint32_t) {}
bool attachmentPart(const Attachment&, std::array<float, 3>&, std::array<float, 4>&) { return false; }
}
namespace camera {
bool view(std::array<float, 3>&, std::array<float, 3>&, std::array<float, 3>&) { return false; }
bool view(std::array<float, 3>&, std::array<float, 3>&, std::array<float, 3>&, std::array<float, 3>&) { return false; }
}
namespace director {
void update(float, const camera::Controls&, bool, const Options&) {}
void reset() {}
bool cut(const std::string&, float) { return false; }
void rig(const Rig&) {}
void release(float) {}
Info info() { return {}; }
}
}

namespace {
// Triangles with the font texture, blended, one sample a pixel.
void draw(const ImDrawData* data, std::vector<float>& image, int width, int height, const unsigned char* font, int fw, int fh) {
    for (const auto* list : data->CmdLists)
        for (const auto& command : list->CmdBuffer)
            for (unsigned i = 0; i + 2 < command.ElemCount; i += 3) {
                const ImDrawVert* v[3];
                for (int k = 0; k < 3; ++k) v[k] = &list->VtxBuffer[list->IdxBuffer[command.IdxOffset + i + k] + command.VtxOffset];
                const auto edge = [](const ImVec2& a, const ImVec2& b, float x, float y) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); };
                const float area = edge(v[0]->pos, v[1]->pos, v[2]->pos.x, v[2]->pos.y);
                if (std::abs(area) < 1e-6f) continue;
                const int x0 = (std::max)(int(std::floor((std::max)(command.ClipRect.x, (std::min)({v[0]->pos.x, v[1]->pos.x, v[2]->pos.x})))), 0);
                const int x1 = (std::min)(int(std::ceil((std::min)(command.ClipRect.z, (std::max)({v[0]->pos.x, v[1]->pos.x, v[2]->pos.x})))), width);
                const int y0 = (std::max)(int(std::floor((std::max)(command.ClipRect.y, (std::min)({v[0]->pos.y, v[1]->pos.y, v[2]->pos.y})))), 0);
                const int y1 = (std::min)(int(std::ceil((std::min)(command.ClipRect.w, (std::max)({v[0]->pos.y, v[1]->pos.y, v[2]->pos.y})))), height);
                for (int y = y0; y < y1; ++y)
                    for (int x = x0; x < x1; ++x) {
                        const float px = x + .5f, py = y + .5f;
                        const float w0 = edge(v[1]->pos, v[2]->pos, px, py) / area, w1 = edge(v[2]->pos, v[0]->pos, px, py) / area, w2 = 1 - w0 - w1;
                        if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                        const float u = w0 * v[0]->uv.x + w1 * v[1]->uv.x + w2 * v[2]->uv.x, t = w0 * v[0]->uv.y + w1 * v[1]->uv.y + w2 * v[2]->uv.y;
                        const int tx = std::clamp(int(u * fw), 0, fw - 1), ty = std::clamp(int(t * fh), 0, fh - 1);
                        float c[4]{};
                        for (int k = 0; k < 3; ++k) {
                            const float w = k == 0 ? w0 : k == 1 ? w1 : w2;
                            for (int n = 0; n < 4; ++n) c[n] += w * ((v[k]->col >> (8 * n)) & 255) / 255.f;
                        }
                        const auto* texel = &font[(ty * fw + tx) * 4];
                        for (int n = 0; n < 3; ++n) c[n] *= texel[n] / 255.f;
                        const float alpha = c[3] * texel[3] / 255.f;
                        auto* p = &image[std::size_t(y * width + x) * 3];
                        for (int n = 0; n < 3; ++n) p[n] = p[n] * (1 - alpha) + c[n] * alpha;
                    }
            }
}

void save(const std::filesystem::path& path, const std::vector<float>& image, int width, int height) {
    const int row = (width * 3 + 3) / 4 * 4;
    std::vector<unsigned char> bytes(std::size_t(row) * height);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            for (int n = 0; n < 3; ++n) bytes[std::size_t(height - 1 - y) * row + x * 3 + n] = static_cast<unsigned char>(std::clamp(image[std::size_t(y * width + x) * 3 + 2 - n] * 255.f, 0.f, 255.f));
    BITMAPFILEHEADER file{0x4d42, DWORD(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + bytes.size()), 0, 0, sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)};
    BITMAPINFOHEADER info{sizeof info, width, height, 1, 24, BI_RGB, DWORD(bytes.size()), 0, 0, 0, 0};
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(&file), sizeof file);
    out.write(reinterpret_cast<const char*>(&info), sizeof info);
    out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    const std::filesystem::path out(argv[1]);
    const auto bin = out / L"bin64";
    std::error_code ignored;
    std::filesystem::remove_all(bin, ignored);
    std::filesystem::create_directories(bin, ignored);
    // The library of FAPS Studio 0.1 comes along, beside what the MMD version keeps.
    std::filesystem::create_directories(bin / L"FAPS" / L"Poses", ignored);
    std::filesystem::create_directories(bin / L"FAPS Studio" / L"Packs" / L"Kept", ignored);
    // FAPS_PREVIEW_FADE=1 lets the windows fade while the scene plays; off by default, so the layout shows plainly.
    // FAPS_PREVIEW_STUDIO="x,y,w,h": where the Studio was left, as shares of the screen.
    {
        const auto ini = (bin / L"FAPS.ini").wstring();
        const char* fade = std::getenv("FAPS_PREVIEW_FADE");
        WritePrivateProfileStringW(L"Settings", L"FadeWhilePlaying", fade && *fade == '1' ? L"1" : L"0", ini.c_str());
        float x = 0, y = 0, w = 0, h = 0;
        if (const char* place = std::getenv("FAPS_PREVIEW_STUDIO"); place && std::sscanf(place, "%f,%f,%f,%f", &x, &y, &w, &h) == 4) {
            WritePrivateProfileStringW(L"Studio", L"X", std::to_wstring(int(x * 10000)).c_str(), ini.c_str());
            WritePrivateProfileStringW(L"Studio", L"Y", std::to_wstring(int(y * 10000)).c_str(), ini.c_str());
            WritePrivateProfileStringW(L"Studio", L"Width", std::to_wstring(int(w * 10000)).c_str(), ini.c_str());
            WritePrivateProfileStringW(L"Studio", L"Height", std::to_wstring(int(h * 10000)).c_str(), ini.c_str());
        }
    }
    ui::configure(bin);
    if (!std::filesystem::exists(bin / L"FAPS" / L"Packs" / L"Kept") || !std::filesystem::exists(bin / L"FAPS" / L"Poses") ||
        std::filesystem::exists(bin / L"FAPS Studio")) {
        std::printf("FAILED: the 0.1 library did not move\n");
        return 1;
    }
    for (const auto* name : {"Evening waltz", "Handstand practice", "Campfire song", "Two step"}) {
        auto made = library::newPack(name);
        auto& p = made.pack;
        p.author = "TAS-69";
        if (std::string(name) == "Evening waltz") {
            p.roles = {{"Lead"}, {"Partner", 0, -.9f, 180}};
            for (int r = 0; r < 2; ++r)
                for (int i = 0; i < 3; ++i) {
                    Clip c;
                    c.role = r;
                    c.motion = "m.motion";
                    c.name = i == 0 ? "Invitation" : i == 1 ? "Turning" : "Bow";
                    c.start = i * 8.f;
                    c.length = 8;
                    c.shared = true;
                    p.clips.push_back(c);
                }
            p.sounds = {{"waltz.mp3", "Waltz in A", 0, 24, 0, 1, false, false, true}, {"step.wav", "Step", 8.5f, 1.5f, 0, .6f}};
            p.events = {{0, 6, -1, "part.hide", "Cloak", "", "Cloak off", true}, {1, 0, 1, "hexappeal.outfit", "a/b", "0", "Evening dress", true}};
            Lock hands;
            hands.start = 8.f;
            hands.length = 8.f;
            Lock waist;
            waist.part = "l_hand";
            waist.otherPart = "hips";
            waist.mover = Lock::Mover::first;
            waist.start = 1.f;
            waist.length = 5.5f;
            p.locks = {hands, waist};
            Expression smile;
            smile.role = 1;
            smile.face = "happy";
            smile.start = 2.f;
            smile.length = 9.f;
            smile.strength = .8f;
            smile.fadeIn = 1.5f;
            smile.fadeOut = 2.f;
            Expression mouth = smile;
            mouth.face = "mouth open";
            mouth.start = 6.f;
            mouth.length = 3.f;
            mouth.strength = .5f;
            mouth.fadeIn = .3f;
            mouth.easeIn = Expression::Ease::sharp;
            mouth.fadeOut = 1.f;
            Expression closed = smile;
            closed.role = 0;
            closed.face = "eyes closed";
            closed.start = 17.f;
            closed.length = 5.f;
            p.expressions = {smile, mouth, closed};
            p.sections = {{"Invitation", 0, 8}, {"Dance", 8, 16, Section::Mode::loop, "Play {next}", true}, {"Bow", 16, 24, Section::Mode::hold, "Leave", false}};
            p.sections[1].curve = Section::presets()[3].keys;
        } else {
            Clip c;
            c.motion = "m.motion";
            c.name = name;
            c.length = 12;
            p.clips = {c};
        }
        std::string error;
        p.tidy();
        savePack(made.folder, p, error);
    }
    // Names in other scripts: a pose whose Japanese name a zip garbled (it reads back as 右手グー), and packs named in
    // Korean and Chinese. Each shows in its own script.
    {
        const auto sjis = [](const wchar_t* text) {
            const int size = WideCharToMultiByte(932, 0, text, -1, nullptr, 0, nullptr, nullptr);
            std::string bytes(size > 1 ? size - 1 : 0, '\0');
            if (size > 1) WideCharToMultiByte(932, 0, text, -1, bytes.data(), size, nullptr, nullptr);
            return bytes;
        };
        const std::string vpd = "Vocaloid Pose Data file\r\n\r\nmodel.osm;\r\n1;\r\n\r\nBone0{" + sjis(L"右人指１") +
            "\r\n  0.000000,0.000000,0.000000;\r\n  0.000000,0.000000,0.382683,0.923880;\r\n}\r\n";
        const auto garbled = out / L"\u00ebE\u00c4\u03a6\u00e2O\u00fc[.vpd";
        std::ofstream(garbled, std::ios::binary).write(vpd.data(), std::streamsize(vpd.size()));
        const auto made = library::importFiles({garbled}, true);
        if (made.pack.name != u8"右手グー") {
            std::printf("FAILED: the garbled pose came in as \"%s\" (%s)\n", made.pack.name.c_str(), made.error.c_str());
            return 1;
        }
        for (const auto* name : {u8"춤 연습", u8"极乐净土"}) library::newPack(name);
    }
    // FAPS_PREVIEW_IMPORT="file;file...": animation files or Skyrim scene files (SexLab, P+, OStim) to import first, as
    // Import animation would, each on its own; what each made, and its note, is printed.
    if (const char* list = std::getenv("FAPS_PREVIEW_IMPORT")) {
        std::string all = list;
        for (std::size_t at = 0; at < all.size();) {
            auto end = all.find(';', at);
            if (end == all.npos) end = all.size();
            const auto one = std::filesystem::u8path(all.substr(at, end - at));
            at = end + 1;
            if (one.empty()) continue;
            const auto made = library::importFiles({one}, false);
            std::printf("import %s: %s%s\n%s\n", one.filename().u8string().c_str(), made.error.empty() ? "made " : "FAILED: ",
                        made.error.empty() ? made.pack.name.c_str() : made.error.c_str(), made.note.c_str());
        }
    }
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    // FAPS_PREVIEW_SIZE="w,h": the display, scaled as the game scales the interface for it.
    int width = 1920, height = 1080;
    if (const char* size = std::getenv("FAPS_PREVIEW_SIZE")) std::sscanf(size, "%d,%d", &width, &height);
    io.DisplaySize = {float(width), float(height)};
    io.DeltaTime = 1.f / 60.f;
    ml::gui::InitStyle(1.f);
    ml::gui::SetDisplayHeight(float(height));
    if (ml::gui::FontsNeedRebuild()) ml::gui::RebuildFonts();
    unsigned char* font = nullptr;
    int fw = 0, fh = 0;
    io.Fonts->GetTexDataAsRGBA32(&font, &fw, &fh);
    auto& s = ui::studio();
    const auto frames = [&](int count) {
        for (int i = 0; i < count; ++i) {
            // As the game's frame does: fonts rebuilt when names bring new characters.
            if (ml::gui::FontsNeedRebuild()) {
                ml::gui::RebuildFonts();
                io.Fonts->GetTexDataAsRGBA32(&font, &fw, &fh);
            }
            ImGui::NewFrame();
            ml::gui::PollToggle();
            ml::gui::Render();
            ImGui::Render();
        }
    };
    const auto shot = [&](const wchar_t* name) {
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
    frames(4);
    shot(L"1-open.bmp");
    // The Play window with folders of the player's own: one inside another, a pack in each, the rest in none.
    {
        auto& lib = ui::packFolders();
        lib = {};
        std::string top, inside;
        folders::add(lib, "", "Favourites", top);
        folders::add(lib, top, "Slow ones", inside);
        for (const auto& item : s.items) {
            if (item.pack.name == "Evening waltz") folders::move(lib, ui::packKey(item), inside);
            if (item.pack.name == "Two step") folders::move(lib, ui::packKey(item), top);
        }
        s.playOpen = true;
        frames(4);
        shot(L"0-play-folders.bmp");
        s.playOpen = false;
        frames(2);
    }
    s.settingsOpen = true;
    for (const auto& item : s.items) if (item.pack.name == "Evening waltz") s.choose(item.folder);
    Sleep(1100);
    frames(4);
    now.open = now.playing = now.waiting = true;
    now.time = 10.6;
    now.duration = 24;
    now.section = 1;
    now.button = "Play Bow";
    now.packName = "Evening waltz";
    now.sectionName = "Dance";
    now.nextSectionName = "Bow";
    now.shown = {true, true};
    frames(4);
    shot(L"2-playing.bmp");
    s.settingsOpen = false;
    s.studioOpen = true;
    frames(6);
    shot(L"3-studio.bmp");
    // No two items one ID: with the scene open and paused (the main window shows the scene's Play beside its own Play row),
    // the pointer goes over every window and Dear ImGui is asked after each place whether two items there share an ID.
    {
        now.playing = false;
        s.playOpen = s.settingsOpen = s.studioOpen = true;
        frames(6);
        struct Box { std::string name; ImRect rect; };
        std::vector<Box> boxes;
        for (auto* window : GImGui->Windows)
            if (window->Active && !window->Hidden && !(window->Flags & (ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_Popup | ImGuiWindowFlags_ChildWindow)))
                boxes.push_back({window->Name, window->Rect()});
        int places = 0, conflicts = 0;
        std::vector<std::string> seen;
        for (const auto& box : boxes)
            for (float y = box.rect.Min.y + 3.f; y < box.rect.Max.y; y += 7.f)
                for (float x = box.rect.Min.x + 3.f; x < box.rect.Max.x; x += 14.f) {
                    io.AddMousePosEvent(x, y);
                    frames(2);
                    ++places;
                    if (GImGui->DebugDrawIdConflicts != 0) {
                        ++conflicts;
                        char where[160];
                        std::snprintf(where, sizeof where, "%s at %.0f,%.0f (id %08x)", box.name.c_str(), x, y, GImGui->DebugDrawIdConflicts);
                        if (seen.size() < 12) seen.push_back(where);
                    }
                }
        io.AddMousePosEvent(-1.f, -1.f);
        frames(2);
        std::printf("ID check: %d places over %zu windows, %d with two items sharing an ID\n", places, boxes.size(), conflicts);
        for (const auto& where : seen) std::printf("  %s\n", where.c_str());
        if (conflicts) {
            std::printf("FAILED: items share an ID\n");
            return 1;
        }
        now.playing = true;
        s.playOpen = s.settingsOpen = false;
        frames(4);
    }
    // While it plays and the mouse rests, the windows fade - all but the play and pause button (FAPS_PREVIEW_FADE=1).
    if (const char* fade = std::getenv("FAPS_PREVIEW_FADE"); fade && *fade == '1') {
        frames(90);
        shot(L"3b-studio-faded.bmp");
    }
    // Clicks of one's own: FAPS_PREVIEW_CLICK="x,y" picks something in the Studio and shows its controls.
    if (const char* at = std::getenv("FAPS_PREVIEW_CLICK")) {
        int x = 0, y = 0;
        if (std::sscanf(at, "%d,%d", &x, &y) == 2) {
            io.AddMousePosEvent(float(x), float(y));
            frames(2);
            io.AddMouseButtonEvent(0, true);
            frames(2);
            io.AddMouseButtonEvent(0, false);
            frames(4);
            shot(L"3c-studio-picked.bmp");
        }
    }
    // Click a clip to see its properties.
    io.AddMousePosEvent(700, 790);
    frames(2);
    io.AddMouseButtonEvent(0, true);
    frames(2);
    io.AddMouseButtonEvent(0, false);
    frames(4);
    shot(L"4-clip.bmp");
    // And a lock.
    io.AddMousePosEvent(420, 891);
    frames(2);
    io.AddMouseButtonEvent(0, true);
    frames(2);
    io.AddMouseButtonEvent(0, false);
    frames(4);
    shot(L"6-lock.bmp");
    // The partner's outfit.
    s.studioOpen = false;
    frames(4);
    io.AddMousePosEvent(836, 444);
    frames(2);
    io.AddMouseButtonEvent(0, true);
    frames(2);
    io.AddMouseButtonEvent(0, false);
    frames(4);
    shot(L"7-outfit.bmp");
    ImGui::CloseCurrentPopup();
    io.AddKeyEvent(ImGuiKey_Escape, true);
    frames(2);
    io.AddKeyEvent(ImGuiKey_Escape, false);
    frames(2);
    ui::showPanel(false);
    frames(4);
    shot(L"5-prompt.bmp");
    // An expression's controls: a click on one.
    if (const auto* at = std::getenv("FAPS_PREVIEW_FACE_CLICK")) {
        int x = 0, y = 0;
        if (std::sscanf(at, "%d,%d", &x, &y) == 2) {
            s.studioOpen = true;
            frames(4);
            io.AddMousePosEvent(float(x), float(y));
            frames(2);
            io.AddMouseButtonEvent(0, true);
            frames(2);
            io.AddMouseButtonEvent(0, false);
            frames(4);
            shot(L"9-face.bmp");
        }
    }
    // A stage's own controls: a click on empty timeline inside it.
    if (const auto* at = std::getenv("FAPS_PREVIEW_STAGE_CLICK")) {
        int x = 0, y = 0;
        if (std::sscanf(at, "%d,%d", &x, &y) == 2) {
            s.studioOpen = true;
            frames(4);
            io.AddMousePosEvent(float(x), float(y));
            frames(2);
            io.AddMouseButtonEvent(0, true);
            frames(2);
            io.AddMouseButtonEvent(0, false);
            frames(4);
            shot(L"8-stage.bmp");
        }
    }
    // A pack of one's own in the Studio, as it opens and scrolled down its lanes: FAPS_PREVIEW_PACK=<pack folder>.
    if (const char* packFolder = std::getenv("FAPS_PREVIEW_PACK")) {
        const auto from = std::filesystem::u8path(packFolder);
        const auto to = bin / L"FAPS" / L"Packs" / from.filename();
        std::filesystem::copy(from, to, std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, ignored);
        now = {};
        s.refresh();
        s.choose(to);
        s.studioOpen = true;
        frames(6);
        shot(L"10-pack.bmp");
        float wheelX = 100, wheelY = 880;
        if (const char* at = std::getenv("FAPS_PREVIEW_SCROLL_AT")) std::sscanf(at, "%f,%f", &wheelX, &wheelY);
        io.AddMousePosEvent(wheelX, wheelY);
        frames(2);
        for (int i = 0; i < 6; ++i) {
            io.AddMouseWheelEvent(0, -3);
            frames(2);
        }
        frames(4);
        shot(L"10b-pack-scrolled.bmp");
        // And a click there (FAPS_PREVIEW_PACK_CLICK="x,y"), for what was clicked's controls.
        if (const char* click = std::getenv("FAPS_PREVIEW_PACK_CLICK")) {
            float x = 0, y = 0;
            if (std::sscanf(click, "%f,%f", &x, &y) == 2) {
                io.AddMousePosEvent(x, y);
                frames(2);
                io.AddMouseButtonEvent(0, true);
                frames(2);
                io.AddMouseButtonEvent(0, false);
                frames(4);
                shot(L"10c-pack-picked.bmp");
            }
        }
    }
    std::printf("Wrote the pictures.\n");
    return 0;
}
