// Draws the interface without the game into BMP files, to look at and to catch drawing mistakes.
// ui_preview.exe <output folder>
// FAPS_PREVIEW_LANG=de|fr|zh-Hans|pseudo (or en, to compare with) looks over that language instead of all the rest: see
// inLanguage.
#include "../core/edits.h"
#include "../core/lang.h"
#include "../core/tags.h"
#include "../game/actions.h"
#include "../game/addresses.h"
#include "../game/library.h"
#include "../game/pose.h"
#include "../game/sound.h"
#include "../game/stage.h"
#include "../game/world.h"
#include "../game/wardrobe.h"
#include "../game/camera.h"
#include "../game/config.h"
#include "../game/director.h"
#include "../game/language.h"
#include "../overlay/core/state.h"
#include "../overlay/gui/menu.h"
#include "../overlay/hooks/input.h"
#include "../ui/menu.h"
#include "../ui/studio.h"
#include "vmd_writer.h"
#include "imgui_internal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <imgui.h>

using namespace faps;

namespace {
stage::Status now;
stage::PlayFlags openedWith;  // how the windows opened the last scene
int stagePicked = -1, stepped = 0, everyones = -1;  // what the Play window's rows asked of the stage
float paceTold = 1.f, secondsTold = 0.f;
int lapsTold = 0;
std::vector<std::string> stagesNow{"Greeting", "Dance", "Bow"};
// Whose gear alone the Outfit window asked the scene for, and what it asked for outside it. In the scene, or not.
std::vector<std::string> outfitAsked;
bool inScene = true;
// Keys held down, for the checks that press them; and the game's window in front, without which none counts. No window
// of this one's is ever in front, so Windows' own answer is put aside for it.
std::vector<int> heldKeys;
bool inFront = false;
bool hudHidden = false;  // the game's HUD was last asked away
camera::Controls flown;  // the free camera's last frame
HWND WINAPI frontWindow() { return inFront ? reinterpret_cast<HWND>(1) : nullptr; }
DWORD WINAPI windowProcess(HWND window, DWORD* process) {
    if (process) *process = window == reinterpret_cast<HWND>(1) ? GetCurrentProcessId() : 0;
    return 1;
}
}
extern "C" {
decltype(&frontWindow) __imp_GetForegroundWindow = &frontWindow;
decltype(&windowProcess) __imp_GetWindowThreadProcessId = &windowProcess;
}
namespace ml::Log { void Write(const char*, const char*, ...) {} }
namespace ml::input {
void MenuOpened() {}
void MenuClosed() {}
void InputModeChanged() {}
SHORT AsyncKeyRaw(int key) { return std::find(heldKeys.begin(), heldKeys.end(), key) != heldKeys.end() ? static_cast<SHORT>(0x8000) : SHORT{0}; }
float mouseMoved = 0.f;  // for the free camera, across
void TakeMouseDelta(float& x, float& y) { x = mouseMoved; y = mouseMoved = 0.f; }
bool rightDown = false;
bool RightButtonDown() { return rightDown; }
unsigned NumpadEnters() { return 0; }
void FeedInput(ImGuiIO&) {}
}
namespace faps {
const Addresses* addresses() { static Addresses a; return &a; }
std::string addressStatus() { return {}; }
std::uintptr_t playerActor() { return 1; }
const char* playableName(std::uint32_t key) { return key == 1 ? "Kliff" : key == 4 ? "Damiane" : key == 6 ? "Oongka" : nullptr; }
std::vector<Character> nearList = {{1, 1, "Player", "Kliff", 0, true}, {2, 2, "Modesty Witch Store", "NHW_Unique_Modesty_Witch_Store", 2.4f, false}, {3, 3, "Inn keeper", "NHM_Inn", 5.f, false}};
std::vector<Character> nearbyCharacters(float) { return nearList; }
std::vector<Character> childrenNear(float) { return {}; }
bool ensurePoseRoutes(std::string& s) { s.clear(); return true; }
void askBody(std::uintptr_t) {}
std::vector<std::uintptr_t> undrawn;  // whom the game has left behind
int drawnLately(std::uintptr_t actor) { return std::find(undrawn.begin(), undrawn.end(), actor) == undrawn.end() ? 1 : -1; }
std::string whyNotNearby(std::uintptr_t, float) { return {}; }
bool actorAlive(std::uintptr_t actor) { return actor >= 1 && actor <= (std::max)(std::size_t(3), nearList.size()); }
bool characterId(std::uintptr_t actor, std::string& id) {
    id.clear();
    for (const auto& c : nearbyCharacters(60.f)) if (c.actor == actor) id = c.id;
    return !id.empty();
}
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
// The game's HUD (game/hud.h): nothing to hide here but what was asked.
namespace hud {
void hide(bool on) { hudHidden = on; }
std::string status() { return "ready"; }
}
namespace camera {
void prepare() {}
bool start() { return true; }
void stop() {}
bool flying = false;
bool active() { return flying; }
std::string status() { return {}; }
std::string unavailableWhy() { return {}; }
void fly(const Controls&, float) {}
void aim(const std::array<float, 3>&, const std::array<float, 3>&, const std::array<float, 3>&, float) {}
// The lens: the game's own cannot be read here, so its slider in Settings can be set.
void letLens(bool) {}
bool lensSettable() { return false; }
void setLens(float) {}
float gameLens() { return 0.f; }
float filmedLens() { return 0.f; }
std::string lensWhyNot() { return {}; }
// Keeping close characters drawn (Settings' switch and its line): off here, as it is as made.
void keepCloseCharacters(bool) {}
std::string keepCloseStatus(bool) { return "off"; }
bool keepingClose() { return false; }
}
namespace wardrobe {
const char* groupName(Group g) { return g == Group::outfit ? "Outfit" : g == Group::underwear ? "Underwear" : g == Group::gear ? "Weapons and gear" : g == Group::body ? "Body" : "Other"; }
std::vector<Part> parts(std::uintptr_t) {
    return {{"Cloak", 1, true, Group::outfit}, {"Helm", 2, false, Group::outfit}, {"Upperbody", 3, true, Group::outfit}, {"Lowerbody", 4, true, Group::outfit},
            {"Underwear", 5, true, Group::underwear}, {"MainWeapon_Sword_R", 6, true, Group::gear}, {"Lantern", 7, false, Group::gear}, {"Hair", 8, true, Group::body}};
}
}
namespace stage {
bool runNow(const std::string& action, std::uintptr_t actor, const std::string& value, const std::string&) {
    outfitAsked.push_back(action + "=" + value + " for " + std::to_string(actor));
    return true;
}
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
void open(std::shared_ptr<const Pack>, std::shared_ptr<const std::filesystem::path>, std::vector<Cast>, PlayFlags flags) {
    now.open = true;
    openedWith = flags;
}
int edits = 0;  // how often it was told the pack changed
void edit(std::shared_ptr<const Pack>) { ++edits; }
void setCast(std::size_t, const Cast&) {}
std::map<std::uintptr_t, int> castableAs;  // what the game has measured of somebody: 1 grown, 0 a child, -1 nothing yet
void getToKnow(std::uintptr_t) {}
int castable(std::uintptr_t actor) { const auto found = castableAs.find(actor); return found == castableAs.end() ? 1 : found->second; }
int plays = 0, pauses = 0;
void play() { ++plays; }
void pause() { ++pauses; }
int seeks = 0;
void seek(double t) { now.time = t; ++seeks; }
int scrubs = 0;  // of those, the ones that are to be heard
void scrub(double t) { seek(t); ++scrubs; }
bool trigger(const std::string&) { return false; }
void close() {}
Status status() { return now; }
void setPartnerContacts(bool) {}
// What the windows last told the stage of the player's own Loop and of exact alignment.
bool loopTold = false, exactTold = false;
void setLooping(bool on) { loopTold = on; }
void setExactAlignment(bool on) { exactTold = on; }
void setPace(float pace) { paceTold = pace; }
void setMovesOn(int laps, float seconds) {
    lapsTold = laps;
    secondsTold = seconds;
}
void step(int frames) { stepped += frames; }
std::vector<std::string> sections() { return stagesNow; }
bool goTo(std::size_t section) {
    stagePicked = static_cast<int>(section);
    now.section = stagePicked;
    return true;
}
bool hideGear(bool hidden) {
    everyones = hidden;
    now.gearHidden = hidden ? now.cast : 0;
    return true;
}
bool hideGear(std::uintptr_t actor, bool hidden) {
    if (inScene) outfitAsked.push_back(std::string("the scene's gear=") + (hidden ? "1" : "0") + " for " + std::to_string(actor));
    return inScene;
}
bool gearHidden(std::uintptr_t) { return now.gearHidden > 0; }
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
// MMD cameras corrected: what the windows last told the stage, and what Auto is said to have found for the cast.
CameraCorrection correctionTold;
CameraAuto autoFound{true, .041f};
void correctCamera(const CameraCorrection& correction) { correctionTold = correction; }
bool cameraAuto(CameraAuto& found) {
    found = {};
    if (!correctionTold.on || !correctionTold.automatic) return false;
    found = autoFound;
    return true;
}
// First person: the roles whose eyes the Play window and Settings offer, while a scene is open.
std::vector<RoleInfo> roles() { return {{"Lead", true, true}, {"Partner", true, false}}; }
void keepCloseCharacters(bool) {}
void filmThroughOwnLens(bool) {}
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
void forget(const std::vector<std::filesystem::path>&, double) {}
void forget(const std::filesystem::path&) {}
bool isSoundFile(const std::filesystem::path& path) { return _wcsicmp(path.extension().c_str(), L".wav") == 0; }
bool isPickableSound(const std::filesystem::path& path) {
    return isSoundFile(path) || _wcsicmp(path.extension().c_str(), L".xwm") == 0 || _wcsicmp(path.extension().c_str(), L".fuz") == 0;
}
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
float turned = 0.f;  // how much the mouse has turned the camera
bool took = false;   // the player's camera, as the last frame was told it
Info told;           // who has the view
void update(float, const camera::Controls& c, bool touched, const Options&) { flown = c, took = touched, turned += std::fabs(c.turnRight); }
void reset() {}
bool cut(const std::string&, float) { return false; }
void rig(const Rig&) {}
void release(float) {}
void recentre() {}
Info info() { return told; }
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

// A window's rows are in a scrolling part of their own under its heading: that part, or the window where it has none.
static ImGuiWindow* rowsIn(ImGuiWindow* window) {
    for (auto* part : GImGui->Windows)
        if (window && part->ParentWindow == window && part->Active && std::strstr(part->Name, "/rows_")) return part;
    return window;
}
static ImGuiWindow* rowsIn(const char* name) { return rowsIn(ImGui::FindWindowByName(name)); }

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
    // F.A.P.S's own keys to begin with: none left in Settings.ini by an earlier run. The welcome is still to be read, as
    // F.A.P.S's first start leaves it.
    if (std::filesystem::exists(config::own(), ignored)) WritePrivateProfileStringW(L"Keys", nullptr, nullptr, config::own().c_str());
    for (const auto* key : {L"InterfaceSize", L"AutoNext", L"AutoNextLaps", L"AutoNextSeconds", L"HideGameHud", L"ShowCameraHint", L"HudHidesGame", L"HudHidesNext", L"HudHidesNotes", L"HudOneSwitch", L"FreeCameraSpeed", L"FreeCameraSensitivity", L"Language"})
        if (std::filesystem::exists(config::own(), ignored)) WritePrivateProfileStringW(L"Settings", key, nullptr, config::own().c_str());
    config::write(L"Settings", L"Welcome", L"1");
    const char* const tongue = std::getenv("FAPS_PREVIEW_LANG");
    if (tongue && *tongue) config::write(L"Settings", L"Language", lang::wide(tongue));
    // And MMD cameras as made: no correction left in Settings.ini, and nothing of this pack library's in Library.json.
    if (std::filesystem::exists(config::own(), ignored))
        for (const auto* key : {L"MmdCameraCorrect", L"MmdCameraAuto", L"MmdCameraOffset", L"ExactAlignment", L"LoopPacks"}) WritePrivateProfileStringW(L"Settings", key, nullptr, config::own().c_str());
    const auto libraryFile = config::folder() / L"FAPS" / L"Library.json";
    for (const auto* name : {L"Library.json", L"Library.json.tmp", L"Library.damaged.json"}) std::filesystem::remove(config::folder() / L"FAPS" / name, ignored);
    // What Library.json does hold from the start is someone else's: another pack's own correction and the player's tags
    // for it, as a later version keeps them. And another program has the file open, with no sharing, from before
    // F.A.P.S first asks for it until the checks of MMD cameras corrected, far below, let go of it - as a virus
    // scanner, a backup or an editor might. A file that cannot be had is not a file that is not there: nothing may be
    // written over it, and every value in it must still be there at the end.
    const std::string theirLibrary = "{\"format\":1,\n\"packs\":{\n\"someone-elses-dance\":{\"mmdCamera.correct\":true,\"mmdCamera.auto\":false,\"mmdCamera.offset\":25,"
                                     "\"tags\":[\"slow\",\"duet\"],\"favourite\":true}\n}}\n";
    std::filesystem::create_directories(config::folder() / L"FAPS", ignored);
    std::ofstream(libraryFile, std::ios::binary | std::ios::trunc) << theirLibrary;
    HANDLE heldLibrary = CreateFileW(libraryFile.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (heldLibrary == INVALID_HANDLE_VALUE) {
        std::printf("FAILED: Library.json could not be held for the test\n");
        return 1;
    }
    // And so has it the player's own folders, until the checks of them just before the picture of the folders.
    const auto foldersFile = config::folder() / L"FAPS" / L"Folders.json";
    for (const auto* name : {L"Folders.json", L"Folders.json.tmp", L"Folders.damaged.json"}) std::filesystem::remove(config::folder() / L"FAPS" / name, ignored);
    const std::string theirFolders = "{\"format\":1,\"folders\":[\"Dances\",\"Dances/Slow\"],\"packs\":{\"someone-elses-dance\":\"Dances/Slow\"}}\n";
    std::ofstream(foldersFile, std::ios::binary | std::ios::trunc) << theirFolders;
    HANDLE heldFolders = CreateFileW(foldersFile.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (heldFolders == INVALID_HANDLE_VALUE) {
        std::printf("FAILED: Folders.json could not be held for the test\n");
        return 1;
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
            // One of them films itself: an MMD camera on its Camera lane, for the Play window's rows about it.
            if (std::string(name) == "Campfire song") {
                vmdtest::Vmd camera;
                camera.shots = {{0, -45, {0, 10, 0}, {0, 0, 0}, 30}, {90, -30, {0, 12, 0}, {0, .5f, 0}, 30}};
                std::filesystem::create_directories(made.folder / L"cameras", ignored);
                vmdtest::write(made.folder / L"cameras" / L"song.vmd", camera.bytes());
                p.cameras.push_back({"song.vmd", "Camera", 0, 0.f, 12.f, 0.f, 1.f});
            }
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
    bool unfolded = false;  // every tree node open, as Dear ImGui has them while it writes a log
    const auto frames = [&](int count) {
        for (int i = 0; i < count; ++i) {
            // As the game's frame does: fonts rebuilt when names bring new characters.
            if (ml::gui::FontsNeedRebuild()) {
                ml::gui::RebuildFonts();
                io.Fonts->GetTexDataAsRGBA32(&font, &fw, &fh);
            }
            ImGui::NewFrame();
            ml::gui::PollToggle();
            if (unfolded) ImGui::LogToBuffer(9);
            ml::gui::Render();
            if (unfolded) ImGui::LogFinish();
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
    // One more frame, and every word the windows drew in it.
    const auto words = [&] {
        frames(1);
        ImGui::NewFrame();
        ml::gui::PollToggle();
        ImGui::LogToBuffer(unfolded ? 9 : 0);
        ml::gui::Render();
        std::string text = GImGui->LogBuffer.c_str();
        ImGui::LogFinish();
        ImGui::Render();
        return text;
    };
    const auto says = [&](const char* line) { return words().find(line) != std::string::npos; };
    // Clicks an item of a window, found by the pointer going over it.
    const auto pressIn = [&](const char* name, const char* label, int button = 0, int row = -1) {
        auto* window = ImGui::FindWindowByName(name);
        if (!window) return false;
        // In another language the ID is made of the English behind the words (lang::label).
        const ImGuiID part = rowsIn(window)->ID, within = row < 0 ? part : ImHashData(&row, sizeof row, part);
        const ImGuiID id = ImHashStr(label, 0, within), other = lang::english() ? id : ImHashStr((std::string("###") + label).c_str(), 0, within);
        const float finer = (std::max)(1.f, s.scale);
        for (float y = window->Pos.y + 3.f; y < window->Pos.y + window->Size.y; y += 5.f * finer)
            for (float x = window->Pos.x + 8.f; x < window->Pos.x + window->Size.x; x += 12.f * finer) {
                io.AddMousePosEvent(x, y);
                frames(2);
                if (GImGui->HoveredId != id && GImGui->HoveredId != other) continue;
                io.AddMouseButtonEvent(button, true);
                frames(2);
                io.AddMouseButtonEvent(button, false);
                frames(2);
                io.AddMousePosEvent(-1.f, -1.f);
                frames(4);
                return true;
            }
        return false;
    };
    // The pointer over every place of a part of the screen, and Dear ImGui asked after each whether two items there share
    // an ID.
    int places = 0, conflicts = 0;
    std::vector<std::string> seen;
    const auto sweep = [&](const std::string& name, const ImRect& rect, float across = 14.f, float down = 7.f) {
        across *= (std::max)(1.f, s.scale);
        down *= (std::max)(1.f, s.scale);
        for (float y = rect.Min.y + 3.f; y < rect.Max.y; y += down)
            for (float x = rect.Min.x + 3.f; x < rect.Max.x; x += across) {
                io.AddMousePosEvent(x, y);
                frames(2);
                ++places;
                if (GImGui->DebugDrawIdConflicts != 0) {
                    ++conflicts;
                    char where[160];
                    std::snprintf(where, sizeof where, "%s at %.0f,%.0f (id %08x)", name.c_str(), x, y, GImGui->DebugDrawIdConflicts);
                    if (seen.size() < 12) seen.push_back(where);
                }
            }
    };
    struct Box { std::string name; ImRect rect; };
    const auto windowsShown = [&] {
        std::vector<Box> boxes;
        for (auto* window : GImGui->Windows)
            if (window->Active && !window->Hidden && !(window->Flags & (ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_Popup | ImGuiWindowFlags_ChildWindow)))
                boxes.push_back({window->Name, window->Rect()});
        return boxes;
    };
    // The windows in another language: that it comes to be used as the settings file has it and as it is chosen by mouse;
    // that no two items share an ID; that the fonts have every letter of it, and of the names in the list of languages;
    // and that nothing sticks out of a window that keeps one width. Beside the pictures, words.txt has every line that was
    // drawn, and in "pseudo" not-translated.txt those with something in them that did not come through the tables: a string
    // that is not marked yet, a name, a file's path.
    const auto inLanguage = [&](const std::string& code) {
        int failures = 0;
        const auto fail = [&](const std::string& what) {
            std::printf("FAILED: %s\n", what.c_str());
            ++failures;
        };
        CloseHandle(heldLibrary);
        CloseHandle(heldFolders);
        if (lang::inUse() != code) fail("[Settings] Language=" + code + " puts \"" + lang::inUse() + "\" to use");
        std::set<std::string> said;
        std::map<std::string, float> outside;
        // A picture, and what there is to say of it. The widths are given a few frames to settle.
        const auto look = [&](const wchar_t* name) {
            frames(8);
            const auto text = words();
            for (std::size_t at = 0; at < text.size();) {
                auto end = text.find_first_of("\r\n", at);
                if (end == text.npos) end = text.size();
                auto from = text.find_first_not_of(' ', at);
                if (from != text.npos && from < end && lang::inUse() == code) said.insert(text.substr(from, end - from));
                at = end + 1;
            }
            for (const auto* window : GImGui->Windows) {
                if (!window->Active || window->Hidden || (window->Flags & (ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_HorizontalScrollbar))) continue;
                const float out = window->DC.CursorMaxPos.x - window->WorkRect.Max.x;
                if (out > 1.f) outside[window->Name] = (std::max)(outside[window->Name], out / s.scale);
            }
            shot(name);
        };
        const auto letters = [&](const std::string& text, const char* whose) {
            std::map<std::string, int> missing;
            const char* const end = text.c_str() + text.size();
            for (const char* at = text.c_str(); at < end;) {
                unsigned c = 0;
                at += ImTextCharFromUtf8(&c, at, end);
                if (c <= ' ' || c == 0xFEFF) continue;
                for (auto* one : io.Fonts->Fonts)
                    if (!one->FindGlyphNoFallback(static_cast<ImWchar>(c))) {
                        char point[16];
                        std::snprintf(point, sizeof point, "U+%04X", c);
                        ++missing[point];
                        break;
                    }
            }
            std::string list;
            int listed = 0;
            for (const auto& [point, count] : missing)
                if (++listed <= 20) list += " " + point;
            if (!missing.empty()) fail("a font lacks " + std::to_string(missing.size()) + " letters of " + whose + ":" + list);
        };
        const auto rowsOf = [&]() -> ImGuiWindow* {
            const auto* settings = ImGui::FindWindowByName("###faps-settings");
            for (auto* window : GImGui->Windows)
                if (settings && window->Active && window->ParentWindow == settings && std::strstr(window->Name, "/rows_")) return window;
            return nullptr;
        };
        // Where an item is, by the pointer going over a window; and a click.
        const auto placeOf = [&](const ImGuiWindow* window, const char* label, ImVec2& at) {
            const ImGuiID id = ImHashStr(label, 0, window->ID);
            const float finer = (std::max)(1.f, s.scale);
            for (float y = window->Rect().Min.y + 3.f; y < window->Rect().Max.y; y += 5.f * finer)
                for (float x = window->Rect().Min.x + 8.f; x < window->Rect().Max.x; x += 24.f * finer) {
                    io.AddMousePosEvent(x, y);
                    frames(2);
                    if (GImGui->HoveredId != id) continue;
                    at = {x, y};
                    return true;
                }
            return false;
        };
        const auto click = [&](ImVec2 at) {
            io.AddMousePosEvent(at.x, at.y);
            frames(2);
            io.AddMouseButtonEvent(0, true);
            frames(2);
            io.AddMouseButtonEvent(0, false);
            frames(4);
        };
        ui::showPanel(true);
        look(L"1-open.bmp");
        if (!pressIn("###faps", "Got it")) fail("\"Got it\" is not found by its English label");
        now.open = now.waiting = true;
        now.time = 10.6;
        now.duration = 24;
        now.section = 1;
        now.button = "Play Bow";
        now.packName = "Evening waltz";
        now.sectionName = "Dance";
        now.nextSectionName = "Bow";
        now.shown = {true, true};
        for (const auto& item : s.items)
            if (item.pack.name == "Evening waltz") s.choose(item.folder);
        ui::setUiSetting("FirstPerson", 1.f);
        s.playOpen = s.settingsOpen = true;
        look(L"2-windows.bmp");
        auto* rows = rowsOf();
        if (!rows) {
            fail("Settings has no scrolling part for its rows");
            return failures;
        }
        // The list of languages, by mouse: each is there under its own name, and choosing one is kept.
        const auto choose = [&](const std::string& wanted) {
            ImVec2 at;
            if (!placeOf(rows, "###language", at)) return false;
            click(at);
            ImGuiWindow* list = nullptr;
            for (auto* window : GImGui->Windows)
                if (window->Active && !window->Hidden && (window->Flags & ImGuiWindowFlags_Popup)) list = window;
            if (!list) return false;
            io.AddMousePosEvent(-1.f, -1.f);
            look(L"3-languages.bmp");
            for (const auto& one : lang::languages()) letters(one.name, "the languages' names");
            if (!placeOf(list, ("###" + wanted).c_str(), at)) return false;
            click(at);
            io.AddMousePosEvent(-1.f, -1.f);
            frames(6);
            return true;
        };
        // What is folded away, and the tab chosen, stay as they are while the words change: from English to another too.
        const auto folded = [&](const char* header) {
            for (const auto* window : GImGui->Windows)
                if (window->Active && window->ParentWindow && std::strstr(window->Name, "/rows_") && window->ParentWindow == ImGui::FindWindowByName("###faps-settings"))
                    return window->StateStorage.GetInt(ImHashStr(header, 0, window->ID), 0) == 0;
            return true;
        };
        language::choose("en");
        frames(4);
        rows->StateStorage.SetInt(ImHashStr("###Holds and bodies", 0, rows->ID), 1);
        frames(4);
        const float tall = rows->ContentSize.y;
        language::choose("de");
        frames(8);
        if (folded("###Holds and bodies") || rows->ContentSize.y < tall * .9f) fail("a heading that was open in English closes in German");
        rows->StateStorage.SetInt(ImHashStr("###Holds and bodies", 0, rows->ID), 0);
        for (const std::string wanted : {"fr", "de"})
            if (!choose(wanted) || lang::inUse() != wanted || config::text(L"Settings", L"Language", L"") != lang::wide(wanted.c_str()))
                fail("\"" + wanted + "\" chosen by mouse in the list of languages: \"" + lang::inUse() + "\" is in use");
        std::wstring kept;
        if (!choose("auto") || language::setting() != "auto" || lang::inUse() != "en" || config::textIn(config::own(), L"Settings", L"Language", kept))
            fail("Automatic chosen by mouse in the list of languages");
        language::choose(code);
        frames(8);
        if (lang::inUse() != code) fail(code + " is not in use again");
        // What opens over the windows.
        for (const auto& [window, label, name] : {std::array<const char*, 3>{"###faps-play", "Filters##browse", "filters"}, {"###faps-play", "Saved casts", "saved-casts"},
                                                  {"###faps-play", "Who may take part", "cast-rules"}}) {
            if (!pressIn(window, label) || !GImGui->OpenPopupStack.Size) fail(std::string("\"") + label + "\" is not found by its English label, or opens nothing");
            else look((L"3-" + lang::wide(name) + L".bmp").c_str());
            if (GImGui->OpenPopupStack.Size) ImGui::ClosePopupToLevel(0, false);
            frames(4);
        }
        for (const auto& box : windowsShown()) sweep(box.name, box.rect);
        // What opens at the bottom of the first window: a click shows it, another puts it away.
        for (const auto& [label, name] : {std::array<const char*, 2>{"What's new", "news"}, {"Controls", "controls"}, {"###languages", "languages"}}) {
            const auto tall = [] { return rowsIn("###faps")->ContentSize.y; };
            const float before = tall();
            const bool pressed = pressIn("###faps", label);
            frames(4);
            if (!pressed || tall() <= before) fail(std::string("\"") + label + "\" is not found by its English label, or shows nothing");
            look((L"3-" + lang::wide(name) + L".bmp").c_str());
            for (const auto& box : windowsShown()) if (std::strstr(box.name.c_str(), "###faps") == box.name.c_str() && box.name.size() == 7) sweep(box.name, box.rect);
            pressIn("###faps", label);
            frames(4);
        }
        // What the words cost: the three windows drawn, and the tags that go with what is typed, looked for every frame.
        {
            const auto time = [](int rounds, const auto& what) {
                LARGE_INTEGER from, to, second;
                QueryPerformanceFrequency(&second);
                QueryPerformanceCounter(&from);
                for (int i = 0; i < rounds; ++i) what();
                QueryPerformanceCounter(&to);
                return 1000. * static_cast<double>(to.QuadPart - from.QuadPart) / static_cast<double>(second.QuadPart) / rounds;
            };
            const double frame = time(200, [&] { frames(1); }), typed = time(50, [] { tags::suggest("an", {}, 8); });
            std::printf("a frame of the windows: %.2f ms; tags for what is typed: %.2f ms\n", frame, typed);
            if (typed > 5.) fail("looking for tags takes too long to be done every frame");
        }
        // Everything in Settings unfolded, one stretch after the other: its rows are wide, and there are thousands of them
        // to go over, so in longer steps.
        unfolded = true;
        for (const char* header : {"###First person", "###Holds and bodies", "###Advanced"}) rows->StateStorage.SetInt(ImHashStr(header, 0, rows->ID), 1);
        look(L"4-settings.bmp");
        sweep("Settings' rows", rows->InnerRect, 36.f, 10.f);
        int stretches = 0;
        for (float to = 0.f; to < rows->ScrollMax.y;) {
            to = (std::min)(to + rows->InnerRect.GetHeight() - 30.f, rows->ScrollMax.y);
            ImGui::SetScrollY(rows, to);
            io.AddMousePosEvent(-1.f, -1.f);
            look((L"4-settings-" + std::to_wstring(++stretches) + L".bmp").c_str());
            sweep("Settings' rows, scrolled", rows->InnerRect, 36.f, 10.f);
        }
        ImGui::SetScrollY(rows, 0.f);
        unfolded = false;
        std::printf("Settings with everything unfolded: %.0f tall, in %d stretches\n", rows->ContentSize.y, stretches + 1);
        // The Studio, then the partner's outfit and body in the Play window.
        s.playOpen = s.settingsOpen = false;
        s.studioOpen = true;
        io.AddMousePosEvent(-1.f, -1.f);
        look(L"5-studio.bmp");
        for (const auto& box : windowsShown()) sweep(box.name, box.rect);
        // What each kind of block has under the lanes: those there are, found by clicking about, and those the row of
        // buttons adds. Then what opens over the Studio.
        ImGui::SetWindowPos("###faps-studio", {io.DisplaySize.x * .02f, io.DisplaySize.y * .02f});
        ImGui::SetWindowSize("###faps-studio", {io.DisplaySize.x * .96f, io.DisplaySize.y * .96f});
        frames(4);
        std::set<int> pictured;
        const auto picture = [&](const char* how) {
            const auto& picked = ui::selectedInStudio();
            if (picked.empty() || !pictured.insert(static_cast<int>(picked.back().kind)).second) return false;
            io.AddMousePosEvent(-1.f, -1.f);
            static const wchar_t* const kinds[]{L"none", L"clip", L"sound", L"action", L"stage", L"character", L"hold", L"face", L"camera", L"shot", L"object", L"effect"};
            look((std::wstring(L"6-") + kinds[static_cast<int>(picked.back().kind)] + L".bmp").c_str());
            for (auto* window : GImGui->Windows)
                if (window->Active && !window->Hidden && std::strstr(window->Name, "/controls_")) sweep(std::string("the controls of a block, by ") + how, window->InnerRect, 36.f, 10.f);
            return true;
        };
        for (const char* label : {"+ Shot", "+ Object", "+ Action", "+ Expression", "+ Lock"})
            if (!pressIn("###faps-studio", label) || !picture("its button")) fail(std::string("\"") + label + "\" is not found by its English label, or adds nothing");
        const auto popupNow = [&]() -> ImGuiWindow* {
            ImGuiWindow* open = nullptr;
            for (auto* window : GImGui->Windows)
                if (window->Active && !window->Hidden && (window->Flags & ImGuiWindowFlags_Popup)) open = window;
            return open;
        };
        const auto put = [&] {
            if (GImGui->OpenPopupStack.Size) ImGui::ClosePopupToLevel(0, false);
            frames(4);
        };
        if (!pressIn("###faps-studio", "+ Effect")) fail("\"+ Effect\" is not found by its English label");
        look(L"7-effects.bmp");
        if (ImVec2 at; popupNow() && placeOf(popupNow(), lang::english() ? "Focus on someone" : "###Focus on someone", at)) {
            click(at);
            picture("the list of effects");
        }
        put();
        for (const auto& [label, name] : {std::pair<const char*, const wchar_t*>{"###beats", L"7-beats.bmp"}, {"+ Game clip", L"7-game-clips.bmp"}}) {
            if (!pressIn("###faps-studio", label)) fail(std::string("\"") + label + "\" is not found");
            look(name);
            put();
        }
        // The longest there is to read beside the pointer: the Studio's mouse and keys.
        if (ImVec2 at; placeOf(ImGui::FindWindowByName("###faps-studio"), "?", at)) {
            io.AddMousePosEvent(at.x, at.y);
            for (int i = 0; i < 60; ++i) frames(1);
            look(L"7-help.bmp");
            const ImGuiWindow* tip = nullptr;
            for (const auto* window : GImGui->Windows)
                if (window->Active && !window->Hidden && (window->Flags & ImGuiWindowFlags_Tooltip)) tip = window;
            if (!tip) fail("the ? has nothing to say");
            else if (tip->Pos.x < 0.f || tip->Pos.y < 0.f || tip->Pos.x + tip->Size.x > io.DisplaySize.x || tip->Pos.y + tip->Size.y > io.DisplaySize.y) fail("what the ? says reaches past the screen");
        } else fail("the Studio's ? is not found");
        for (auto* window : GImGui->Windows)
            if (window->Active && std::strstr(window->Name, "/lanes_"))
                for (float to = 0.f, last = -1.f; to > last; last = to, to = (std::min)(to + window->InnerRect.GetHeight() * .5f, window->ScrollMax.y))
                    for (float down = 8.f; down < window->InnerRect.GetHeight(); down += 11.f * s.scale)
                        for (const float across : {.25f, .4f, .6f}) {
                            ImGui::SetScrollY(window, to);
                            frames(2);
                            click({window->InnerRect.Min.x + window->InnerRect.GetWidth() * across, window->InnerRect.Min.y + down});
                            picture("a click");
                        }
        for (const auto kind : {edits::Kind::clip, edits::Kind::sound, edits::Kind::section, edits::Kind::lock, edits::Kind::face})
            if (!pictured.count(static_cast<int>(kind))) fail("no block of kind " + std::to_string(static_cast<int>(kind)) + " is found in the lanes");
        s.studioOpen = false;
        s.playOpen = true;
        frames(4);
        for (const auto& [label, name] : {std::pair<const char*, const wchar_t*>{"Outfit", L"8-outfit.bmp"}, {"Body", L"8-body.bmp"}}) {
            if (!pressIn("###faps-play", label, 0, 1)) fail(std::string("\"") + label + "\" is not found by its English label");
            look(name);
            put();
        }
        ui::showPanel(false);
        look(L"9-prompt.bmp");
        ui::showPanel(true);
        s.playOpen = s.settingsOpen = true;
        for (const int size : {75, 200}) {
            ui::setUiSetting("InterfaceSize", static_cast<float>(size));
            look((L"10-sizes-" + std::to_wstring(size) + L".bmp").c_str());
            std::printf("fonts at %d%%: %d x %d\n", size, io.Fonts->TexWidth, io.Fonts->TexHeight);
            for (const auto& box : windowsShown())
                if (box.rect.Min.x < 0.f || box.rect.Min.y < 0.f || box.rect.Max.x > io.DisplaySize.x || box.rect.Max.y > io.DisplaySize.y) fail(box.name + " reaches past the screen");
        }
        // The largest there is: twice the size, on a screen twice as tall.
        io.DisplaySize = {width * 2.f, height * 2.f};
        ml::gui::SetDisplayHeight(height * 2.f);
        const auto began = GetTickCount64();
        frames(2);
        std::printf("fonts at 200%% on a screen %d high: %d x %d, made in %llu ms\n", height * 2, io.Fonts->TexWidth, io.Fonts->TexHeight, GetTickCount64() - began);
        if (io.Fonts->TexWidth > 16384 || io.Fonts->TexHeight > 16384) fail("the fonts need more than a texture holds");
        io.DisplaySize = {float(width), float(height)};
        ml::gui::SetDisplayHeight(float(height));
        ui::setUiSetting("InterfaceSize", 100.f);
        frames(8);
        // Every letter: of all there is in the table, drawn or not, and of all that was drawn.
        std::string all;
        std::size_t texts = 0;
        lang::each([&](const std::string& text) { all += text, ++texts; });
        letters(all, "the table");
        std::string drawn;
        for (const auto& line : said) drawn += line;
        letters(drawn, "what was drawn");
        std::ofstream every(out / L"words.txt", std::ios::binary | std::ios::trunc), left;
        if (code == "pseudo") left.open(out / L"not-translated.txt", std::ios::binary | std::ios::trunc);
        std::size_t without = 0;
        for (const auto& line : said) {
            every << line << "\n";
            // A made-up string has no plain small letter left in it.
            const auto letter = [&](std::size_t i) { return line[i] >= 'a' && line[i] <= 'z'; };
            bool plain = false;
            for (std::size_t i = 0; i + 1 < line.size() && !plain; ++i) plain = letter(i) && letter(i + 1);
            if (!plain) continue;
            ++without;
            if (left) left << line << "\n";
        }
        std::printf("%s: %zu texts in the table, %zu lines drawn%s\n", code.c_str(), texts, said.size(),
                    code == "pseudo" ? (", " + std::to_string(without) + " of them not all from the tables").c_str() : "");
        std::printf("ID check: %d places, %d with two items sharing an ID\n", places, conflicts);
        for (const auto& where : seen) std::printf("  %s\n", where.c_str());
        if (conflicts) fail("items share an ID");
        for (const auto& [window, by] : outside) {
            std::printf("  %.0f too wide for %s\n", by, window.c_str());
            if (code != "en") fail("something sticks out of " + window);
        }
        // On a computer without the fonts of a language, it is in English and says so; with another font for it, it is not.
        if (lang::chinese()) {
            const auto windows = ui::fontFolder();
            const auto some = std::filesystem::u8path(out.u8string()) / L"fonts";
            std::filesystem::create_directories(some, ignored);
            for (const auto* file : {"segoeui.ttf", "segoeuib.ttf"}) std::filesystem::copy_file(windows + file, some / file, std::filesystem::copy_options::overwrite_existing, ignored);
            ui::fontFolder() = some.string() + "\\";
            ml::gui::RebuildFonts();
            io.Fonts->GetTexDataAsRGBA32(&font, &fw, &fh);
            frames(4);
            if (!lang::english() || language::setting() != code || s.message.find(code) == std::string::npos) fail("without a font for it, \"" + lang::inUse() + "\" is in use");
            shot(L"11-no-fonts.bmp");
            std::filesystem::copy_file(windows + "simsun.ttc", some / L"simsun.ttc", std::filesystem::copy_options::overwrite_existing, ignored);
            ui::fontFolder() = some.string() + "/";  // another name for it: the files it has are read once
            language::choose(code);
            frames(4);
            if (lang::inUse() != code) fail("with SimSun alone, \"" + lang::inUse() + "\" is in use");
            letters(all, "the table, by SimSun");
            shot(L"11-simsun.bmp");
            ui::fontFolder() = windows;
            std::filesystem::remove_all(some, ignored);
        }
        config::remove(L"Settings", L"Language");
        ui::setUiSetting("FirstPerson", 0.f);
        return failures;
    };
    if (tongue && *tongue) {
        const int failures = inLanguage(tongue);
        std::printf(failures ? "%d failed\n" : "Wrote the pictures.\n", failures);
        return failures ? 1 : 0;
    }
    ui::showPanel(true);
    frames(4);
    shot(L"1-open.bmp");
    // The welcome, on the first start, names the keys as they are; read, it is gone for good.
    {
        std::wstring left;
        const auto text = words();
        for (const char* line : {"Welcome to F.A.P.S", "Num Enter", "Num *", "Num -", "Num /", "Num +", "Num ."})
            if (text.find(line) == std::string::npos) {
                std::printf("FAILED: the welcome says \"%s\"\n", line);
                return 1;
            }
        if (!pressIn("###faps", "Got it") || says("Welcome to F.A.P.S") || config::textIn(config::own(), L"Settings", L"Welcome", left)) {
            std::printf("FAILED: \"Got it\" puts the welcome away for good\n");
            return 1;
        }
    }
    // The player's own folders while another program has Folders.json: from before it was first asked for, then again as
    // a new folder is to be written. Nothing of theirs may be lost, and the Play window says what is the matter.
    {
        const auto fail = [](const char* what) {
            std::printf("FAILED: Folders.json held by another program: %s\n", what);
            return 1;
        };
        const auto onDisk = [&] {
            std::ifstream in(foldersFile, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        };
        const auto clean = [&] {
            return !std::filesystem::exists(config::folder() / L"FAPS" / L"Folders.json.tmp") && !std::filesystem::exists(config::folder() / L"FAPS" / L"Folders.damaged.json");
        };
        // Clicks an item of a window, found by the pointer going over it.
        const auto press = [&](ImGuiWindow* window, ImGuiID id) {
            if (!window) return false;
            for (float y = window->Pos.y + 3.f; y < window->Pos.y + window->Size.y; y += 5.f)
                for (float x = window->Pos.x + 4.f; x < window->Pos.x + window->Size.x; x += 6.f) {
                    io.AddMousePosEvent(x, y);
                    frames(2);
                    if (GImGui->HoveredId != id) continue;
                    io.AddMouseButtonEvent(0, true);
                    frames(2);
                    io.AddMouseButtonEvent(0, false);
                    frames(2);
                    io.AddMousePosEvent(-1.f, -1.f);
                    frames(4);
                    return true;
                }
            return false;
        };
        // "+" beside the tabs, a name, "Make it": as a player makes a folder.
        const auto popup = [] { return GImGui->OpenPopupStack.Size ? GImGui->OpenPopupStack.back().Window : nullptr; };
        const auto makeFolder = [&](const char* name) {
            auto* play = rowsIn("###faps-play");
            if (!play || !press(play, ImHashStr("+##newfolder", 0, ImHashStr("##kinds", 0, play->ID)))) return false;
            io.AddInputCharactersUTF8(name);
            frames(4);
            auto* asks = popup();
            return asks && press(asks, ImHashStr("Make it", 0, asks->ID));
        };
        s.playOpen = true;
        frames(6);
        const char* const unread = "Your folders are not shown: Folders.json cannot be read just now.";
        const char* const unsaved = "Not saved yet: Folders.json cannot be written.";
        if (!says(unread) || !ui::packFolders().folders.empty()) return fail("while it cannot be read, the Play window says so");
        if (!makeFolder("Mine") || !ui::packFolders().folders.empty() || !popup() || !s.messageBad || s.message.find("cannot be changed") == std::string::npos)
            return fail("while it cannot be read no folder is made, and the player is told why");
        // Even something that changes them without asking writes nothing.
        ui::savePackFolders();
        if (auto* asks = popup(); !press(asks, ImHashStr("Cancel", 0, asks->ID)) || popup()) return fail("the question for a folder's name is put away");
        CloseHandle(heldFolders);
        if (onDisk() != theirFolders || !clean()) return fail("the file is as it was, with nothing beside it");
        frames(620);
        if (says(unread) || ui::packFolders().folders.size() != 2 || folders::folderOf(ui::packFolders(), "someone-elses-dance") != "Dances/Slow" || onDisk() != theirFolders)
            return fail("let go of, it is read: every folder is there, and reading it writes nothing");
        // Now read by another program as a folder is made: it cannot be replaced.
        heldFolders = CreateFileW(foldersFile.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (heldFolders == INVALID_HANDLE_VALUE) return fail("it could not be held again for the test");
        const bool madeIt = makeFolder("Mine");
        const bool waits = ui::packFolders().folders.size() == 3 && says(unsaved) && onDisk() == theirFolders && clean();
        CloseHandle(heldFolders);
        if (!madeIt || !waits) return fail("a folder made while it cannot be written stays, the file is whole, and the window says it is not saved yet");
        if (!s.message.empty()) return fail("the earlier word that folders cannot be changed is gone once one has been");
        frames(620);
        const auto saved = folders::read(onDisk());
        if (says(unsaved) || saved.folders.size() != 3 || !folders::exists(saved, "Mine") || folders::folderOf(saved, "someone-elses-dance") != "Dances/Slow" || !clean())
            return fail("let go of, it is written: the new folder beside every one that was there");
        std::printf("Folders.json held by another program from the start, and again as a folder is made: nothing lost, and the Play window says so while it lasts\n");
        s.message.clear();
        s.playOpen = false;
        frames(2);
    }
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
    // First person switched on for it, and its block in Settings unfolded, so its rows and the Play window's are under
    // the pointer too; and as Settings' rows scroll in a part of their own (its keys stay in sight below them), every
    // stretch of them is brought under the pointer in turn.
    {
        now.playing = false;
        s.playOpen = s.settingsOpen = s.studioOpen = true;
        frames(6);
        auto* settings = ImGui::FindWindowByName("###faps-settings");
        auto* play = rowsIn("###faps-play");
        ImGuiWindow* rows = nullptr;
        for (auto* window : GImGui->Windows)
            if (settings && window->ParentWindow == settings && (window->Flags & ImGuiWindowFlags_ChildWindow) && std::strstr(window->Name, "/rows_")) rows = window;
        if (!settings || !play || !rows) {
            std::printf("FAILED: Settings has no scrolling part for its rows, or a window is missing\n");
            return 1;
        }
        const float foldedRows = rows->ContentSize.y, foldedRoom = rows->InnerRect.GetHeight();
        ui::setUiSetting("FirstPerson", 1.f);
        rows->StateStorage.SetInt(rows->GetID("###First person"), 1);
        frames(6);
        std::printf("Settings at %.0f x %.0f: %.0f tall from y %.0f; its rows %.0f tall in %.0f with nothing unfolded, %.0f in %.0f with First person unfolded\n",
                    io.DisplaySize.x, io.DisplaySize.y, settings->Size.y, settings->Pos.y, foldedRows, foldedRoom, rows->ContentSize.y, rows->InnerRect.GetHeight());
        // Never past the screen's lower edge, and its rows never outside it.
        if (settings->Pos.y + settings->Size.y > io.DisplaySize.y || rows->Rect().Min.y < settings->Pos.y || rows->Rect().Max.y > settings->Pos.y + settings->Size.y) {
            std::printf("FAILED: Settings reaches past the screen, or its rows past its frame\n");
            return 1;
        }
        // In the first window, its keys shown and a scene open: every key, Camera's the last of them, and Default keys below
        // them are in sight without scrolling anything.
        ui::setUiSetting("KeysPage", 1.f);
        frames(6);
        auto* first = rowsIn("###faps");
        ImGui::FocusWindow(first);  // as a click on its button would leave it
        frames(2);
        std::printf("The first window with its keys: %.0f tall from y %.0f, %.0f of it to scroll\n", first->Size.y, first->Pos.y, first->ScrollMax.y);
        const auto inSight = [&](ImGuiID id) {
            for (float y = first->Pos.y; y < (std::min)(first->Pos.y + first->Size.y, io.DisplaySize.y); y += 5.f) {
                io.AddMousePosEvent(first->Pos.x + 60.f, y);
                frames(2);
                if (GImGui->HoveredId == id) return true;
            }
            return false;
        };
        for (const char* item : {"###key0", "###key5", "Default keys"})
            if (!inSight(ImHashStr(item, 0, first->ID))) {
                std::printf("FAILED: %s isn't in sight in the first window with its keys shown\n", item);
                return 1;
            }
        io.AddMousePosEvent(-1.f, -1.f);
        frames(2);
        shot(L"14-first-person.bmp");
        const auto boxes = windowsShown();
        for (const auto& box : boxes) sweep(box.name, box.rect);
        int stretches = 0;
        for (float wanted = rows->InnerRect.GetHeight() - 30.f;; wanted += rows->InnerRect.GetHeight() - 30.f) {
            const float to = (std::min)(wanted, rows->ScrollMax.y);
            if (to <= 0.f) break;
            ImGui::SetScrollY(rows, to);
            frames(4);
            if (++stretches == 1) shot(L"14b-first-person-scrolled.bmp");
            sweep("Settings' rows, scrolled", rows->InnerRect);
            if (to >= rows->ScrollMax.y) break;
        }
        ImGui::SetScrollY(rows, 0.f);
        io.AddMousePosEvent(-1.f, -1.f);
        frames(4);
        std::printf("ID check: %d places over %zu windows and %d more stretches of Settings' rows, %d with two items sharing an ID\n", places, boxes.size(), stretches,
                    conflicts);
        for (const auto& where : seen) std::printf("  %s\n", where.c_str());
        ui::setUiSetting("KeysPage", 0.f);
        if (conflicts) {
            std::printf("FAILED: items share an ID\n");
            return 1;
        }
        // Whose eyes, by mouse: the Play window's View list, each of its three rows clicked in turn - the partner's eyes
        // (kept by the role's number), the player's own (kept as 0, whatever their role's number), the free camera.
        const auto kept = [](const char* key) {
            float value = -1.f;
            ui::uiSetting(key, value);
            return static_cast<int>(std::lround(value));
        };
        const auto pick = [&](int row) {
            const ImGuiID list = ImHashStr("##view", 0, play->ID);
            ImVec2 at{-1.f, -1.f};
            for (float y = play->Pos.y; at.x < 0.f && y < play->Pos.y + play->Size.y; y += 5.f) {
                io.AddMousePosEvent(play->Pos.x + 300.f, y);
                frames(2);
                if (GImGui->HoveredId == list) at = {play->Pos.x + 300.f, y};
            }
            if (at.x < 0.f) return false;
            const auto click = [&](ImVec2 where) {
                io.AddMousePosEvent(where.x, where.y);
                frames(2);
                io.AddMouseButtonEvent(0, true);
                frames(2);
                io.AddMouseButtonEvent(0, false);
                frames(4);
            };
            click(at);
            ImGuiWindow* popup = nullptr;
            for (auto* window : GImGui->Windows)
                if (window->Active && !window->Hidden && (window->Flags & ImGuiWindowFlags_Popup)) popup = window;
            if (!popup) return false;
            if (row == 2) shot(L"15-view-list.bmp");
            // Down the list: each new item the pointer comes over is the next row.
            ImGuiID last = 0;
            int found = -1;
            for (float y = popup->Pos.y + 2.f; y < popup->Pos.y + popup->Size.y; y += 3.f) {
                io.AddMousePosEvent(popup->Pos.x + popup->Size.x * .5f, y);
                frames(2);
                if (GImGui->HoveredId && GImGui->HoveredId != last) {
                    last = GImGui->HoveredId;
                    if (++found == row) {
                        click({popup->Pos.x + popup->Size.x * .5f, y});
                        io.AddMousePosEvent(-1.f, -1.f);
                        frames(4);
                        return true;
                    }
                }
            }
            return false;
        };
        if (!pick(2) || kept("FirstPerson") != 1 || kept("FirstPersonRole") != 2) {
            std::printf("FAILED: the partner's eyes chosen in the Play window's View list: first person %d, role %d kept\n", kept("FirstPerson"), kept("FirstPersonRole"));
            return 1;
        }
        if (!pick(1) || kept("FirstPerson") != 1 || kept("FirstPersonRole") != 0) {
            std::printf("FAILED: the player's own eyes chosen in the View list: first person %d, role %d kept\n", kept("FirstPerson"), kept("FirstPersonRole"));
            return 1;
        }
        if (!pick(0) || kept("FirstPerson") != 0) {
            std::printf("FAILED: the free camera chosen in the View list: first person %d\n", kept("FirstPerson"));
            return 1;
        }
        std::printf("View list: the partner's eyes, the player's own and the free camera each chosen by mouse and kept\n");
        // As it was for the pictures that follow, which click at places of their own.
        rows->StateStorage.SetInt(rows->GetID("###First person"), 0);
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
    // F.A.P.S's keys in the first window, once their button shows them, and its buttons showing them: Play and Studio swapped in
    // Settings.ini (11-keys.bmp); Play's key clicked, waiting for a key, and an Escape the windows hear leaving them open
    // (12-key-waiting.bmp); clicked again to give up, then right-clicked for its own key, Studio taking Num - back and
    // Settings.ini left without either (13-key-default.bmp).
    {
        const auto own = config::own();
        config::writeTo(own, L"Keys", L"Play", L"109");
        config::writeTo(own, L"Keys", L"Studio", L"106");
        ui::configure(bin);
        now = {};
        s.playOpen = s.studioOpen = false;
        s.mainOpen = s.settingsOpen = true;
        frames(4);
        const bool before = says("Click a key, then press the one you want.");
        if (before || !pressIn("###faps", "Controls") || !says("Click a key, then press the one you want.")) {
            std::printf("FAILED: F.A.P.S's keys are away until the Controls button shows them\n");
            return 1;
        }
        shot(L"11-keys.bmp");
        // Where Play's key is: the pointer goes down the window's left side until Dear ImGui says it is over it.
        const auto* settings = rowsIn("###faps");
        const ImGuiID play = settings ? ImHashStr("###key1", 0, settings->ID) : 0;
        ImVec2 at{-1.f, -1.f};
        for (float y = settings ? settings->Pos.y : 0.f; settings && at.x < 0.f && y < settings->Pos.y + settings->Size.y; y += 6.f) {
            io.AddMousePosEvent(settings->Pos.x + 60.f, y);
            frames(2);
            if (GImGui->HoveredId == play) at = {settings->Pos.x + 60.f, y};
        }
        if (at.x < 0.f) {
            std::printf("FAILED: Play's key isn't in the first window\n");
            return 1;
        }
        // A click on it, the pointer then moved off, so no tip covers the picture.
        const auto click = [&](int button) {
            io.AddMousePosEvent(at.x, at.y);
            frames(2);
            io.AddMouseButtonEvent(button, true);
            frames(2);
            io.AddMouseButtonEvent(button, false);
            frames(2);
            io.AddMousePosEvent(-1.f, -1.f);
            frames(2);
        };
        click(0);
        io.AddKeyEvent(ImGuiKey_Escape, true);
        frames(2);
        io.AddKeyEvent(ImGuiKey_Escape, false);
        frames(2);
        shot(L"12-key-waiting.bmp");
        if (!s.mainOpen || !s.settingsOpen) {
            std::printf("FAILED: Escape while a key was being set put the windows away\n");
            return 1;
        }
        click(0);
        click(1);
        shot(L"13-key-default.bmp");
        std::wstring left;
        if (config::textIn(own, L"Keys", L"Play", left) || config::textIn(own, L"Keys", L"Studio", left)) {
            std::printf("FAILED: Play and Studio back to their own keys are still in Settings.ini\n");
            return 1;
        }
    }
    // MMD cameras corrected, in the Play window, for a pack with an MMD camera: the switch, whose the choice is, Auto,
    // the offset and what Auto found (16-mmd-correction.bmp). Each is clicked: the switch is every pack's until "This
    // pack" is chosen, then the pack's own in Library.json beside the library, and "All packs" forgets it again.
    {
        now = {};
        s.settingsOpen = s.studioOpen = false;
        s.mainOpen = s.playOpen = true;
        for (const auto& item : s.items) if (item.pack.name == "Campfire song") s.choose(item.folder);
        std::string key;
        for (const auto& item : s.items) if (item.pack.name == "Campfire song") key = ui::packKey(item);
        frames(6);
        auto* play = rowsIn("###faps-play");
        if (!play || key.empty() || s.draft.cameras.empty()) {
            std::printf("FAILED: the pack with an MMD camera isn't on show in the Play window\n");
            return 1;
        }
        // Where an item of the Play window is: the pointer goes over the window until Dear ImGui says it is on it.
        const auto where = [&](const char* label) {
            const ImGuiID id = ImHashStr(label, 0, play->ID);
            for (float y = play->Pos.y + 3.f; y < play->Pos.y + play->Size.y; y += 5.f)
                for (float x = play->Pos.x + 8.f; x < play->Pos.x + play->Size.x; x += 12.f) {
                    io.AddMousePosEvent(x, y);
                    frames(2);
                    if (GImGui->HoveredId == id) return ImVec2{x, y};
                }
            return ImVec2{-1.f, -1.f};
        };
        const auto click = [&](const char* label) {
            const auto at = where(label);
            if (at.x < 0.f) return false;
            io.AddMousePosEvent(at.x, at.y);
            frames(2);
            io.AddMouseButtonEvent(0, true);
            frames(2);
            io.AddMouseButtonEvent(0, false);
            frames(2);
            io.AddMousePosEvent(-1.f, -1.f);
            frames(4);
            return true;
        };
        const auto kept = [](const char* name) {
            float value = -1.f;
            ui::uiSetting(name, value);
            return static_cast<int>(std::lround(value));
        };
        const auto library = [&] {
            std::ifstream in(libraryFile, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        };
        const auto fail = [](const char* what) {
            std::printf("FAILED: MMD cameras corrected: %s\n", what);
            return 1;
        };
        const auto leftBeside = [&] {
            return std::filesystem::exists(config::folder() / L"FAPS" / L"Library.json.tmp") || std::filesystem::exists(config::folder() / L"FAPS" / L"Library.damaged.json");
        };
        // Which file Library.json is now, and when it was written: each save puts a new file in its place, so this
        // tells one that was written again from one left alone - whatever was written into it.
        const auto stamp = [&] {
            std::array<unsigned long long, 3> is{};
            const HANDLE file = CreateFileW(libraryFile.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
            BY_HANDLE_FILE_INFORMATION info{};
            if (file != INVALID_HANDLE_VALUE && GetFileInformationByHandle(file, &info))
                is = {(static_cast<unsigned long long>(info.nFileIndexHigh) << 32) | info.nFileIndexLow,
                      (static_cast<unsigned long long>(info.ftLastWriteTime.dwHighDateTime) << 32) | info.ftLastWriteTime.dwLowDateTime,
                      (static_cast<unsigned long long>(info.ftCreationTime.dwHighDateTime) << 32) | info.ftCreationTime.dwLowDateTime};
            if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
            return is;
        };
        const std::string theirs = "\"someone-elses-dance\":{\"mmdCamera.correct\":true,\"mmdCamera.auto\":false,\"mmdCamera.offset\":25,\"tags\":[\"slow\",\"duet\"],\"favourite\":true}";
        if (where("Auto##mmdcorrect").x >= 0.f || kept("MmdCameraCorrect") != 0) return fail("as made the switch is off and Auto and the offset are not shown");

        // ---- Library.json held by another program since before it was first asked for ----
        // Everything above ran with it held. It is as it was, to the byte; nothing was put aside as damaged and nothing
        // left beside it; and until it can be read, nothing can be kept for this pack alone.
        {
            // The file as the program holding it sees it.
            const auto through = [&] {
                std::string text(theirLibrary.size() + 16, '\0');
                DWORD got = 0;
                SetFilePointer(heldLibrary, 0, nullptr, FILE_BEGIN);
                ReadFile(heldLibrary, text.data(), static_cast<DWORD>(text.size()), &got, nullptr);
                text.resize(got);
                return text;
            };
            // Whether an item of the Play window is greyed out: Dear ImGui says so of the item the pointer is on.
            const auto greyed = [&](const char* label) {
                const auto at = where(label);
                if (at.x < 0.f) return false;
                io.AddMousePosEvent(at.x, at.y);
                frames(2);
                const bool disabled = GImGui->HoveredIdIsDisabled;
                io.AddMousePosEvent(-1.f, -1.f);
                frames(2);
                return disabled;
            };
            if (through() != theirLibrary || leftBeside()) return fail("a Library.json another program has open is left exactly as it is, with nothing put beside it");
            if (!greyed("This pack##mmdcorrect") || !greyed("All packs##mmdcorrect")) return fail("while Library.json cannot be read, whose the choice is cannot be changed");
            // And the pointer resting on either says why: Dear ImGui gives a greyed item no tip unless asked to.
            const auto tells = [&](const char* label) {
                const auto at = where(label);
                if (at.x < 0.f) return false;
                io.AddMousePosEvent(at.x, at.y);
                frames(40);
                const bool shown = std::any_of(GImGui->Windows.begin(), GImGui->Windows.end(),
                                               [](const ImGuiWindow* w) { return w->Active && !w->Hidden && (w->Flags & ImGuiWindowFlags_Tooltip); });
                io.AddMousePosEvent(-1.f, -1.f);
                frames(4);
                return shown;
            };
            if (!tells("Correct MMD camera")) return fail("the switch has a tip");
            if (!tells("This pack##mmdcorrect") || !tells("All packs##mmdcorrect")) return fail("greyed, \"This pack\" and \"All packs\" still say why");
            // Clicked all the same, nothing is kept for the pack and nothing written.
            if (!click("This pack##mmdcorrect") || through() != theirLibrary || leftBeside()) return fail("while Library.json cannot be read, nothing is kept for one pack alone");
            // The switch still works: it is every pack's, in Settings.ini.
            if (!click("Correct MMD camera") || kept("MmdCameraCorrect") != 1 || !stage::correctionTold.on || leftBeside())
                return fail("while Library.json cannot be read, the switch is every pack's and nothing is written beside the file");
            if (!click("Correct MMD camera") || kept("MmdCameraCorrect") != 0) return fail("and unticked again");
            CloseHandle(heldLibrary);
            heldLibrary = INVALID_HANDLE_VALUE;
            if (library() != theirLibrary) return fail("let go of, Library.json holds what it held");
            // It is asked for again from time to time: ten seconds of frames at the most.
            frames(620);
            if (greyed("This pack##mmdcorrect") || where("This pack##mmdcorrect").x < 0.f || library() != theirLibrary || leftBeside())
                return fail("once Library.json can be read, a pack's own can be kept; reading it writes nothing");
        }

        if (!click("Correct MMD camera") || kept("MmdCameraCorrect") != 1 || kept("MmdCameraAuto") != 1 || !stage::correctionTold.on || !stage::correctionTold.automatic)
            return fail("ticked, the switch is on for every pack, Auto with it, and the stage is told");
        if (where("Auto##mmdcorrect").x < 0.f || where("Offset##mmdcorrect").x < 0.f) return fail("with the switch on, Auto and the offset show");
        if (library() != theirLibrary) return fail("a choice for every pack is kept in Settings.ini, not in Library.json");
        // A scene of it open, so the line says what Auto found for the cast.
        now.open = now.playing = true;
        now.duration = 12;
        now.time = 3.2;
        now.packName = "Campfire song";
        now.packId = s.draft.id;
        now.shown = {true};
        io.AddMousePosEvent(-1.f, -1.f);
        frames(6);
        shot(L"16-mmd-correction.bmp");
        // What the line says, for each thing the stage may answer.
        {
            const auto found = stage::autoFound;
            if (!says("Auto: chest matched, floor +4 cm")) return fail("the line tells what Auto found for the cast");
            const struct { stage::CameraAuto answer; const char* line; } lines[]{
                {{true, .002f}, "Auto: chest matched, nothing else to correct"},
                {{false, 0.f, true, false}, "Auto: nobody to film in this camera's role"},
                {{false, 0.f, false, true}, "Auto: measuring the cast"}};
            for (const auto& each : lines) {
                stage::autoFound = each.answer;
                if (!says(each.line)) {
                    std::printf("FAILED: MMD cameras corrected: the line should say \"%s\"\n", each.line);
                    return 1;
                }
            }
            stage::autoFound = found;
            // A scene another mod opened plays, of a pack of its own: what Auto found is for that one, not for the
            // pack chosen here, of which nothing is known until it plays.
            now.packId = "another-mods-dance";
            const auto other = words();
            if (other.find("Auto: worked out when this pack plays") == std::string::npos || other.find("Auto: chest matched") != std::string::npos)
                return fail("what Auto found for the pack playing is not told of another pack");
            now.packId = s.draft.id;
            if (!says("Auto: chest matched")) return fail("and told again of its own");
        }
        if (!click("This pack##mmdcorrect") || library().find("\"" + key + "\":{\"mmdCamera.correct\":true,\"mmdCamera.auto\":true,\"mmdCamera.offset\":0}") == std::string::npos)
            return fail("\"This pack\" keeps the three for this pack in Library.json, starting as every pack has them");
        // The file that was held at the start has not lost a thing: the other pack's own values, and its tags.
        if (library().find(theirs) == std::string::npos || leftBeside())
            return fail("a pack's own kept in Library.json leaves every other pack's values and tags in it, and nothing beside it");
        if (!click("Correct MMD camera") || kept("MmdCameraCorrect") != 1 || stage::correctionTold.on ||
            library().find("\"" + key + "\":{\"mmdCamera.correct\":false") == std::string::npos)
            return fail("unticked for this pack alone: every pack's stays on, this pack's is off, and the stage is told so");
        if (!click("Correct MMD camera") || !stage::correctionTold.on) return fail("and ticked for it again");

        // ---- The offset dragged ----
        // The pointer is put on the slider, pressed, and moved along it a frame at a time. Each frame the stage is told
        // the offset in metres (the slider is in whole centimetres, 60 either way); the file is written when the
        // button is let go, once, and not in any frame before.
        {
            const auto at = where("Offset##mmdcorrect");
            if (at.x < 0.f) return fail("the offset slider is there to drag");
            const auto before = stamp();
            io.AddMousePosEvent(at.x, at.y);
            frames(2);
            io.AddMouseButtonEvent(0, true);
            frames(2);
            int moved = 0;
            float last = 0.f;
            for (int i = 1; i <= 40; ++i) {
                io.AddMousePosEvent(at.x + 2.f * static_cast<float>(i), at.y);
                frames(1);
                const float told = stage::correctionTold.offset;
                if (!(std::fabs(told) <= .6f) || std::fabs(told * 100.f - std::round(told * 100.f)) > 1e-3f) return fail("while the offset is dragged the stage is told it in metres, whole centimetres of them");
                if (told != last) ++moved;
                last = told;
                if (stamp() != before) return fail("Library.json is not written while the offset is being dragged");
            }
            if (moved < 5 || last == 0.f) return fail("dragging the offset changes what the stage is told, frame by frame");
            io.AddMouseButtonEvent(0, false);
            frames(2);
            io.AddMousePosEvent(-1.f, -1.f);
            frames(4);
            // The stage hears of a frame's change in the next frame: what it was told last is where the slider was let go.
            last = stage::correctionTold.offset;
            char written[64];
            std::snprintf(written, sizeof written, "\"mmdCamera.offset\":%d}", static_cast<int>(std::lround(last * 100.f)));
            const auto after = stamp();
            if (last == 0.f || std::fabs(last) > .6f || after == before || library().find("\"" + key + "\":{\"mmdCamera.correct\":true,\"mmdCamera.auto\":true," + written) == std::string::npos)
                return fail("let go of, the offset is written to Library.json for this pack, in centimetres");
            if (stage::correctionTold.offset != last || library().find(theirs) == std::string::npos || leftBeside())
                return fail("the stage keeps the offset it was told, and the other pack's values are still in the file");
            // Left alone, with the rows on show and the scene open: the file is not written again.
            frames(300);
            if (stamp() != after) return fail("Library.json is written when something changes, not in frames in which nothing does");

            // Auto unticked for this pack: the stage is told at once, the file says so, and the offset stays.
            if (!click("Auto##mmdcorrect") || stage::correctionTold.automatic || !stage::correctionTold.on || stage::correctionTold.offset != last ||
                library().find("\"" + key + "\":{\"mmdCamera.correct\":true,\"mmdCamera.auto\":false," + written) == std::string::npos)
                return fail("Auto unticked for this pack alone: the stage is told, Library.json says so, and the offset stays");
            frames(30);
            if (stage::correctionTold.automatic || kept("MmdCameraAuto") != 1) return fail("a pack's own Auto is read back from what was kept for it, whatever every pack's is");

            // Another pack chosen in the list while this one's scene plays on: the stage goes on being told this
            // pack's own, not what the pack looked at has.
            const auto playing = s.chosen;
            for (const auto& item : s.items) if (item.pack.name == "Two step") s.choose(item.folder);
            frames(6);
            if (s.chosen == playing) return fail("another pack is chosen in the list");
            if (!stage::correctionTold.on || stage::correctionTold.automatic || stage::correctionTold.offset != last)
                return fail("with another pack chosen in the list, the stage is still told the playing pack's own correction");
            now = {};
            frames(4);
            if (!stage::correctionTold.on || !stage::correctionTold.automatic || stage::correctionTold.offset != 0.f)
                return fail("with no scene open, the stage is told what the chosen pack has: here every pack's");
            s.choose(playing);
            now.open = now.playing = true;
            now.duration = 12;
            now.time = 3.2;
            now.packName = "Campfire song";
            now.packId = s.draft.id;
            now.shown = {true};
            frames(6);
            play = rowsIn("###faps-play");
            if (!play || stage::correctionTold.automatic || stage::correctionTold.offset != last) return fail("chosen again, the pack has its own correction as it was kept");

            // ---- A write that cannot go through ----
            // Another program is reading Library.json as the switch is unticked for this pack: the file cannot be
            // replaced under it. It is left whole, nothing is left beside it, the choice holds meanwhile - and it is
            // written once the file is let go of, without another change being made.
            const auto whole = library();
            const HANDLE reading = CreateFileW(libraryFile.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (reading == INVALID_HANDLE_VALUE) return fail("Library.json could not be held for the test");
            const char* const unsaved = "Not saved yet: Library.json cannot be written.";
            if (says(unsaved)) return fail("with everything saved, the window does not say otherwise");
            const bool clicked = click("Correct MMD camera");
            const bool heldWhole = library() == whole && !leftBeside() && !stage::correctionTold.on;
            const bool told = says(unsaved);
            CloseHandle(reading);
            if (!clicked || !heldWhole) return fail("a Library.json being read elsewhere is not replaced: it is whole, nothing is left beside it, and the choice holds meanwhile");
            if (!told) return fail("while a change is not in the file, the window says so");
            // Tried again in a while, not in every frame: the program that has it is not asked sixty times a second.
            frames(5);
            if (library() != whole) return fail("a write that did not go through is not tried again in every frame");
            frames(620);
            if (says(unsaved)) return fail("and no longer once it is");
            if (library().find("\"" + key + "\":{\"mmdCamera.correct\":false,\"mmdCamera.auto\":false," + written) == std::string::npos || library().find(theirs) == std::string::npos ||
                leftBeside())
                return fail("a change that could not be written is written once the file is let go of");
        }
        if (!click("All packs##mmdcorrect") || library().find(key) != std::string::npos || !stage::correctionTold.on || library().find(theirs) == std::string::npos || leftBeside())
            return fail("\"All packs\" forgets the pack's own, and it follows every pack's again; the other pack's values stay");
        std::printf("MMD cameras corrected: the switch, \"This pack\", Auto and \"All packs\" each clicked and the offset dragged; Library.json, held by another program from the "
                    "start, lost nothing, was written once a change and never in between\n");
        // No two items one ID in the Play window with these rows on show.
        int conflicts = 0;
        for (float y = play->Pos.y + 3.f; y < play->Pos.y + play->Size.y; y += 7.f)
            for (float x = play->Pos.x + 3.f; x < play->Pos.x + play->Size.x; x += 14.f) {
                io.AddMousePosEvent(x, y);
                frames(2);
                if (GImGui->DebugDrawIdConflicts != 0) ++conflicts;
            }
        io.AddMousePosEvent(-1.f, -1.f);
        frames(2);
        if (conflicts) return fail("items of the Play window share an ID");
        // As made again, for the next run.
        ui::setUiSetting("MmdCameraCorrect", 0.f);
        now = {};
        frames(2);

        // Exact alignment and the player's own Loop, in the same window. Exact alignment is one switch, kept in
        // Settings.ini. Loop is kept for the pack in Library.json, and with nothing kept for it a pack follows Settings;
        // the pack's own file never hears of either.
        const auto failed = [](const char* what) {
            std::printf("FAILED: exact alignment and looping: %s\n", what);
            return 1;
        };
        const auto inOwn = [](const wchar_t* name) {
            std::wstring value;
            return config::textIn(config::own(), L"Settings", name, value) ? value : std::wstring(L"-");
        };
        const auto packFile = s.chosen / L"pack.json";
        const auto packNow = [&] {
            std::ifstream in(packFile, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        };
        const auto endingGreyed = [&] {
            const auto at = where("##ending");
            if (at.x < 0.f) return false;
            io.AddMousePosEvent(at.x, at.y);
            frames(2);
            const bool greyed = GImGui->HoveredIdIsDisabled;
            io.AddMousePosEvent(-1.f, -1.f);
            frames(2);
            return greyed;
        };
        const auto packBefore = packNow();
        if (packBefore.empty()) return failed("the pack's own file is there");
        if (kept("ExactAlignment") != 0 || kept("LoopPacks") != 0 || stage::exactTold || stage::loopTold || inOwn(L"ExactAlignment") != L"-" || inOwn(L"LoopPacks") != L"-" ||
            endingGreyed())
            return failed("both are off as made, with nothing kept, and what the pack does at its end can be chosen");
        if (!click("Exact alignment") || kept("ExactAlignment") != 1 || !stage::exactTold || inOwn(L"ExactAlignment") != L"1")
            return failed("exact alignment ticked: the stage is told, and Settings.ini keeps it");
        if (!click("Loop smoothly") || kept("LoopPacks") != 0 || !stage::loopTold || inOwn(L"LoopPacks") != L"-" ||
            library().find("\"" + key + "\":{\"play.loop\":true}") == std::string::npos || library().find(theirs) == std::string::npos)
            return failed("Loop ticked: the stage is told, and Library.json keeps it for this pack alone");
        if (!endingGreyed()) return failed("with Loop on, what the pack does at its end is greyed");
        io.AddMousePosEvent(-1.f, -1.f);
        frames(4);
        shot(L"17-exact-and-loop.bmp");
        const auto here = s.chosen;
        for (const auto& item : s.items) if (item.pack.name == "Two step") s.choose(item.folder);
        frames(4);
        if (stage::loopTold || !stage::exactTold) return failed("another pack does not loop for it; exact alignment is for every pack");
        ui::setUiSetting("LoopPacks", 1.f);
        frames(4);
        if (!stage::loopTold || inOwn(L"LoopPacks") != L"1") return failed("Loop for every pack, in Settings, is what a pack with nothing of its own does");
        s.choose(here);
        frames(4);
        play = rowsIn("###faps-play");
        if (!click("Loop smoothly") || stage::loopTold || library().find("\"" + key + "\":{\"play.loop\":false}") == std::string::npos)
            return failed("unticked for this pack while every pack loops: kept as its own");
        if (!click("Loop smoothly") || !stage::loopTold || library().find(key) != std::string::npos)
            return failed("ticked again it is as every pack has it: nothing is kept for it");
        ui::setUiSetting("LoopPacks", 0.f);
        frames(4);
        if (stage::loopTold || inOwn(L"LoopPacks") != L"-") return failed("and it follows Settings back to off, with nothing left in Settings.ini");
        if (!click("Exact alignment") || stage::exactTold || inOwn(L"ExactAlignment") != L"-") return failed("exact alignment off again leaves nothing in Settings.ini");
        if (packNow() != packBefore) return failed("the pack's own file is as it was, to the byte");
        // A scene opened from these windows is the player's own; one another mod opens is not (api.cpp gives no such flag).
        now = {};
        s.play();
        if (!openedWith.byPlayer || openedWith.playerFree || openedWith.walkAlong) return failed("a pack played from here is played as the player's own");
        now = {};
        // The Exact key's row among the keys, where it has no key as made (18-exact-key.bmp). (A press needs the game's own
        // window in front, which this has none of.)
        s.playOpen = false;
        s.mainOpen = true;
        ui::setUiSetting("KeysPage", 1.f);
        frames(6);
        if (!says("Exact: exact alignment on or off")) return failed("the keys have a row for the Exact key");
        shot(L"18-exact-key.bmp");
        ui::setUiSetting("KeysPage", 0.f);
        s.mainOpen = false;
        frames(2);
        std::printf("Exact alignment and looping: ticked, kept and forgotten where each belongs, the pack's file untouched\n");
    }
    // Stages, speed, gear, faces, the HUD and what is new: each as it is made, then clicked; and the line that says
    // what is on. Then all three windows at 75%, 100% and 200%: none may reach past the screen.
    {
        const auto failed = [](const char* what) {
            std::printf("FAILED: the Play window's conveniences: %s\n", what);
            return 1;
        };
        const auto kept = [](const char* name) {
            float value = -1.f;
            ui::uiSetting(name, value);
            return value;
        };
        now = {};
        s.studioOpen = s.settingsOpen = false;
        s.mainOpen = s.playOpen = true;
        for (const auto& item : s.items) if (item.pack.name == "Evening waltz") s.choose(item.folder);
        frames(4);
        if (paceTold != 1.f || lapsTold != 0 || secondsTold != 0.f || kept("AutoNext") != 0.f || kept("HideGameHud") != 1.f || kept("HudHidesGame") != 1.f || kept("ShowCameraHint") != 1.f || kept("HudHidesNext") != 0.f || kept("HudHidesNotes") != 0.f || kept("FreeCameraSpeed") != 1.f ||
            kept("FreeCameraSensitivity") != 1.f || simSettings().faceChoice != 0.f || says("Right now:"))
            return failed("as made nothing is on, and no line says so");
        now.open = now.playing = now.waiting = true;
        now.time = 10.6;
        now.duration = 24;
        now.section = 1;
        now.button = "Play Bow";
        now.packName = "Evening waltz";
        now.packId = s.draft.id;
        now.sectionName = "Dance";
        now.nextSectionName = "Bow";
        now.shown = {true, true};
        now.cast = 2;
        now.flags.byPlayer = true;
        frames(6);
        if (says("Right now:")) return failed("nor while a scene plays");
        if (!pressIn("###faps-play", "Back##stage") || stagePicked != 0) return failed("Back goes to the stage before");
        now.section = 1;
        if (!pressIn("###faps-play", "###frameOn") || stepped < 1) return failed("+1 goes a frame on");
        stepped = 0;
        if (!pressIn("###faps-play", "###frameBack") || stepped > -1) return failed("-1 goes a frame back");
        if (!pressIn("###faps-play", "###gear") || everyones != 1 || !says("Right now: everyone's gear hidden.")) return failed("the gear button hides everyone's, and the line says so");
        now.gearHidden = 1;
        if (!says("Right now: gear hidden on 1 of 2.")) return failed("or whose");
        if (!pressIn("###faps-play", "###gear") || everyones != 1 || !pressIn("###faps-play", "###gear") || everyones != 0 || says("Right now:")) return failed("the rest, then all back");
        // One of the cast's: their Outfit window, with everything at once above its groups.
        if (!pressIn("###faps-play", "Outfit", 0, 1)) return failed("each role has its Outfit window");
        shot(L"18b-outfit.bmp");
        // Everything at once: the scene's to give back for one of its cast, F.A.P.S's own action for anyone else.
        {
            const auto* popup = GImGui->OpenPopupStack.Size ? GImGui->OpenPopupStack.back().Window : nullptr;
            const std::string outfit = popup ? popup->Name : "";
            const auto asks = [&](const char* button, bool cast, int hidden, const char* what) {
                inScene = cast;
                now.gearHidden = hidden;
                outfitAsked.clear();
                return pressIn(outfit.c_str(), button) && outfitAsked == std::vector<std::string>{what};
            };
            const auto actor = std::to_string(s.cast.size() > 1 ? s.cast[1] : 0);
            if (!asks("Hide everything", true, 0, ("the scene's gear=1 for " + actor).c_str()) || !asks("Show everything", true, 2, ("the scene's gear=0 for " + actor).c_str()))
                return failed("everything of one of the cast's is hidden and shown by the scene, which gives it back when it ends");
            if (!asks("Hide everything", false, 0, ("outfit.all=1 for " + actor).c_str()) || !asks("Show everything", false, 0, ("outfit.all=0 for " + actor).c_str()))
                return failed("everything of somebody in no scene is hidden and shown all at once, not their outfit alone");
            inScene = true;
            now.gearHidden = 0;
        }
        ImGui::ClosePopupsOverWindow(nullptr, false);
        frames(4);
        // The pointer on the speed's slider, moved left; and right-clicked, back as made.
        if (!pressIn("###faps-play", "##speed") || paceTold == 1.f || !says("Right now: speed ")) return failed("the speed's slider sets the pace");
        if (!pressIn("###faps-play", "##speed", 1) || paceTold != 1.f) return failed("and a right-click puts it back");
        ui::setUiSetting("AutoNext", 1.f);
        ui::setUiSetting("AutoNextLaps", 4.f);
        frames(4);
        if (lapsTold != 4 || secondsTold != 0.f || !says("stages move on by themselves")) return failed("stages move on after four times round");
        ui::setUiSetting("AutoNext", 2.f);
        frames(4);
        if (lapsTold != 0 || secondsTold != 15.f) return failed("or after fifteen seconds");
        // A pack of one stage that waits for its button moves on by itself as well; there is no other stage to go to.
        const auto whole = std::pair{stagesNow, s.draft.sections};
        stagesNow = {"Round"};
        s.draft.sections.resize(1);
        s.draft.sections[0].mode = Section::Mode::loop;
        now.section = 0;
        frames(4);
        if (!says("Moves on") || !says("After so many seconds") || says("1. Round")) return failed("a pack of one stage that goes round has the row for moving on, and no stages to choose from");
        now.open = false;
        if (!says("Moves on")) return failed("before it plays as well");
        s.draft.sections[0].mode = Section::Mode::once;
        if (says("Moves on")) return failed("one that waits for nothing has no such row");
        stagesNow = whole.first;
        s.draft.sections = whole.second;
        now.open = true;
        now.section = 1;
        frames(4);
        simSettings().faceChoice = 1.f;
        ui::setUiSetting("HudHidesNext", 1.f);
        if (!says("Right now: softer faces, stages move on by themselves, the Next button hidden.")) return failed("the line has all that is on");
        shot(L"19-conveniences.bmp");
        ui::setUiSetting("HudHidesNext", 0.f);
        // One switch for the HUD: the Play window's tick is Settings' own, and Settings has what it hides.
        const char* const hudSwitch = "Hide the game's HUD while you film";
        if (!pressIn("###faps-play", hudSwitch) || kept("HideGameHud") != 0.f) return failed("the Play window's tick is the HUD's switch");
        s.settingsOpen = true;
        s.mainOpen = false;
        frames(6);
        if (!pressIn("###faps-settings", hudSwitch) || kept("HideGameHud") != 1.f) return failed("and Settings' is the same one");
        for (const auto& [label, key] : {std::pair<const char*, const char*>{"The game's HUD", "HudHidesGame"}, {"Camera keys", "ShowCameraHint"}, {"The Next button", "HudHidesNext"}, {"F.A.P.S's notes", "HudHidesNotes"}}) {
            const float was = kept(key);
            if (!pressIn("###faps-settings", label) || kept(key) == was) return failed("Settings has what the switch hides");
            if (!pressIn("###faps-settings", label) || kept(key) != was) return failed("each to tick and untick");
        }
        shot(L"19b-hud-parts.bmp");
        s.settingsOpen = false;
        // With every window closed: the prompt and the camera's line as made; with all of it ticked, nothing at all.
        s.mainOpen = s.playOpen = false;
        frames(4);
        const auto drawn = [](const char* name) {
            const auto* window = ImGui::FindWindowByName(name);
            return window && window->Active && !window->Hidden;
        };
        if (!drawn("##hud") || !drawn("##camerahint") || !says("Free camera: mouse looks")) return failed("as made the Next button and the line of camera keys are there");
        ui::setUiSetting("HudHidesNext", 1.f);
        frames(4);
        if (drawn("##hud") || !drawn("##camerahint")) return failed("the Next button hidden, the line stays");
        ui::setUiSetting("ShowCameraHint", 0.f);
        frames(4);
        if (!words().empty() || drawn("##hud") || drawn("##camerahint")) return failed("both hidden, nothing of F.A.P.S's is drawn");
        ui::setUiSetting("HideGameHud", 0.f);
        frames(4);
        if (!drawn("##hud") || !drawn("##camerahint")) return failed("the switch off, all of it is there, whatever is ticked below it");
        // The camera has the view: the game's HUD steps aside with the switch on and its own tick on, and not otherwise.
        camera::flying = true;
        frames(2);
        const bool off = hudHidden;
        ui::setUiSetting("HideGameHud", 1.f);
        frames(2);
        const bool on = hudHidden;
        ui::setUiSetting("HudHidesGame", 0.f);
        frames(2);
        if (off || !on || hudHidden) return failed("the game's HUD goes by the switch, and by its own tick under it");
        ui::setUiSetting("HudHidesGame", 1.f);
        ui::setUiSetting("HudHidesNext", 0.f);
        ui::setUiSetting("ShowCameraHint", 1.f);
        // Up to 1.0.5 the camera keys had a switch of their own. Both off then: the HUD stays, the line stays away - once.
        config::write(L"Settings", L"HideGameHud", L"0");
        config::write(L"Settings", L"ShowCameraHint", L"0");
        config::remove(L"Settings", L"HudOneSwitch");
        ui::configure(bin);
        frames(2);
        if (kept("HideGameHud") != 1.f || kept("HudHidesGame") != 0.f || kept("ShowCameraHint") != 0.f || hudHidden) return failed("both off in 1.0.5 is the HUD up and the line away");
        ui::setUiSetting("HudHidesGame", 1.f);
        ui::setUiSetting("HideGameHud", 0.f);
        ui::configure(bin);
        if (kept("HideGameHud") != 0.f || kept("HudHidesGame") != 1.f) return failed("the next start leaves the player's choice alone");
        ui::setUiSetting("HideGameHud", 1.f);
        ui::setUiSetting("ShowCameraHint", 1.f);
        frames(2);
        // The free camera's own speed and sensitivity, as the camera is told them.
        ml::input::mouseMoved = 100.f;
        frames(1);
        const float made = flown.turnRight, speedMade = flown.pace;
        ui::setUiSetting("FreeCameraSensitivity", 2.f);
        ui::setUiSetting("FreeCameraSpeed", 3.f);
        ml::input::mouseMoved = 100.f;
        frames(1);
        if (!(made > 0.f) || speedMade != 1.f || std::abs(flown.turnRight - 2.f * made) > 1e-6f || flown.pace != 3.f || std::abs(camera::flyingSpeed(flown) - 3.f * camera::flyingSpeed({})) > 1e-5f)
            return failed("twice the sensitivity turns the free camera twice as far, and three times the speed flies it three times as fast");
        ui::setUiSetting("FreeCameraSensitivity", 1.f);
        ui::setUiSetting("FreeCameraSpeed", 1.f);
        camera::flying = false;
        frames(2);
        // The Gear key and the HUD key, given one each: a press does what the button and the tick do, once.
        {
            config::writeTo(config::own(), L"Keys", L"Gear", L"118");
            config::writeTo(config::own(), L"Keys", L"HideHud", L"119");
            ui::configure(bin);
            inFront = true;
            const auto press = [&](int key) {
                heldKeys = {key};
                frames(3);
                heldKeys.clear();
                frames(2);
            };
            frames(2);
            everyones = -1;
            press(VK_F7);
            if (everyones != 1 || now.gearHidden != 2 || !says("Everyone's gear is hidden")) return failed("the Gear key hides everyone's gear, and says so");
            press(VK_F7);
            if (everyones != 0 || now.gearHidden != 0 || !says("Everyone's gear is back")) return failed("and shows it again");
            press(VK_F8);
            if (kept("HideGameHud") != 0.f || everyones != 0 || !says("The HUD stays while you film")) return failed("the HUD key unticks its switch, and says so");
            ui::setUiSetting("HudHidesNotes", 1.f);
            press(VK_F8);
            if (kept("HideGameHud") != 1.f || says("The HUD is hidden while you film")) return failed("and ticks it; with F.A.P.S's notes hidden too, nothing is said");
            ui::setUiSetting("HudHidesNotes", 0.f);
            if (!says("The HUD is hidden while you film")) return failed("and otherwise it is");
            now.open = false;
            now.cast = 0;
            everyones = -1;
            press(VK_F7);
            if (everyones != -1) return failed("with no scene there is nobody's gear for the key");
            now.open = true;
            now.cast = 2;
            inFront = false;
            for (const auto* key : {L"Gear", L"HideHud"}) config::remove(L"Keys", key);
            ui::configure(bin);
            frames(2);
        }
        s.mainOpen = true;
        frames(4);
        if (!pressIn("###faps", "What's new") || !says("Hide everyone's gear")) return failed("what is new is a click away");
        frames(4);
        if (const auto* first = rowsIn("###faps")) std::printf("What's new: the first window is %.0f tall, scrolls %.0f, its bar %s\n", first->Size.y, first->ScrollMax.y, first->ScrollbarY ? "shown" : "not shown");
        shot(L"20-whats-new.bmp");
        if (!pressIn("###faps", "What's new") || says("Hide everyone's gear")) return failed("and another click puts it away");
        ui::setUiSetting("HudHidesNext", 1.f);
        s.playOpen = s.settingsOpen = true;
        now.gearHidden = 2;
        for (const int size : {75, 100, 200}) {
            ui::setUiSetting("InterfaceSize", static_cast<float>(size));
            Sleep(1100);
            frames(12);
            for (const auto* name : {"###faps", "###faps-play", "###faps-settings"}) {
                const auto* window = ImGui::FindWindowByName(name);
                if (!window) return failed("every window is open");
                std::printf("  %s at %d%%: %.0f x %.0f at %.0f,%.0f, %.0f of it to scroll\n", name, size, window->Size.x, window->Size.y, window->Pos.x, window->Pos.y, window->ScrollMax.y);
                if (width == 1920 && height == 1080 && (window->Pos.x < 0.f || window->Pos.y < 0.f || window->Pos.x + window->Size.x > io.DisplaySize.x || window->Pos.y + window->Size.y > io.DisplaySize.y))
                    return failed("no window reaches past the screen");
                const auto* part = rowsIn(name);
                const float frame = 8.f * s.scale;
                std::printf("    its rows from %.0f to %.0f of it, %.0f to scroll, the bar %s\n", part->Pos.y - window->Pos.y, part->Pos.y + part->Size.y - window->Pos.y, part->ScrollMax.y, part->ScrollbarY ? "shown" : "not shown");
                if (part == window) return failed("every window's rows are in a part of their own");
                if (part->ClipRect.Min.y < window->Pos.y + frame || part->ClipRect.Max.y > window->Pos.y + window->Size.y - frame || part->ClipRect.Min.x < window->Pos.x + frame ||
                    part->ClipRect.Max.x > window->Pos.x + window->Size.x - frame)
                    return failed("a window's rows end inside its frame");
                if (part->ScrollMax.y > 0.f && !part->ScrollbarY) return failed("what does not fit has a bar to scroll with");
                if (window->ScrollMax.y > 0.f && part->Size.y > 120.f * s.scale) return failed("the rows scroll, not the window with its heading");
            }
            shot((L"21-sizes-" + std::to_wstring(size) + L".bmp").c_str());
            // Settings' rows have a third of it at the least.
            const auto rowsOf = [] {
                const auto* settings = ImGui::FindWindowByName("###faps-settings");
                for (auto* window : GImGui->Windows)
                    if (settings && window->ParentWindow == settings && window->Active && std::strstr(window->Name, "/rows_")) return window;
                return static_cast<ImGuiWindow*>(nullptr);
            };
            const auto* rows = rowsOf();
            if (!rows) return failed("Settings has its rows");
            const float tall = ImGui::FindWindowByName("###faps-settings")->Size.y, room = rows->InnerRect.GetHeight();
            std::printf("    its rows have %.0f of it, %.0f to scroll\n", room, rows->ScrollMax.y);
            if (room < tall / 3.f) return failed("Settings' rows have at least a third of it to scroll in");
            if (size == 200) {
                const bool playWas = now.playing;
                s.mainOpen = s.playOpen = s.settingsOpen = false;
                ui::setUiSetting("KeysPage", 0.f);
                // (Keys were set above, which retires it.)
                config::remove(L"Keys", L"EmergencyRetired");
                ui::configure(bin);
                frames(2);
                inFront = true;
                heldKeys = {VK_F11};
                frames(3);
                heldKeys.clear();
                frames(20);
                inFront = false;
                const auto* first = rowsIn("###faps");
                std::printf("    by the emergency key the first window is %.0f tall, scrolled %.0f of %.0f\n", first ? first->Size.y : 0.f, first ? first->Scroll.y : 0.f, first ? first->ScrollMax.y : 0.f);
                if (!s.mainOpen || !first || first->Scroll.y < first->ScrollMax.y - 1.f || !says("Click a key, then press the one you want.")) return failed("opened with the emergency key it shows its keys");
                shot(L"22-large-by-emergency.bmp");
                s.mainOpen = s.playOpen = s.settingsOpen = true;
                now.playing = playWas;
                frames(12);
            }
        }
        ui::setUiSetting("InterfaceSize", 100.f);
        ui::setUiSetting("HudHidesNext", 0.f);
        ui::setUiSetting("AutoNext", 0.f);
        ui::setUiSetting("AutoNextLaps", 3.f);
        simSettings().faceChoice = 0.f;
        now = {};
        frames(4);
        // F.A.P.S's very first start: neither settings nor a library. The welcome is to come, until it is read; with
        // either there, it is not.
        const auto first = [&](const wchar_t* folder, bool settings) {
            const auto there = out / folder;
            std::filesystem::remove_all(there, ignored);
            std::filesystem::create_directories(there, ignored);
            const auto own = std::filesystem::path(config::own()), aside = std::filesystem::path(config::own() + L".aside");
            std::filesystem::remove(aside, ignored);
            if (!settings) std::filesystem::rename(own, aside, ignored);
            else config::write(L"Settings", L"CastReach", L"50");
            ui::configure(there);
            std::wstring value;
            const bool welcomed = config::textIn(config::own(), L"Settings", L"Welcome", value);
            if (!settings) {
                std::filesystem::remove(own, ignored);
                std::filesystem::rename(aside, own, ignored);
            } else config::remove(L"Settings", L"CastReach");
            return welcomed;
        };
        if (!first(L"first-start", false) || first(L"not-first", true)) return failed("the welcome comes at the first start alone");
        ui::configure(bin);
        std::printf("Stages, speed, gear, faces, the HUD, what's new and the welcome: each as made, then used; every window on the screen at 75%%, 100%% and 200%%\n");
    }
    std::printf("Wrote the pictures.\n");
    return 0;
}
