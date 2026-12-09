#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "menu.h"
#include "skin.h"
#include "studio.h"

#include "../game/actions.h"
#include "../game/camera.h"
#include "../game/director.h"
#include "../game/sound.h"
#include "../game/wardrobe.h"
#include "../core/holds.h"
#include "../core/mmd.h"

#include <algorithm>
#include <cmath>
#include <future>
#include <map>

// The Studio: a timeline with a lane for each character, the sounds, the actions and the sections. Everything
// can be dragged, trimmed at its ends and scrubbed, and the characters show it at once.
namespace faps::ui {
namespace {

enum class Kind { none, clip, sound, event, section, role, lock, face, camera, shot, object, effect };
struct Selection {
    Kind kind = Kind::none;
    std::size_t index = 0;
} chosen;

float zoomAtOne = 60.f, scroll = 0.f;  // pixels a second at interface size 1, seconds
// Pixels a second as drawn: the timeline shows the same seconds at any interface size or display.
float pps();
std::string clipSearch;
std::vector<std::string> clipResults;
std::string clipSearched = "\x01";

constexpr ImU32 laneColour = IM_COL32(58, 18, 64, 255), lineColour = IM_COL32(112, 52, 112, 150), textColour = IM_COL32(52, 10, 56, 255),
                labelColour = IM_COL32(255, 241, 232, 255), quietColour = IM_COL32(206, 172, 212, 255), playColour = IM_COL32(255, 205, 92, 255);
constexpr ImVec4 roleColours[]{skin::rgb(250, 118, 138), skin::rgb(200, 162, 226), skin::rgb(246, 182, 84), skin::rgb(240, 144, 196),
                               skin::rgb(255, 170, 130), skin::rgb(164, 146, 232), skin::rgb(226, 196, 130), skin::rgb(222, 110, 168)};
constexpr ImVec4 soundTone = skin::rgb(244, 214, 226), onceTone = skin::rgb(196, 160, 204), loopTone = skin::rgb(255, 205, 92), holdTone = skin::rgb(250, 140, 170),
                 eventTone = skin::rgb(255, 176, 150), lockTone = skin::rgb(214, 170, 255), lockReachTone = skin::rgb(160, 214, 255),
                 faceTone = skin::rgb(255, 224, 168), cameraTone = skin::rgb(170, 220, 236);

std::size_t pickedRole() {
    const auto& draft = studio().draft;
    if (chosen.kind == Kind::role && chosen.index < draft.roles.size()) return chosen.index;
    if (chosen.kind == Kind::clip && chosen.index < draft.clips.size()) return static_cast<std::size_t>(draft.clips[chosen.index].role);
    if (chosen.kind == Kind::face && chosen.index < draft.expressions.size()) return static_cast<std::size_t>(draft.expressions[chosen.index].role);
    return 0;
}

float playhead() {
    const auto& s = studio();
    return s.scene.open ? static_cast<float>(s.scene.time) : 0.f;
}

// Where an edge lands when it comes near something worth meeting.
float snap(float value, const Pack& pack, const void* self) {
    if (ImGui::GetIO().KeyAlt) return value;
    const float reach = 7.f / pps();
    float best = value, distance = reach;
    const auto meet = [&](float at) {
        if (std::abs(at - value) < distance) {
            distance = std::abs(at - value);
            best = at;
        }
    };
    meet(0.f);
    meet(playhead());
    for (const auto& clip : pack.clips)
        if (&clip != self) {
            meet(clip.start);
            meet(clip.start + clip.length);
        }
    for (const auto& item : pack.sounds)
        if (&item != self) {
            meet(item.start);
            meet(item.start + item.length);
        }
    for (const auto& section : pack.sections)
        if (&section != self) meet(section.end);
    return best;
}

float pps() { return zoomAtOne * studio().scale; }

struct Canvas {
    ImVec2 origin;
    float left, width;
    float x(float seconds) const { return left + (seconds - scroll) * pps(); }
    float seconds(float px) const { return (px - left) / pps() + scroll; }
};

// A box on the timeline. Returns true while something about it changes; `start` and `length` follow the mouse.
bool box(const Canvas& c, const char* id, float y, float height, float& start, float& length, const ImVec4& colour, const char* label, bool selected,
         bool& clicked, const void* self, bool trimStart = true, float* in = nullptr, float speed = 1.f) {
    auto* draw = ImGui::GetWindowDrawList();
    const float x0 = c.x(start), x1 = (std::max)(c.x(start + length), x0 + 4.f);
    clicked = false;
    if (x1 < c.left || x0 > c.left + c.width) return false;
    ImGui::SetCursorScreenPos({(std::max)(x0, c.left), y});
    ImGui::InvisibleButton(id, {(std::max)(4.f, (std::min)(x1, c.left + c.width) - (std::max)(x0, c.left)), height});
    const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    static int mode = 0;  // 1 move, 2 start, 3 end
    static float fromStart = 0, fromLength = 0, fromIn = 0;
    const float edge = (std::min)(7.f, (x1 - x0) * .3f);
    const float mouse = ImGui::GetIO().MousePos.x;
    const bool onStart = trimStart && mouse < x0 + edge, onEnd = mouse > x1 - edge;
    if (hovered && (onStart || onEnd)) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    bool changed = false;
    if (ImGui::IsItemActivated()) {
        clicked = true;
        mode = onStart ? 2 : onEnd ? 3 : 1;
        fromStart = start;
        fromLength = length;
        fromIn = in ? *in : 0.f;
        studio().remember();
    }
    if (active && ImGui::IsMouseDragging(0, 3.f)) {
        const float moved = ImGui::GetMouseDragDelta(0, 3.f).x / pps();
        const auto& pack = studio().draft;
        if (mode == 1) {
            float to = (std::max)(0.f, fromStart + moved);
            const float begin = snap(to, pack, self), finish = snap(to + fromLength, pack, self) - fromLength;
            to = std::abs(begin - to) <= std::abs(finish - to) && begin != to ? begin : finish != to ? finish : begin;
            changed = to != start;
            start = (std::max)(0.f, to);
        } else if (mode == 2) {
            const float end = fromStart + fromLength;
            float to = std::clamp(snap(fromStart + moved, pack, self), 0.f, end - .05f);
            if (in) to = (std::max)(to, fromStart - fromIn / speed);
            changed = to != start;
            start = to;
            length = end - to;
            if (in) *in = (std::max)(0.f, fromIn + (to - fromStart) * speed);
        } else {
            const float to = (std::max)(.05f, snap(fromStart + fromLength + moved, pack, self) - fromStart);
            changed = to != length;
            length = to;
        }
    }
    draw->PushClipRect({c.left, y}, {c.left + c.width, y + height}, true);
    skin::block(draw, {x0, y + 1}, {x1, y + height - 1}, colour, selected);
    if (label && *label) {
        draw->PushClipRect({x0 + 5, y}, {x1 - 4, y + height}, true);
        draw->AddText({(std::max)(x0, c.left) + 6, y + (height - ImGui::GetFontSize()) * .5f}, textColour, label);
        draw->PopClipRect();
    }
    draw->PopClipRect();
    return changed;
}

// Items laid out left to right, onto a new line when the next would run past the right edge: rows that fit a window
// of any width, at any interface size.
struct Flow {
    bool fresh = true;  // the next item starts a line of its own
    // Before an item `width` wide.
    void place(float width) {
        if (fresh) {
            fresh = false;
            return;
        }
        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right) ImGui::SameLine();
    }
    // The next item starts a new line.
    void line() { fresh = true; }
};

void addMenu(Flow& flow) {
    auto& s = studio();
    const auto item = [&] { return library::Item{s.chosen, s.draft}; };
    const float at = playhead();
    flow.place(skin::buttonWidth("+ Animation"));
    if (skin::button("+ Animation")) {
        const int role = static_cast<int>(pickedRole());
        pickFiles(L"Add an animation", L"Animations (FBX, GLB, glTF, VMD, VPD, Skyrim HKX)", L"*.fbx;*.glb;*.gltf;*.vmd;*.vpd;*.hkx", false, [=](auto files) {
            if (files.empty() || studio().chosen.empty()) return;
            auto& now = studio();
            now.save();
            now.start("Importing " + mmdName(files[0], true),
                [item = library::Item{now.chosen, now.draft}, file = files[0], role, at] { return library::addAnimation(item, file, role, at); });
        });
    }
    tip("Added at the playhead, to the selected character.");
    flow.place(skin::buttonWidth("+ Game clip"));
    if (skin::button("+ Game clip")) ImGui::OpenPopup("clips");
    if (ImGui::BeginPopup("clips")) {
        ImGui::SetNextItemWidth(420.f * s.scale);
        inputText("##find", clipSearch, "Search the game's own animations, such as: phw dance");
        if (clipSearch != clipSearched && clipSearch.size() > 2) {
            clipSearched = clipSearch;
            clipResults = stage::findGameClips(clipSearch, 200);
        }
        if (ImGui::BeginChild("results", {420.f * s.scale, 260.f * s.scale}, ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened))
            for (const auto& path : clipResults) {
                const auto name = path.substr(path.rfind('/') + 1);
                if (ImGui::Selectable((name + "##" + path).c_str()) && !s.busy()) {
                    s.save();
                    s.start("Adding " + name, [it = item(), path, role = static_cast<int>(pickedRole()), at] { return library::addGameClip(it, path, role, at); });
                    ImGui::CloseCurrentPopup();
                }
            }
        ImGui::EndChild();
        ImGui::EndPopup();
    }
    flow.place(skin::buttonWidth("+ Sound"));
    if (skin::button("+ Sound"))
        pickFiles(L"Add a sound", L"Sounds (WAV, MP3, M4A, AAC, WMA, FLAC)", sound::fileFilter, false, [=](auto files) {
            if (files.empty() || studio().chosen.empty()) return;
            auto& now = studio();
            now.save();
            now.start("Adding " + files[0].filename().u8string(),
                [item = library::Item{now.chosen, now.draft}, file = files[0], at] { return library::addSound(item, file, at); });
        });
    flow.place(skin::buttonWidth("+ Action"));
    if (skin::button("+ Action")) {
        s.remember();
        Event event;
        event.role = static_cast<int>(pickedRole());
        event.time = at;
        event.action = "part.hide";
        event.label = "Action";
        s.draft.events.push_back(event);
        chosen = {Kind::event, s.draft.events.size() - 1};
        s.changed();
    }
    tip("Change an outfit, hide a part, or anything another mod offers, at the playhead.");
    flow.place(skin::buttonWidth("+ Expression"));
    if (skin::button("+ Expression")) {
        s.remember();
        Expression face;
        face.role = static_cast<int>(pickedRole());
        face.start = at;
        face.length = 2.f;
        s.draft.expressions.push_back(face);
        chosen = {Kind::face, s.draft.expressions.size() - 1};
        s.changed();
    }
    tip("A face for the selected character at the playhead: smiling, angry, eyes closed, mouth open... at a strength, fading in "
        "and out. Expressions that overlap add together.");
    flow.place(skin::buttonWidth("+ Section"));
    if (skin::button("+ Section")) {
        s.remember();
        auto& sections = s.draft.sections;
        const float end = (std::max)(s.draft.duration(), .2f);
        if (sections.empty()) {
            // The playhead divides the scene; at the very start or end the whole scene is one section.
            if (at > .1f && at < end - .1f) sections.push_back({"Section 1", 0.f, at});
            sections.push_back({"Section " + std::to_string(sections.size() + 1), sections.empty() ? 0.f : at, end});
        } else {
            const auto inside = std::find_if(sections.begin(), sections.end(), [&](const Section& x) { return at > x.start + .1f && at < x.end - .1f; });
            if (inside != sections.end()) {
                auto second = *inside;
                second.start = at;
                second.mode = Section::Mode::once;
                second.name = "Section " + std::to_string(sections.size() + 1);
                inside->end = at;
                sections.insert(inside + 1, second);
            } else sections.push_back({"Section " + std::to_string(sections.size() + 1), sections.back().end, sections.back().end + 4.f});
        }
        s.changed();
    }
    tip("Splits the timeline at the playhead. A section can loop or hold until its button is pressed.");
    flow.place(skin::buttonWidth("+ Shot"));
    if (skin::button("+ Shot")) {
        s.remember();
        Shot shot;
        std::array<float, 3> eye{}, forward{}, up{};
        const bool here = s.scene.open && camera::view(eye, forward, up) && stage::shotFromView(eye, forward, shot);
        shot.name = "Shot " + std::to_string(s.draft.shots.size() + 1);
        shot.start = at;
        shot.length = 4.f;
        s.draft.shots.push_back(shot);
        chosen = {Kind::shot, s.draft.shots.size() - 1};
        s.changed();
        s.say(here ? "The shot stands where the camera is, looking at who is in front of it."
                   : "The shot stands in front of the first character. Play the scene, fly the camera, and press Stand here to move it.");
    }
    tip("A camera placed in the scene at the playhead, standing where the free camera is now and looking at whoever is in front "
        "of it. It can stand still, or follow someone and keep them in view, and cut or glide in.");
    flow.place(skin::buttonWidth("+ Object"));
    if (skin::button("+ Object")) {
        s.remember();
        Attachment a;
        a.role = a.other = static_cast<int>(pickedRole());
        a.start = at;
        a.length = 3.f;
        s.draft.attachments.push_back(a);
        chosen = {Kind::object, s.draft.attachments.size() - 1};
        s.changed();
    }
    tip("Something the character carries - the sword on the hip, the shield on the back, what a hand holds - put in a hand or "
        "on any part of them or of someone else, from the playhead: a sword drawn, a shield taken up, a weapon handed over. "
        "It starts as the sword on their left hip going to their right hand.");
    flow.place(skin::buttonWidth("+ Effect"));
    if (skin::button("+ Effect")) ImGui::OpenPopup("effects");
    tip("Something done to the whole picture from the playhead: a fade to black or white and back, a flash, colour drained or "
        "heightened, a tint, a blur, the focus held on a part of someone, film bars. F.A.P.S's own windows stay as they are.");
    if (ImGui::BeginPopup("effects")) {
        for (const auto& preset : effectPresets())
            if (ImGui::Selectable(preset.name)) {
                s.remember();
                Effect e = preset.effect;
                e.start = at;
                e.role = static_cast<int>(pickedRole());
                s.draft.effects.push_back(e);
                chosen = {Kind::effect, s.draft.effects.size() - 1};
                s.changed();
            }
        ImGui::EndPopup();
    }
    flow.place(skin::buttonWidth("+ Lock"));
    if (skin::button("+ Lock")) {
        s.remember();
        Lock lock;
        lock.role = static_cast<int>(pickedRole());
        lock.other = s.draft.roles.size() > 1 ? (lock.role == 0 ? 1 : 0) : lock.role;
        if (lock.other == lock.role) lock.otherPart = "hips";
        lock.start = at;
        lock.length = 2.f;
        s.draft.locks.push_back(lock);
        chosen = {Kind::lock, s.draft.locks.size() - 1};
        s.changed();
    }
    tip("Holds two body parts together at the playhead: a hand on a wrist, two palms, a hand on a hip. It fits every body.");
    flow.place(skin::buttonWidth("Find holds"));
    ImGui::BeginDisabled(s.draft.roles.size() < 2);
    if (skin::button("Find holds")) {
        stage::Motions motions;
        motions.folder(s.chosen);
        auto found = findHolds(s.draft, [&](const std::string& name) { return motions.get(name); });
        std::size_t added = 0;
        s.remember();
        for (auto& lock : found) {
            const bool known = std::any_of(s.draft.locks.begin(), s.draft.locks.end(), [&](const Lock& l) {
                return l.role == lock.role && l.part == lock.part && l.other == lock.other && l.otherPart == lock.otherPart &&
                       l.start < lock.start + lock.length && lock.start < l.start + l.length;
            });
            if (known) continue;
            s.draft.locks.push_back(std::move(lock));
            ++added;
        }
        if (added) s.changed();
        s.say(added ? "Found " + std::to_string(added) + (added == 1 ? " hold." : " holds.") : std::string("No holds found that are not locked already."));
    }
    ImGui::EndDisabled();
    tip("Looks through the animations for hands and feet that rest on a partner, and locks each one, so it holds whatever the bodies.");
    ImGui::BeginDisabled(s.draft.roles.size() >= 8);
    flow.place(skin::buttonWidth("+ Character"));
    if (skin::button("+ Character")) {
        s.remember();
        s.draft.roles.push_back({"Character " + std::to_string(s.draft.roles.size() + 1), .8f * s.draft.roles.size()});
        chosen = {Kind::role, s.draft.roles.size() - 1};
        s.changed();
        s.fillCast();
    }
    ImGui::EndDisabled();
}

// Whether a clip lies over the character's other animation (an MMD hand pose or head turn): read once per motion of the
// pack shown.
bool overlayClip(const Clip& clip) {
    static std::filesystem::path folder;
    static std::map<std::string, bool> known;
    auto& s = studio();
    if (folder != s.chosen) {
        folder = s.chosen;
        known.clear();
    }
    const auto found = known.find(clip.motion);
    if (found != known.end()) return found->second;
    stage::Motions motions;
    motions.folder(folder);
    const auto* motion = motions.get(clip.motion);
    return known[clip.motion] = motion && motion->overlays();
}

// What a carrying bone or spot is called, as a place on someone.
std::string partLabel(const std::string& id) {
    if (const int carry = carryIndex(id); carry >= 0) return carryInfo(carry).label;
    if (const int spot = spotIndex(id); spot >= 0) return spotInfo(spot).label;
    return id;
}
std::string describeAttachment(const Pack& d, const Attachment& a) {
    const auto name = [&](int role) { return role >= 0 && role < static_cast<int>(d.roles.size()) ? d.roles[static_cast<std::size_t>(role)].name : std::string("?"); };
    return name(a.role) + ": " + partLabel(a.object) + " to " + (a.other == a.role ? std::string("their") : name(a.other) + "'s") + " " + partLabel(a.to);
}

void removeChosen() {
    auto& s = studio();
    auto& d = s.draft;
    const auto erase = [&](auto& list) {
        if (chosen.index >= list.size()) return;
        s.remember();
        list.erase(list.begin() + static_cast<std::ptrdiff_t>(chosen.index));
        if (chosen.kind == Kind::section)
            for (auto& event : d.events) {
                if (event.section == static_cast<int>(chosen.index)) event.section = -1;
                else if (event.section > static_cast<int>(chosen.index)) --event.section;
            }
        if (chosen.kind == Kind::role) {
            const int gone = static_cast<int>(chosen.index);
            d.locks.erase(std::remove_if(d.locks.begin(), d.locks.end(), [&](const Lock& l) { return l.role == gone || l.other == gone; }), d.locks.end());
            for (auto& l : d.locks) {
                if (l.role > gone) --l.role;
                if (l.other > gone) --l.other;
            }
            d.clips.erase(std::remove_if(d.clips.begin(), d.clips.end(), [&](const Clip& c) { return c.role == gone; }), d.clips.end());
            d.events.erase(std::remove_if(d.events.begin(), d.events.end(), [&](const Event& e) { return e.role == gone; }), d.events.end());
            d.expressions.erase(std::remove_if(d.expressions.begin(), d.expressions.end(), [&](const Expression& e) { return e.role == gone; }),
                                d.expressions.end());
            for (auto& c : d.clips) if (c.role > gone) --c.role;
            for (auto& e : d.events) if (e.role > gone) --e.role;
            for (auto& e : d.expressions) if (e.role > gone) --e.role;
            for (auto& c : d.cameras) if (c.role >= gone && c.role > 0) --c.role;
            d.attachments.erase(std::remove_if(d.attachments.begin(), d.attachments.end(),
                                               [&](const Attachment& a) { return a.role == gone || a.other == gone; }),
                                d.attachments.end());
            for (auto& a : d.attachments) {
                if (a.role > gone) --a.role;
                if (a.other > gone) --a.other;
            }
            // A focus on the character who went falls on the first.
            for (auto& e : d.effects) {
                if (e.role == gone) e.role = 0;
                else if (e.role > gone) --e.role;
            }
            // A shot on the character who went stands where it was in the scene's own terms: fixed, at the first's place.
            for (auto& shot : d.shots)
                for (auto* point : {&shot.eye, &shot.target}) {
                    if (point->role == gone) point->role = -1;
                    else if (point->role > gone) --point->role;
                }
            if (chosen.index < s.cast.size()) s.cast.erase(s.cast.begin() + gone);
        }
        chosen = {};
        s.changed();
    };
    switch (chosen.kind) {
    case Kind::clip: erase(d.clips); break;
    case Kind::sound: erase(d.sounds); break;
    case Kind::camera: erase(d.cameras); break;
    case Kind::shot: erase(d.shots); break;
    case Kind::object: erase(d.attachments); break;
    case Kind::effect: erase(d.effects); break;
    case Kind::event: erase(d.events); break;
    case Kind::lock: erase(d.locks); break;
    case Kind::face: erase(d.expressions); break;
    case Kind::section: erase(d.sections); break;
    case Kind::role: if (d.roles.size() > 1) erase(d.roles); break;
    default: break;
    }
}

// An edited value: remembered once for undo when it starts changing. Its fields flow along rows that wrap.
struct Edit {
    Flow& flow;
    bool changed = false;
    explicit Edit(Flow& rows) : flow(rows) {}
    void watch() {
        if (ImGui::IsItemActivated()) studio().remember();
    }
    // A label and its field, kept together: labels come first, so a row reads left to right.
    std::string lead(const char* label, float width) {
        const float s = studio().scale, field = width * s, gap = 5.f * s;
        flow.place(ImGui::CalcTextSize(label, nullptr, true).x + gap + field);
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", label);
        ImGui::SameLine(0.f, gap);
        ImGui::SetNextItemWidth(field);
        return std::string("##") + label;
    }
    void slider(const char* label, float& value, float low, float high, const char* format) {
        const auto id = lead(label, 140.f);
        changed |= ImGui::SliderFloat(id.c_str(), &value, low, high, format);
        watch();
    }
    void drag(const char* label, float& value, float step, float low, float high, const char* format) {
        const auto id = lead(label, 84.f);
        changed |= ImGui::DragFloat(id.c_str(), &value, step, low, high, format, ImGuiSliderFlags_AlwaysClamp);
        watch();
    }
    void check(const char* label, bool& value, const char* help = nullptr) {
        flow.place(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(label, nullptr, true).x);
        if (ImGui::Checkbox(label, &value)) changed = true;
        watch();
        if (help) tip(help);
    }
    void text(const char* label, std::string& value, float width = 170.f, const char* hint = nullptr) {
        const auto id = lead(label, width);
        changed |= inputText(id.c_str(), value, hint);
        watch();
    }
    // A note in the row.
    void note(const ImVec4& colour, const char* text) {
        flow.place(ImGui::CalcTextSize(text).x);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(colour, "%s", text);
    }
    // The fields after this start a new row.
    void row() { flow.line(); }
};

// Moving and turning a carried object as the camera sees it, by these steps a press (held, a button repeats). They need
// the scene playing or paused with the free camera, which says which way is left and the part's turn this moment.
float nudgeMove = .02f, nudgeTurn = 15.f;
void nudgePad(Edit& e, Attachment& x) {
    auto& s = studio();
    std::array<float, 3> eye{}, forward{}, up{}, right{}, place{};
    std::array<float, 4> part{};
    const bool live = s.scene.open && camera::view(eye, forward, up, right) && stage::attachmentPart(x, place, part);
    const auto scaled = [](std::array<float, 3> v, float k) {
        for (auto& f : v) f *= k;
        return v;
    };
    const auto press = [&](const char* label, const char* help) {
        e.flow.place(skin::buttonWidth(label));
        ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
        const bool pressed = skin::button(label);
        ImGui::PopItemFlag();
        if (live && ImGui::IsItemActivated()) s.remember();
        tip(help);
        if (pressed && !live) s.say("Play or pause the scene with the free camera on to move it as you see it.", true);
        return pressed && live;
    };
    const auto move = [&](const std::array<float, 3>& way) {
        nudgeAttachment(x, part, scaled(way, nudgeMove), {0, 0, 0, 1});
        e.changed = true;
    };
    const auto turn = [&](const std::array<float, 3>& from, const std::array<float, 3>& to) {
        nudgeAttachment(x, part, {0, 0, 0}, turnTowards(from, to, nudgeTurn));
        e.changed = true;
    };
    const auto back = scaled(forward, -1.f), left = scaled(right, -1.f), down = scaled(up, -1.f);
    e.note(skin::quiet, "Move as you see it:");
    if (press("Left", "Moves it left as the camera sees it. Hold to keep moving.")) move(left);
    if (press("Right", "Moves it right as the camera sees it. Hold to keep moving.")) move(right);
    if (press("Up", "Moves it up the screen. Hold to keep moving.")) move(up);
    if (press("Down", "Moves it down the screen. Hold to keep moving.")) move(down);
    if (press("Nearer", "Moves it toward the camera. Hold to keep moving.")) move(back);
    if (press("Farther", "Moves it away from the camera. Hold to keep moving.")) move(forward);
    {
        const auto id = e.lead("by", 70.f);
        ImGui::DragFloat(id.c_str(), &nudgeMove, .001f, .001f, .5f, "%.3f m", ImGuiSliderFlags_AlwaysClamp);
    }
    e.row();
    e.note(skin::quiet, "Turn as you see it:");
    if (press("Turn left", "Turns its side facing the camera to the left, about its own place.")) turn(back, left);
    if (press("Turn right", "Turns its side facing the camera to the right, about its own place.")) turn(back, right);
    if (press("Tip toward", "Tips its top toward the camera.")) turn(up, back);
    if (press("Tip away", "Tips its top away from the camera.")) turn(up, forward);
    if (press("Roll left", "Rolls it anticlockwise as you see it.")) turn(up, left);
    if (press("Roll right", "Rolls it clockwise as you see it.")) turn(up, right);
    {
        const auto id = e.lead("by ", 70.f);
        ImGui::DragFloat(id.c_str(), &nudgeTurn, .5f, 1.f, 180.f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
    }
    e.row();
}

// How long a stage takes to play at its speed, in real seconds.
float playedLength(const Section& x) {
    const float span = x.end - x.start;
    float total = 0.f;
    constexpr int steps = 200;
    for (int i = 0; i < steps; ++i) total += span / steps / x.speedAt((i + .5f) / steps);
    return total;
}

// The stage's speed curve: across, the stage from start to end; up, how fast. Drag a point; double-click to add one;
// right-click one to take it away.
void curveEditor(Section& x, bool& changed) {
    auto& s = studio();
    const ImVec2 size{360.f * s.scale, 96.f * s.scale};
    constexpr float low = .1f, high = 2.5f;
    ImGui::BeginGroup();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Speed curve");
    for (const auto& preset : Section::presets()) {
        ImGui::SameLine();
        if (skin::button(preset.name)) {
            s.remember();
            x.curve = preset.keys;
            changed = true;
        }
    }
    tip("Even plays the stage at one speed. Build up starts slow and ends fast, Wind down the other way, and Swell speeds up in the middle.");
    auto* draw = ImGui::GetWindowDrawList();
    const auto at = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("curve", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered();
    const auto px = [&](float along) { return at.x + along * size.x; };
    const auto py = [&](float speed) { return at.y + size.y * (1.f - (speed - low) / (high - low)); };
    const auto mouse = ImGui::GetIO().MousePos;
    const auto alongOf = [&](float x0) { return std::clamp((x0 - at.x) / size.x, 0.f, 1.f); };
    const auto speedOf = [&](float y0) { return std::clamp(low + (1.f - (y0 - at.y) / size.y) * (high - low), low, 4.f); };
    draw->AddRectFilled(at, {at.x + size.x, at.y + size.y}, IM_COL32(44, 12, 52, 255), 6.f * s.scale);
    for (const float v : {.5f, 1.f, 1.5f, 2.f}) {
        draw->AddLine({at.x, py(v)}, {at.x + size.x, py(v)}, v == 1.f ? IM_COL32(206, 172, 212, 140) : lineColour);
        char label[8];
        std::snprintf(label, sizeof label, "%.1fx", v);
        draw->AddText({at.x + 3, py(v) - ImGui::GetFontSize()}, quietColour, label);
    }
    for (const float u : {.25f, .5f, .75f}) draw->AddLine({px(u), at.y}, {px(u), at.y + size.y}, lineColour);
    // The shape, as played: the stage's speed times the curve.
    ImVec2 last{};
    for (int i = 0; i <= 120; ++i) {
        const float u = i / 120.f;
        const ImVec2 point{px(u), py((std::min)(high, x.speedAt(u)))};
        if (i) draw->AddLine(last, point, playColour, 2.f);
        last = point;
    }
    static int dragging = -1;
    int under = -1;
    for (std::size_t k = 0; k < x.curve.size(); ++k) {
        const ImVec2 point{px(x.curve[k].at), py((std::min)(high, x.curve[k].speed * x.speed))};
        const bool onIt = std::abs(point.x - mouse.x) < 8.f * s.scale && std::abs(point.y - mouse.y) < 8.f * s.scale;
        if (onIt && hovered) under = static_cast<int>(k);
        draw->AddCircleFilled(point, (onIt || dragging == static_cast<int>(k) ? 6.f : 4.5f) * s.scale, IM_COL32(255, 241, 232, 255));
    }
    const float scaleBy = (std::max)(.1f, x.speed);
    if (hovered && ImGui::IsMouseDoubleClicked(0) && under < 0) {
        s.remember();
        if (x.curve.empty()) x.curve = {{0.f, 1.f}, {1.f, 1.f}};
        x.curve.push_back({alongOf(mouse.x), speedOf(mouse.y) / scaleBy});
        std::stable_sort(x.curve.begin(), x.curve.end(), [](const Section::Key& a, const Section::Key& b) { return a.at < b.at; });
        changed = true;
    } else if (ImGui::IsItemActivated() && ImGui::IsMouseClicked(0) && under >= 0) {
        s.remember();
        dragging = under;
    }
    if (hovered && under >= 0 && ImGui::IsMouseClicked(1)) {
        s.remember();
        x.curve.erase(x.curve.begin() + under);
        if (x.curve.size() == 1) x.curve.clear();
        changed = true;
        dragging = -1;
    }
    if (dragging >= 0 && dragging < static_cast<int>(x.curve.size()) && ImGui::IsMouseDown(0)) {
        auto& key = x.curve[static_cast<std::size_t>(dragging)];
        const float before = dragging > 0 ? x.curve[static_cast<std::size_t>(dragging - 1)].at + .01f : 0.f;
        const float after = dragging + 1 < static_cast<int>(x.curve.size()) ? x.curve[static_cast<std::size_t>(dragging + 1)].at - .01f : 1.f;
        key.at = std::clamp(alongOf(mouse.x), before, (std::max)(before, after));
        key.speed = std::clamp(speedOf(mouse.y) / scaleBy, .1f, 4.f);
        changed = true;
    } else dragging = -1;
    if (hovered) tip("Drag a point to change how fast this part of the stage plays. Double-click to add a point; right-click one to take it away.");
    ImGui::EndGroup();
}

// The selection's own controls, below the lanes. Every row wraps to the room there is; the area scrolls when they need
// more height than it has.
void properties() {
    auto& s = studio();
    auto& d = s.draft;
    Flow flow;
    Edit e(flow);
    const auto roleBox = [&](const char* label, int& role, float width) {
        const auto id = e.lead(label, width);
        if (ImGui::BeginCombo(id.c_str(), d.roles[static_cast<std::size_t>(role)].name.c_str())) {
            for (std::size_t i = 0; i < d.roles.size(); ++i)
                if (ImGui::Selectable((d.roles[i].name + "##" + std::to_string(i)).c_str(), static_cast<int>(i) == role)) {
                    s.remember();
                    role = static_cast<int>(i);
                    e.changed = true;
                }
            ImGui::EndCombo();
        }
    };
    if (chosen.kind == Kind::clip && chosen.index < d.clips.size()) {
        auto& c = d.clips[chosen.index];
        e.text("Name", c.name);
        roleBox("Character", c.role, 150.f);
        if (overlayClip(c)) {
            e.row();
            e.note(skin::quiet, "Lies over the character's other animation and moves only the parts it keys: fingers, hands, arms or head.");
            e.row();
        }
        e.check("Loop", c.loop);
        e.check("Stay in place", c.inPlace, "Takes steady travel out, so a walk walks on the spot.");
        e.check("Shared space", c.shared, "Stands where the file puts them, so characters animated together stay together.");
        e.row();
        e.drag("Starts", c.start, .01f, 0, 7200, "%.2f s");
        e.drag("Lasts", c.length, .01f, .05f, 7200, "%.2f s");
        e.drag("From", c.in, .01f, 0, 7200, "%.2f s");
        e.drag("Speed", c.speed, .005f, .05f, 8, "%.2fx");
        e.drag("Blend in", c.blendIn, .01f, 0, 10, "%.2f s");
        e.drag("out", c.blendOut, .01f, 0, 10, "%.2f s");
        e.row();
        e.drag("Left", c.x, .005f, -50, 50, "%.2f m");
        e.drag("Back", c.z, .005f, -50, 50, "%.2f m");
        e.drag("Turn", c.yaw, .5f, -360, 360, "%.0f deg");
        e.drag("Height", c.lift, .005f, -5, 5, "%.2f m");
        e.check("Floor", c.floor, "Whatever holds the body up in the animation - feet, hands, knees, back - meets the floor here.");
        e.check("Contacts", c.contacts, "Hands keep touching what they touch: their own body and their partner.");
        e.check("Clearance", c.clearance, "Arms and thighs stay out of a fuller body.");
    } else if (chosen.kind == Kind::sound && chosen.index < d.sounds.size()) {
        auto& x = d.sounds[chosen.index];
        e.text("Name", x.name);
        e.slider("Volume", x.volume, 0, 2, "%.2f");
        e.check("Loop", x.loop);
        e.check("Keeps the time", x.clock, "The animation follows this sound exactly. Use it for the music.");
        e.check("Plays through loops", x.through, "Goes on when a section loops, instead of starting again with it.");
        e.row();
        e.drag("Starts", x.start, .01f, 0, 7200, "%.2f s");
        e.drag("Lasts", x.length, .01f, .02f, 7200, "%.2f s");
        e.drag("From", x.in, .01f, 0, 7200, "%.2f s");
        // MMD's music offset: the song against a dance that starts at 0, in MMD's frames. Later is above 0; below 0
        // the song starts that far in.
        float frames = std::round((x.start - x.in) * 30.f);
        const bool before = e.changed;
        e.changed = false;
        e.drag("Offset", frames, .25f, -216000, 216000, "%+.0f frames");
        if (e.changed) {
            x.start = (std::max)(0.f, frames) / 30.f;
            x.in = (std::max)(0.f, -frames) / 30.f;
        }
        e.changed |= before;
        tip("The music against the dance in MMD's frames, 30 a second: 0 starts the song with the dance's first frame, as MMD "
            "does; above 0 starts it that many frames later; below 0 starts that far into the song.");
    } else if (chosen.kind == Kind::object && chosen.index < d.attachments.size()) {
        auto& x = d.attachments[chosen.index];
        roleBox("Carried by", x.role, 150.f);
        {
            const auto id = e.lead("Object", 210.f);
            if (ImGui::BeginCombo(id.c_str(), partLabel(x.object).c_str())) {
                for (int i = 0; i < carryCount(); ++i)
                    if (ImGui::Selectable(carryInfo(i).label, x.object == carryInfo(i).id)) {
                        s.remember();
                        x.object = carryInfo(i).id;
                        e.changed = true;
                    }
                ImGui::EndCombo();
            }
            tip("The bone the game hangs it on. The player's sword hangs on the left hip and his shield on the upper back; what "
                "a hand holds is on its grip. What each character has where depends on what they carry: an empty bone moves nothing.");
        }
        e.row();
        roleBox("Goes to", x.other, 150.f);
        {
            const auto id = e.lead("on", 210.f);
            if (ImGui::BeginCombo(id.c_str(), partLabel(x.to).c_str())) {
                ImGui::TextDisabled("Where things are carried");
                for (int i = 0; i < carryCount(); ++i)
                    if (ImGui::Selectable(carryInfo(i).label, x.to == carryInfo(i).id)) {
                        s.remember();
                        x.to = carryInfo(i).id;
                        e.changed = true;
                    }
                ImGui::Separator();
                ImGui::TextDisabled("Parts of the body");
                for (int i = 0; i < spCount; ++i)
                    if (ImGui::Selectable((std::string(spotInfo(i).label) + "##spot").c_str(), x.to == spotInfo(i).id)) {
                        s.remember();
                        x.to = spotInfo(i).id;
                        e.changed = true;
                    }
                ImGui::EndCombo();
            }
            tip("A hand's grip holds it as the game holds a drawn weapon. A carrying bone hangs it there as it would hang its own; "
                "a part of the body puts it on that part, turned with it.");
        }
        e.row();
        e.drag("Move X", x.x, .005f, -5, 5, "%.3f m");
        e.drag("Y", x.y, .005f, -5, 5, "%.3f m");
        e.drag("Z", x.z, .005f, -5, 5, "%.3f m");
        e.drag("Turn yaw", x.yaw, .5f, -360, 360, "%.0f deg");
        e.drag("pitch", x.pitch, .5f, -360, 360, "%.0f deg");
        e.drag("roll", x.roll, .5f, -360, 360, "%.0f deg");
        e.drag("Size", x.size, .005f, .1f, 5.f, "%.2fx");
        tip("How big it is drawn: 1 as the game draws it.");
        flow.place(skin::buttonWidth("Reset"));
        if (skin::button("Reset")) {
            s.remember();
            x.x = x.y = x.z = 0.f;
            x.yaw = x.pitch = x.roll = 0.f;
            x.size = 1.f;
            e.changed = true;
        }
        tip("Back to where the part holds it, unturned, at its own size.");
#ifndef FAPS_RELEASE
        // Dev builds: physics off pins the item (game/objects.h), which release builds leave out (the World objects work).
        e.check("Physics", x.physics,
                "On: it sways and swings with the game's own physics as it moves. Off: fixed to the part it goes to, "
                "exactly still against it - a held weapon, a pin, a clip.");
#endif
        e.row();
        nudgePad(e, x);
        e.drag("Starts", x.start, .01f, 0, 7200, "%.2f s");
        e.drag("Lasts", x.length, .01f, .05f, 7200, "%.2f s");
        e.drag("Blend in", x.blendIn, .01f, 0, 10, "%.2f s");
        e.drag("out", x.blendOut, .01f, 0, 10, "%.2f s");
        e.text("Label", x.label, 170.f, describeAttachment(d, x).c_str());
        e.row();
        e.note(skin::quiet, "Move X, Y, Z and the turns are in that part's own axes. Pause where it shows and move it as you see it; "
                            "another block of the same object later on carries it on from there.");
    } else if (chosen.kind == Kind::effect && chosen.index < d.effects.size()) {
        auto& x = d.effects[chosen.index];
        {
            const auto id = e.lead("Effect", 200.f);
            const int kind = (std::max)(0, effectIndex(x.kind));
            if (ImGui::BeginCombo(id.c_str(), effectInfo(kind).label)) {
                for (int i = 0; i < effectCount(); ++i)
                    if (ImGui::Selectable(effectInfo(i).label, i == kind) && i != kind) {
                        s.remember();
                        x.kind = effectInfo(i).id;
                        x.amount = effectInfo(i).fallback;
                        e.changed = true;
                    }
                ImGui::EndCombo();
            }
        }
        const auto& info = effectInfo((std::max)(0, effectIndex(x.kind)));
        e.slider(info.amount, x.amount, info.low, info.high, info.format);
        if (info.colour) {
            const auto id = e.lead("Colour", ImGui::GetFrameHeight() / studio().scale);
            if (ImGui::ColorEdit3(id.c_str(), x.colour.data(), ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel)) e.changed = true;
            e.watch();
            for (const auto& [name, value] : {std::pair<const char*, float>{"Black", 0.f}, {"White", 1.f}}) {
                flow.place(skin::buttonWidth(name));
                if (skin::button(name)) {
                    s.remember();
                    x.colour = {value, value, value};
                    e.changed = true;
                }
            }
        }
        if (x.kind == "focus") {
            e.row();
            roleBox("On", x.role, 150.f);
            {
                const auto id = e.lead("part", 170.f);
                const int spot = spotIndex(x.spot);
                if (ImGui::BeginCombo(id.c_str(), spot >= 0 ? spotInfo(spot).label : "Head")) {
                    for (int i = 0; i < spCount; ++i)
                        if (ImGui::Selectable(spotInfo(i).label, i == spot)) {
                            s.remember();
                            x.spot = spotInfo(i).id;
                            e.changed = true;
                        }
                    ImGui::EndCombo();
                }
            }
            e.drag("Sharp within", x.radius, .005f, .02f, 5.f, "%.2f m");
            tip("How far around that part stays sharp, in metres: the picture blurs beyond it, more toward the edges.");
        }
        e.row();
        e.drag("Starts", x.start, .01f, 0, 7200, "%.2f s");
        e.drag("Lasts", x.length, .01f, .05f, 7200, "%.2f s");
        e.drag("Fade in", x.fadeIn, .01f, 0, 60, "%.2f s");
        e.drag("out", x.fadeOut, .01f, 0, 60, "%.2f s");
        e.text("Label", x.label, 170.f, effectName(x).c_str());
        e.row();
        e.note(skin::quiet, x.kind == "focus"
            ? "The focus is where that part shows through the free camera; F.A.P.S cannot see the game's depth, so it blurs by distance on the screen."
            : "Over the game's picture, under F.A.P.S's windows. Effects that overlap add up. Settings > Screen effects turns them all off.");
    } else if (chosen.kind == Kind::shot && chosen.index < d.shots.size()) {
        auto& x = d.shots[chosen.index];
        e.text("Name", x.name);
        e.check("Cue", x.cue, "Plays only when called - a \"Cut to a camera shot\" action (at a stage's trigger, say) or another mod - "
                              "for its length. Off, it plays at its place on the timeline.");
        e.row();
        e.drag("Starts", x.start, .01f, 0, 7200, "%.2f s");
        e.drag("Lasts", x.length, .01f, .05f, 7200, "%.2f s");
        e.drag("Glide in", x.glide, .01f, 0, 30, "%.2f s");
        tip("Seconds it moves over from the view before it, as a crane or a dolly would; 0 cuts straight to it.");
        e.drag("Lag", x.lag, .005f, 0, 5, "%.2f s");
        tip("Seconds it trails what it follows, as a person holding a camera would; 0 keeps exactly with it.");
        // Where it stands and what it looks at: fixed in the scene, or on someone.
        const auto point = [&](const char* label, Shot::Point& p, bool stands) {
            e.row();
            ImGui::PushID(label);
            const auto id = e.lead(label, 150.f);
            const auto who = p.role < 0 ? std::string("A place in the scene") : d.roles[static_cast<std::size_t>(p.role)].name;
            // Offsets mean something else on a character than in the scene: a switch between the two starts from a
            // sensible place - in front of the face, or level with the first character's chest.
            const auto choose = [&](int role) {
                if (role == p.role) return;
                s.remember();
                if ((role < 0) != (p.role < 0)) {
                    if (role >= 0) {
                        p.spot = stands ? "head" : p.spot;
                        p.x = 0.f;
                        p.y = stands ? .1f : 0.f;
                        p.z = stands ? -1.4f : 0.f;
                    } else {
                        p.x = 0.f;
                        p.y = stands ? 1.6f : 1.3f;
                        p.z = stands ? -3.f : 0.f;
                    }
                }
                p.role = role;
                e.changed = true;
            };
            if (ImGui::BeginCombo(id.c_str(), who.c_str())) {
                if (ImGui::Selectable("A place in the scene", p.role < 0)) choose(-1);
                for (std::size_t i = 0; i < d.roles.size(); ++i)
                    if (ImGui::Selectable((d.roles[i].name + "##" + std::to_string(i)).c_str(), static_cast<int>(i) == p.role)) choose(static_cast<int>(i));
                ImGui::EndCombo();
            }
            if (p.role >= 0) {
                const auto spotId = e.lead("at", 120.f);
                const int now = spotIndex(p.spot);
                if (ImGui::BeginCombo(spotId.c_str(), p.spot == "feet" ? "Feet" : now >= 0 ? spotInfo(now).label : "Head")) {
                    if (ImGui::Selectable("Feet", p.spot == "feet")) {
                        s.remember();
                        p.spot = "feet";
                        e.changed = true;
                    }
                    for (int i = 0; i < spCount; ++i)
                        if (ImGui::Selectable(spotInfo(i).label, i == now)) {
                            s.remember();
                            p.spot = spotInfo(i).id;
                            e.changed = true;
                        }
                    ImGui::EndCombo();
                }
            }
            e.drag("Left", p.x, .01f, -200, 200, "%.2f m");
            e.drag("Up", p.y, .01f, -200, 200, "%.2f m");
            e.drag("Back", p.z, .01f, -200, 200, "%.2f m");
            ImGui::PopID();
        };
        point("Stands", x.eye, true);
        tip("Where the camera stands: a fixed place, from the first character's spot (left, up and behind them), or on someone, "
            "from a part of them in their own directions, so it follows them.");
        point("Looks at", x.target, false);
        tip("What it keeps in view: a fixed place, or a part of someone, wherever they go.");
        e.row();
        const auto fromView = [&](Shot& made) {
            std::array<float, 3> eye{}, forward{}, up{};
            if (s.scene.open && camera::view(eye, forward, up) && stage::shotFromView(eye, forward, made)) return true;
            s.say("Play the scene and fly the camera to where you want it first.", true);
            return false;
        };
        flow.place(skin::buttonWidth("Stand here"));
        if (skin::button("Stand here")) {
            Shot made;
            if (fromView(made)) {
                s.remember();
                x.eye = made.eye;
                e.changed = true;
            }
        }
        tip("Puts the camera where the free camera is now, fixed in the scene.");
        flow.place(skin::buttonWidth("Look where I look"));
        if (skin::button("Look where I look")) {
            Shot made;
            if (fromView(made)) {
                s.remember();
                x.target = made.target;
                e.changed = true;
            }
        }
        tip("Makes it look at whoever the free camera looks at now (their head, chest or hips), or at the place ahead.");
        flow.place(skin::buttonWidth("Look through it"));
        if (skin::button("Look through it")) {
            if (!s.scene.open) s.openScene();
            if (!director::cut(std::to_string(chosen.index + 1), x.length)) s.say("Save and play the scene to look through its shots.", true);
        }
        tip("Shows the scene through this shot now, for its length, wherever the timeline is.");
        e.row();
        e.note(skin::quiet, "Films the scene when Settings > Camera shots direct the free camera is on. Moving or looking takes the camera.");
    } else if (chosen.kind == Kind::camera && chosen.index < d.cameras.size()) {
        auto& x = d.cameras[chosen.index];
        e.text("Name", x.name);
        roleBox("Frames", x.role, 150.f);
        tip("The character this MMD camera films: each shot is laid over their body, so a close-up stays on their face whatever their proportions.");
        e.slider("Distance", x.distance, .25f, 4.f, "%.2fx");
        tip("How far the camera stands from what it looks at, as a multiple of the MMD camera's own distance.");
        e.row();
        e.drag("Starts", x.start, .01f, 0, 7200, "%.2f s");
        e.drag("Lasts", x.length, .01f, .05f, 7200, "%.2f s");
        e.drag("From", x.in, .01f, 0, 7200, "%.2f s");
        e.note(skin::quiet, "Plays when Settings > MMD cameras direct the free camera is on.");
    } else if (chosen.kind == Kind::event && chosen.index < d.events.size()) {
        auto& x = d.events[chosen.index];
        const auto list = actions::list();
        const auto current = std::find_if(list.begin(), list.end(), [&](const auto& a) { return a.id == x.action; });
        const auto id = e.lead("Action", 240.f);
        if (ImGui::BeginCombo(id.c_str(), current == list.end() ? (x.action + " (its mod is not loaded)").c_str() : current->label.c_str())) {
            std::string group;
            for (const auto& a : list) {
                if (a.group != group) ImGui::TextDisabled("%s", (group = a.group).c_str());
                if (ImGui::Selectable((a.label + "##" + a.id).c_str(), a.id == x.action)) {
                    s.remember();
                    x.action = a.id;
                    if (x.label == "Action" || x.label.empty()) x.label = a.label;
                    e.changed = true;
                }
                if (!a.available) tip(a.why.c_str());
            }
            ImGui::EndCombo();
        }
        roleBox("Character", x.role, 150.f);
        e.check("Put back after", x.restore, "The change is undone when the scene ends.");
        if (current != list.end() && !current->valueLabel.empty()) {
            e.text(current->valueLabel.c_str(), x.value, 240.f, current->valueHint.c_str());
            // The parts this character really has, from the game.
            const auto actor = x.role >= 0 && static_cast<std::size_t>(x.role) < s.cast.size() ? s.cast[static_cast<std::size_t>(x.role)] : 0;
            if ((x.action == "part.hide" || x.action == "part.show") && actor) {
                flow.place(170.f * s.scale);
                ImGui::SetNextItemWidth(170.f * s.scale);
                if (ImGui::BeginCombo("##partlist", "Their parts")) {
                    for (const auto& part : wardrobe::parts(actor))
                        if (part.group != wardrobe::Group::body && ImGui::Selectable((part.name + "##" + std::to_string(part.key)).c_str(), part.name == x.value)) {
                            s.remember();
                            x.value = part.name;
                            if (x.label == "Action" || x.label.empty() || x.label.rfind("Hide ", 0) == 0 || x.label.rfind("Show ", 0) == 0)
                                x.label = (x.action == "part.hide" ? "Hide " : "Show ") + part.name;
                            e.changed = true;
                        }
                    ImGui::EndCombo();
                }
            }
            if (!current->extraChoices.empty()) {
                const int at = x.extra.empty() ? static_cast<int>(current->extraChoices.size()) - 1 : std::clamp(std::atoi(x.extra.c_str()), 0, static_cast<int>(current->extraChoices.size()) - 1);
                const auto who = e.lead(current->extraLabel.c_str(), 150.f);
                if (ImGui::BeginCombo(who.c_str(), current->extraChoices[static_cast<std::size_t>(at)].c_str())) {
                    for (std::size_t i = 0; i < current->extraChoices.size(); ++i)
                        if (ImGui::Selectable(current->extraChoices[i].c_str(), static_cast<int>(i) == at)) {
                            s.remember();
                            x.extra = std::to_string(i);
                            e.changed = true;
                        }
                    ImGui::EndCombo();
                }
            } else if (!current->extraLabel.empty()) e.text(current->extraLabel.c_str(), x.extra);
        }
        e.text("Label", x.label);
        e.row();
        const auto whenId = e.lead("When", 260.f);
        const auto when = x.section >= 0 && x.section < static_cast<int>(d.sections.size()) ? "When the button of " + d.sections[static_cast<std::size_t>(x.section)].name + " is pressed" : std::string("At a time");
        if (ImGui::BeginCombo(whenId.c_str(), when.c_str())) {
            if (ImGui::Selectable("At a time", x.section < 0)) {
                s.remember();
                x.section = -1;
                e.changed = true;
            }
            for (std::size_t i = 0; i < d.sections.size(); ++i)
                if (d.sections[i].mode != Section::Mode::once && ImGui::Selectable(("When the button of " + d.sections[i].name + " is pressed##" + std::to_string(i)).c_str(), x.section == static_cast<int>(i))) {
                    s.remember();
                    x.section = static_cast<int>(i);
                    e.changed = true;
                }
            ImGui::EndCombo();
        }
        if (x.section < 0) e.drag("Time", x.time, .01f, 0, 7200, "%.2f s");
    } else if (chosen.kind == Kind::lock && chosen.index < d.locks.size()) {
        auto& x = d.locks[chosen.index];
        const auto partBox = [&](const char* label, std::string& part) {
            const auto id = e.lead(label, 150.f);
            const int now = (std::max)(0, spotIndex(part));
            if (ImGui::BeginCombo(id.c_str(), spotInfo(now).label)) {
                for (int i = 0; i < spCount; ++i)
                    if (ImGui::Selectable(spotInfo(i).label, i == now)) {
                        s.remember();
                        part = spotInfo(i).id;
                        e.changed = true;
                    }
                ImGui::EndCombo();
            }
        };
        roleBox("Who", x.role, 130.f);
        partBox("with", x.part);
        roleBox("holds", x.other, 130.f);
        partBox("by", x.otherPart);
        static const char* const movers[]{"the second leads, the first follows", "the first leads, the second follows", "they meet half way",
                                          "neither moves, only spacing"};
        int mover = static_cast<int>(x.mover);
        const auto moverId = e.lead("and", 230.f);
        if (ImGui::Combo(moverId.c_str(), &mover, movers, 4)) {
            s.remember();
            x.mover = static_cast<Lock::Mover>(mover);
            e.changed = true;
        }
        tip("Who leads. The one who follows has that part of their body taken over: its arm, leg, neck or body goes wherever the "
            "leader's part goes, every moment, instead of where its own animation would put it.");
        if (s.scene.open && chosen.index < s.scene.lockGaps.size()) {
            const float gap = s.scene.lockGaps[chosen.index];
            char text[64];
            if (std::isnan(gap)) e.note(skin::quiet, "Not holding at this moment.");
            else {
                std::snprintf(text, sizeof text, "Holding: %.0f mm apart", gap * 1000.f);
                e.note(std::abs(gap - x.gap) < .015f ? skin::good : skin::bad, text);
            }
        }
        e.row();
        e.drag("Starts", x.start, .01f, 0, 7200, "%.2f s");
        e.drag("Lasts", x.length, .01f, .05f, 7200, "%.2f s");
        e.drag("Blend in", x.blendIn, .01f, 0, 10, "%.2f s");
        e.drag("out", x.blendOut, .01f, 0, 10, "%.2f s");
        e.slider("Strength", x.strength, 0, 1, "%.2f");
        e.slider("Body gives", x.give, 0, 1, "%.2f");
        tip("Once the held arm or leg reaches the end of its range, how much the rest of the body goes with it. 0: the limb "
            "stops there. 1: the collarbone and back bend as a person's would; someone lying down arches, hips lifting, "
            "when a leg is lifted over them.");
        e.row();
        float gapMm = x.gap * 1000.f;
        const auto gapId = e.lead("Gap", 84.f);
        if (ImGui::DragFloat(gapId.c_str(), &gapMm, .5f, -100.f, 500.f, "%.0f mm", ImGuiSliderFlags_AlwaysClamp)) {
            x.gap = gapMm / 1000.f;
            e.changed = true;
        }
        e.watch();
        tip("Space left between the two surfaces. 0 touches; more hovers; less presses in.");
        e.drag("Spacing up to", x.spacing, .01f, 0, 3, "%.2f m");
        tip("How far the scene may move a character so the parts can meet when an arm or leg is too short. 0 keeps everyone where the pack puts them.");
        e.drag("Nudge left", x.x, .002f, -1, 1, "%.3f m");
        e.drag("up", x.y, .002f, -1, 1, "%.3f m");
        e.drag("forward", x.z, .002f, -1, 1, "%.3f m");
        tip("Moves where they meet, seen from the second character.");
        e.text("Label", x.label, 300.f, describeLock(d, x).c_str());
    } else if (chosen.kind == Kind::face && chosen.index < d.expressions.size()) {
        auto& x = d.expressions[chosen.index];
        roleBox("Who", x.role, 130.f);
        {
            const auto id = e.lead("looks", 150.f);
            if (ImGui::BeginCombo(id.c_str(), x.face.c_str())) {
                for (const auto& name : faceNames())
                    if (ImGui::Selectable(name.c_str(), name == x.face)) {
                        s.remember();
                        x.face = name;
                        if (name == "mouth open") x.part.clear();  // always the mouth
                        e.changed = true;
                    }
                ImGui::EndCombo();
            }
        }
        tip("One of the game's own expressions, as that character's face makes it. Mouth open moves the jaw and lips alone, so it "
            "goes with any other expression.");
        if (x.face != "mouth open") {
            const auto shown = [](const std::string& part) { return part.empty() ? std::string("whole face") : part; };
            const auto id = e.lead("moving", 120.f);
            if (ImGui::BeginCombo(id.c_str(), shown(x.part).c_str())) {
                for (const auto& part : faceParts())
                    if (ImGui::Selectable(shown(part).c_str(), part == x.part)) {
                        s.remember();
                        x.part = part;
                        e.changed = true;
                    }
                ImGui::EndCombo();
            }
            tip("The whole face, or its brows, its eyes or its mouth alone, the rest of the face staying as the game has it. "
                "An MMD morph's face moves the part the morph moves: a smirk the mouth, smiling brows the brows.");
        }
        e.slider("Strength", x.strength, 0, 1, "%.2f");
        tip("How much of the expression shows at its fullest: 0 none, 1 all of it. Overlapping expressions add together.");
        e.check("Play its motion", x.play, "Plays the expression's own movement - its blinks and twitches - over and over. Off, the face holds the "
                                           "expression at its strongest.");
        e.row();
        e.drag("Starts", x.start, .01f, 0, 7200, "%.2f s");
        e.drag("Lasts", x.length, .01f, .05f, 7200, "%.2f s");
        const auto easeBox = [&](const char* label, Expression::Ease& how) {
            const auto id = e.lead(label, 110.f);
            if (ImGui::BeginCombo(id.c_str(), easeName(how))) {
                for (int i = 0; i <= 4; ++i) {
                    const auto option = static_cast<Expression::Ease>(i);
                    if (ImGui::Selectable(easeName(option), option == how)) {
                        s.remember();
                        how = option;
                        e.changed = true;
                    }
                }
                ImGui::EndCombo();
            }
        };
        e.drag("Fade in", x.fadeIn, .01f, 0, 30, "%.2f s");
        easeBox("eased", x.easeIn);
        e.drag("Fade out", x.fadeOut, .01f, 0, 30, "%.2f s");
        easeBox("eased ", x.easeOut);
        tip("How it comes and goes: Even at a steady pace, Smooth easing at both ends, Slow start creeping in, Slow end settling, Snap "
            "quick then easing to its fullest.");
        e.text("Label", x.label, 220.f, x.face.c_str());
        // The expression's strength over its length, as it will play.
        {
            const ImVec2 size{260.f * s.scale, 86.f * s.scale};
            flow.place(size.x);
            const auto at = ImGui::GetCursorScreenPos();
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(at, {at.x + size.x, at.y + size.y}, IM_COL32(44, 12, 52, 255), 8.f * s.scale);
            const float high = at.y + 8.f * s.scale, low = at.y + size.y - 8.f * s.scale;
            draw->AddLine({at.x + 6, low}, {at.x + size.x - 6, low}, lineColour);
            draw->AddLine({at.x + 6, high}, {at.x + size.x - 6, high}, IM_COL32(112, 52, 112, 90));
            ImVec2 last{};
            for (int k = 0; k <= 80; ++k) {
                const float t = x.start + x.length * static_cast<float>(k) / 80.f;
                const float w = x.weightAt(t);
                const ImVec2 point{at.x + 6 + (size.x - 12) * static_cast<float>(k) / 80.f, low - (low - high) * w};
                if (k) draw->AddLine(last, point, IM_COL32(255, 205, 92, 255), 2.f);
                last = point;
            }
            draw->AddText({at.x + 10, at.y + 6}, quietColour, "strength over its length");
            ImGui::Dummy(size);
        }
    } else if (chosen.kind == Kind::section && chosen.index < d.sections.size()) {
        auto& x = d.sections[chosen.index];
        e.text("Name", x.name);
        const auto modeId = e.lead("It", 200.f);
        static const char* const modes[]{"plays once", "loops until its button", "holds until its button"};
        int mode = static_cast<int>(x.mode);
        if (ImGui::Combo(modeId.c_str(), &mode, modes, 3)) {
            s.remember();
            x.mode = static_cast<Section::Mode>(mode);
            e.changed = true;
        }
        if (x.mode != Section::Mode::once) {
            e.text("Button", x.button, 140.f, d.button.c_str());
            tip("What its button says. Left empty, it says what the pack's buttons say. {next} puts in the next stage's name and "
                "{this} this one's, so \"Play {next}\" reads \"Play Groove\".");
        }
        e.row();
        e.drag("Ends", x.end, .01f, x.start + .1f, 7200, "%.2f s");
        if (x.mode == Section::Mode::loop) e.check("Finish the loop first", x.finish, "The button lets this turn of the loop play out. Otherwise the scene blends on at once.");
        e.slider("Speed", x.speed, .1f, 4.f, "%.2fx");
        tip("How fast the whole stage plays: its animations, holds, actions and sounds alike. Sounds keep their pitch.");
        char length[80];
        std::snprintf(length, sizeof length, "%.2f s long, plays in %.2f s", x.end - x.start, playedLength(x));
        e.note(skin::quiet, length);
        e.row();
        e.note(skin::quiet, "Click a stage's name on the timeline to rename it; drag its right edge to move the join.");
        // The speed curve beside, or below when there is no room.
        float wide = 360.f * s.scale, presets = ImGui::CalcTextSize("Speed curve").x;
        for (const auto& preset : Section::presets()) presets += ImGui::GetStyle().ItemSpacing.x + skin::buttonWidth(preset.name);
        flow.place((std::max)(wide, presets));
        curveEditor(x, e.changed);
    } else if (chosen.kind == Kind::role && chosen.index < d.roles.size()) {
        auto& x = d.roles[chosen.index];
        e.text("Name", x.name);
        {
            static const char* const kinds[]{"anyone", "a man", "a woman"};
            int kind = x.sex == "male" ? 1 : x.sex == "female" ? 2 : 0;
            const auto id = e.lead("Part for", 110.f);
            if (ImGui::Combo(id.c_str(), &kind, kinds, 3)) {
                s.remember();
                x.sex = kind == 1 ? "male" : kind == 2 ? "female" : "";
                e.changed = true;
                s.fillCast();
            }
            const auto guessed = roleSex(d, chosen.index);
            tip(x.sex.empty() && !guessed.empty()
                    ? (guessed == "male" ? "Whose part this is, for the cast. Its name or clips say a man's, so men are cast in it first."
                                         : "Whose part this is, for the cast. Its name or clips say a woman's, so women are cast in it first.")
                    : "Whose part this is, for the cast: the player and the people nearby are given parts made for them first.");
        }
        e.drag("Left", x.x, .005f, -50, 50, "%.2f m");
        e.drag("Back", x.z, .005f, -50, 50, "%.2f m");
        e.drag("Turn", x.yaw, .5f, -360, 360, "%.0f deg");
        e.note(skin::quiet, "Where they stand, from the first character.");
    } else {
        e.text("Pack name", d.name, 220.f);
        e.text("Author", d.author, 150.f);
        e.text("Version", d.version, 70.f);
        {
            static const char* const endings[]{"go back to the start", "stay where it ends", "loop"};
            int ending = static_cast<int>(d.ending);
            const auto id = e.lead("At the end", 170.f);
            if (ImGui::Combo(id.c_str(), &ending, endings, 3)) {
                s.remember();
                d.ending = static_cast<Pack::Ending>(ending);
                e.changed = true;
            }
        }
        e.text("Buttons say", d.button, 150.f, "Next stage");
        tip("The wording of every section's button, unless a section has its own.");
        e.row();
        // As wide as there is room for, up to a long line.
        const float label = ImGui::CalcTextSize("About").x + 5.f * s.scale;
        e.text("About", d.about, std::clamp((ImGui::GetContentRegionAvail().x - label) / s.scale - 8.f, 160.f, 900.f));
    }
    if (chosen.kind != Kind::none) {
        const bool only = chosen.kind == Kind::role && d.roles.size() == 1;
        if (!only) {
            e.row();
            flow.place(skin::buttonWidth("Delete"));
            if (skin::button("Delete")) {
                removeChosen();
                return;
            }
            tip("Takes the selection away. Delete on the keyboard does the same; Ctrl+Z brings it back.");
        }
    }
    if (e.changed) s.changed();
}

// How the lanes stack: sounds share lanes where they do not overlap, and each character's expressions sit under its
// animation on as many rows as overlap. The window sizes the lanes from this before drawing them.
struct Rows {
    std::vector<std::size_t> soundLane, faceRow, faceRows;
    std::size_t soundLanes = 1;
    float lane = 0.f, thin = 0.f, height = 0.f;
};
Rows rowsOf(const Pack& d) {
    const float scale = studio().scale;
    Rows r;
    r.lane = 30.f * scale;
    r.thin = 24.f * scale;
    r.soundLane.resize(d.sounds.size());
    std::vector<float> laneEnds;
    std::vector<std::size_t> order(d.sounds.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) { return d.sounds[a].start < d.sounds[b].start; });
    for (const auto i : order) {
        std::size_t found = 0;
        while (found < laneEnds.size() && laneEnds[found] > d.sounds[i].start + 1e-3f) ++found;
        if (found == laneEnds.size()) laneEnds.push_back(0.f);
        laneEnds[found] = d.sounds[i].start + d.sounds[i].length;
        r.soundLane[i] = found;
    }
    r.soundLanes = (std::max)(std::size_t{1}, laneEnds.size());
    r.faceRow.resize(d.expressions.size());
    r.faceRows.assign(d.roles.size(), 1);
    for (std::size_t role = 0; role < d.roles.size(); ++role) {
        std::vector<float> rowEnds;
        std::vector<std::size_t> mine;
        for (std::size_t i = 0; i < d.expressions.size(); ++i) if (d.expressions[i].role == static_cast<int>(role)) mine.push_back(i);
        std::stable_sort(mine.begin(), mine.end(), [&](auto a, auto b) { return d.expressions[a].start < d.expressions[b].start; });
        for (const auto i : mine) {
            std::size_t found = 0;
            while (found < rowEnds.size() && rowEnds[found] > d.expressions[i].start + 1e-3f) ++found;
            if (found == rowEnds.size()) rowEnds.push_back(0.f);
            rowEnds[found] = d.expressions[i].start + d.expressions[i].length;
            r.faceRow[i] = found;
        }
        r.faceRows[role] = (std::max)(std::size_t{1}, rowEnds.size());
    }
    float faceHeight = 0.f;
    for (const auto rows : r.faceRows) faceHeight += r.thin * static_cast<float>(rows);
    r.height = r.thin * 4 + r.lane * static_cast<float>(d.roles.size()) + faceHeight + r.lane * static_cast<float>(r.soundLanes) + r.thin * 2 +
        (d.cameras.empty() ? 0.f : r.thin) + (d.shots.empty() ? 0.f : r.thin);
    return r;
}

void timeline() {
    auto& s = studio();
    auto& d = s.draft;
    const auto rows = rowsOf(d);
    const float labels = 120.f * s.scale, lane = rows.lane, thin = rows.thin, height = rows.height;
    const auto& soundLane = rows.soundLane;
    const auto& faceRow = rows.faceRow;
    const auto& faceRows = rows.faceRows;
    const float available = ImGui::GetContentRegionAvail().x;
    auto origin = ImGui::GetCursorScreenPos();
    Canvas c{origin, origin.x + labels, (std::max)(50.f, available - labels)};
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 corner{origin.x + available, origin.y + height};
    draw->AddRectFilled(origin, corner, IM_COL32(34, 8, 42, 255), 12.f * s.scale);
    // The lanes' own background and this one fade away entirely while the windows fade (skin::fade).
    skin::backdrop(draw, 0, draw->VtxBuffer.Size);
    bool changed = false;
    float y = origin.y;

    // Ruler. Click or drag to scrub.
    ImGui::SetCursorScreenPos({c.left, y});
    ImGui::InvisibleButton("ruler", {c.width, thin});
    if (ImGui::IsItemActive()) {
        s.openScene();
        stage::seek((std::max)(0.f, c.seconds(ImGui::GetIO().MousePos.x)));
    }
    const float steps[]{.1f, .25f, .5f, 1, 2, 5, 10, 30, 60, 120};
    float step = 120.f;
    for (const float candidate : steps)
        if (candidate * pps() > 60.f * s.scale) {
            step = candidate;
            break;
        }
    for (float t = std::floor(scroll / step) * step; c.x(t) < c.left + c.width; t += step) {
        const float x = c.x(t);
        if (x < c.left) continue;
        char text[16];
        if (t >= 60) std::snprintf(text, sizeof text, "%d:%04.1f", static_cast<int>(t) / 60, std::fmod(t, 60.f));
        else std::snprintf(text, sizeof text, step < 1 ? "%.2f" : "%.0f", t);
        draw->AddLine({x, y + thin * .6f}, {x, corner.y}, lineColour);
        draw->AddText({x + 4, y + 3}, quietColour, text);
    }
    y += thin;

    const auto label = [&](const char* text, float at, float tall, ImU32 colour) {
        draw->PushClipRect({origin.x, at}, {c.left - 4, at + tall}, true);
        draw->AddText({origin.x + 10, at + (tall - ImGui::GetFontSize()) * .5f}, colour, text);
        draw->PopClipRect();
    };
    // Each stage is a band down the whole timeline, every other one brighter, and the lanes alternate too: a checker
    // that shows at a glance which stage anything belongs to.
    int row = 0;
    const auto laneBack = [&](float tall) {
        const int first = draw->VtxBuffer.Size;
        struct Marked {
            ImDrawList* list;
            int first;
            ~Marked() { skin::backdrop(list, first, list->VtxBuffer.Size); }
        } behind{draw, first};
        const int lift = (row++ % 2) ? 7 : 0;
        const auto tone = [](int extra) { return IM_COL32(58 + extra, 18 + extra / 2, 64 + extra, 255); };
        draw->AddRectFilled({c.left, y + 1}, {c.left + c.width, y + tall - 1}, tone(lift));
        for (std::size_t i = 0; i < d.sections.size(); ++i) {
            const float x0 = (std::max)(c.x(d.sections[i].start), c.left), x1 = (std::min)(c.x(d.sections[i].end), c.left + c.width);
            if (x1 > x0) draw->AddRectFilled({x0, y + 1}, {x1, y + tall - 1}, tone(lift + (i % 2 ? 22 : -6)));
        }
    };

    // Stages: named at the top of their bands. Click a name to rename it; click elsewhere in a band for the stage's own
    // controls; drag the line at a band's right end to move the join.
    laneBack(thin);
    label("Stages", y, thin, quietColour);
    static int renaming = -1;
    static std::string newName;
    static int joining = -1;
    static float joinFrom = 0.f;
    for (std::size_t i = 0; i < d.sections.size(); ++i) {
        auto& x = d.sections[i];
        const float x0 = c.x(x.start), x1 = c.x(x.end);
        if (x1 < c.left || x0 > c.left + c.width) continue;
        const float left = (std::max)(x0, c.left) + 6.f * s.scale;
        ImGui::PushID(static_cast<int>(i));
        const bool selected = chosen.kind == Kind::section && chosen.index == i;
        if (selected) draw->AddRectFilled({(std::max)(x0, c.left), y + 1}, {(std::min)(x1, c.left + c.width), y + thin - 1}, IM_COL32(170, 52, 100, 200));
        if (renaming == static_cast<int>(i)) {
            ImGui::SetCursorScreenPos({left, y + 1});
            ImGui::SetNextItemWidth((std::max)(80.f * s.scale, (std::min)(x1, c.left + c.width) - left - 8.f));
            static bool focused = false;
            if (!focused) {
                ImGui::SetKeyboardFocusHere();
                focused = true;
            }
            inputText("##rename", newName);
            // Enter, a click elsewhere or Escape ends it; Escape keeps the old name.
            const bool cancel = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
            if (cancel) newName = x.name;
            if (ImGui::IsItemDeactivated() || cancel) {
                focused = false;
                if (!newName.empty() && newName != x.name) {
                    s.remember();
                    x.name = newName;
                    changed = true;
                }
                renaming = -1;
            }
        } else {
            const std::string tag = x.mode == Section::Mode::loop ? "  loop" : x.mode == Section::Mode::hold ? "  hold" : "";
            const bool paced = x.speed != 1.f || !x.curve.empty();
            const auto name = x.name.empty() ? std::string("Stage ") + std::to_string(i + 1) : x.name;
            const auto wide = ImGui::CalcTextSize(name.c_str()).x;
            draw->PushClipRect({(std::max)(x0, c.left), y}, {(std::min)(x1, c.left + c.width) - 6.f, y + thin}, true);
            draw->AddText({left, y + (thin - ImGui::GetFontSize()) * .5f}, labelColour, name.c_str());
            if (!tag.empty() || paced) {
                char extra[48];
                std::snprintf(extra, sizeof extra, "%s%s", tag.c_str(), paced ? "  speed" : "");
                draw->AddText({left + wide, y + (thin - ImGui::GetFontSize()) * .5f}, quietColour, extra);
            }
            draw->PopClipRect();
            // The name itself: a click renames.
            ImGui::SetCursorScreenPos({left, y});
            ImGui::InvisibleButton("name", {(std::max)(8.f, (std::min)(wide, (std::min)(x1, c.left + c.width) - left - 8.f)), thin});
            if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
            if (ImGui::IsItemClicked()) {
                chosen = {Kind::section, i};
                renaming = static_cast<int>(i);
                newName = x.name;
            }
        }
        // The join with the next stage.
        if (x1 > c.left && x1 < c.left + c.width) {
            draw->AddLine({x1, y}, {x1, origin.y + height}, IM_COL32(255, 205, 92, 120), 1.5f);
            ImGui::SetCursorScreenPos({x1 - 4.f * s.scale, y});
            ImGui::InvisibleButton("join", {8.f * s.scale, thin});
            if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            if (ImGui::IsItemActivated()) {
                s.remember();
                joining = static_cast<int>(i);
                joinFrom = x.end;
                chosen = {Kind::section, i};
            }
            if (ImGui::IsItemActive() && joining == static_cast<int>(i) && ImGui::IsMouseDragging(0, 2.f)) {
                const float to = (std::max)(x.start + .1f, snap(joinFrom + ImGui::GetMouseDragDelta(0, 2.f).x / pps(), d, &x));
                if (to != x.end) {
                    x.end = to;
                    changed = true;
                }
            }
        }
        ImGui::PopID();
    }
    y += thin;

    // Characters.
    for (std::size_t role = 0; role < d.roles.size(); ++role) {
        laneBack(lane);
        ImGui::PushID(static_cast<int>(1000 + role));
        ImGui::SetCursorScreenPos({origin.x, y});
        ImGui::InvisibleButton("role", {labels, lane});
        if (ImGui::IsItemClicked()) chosen = {Kind::role, role};
        ImGui::PopID();
        if (chosen.kind == Kind::role && chosen.index == role) draw->AddRectFilled({origin.x + 4, y + 2}, {c.left - 4, y + lane - 2}, IM_COL32(170, 52, 100, 255), 9.f * s.scale);
        const bool shown = s.scene.open && role < s.scene.shown.size() && s.scene.shown[role];
        label(d.roles[role].name.c_str(), y, lane, shown ? IM_COL32(255, 214, 120, 255) : labelColour);
        // Whole clips first; overlays (a hand pose over a dance) as slimmer blocks along the bottom, on top.
        for (const bool overlays : {false, true})
            for (std::size_t i = 0; i < d.clips.size(); ++i) {
                auto& x = d.clips[i];
                if (x.role != static_cast<int>(role) || overlayClip(x) != overlays) continue;
                bool clicked = false;
                ImGui::PushID(static_cast<int>(2000 + i));
                const float top = overlays ? y + lane * .42f : y, tall = overlays ? lane * .58f : lane;
                const auto tone = overlays ? skin::rgb(252, 214, 140) : roleColours[role % std::size(roleColours)];
                changed |= box(c, "clip", top, tall, x.start, x.length, tone, x.name.c_str(), chosen.kind == Kind::clip && chosen.index == i,
                               clicked, &x, true, &x.in, x.speed);
                ImGui::PopID();
                if (clicked) chosen = {Kind::clip, i};
            }
        y += lane;
        // Its face: each expression with its strength drawn over it.
        const float faceTop = y;
        for (std::size_t line = 0; line < faceRows[role]; ++line) {
            laneBack(thin);
            if (!line) label("  face", y, thin, quietColour);
            y += thin;
        }
        for (std::size_t i = 0; i < d.expressions.size(); ++i) {
            auto& x = d.expressions[i];
            if (x.role != static_cast<int>(role)) continue;
            const float top = faceTop + thin * faceRow[i];
            bool clicked = false;
            ImGui::PushID(static_cast<int>(10000 + i));
            char text[128];
            // "smug (mouth) 100%": a face kept to one part says which.
            if (x.label.empty() && !x.part.empty())
                std::snprintf(text, sizeof text, "%s (%s) %.0f%%", x.face.c_str(), x.part.c_str(), x.strength * 100.f);
            else std::snprintf(text, sizeof text, "%s %.0f%%", x.label.empty() ? x.face.c_str() : x.label.c_str(), x.strength * 100.f);
            changed |= box(c, "face", top, thin, x.start, x.length, faceTone, text, chosen.kind == Kind::face && chosen.index == i, clicked, &x);
            ImGui::PopID();
            if (clicked) chosen = {Kind::face, i};
            const float x0 = (std::max)(c.x(x.start), c.left), x1 = (std::min)(c.x(x.start + x.length), c.left + c.width);
            if (x1 > x0) {
                draw->PushClipRect({x0, top}, {x1, top + thin}, true);
                ImVec2 last{};
                bool first = true;
                for (float px = x0; px <= x1; px += 2.f) {
                    const float w = x.weightAt(c.seconds(px));
                    const ImVec2 point{px, top + thin - 2.f - (thin - 4.f) * w};
                    if (!first) draw->AddLine(last, point, IM_COL32(180, 84, 40, 200), 1.5f);
                    last = point;
                    first = false;
                }
                draw->PopClipRect();
            }
        }
    }

    // Sounds.
    const float soundTop = y;
    for (std::size_t i = 0; i < rows.soundLanes; ++i) {
        laneBack(lane);
        if (!i) label("Sound", y, lane, quietColour);
        y += lane;
    }
    for (std::size_t i = 0; i < d.sounds.size(); ++i) {
        auto& x = d.sounds[i];
        const float top = soundTop + lane * soundLane[i];
        bool clicked = false;
        ImGui::PushID(static_cast<int>(4000 + i));
        changed |= box(c, "sound", top, lane, x.start, x.length, soundTone, "", chosen.kind == Kind::sound && chosen.index == i, clicked, &x, true, &x.in);
        ImGui::PopID();
        if (clicked) chosen = {Kind::sound, i};
        // The wave, so hits can be lined up by eye.
        const auto file = s.chosen / L"sounds" / std::filesystem::u8path(x.file);
        sound::prepare(file);
        std::size_t count = 0;
        const auto* peaks = sound::peaks(file, count);
        const double total = sound::length(file);
        draw->PushClipRect({c.left, top}, {c.left + c.width, top + lane}, true);
        if (peaks && total > 0)
            for (float px = (std::max)(c.x(x.start), c.left); px < (std::min)(c.x(x.start + x.length), c.left + c.width); px += 2.f) {
                double at = x.in + c.seconds(px) - x.start;
                if (x.loop) at = std::fmod(at, total);
                if (at < 0 || at >= total) continue;
                const float tall = peaks[static_cast<std::size_t>(at / total * count) % count] * lane * .42f;
                draw->AddLine({px, top + lane * .5f - tall}, {px, top + lane * .5f + tall}, IM_COL32(206, 52, 104, 170));
            }
        const ImVec2 at{(std::max)(c.x(x.start), c.left) + 8, top + (lane - ImGui::GetFontSize()) * .5f};
        const auto wide = ImGui::CalcTextSize(x.name.c_str()).x;
        draw->AddRectFilled({at.x - 4, at.y}, {at.x + wide + 4, at.y + ImGui::GetFontSize() + 1}, IM_COL32(252, 232, 238, 225), 5.f * s.scale);
        draw->AddText(at, textColour, x.name.c_str());
        draw->PopClipRect();
    }

    // MMD cameras, then placed shots on a row of their own (a cue in a paler block: it plays only when called).
    if (!d.cameras.empty()) {
        laneBack(thin);
        label("Camera", y, thin, quietColour);
        for (std::size_t i = 0; i < d.cameras.size(); ++i) {
            auto& x = d.cameras[i];
            bool clicked = false;
            ImGui::PushID(static_cast<int>(7000 + i));
            changed |= box(c, "camera", y, thin, x.start, x.length, cameraTone, x.name.c_str(), chosen.kind == Kind::camera && chosen.index == i,
                           clicked, &x, true, &x.in);
            ImGui::PopID();
            if (clicked) chosen = {Kind::camera, i};
        }
        y += thin;
    }
    if (!d.shots.empty()) {
        laneBack(thin);
        label("Shots", y, thin, quietColour);
        for (std::size_t i = 0; i < d.shots.size(); ++i) {
            auto& x = d.shots[i];
            bool clicked = false;
            ImGui::PushID(static_cast<int>(7500 + i));
            const auto text = x.cue ? x.name + "  (cue)" : x.name;
            changed |= box(c, "shot", y, thin, x.start, x.length, x.cue ? skin::rgb(214, 226, 236) : skin::rgb(132, 214, 196), text.c_str(),
                           chosen.kind == Kind::shot && chosen.index == i, clicked, &x);
            ImGui::PopID();
            if (clicked) chosen = {Kind::shot, i};
        }
        y += thin;
    }

    // Actions.
    laneBack(thin);
    label("Actions", y, thin, quietColour);
    for (std::size_t i = 0; i < d.events.size(); ++i) {
        auto& x = d.events[i];
        const bool button = x.section >= 0 && x.section < static_cast<int>(d.sections.size());
        float start = button ? d.sections[static_cast<std::size_t>(x.section)].end : x.time;
        float length = (std::max)(16.f / pps(), (ImGui::CalcTextSize(x.label.c_str()).x + 14.f) / pps());
        bool clicked = false;
        ImGui::PushID(static_cast<int>(6000 + i));
        const float before = start;
        box(c, "event", y, thin, start, length, button ? loopTone : eventTone, x.label.c_str(),
            chosen.kind == Kind::event && chosen.index == i, clicked, &x, false);
        ImGui::PopID();
        if (clicked) chosen = {Kind::event, i};
        if (!button && start != before) {
            x.time = start;
            changed = true;
        }
    }
    y += thin;

    // Objects carried.
    laneBack(thin);
    label("Objects", y, thin, quietColour);
    for (std::size_t i = 0; i < d.attachments.size(); ++i) {
        auto& x = d.attachments[i];
        bool clicked = false;
        ImGui::PushID(static_cast<int>(9000 + i));
        const auto text = x.label.empty() ? describeAttachment(d, x) : x.label;
        changed |= box(c, "object", y, thin, x.start, x.length, skin::rgb(236, 196, 120), text.c_str(),
                       chosen.kind == Kind::object && chosen.index == i, clicked, &x);
        ImGui::PopID();
        if (clicked) chosen = {Kind::object, i};
    }
    y += thin;

    // Screen effects.
    laneBack(thin);
    label("Effects", y, thin, quietColour);
    for (std::size_t i = 0; i < d.effects.size(); ++i) {
        auto& x = d.effects[i];
        bool clicked = false;
        ImGui::PushID(static_cast<int>(9500 + i));
        const auto text = x.label.empty() ? effectName(x) : x.label;
        changed |= box(c, "effect", y, thin, x.start, x.length, skin::rgb(168, 150, 236), text.c_str(),
                       chosen.kind == Kind::effect && chosen.index == i, clicked, &x);
        ImGui::PopID();
        if (clicked) chosen = {Kind::effect, i};
    }
    y += thin;

    // Locks.
    laneBack(thin);
    label("Locks", y, thin, quietColour);
    for (std::size_t i = 0; i < d.locks.size(); ++i) {
        auto& x = d.locks[i];
        bool clicked = false;
        ImGui::PushID(static_cast<int>(8000 + i));
        const auto text = x.label.empty() ? describeLock(d, x) : x.label;
        changed |= box(c, "lock", y, thin, x.start, x.length, x.mover == Lock::Mover::both ? lockTone : lockReachTone, text.c_str(),
            chosen.kind == Kind::lock && chosen.index == i, clicked, &x);
        ImGui::PopID();
        if (clicked) chosen = {Kind::lock, i};
    }
    y += thin;

    const float px = c.x(playhead());
    if (px >= c.left && px <= c.left + c.width) {
        draw->AddLine({px, origin.y}, {px, corner.y}, playColour, 1.5f);
        draw->AddTriangleFilled({px - 5, origin.y}, {px + 5, origin.y}, {px, origin.y + 8}, playColour);
    }

    // A click on empty timeline, inside a stage, brings up that stage's own controls; outside any, the pack's.
    {
        const auto mouse = ImGui::GetIO().MousePos;
        if (ImGui::IsMouseClicked(0) && !ImGui::IsAnyItemHovered() && ImGui::IsWindowHovered() && mouse.x > c.left && mouse.x < c.left + c.width &&
            mouse.y > origin.y + thin && mouse.y < corner.y) {
            const float at = c.seconds(mouse.x);
            chosen = {};
            for (std::size_t i = 0; i < d.sections.size(); ++i)
                if (at >= d.sections[i].start && at < d.sections[i].end) chosen = {Kind::section, i};
        }
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy({available, height});
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseHoveringRect(origin, corner)) {
        const auto& io = ImGui::GetIO();
        if (io.MouseWheel != 0.f) {
            if (io.KeyCtrl || io.MousePos.x < c.left) ImGui::SetScrollY((std::max)(0.f, ImGui::GetScrollY() - io.MouseWheel * lane * 2.f));
            else if (io.KeyShift) scroll = (std::max)(0.f, scroll - io.MouseWheel * 80.f / pps());
            else {
                const float under = c.seconds(io.MousePos.x);
                zoomAtOne = std::clamp(zoomAtOne * std::pow(1.2f, io.MouseWheel), 4.f, 600.f);
                scroll = (std::max)(0.f, under - (io.MousePos.x - c.left) / pps());
            }
        }
        if (ImGui::IsMouseDragging(2, 1.f)) {
            scroll = (std::max)(0.f, scroll - io.MouseDelta.x / pps());
        }
    }
    // The view follows the playhead while it plays.
    if (s.scene.playing && px > c.left + c.width * .92f) scroll = playhead() - c.width * .15f / pps();
    if (changed) s.changed();
}

}

void drawStudio() {
    auto& s = studio();
    const auto& io = ImGui::GetIO();
    const auto display = io.DisplaySize;
    // Where it was left, kept as shares of the screen: it comes back alike on any display, and is placed again when
    // the resolution changes. The first time, along the bottom of the screen.
    static ImVec2 placedFor{0.f, 0.f};
    // The F.A.P.S and Play windows' lowest edge, once it has stayed put a few frames: windows opened in the same frame
    // as this one are not measured yet.
    static float aboveWas = -1.f;
    static int aboveSteady = 0;
    const float above = upperWindowsBottom();
    aboveSteady = std::fabs(above - aboveWas) < 1.f ? aboveSteady + 1 : 0;
    aboveWas = above;
    if (display.x != placedFor.x || display.y != placedFor.y) {
        float x = 0.f, y = 0.f, w = 0.f, h = 0.f;
        ImVec2 at, size;
        bool settled = true;
        if (studioPlace(x, y, w, h)) {
            size = {w * display.x, h * display.y};
            at = {x * display.x, y * display.y};
        } else {
            // Below the F.A.P.S and Play windows when there is room for it there, so it hides neither; over them when not.
            const float least = (std::min)(380.f * s.scale, display.y - 48.f * s.scale);
            float tall = (std::min)(std::clamp(display.y * .52f, 380.f * s.scale, 780.f * s.scale), display.y - 48.f * s.scale);
            settled = above <= 0.f || aboveSteady >= 3;
            if (above > 0.f && settled) tall = (std::max)(least, (std::min)(tall, display.y - above - 38.f * s.scale));
            size = {display.x - 48.f * s.scale, tall};
            at = {24.f * s.scale, display.y - tall - 24.f * s.scale};
        }
        // Till the windows above are measured it stands as it would without them, and is placed again then.
        if (settled) placedFor = display;
        ImGui::SetNextWindowPos(at, ImGuiCond_Always);
        ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    }
    const ImVec2 least{(std::min)(560.f * s.scale, display.x), (std::min)(320.f * s.scale, display.y)};
    ImGui::SetNextWindowSizeConstraints(least, display);
    if (skin::begin("###faps-studio", "Studio", &s.studioOpen, 2, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        // Its place is kept once the mouse lets go of a move or a resize - the player's own, not its placing itself.
        {
            static ImVec2 keptAt{-1.f, -1.f}, keptSize{-1.f, -1.f};
            static bool held = false;
            const auto at = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
            const bool down = ImGui::IsMouseDown(0), letGo = held && !down;
            held = down;
            if (!down && (at.x != keptAt.x || at.y != keptAt.y || size.x != keptSize.x || size.y != keptSize.y)) {
                if (letGo && keptAt.x >= 0.f && display.x > 0.f && display.y > 0.f)
                    saveStudioPlace(at.x / display.x, at.y / display.y, size.x / display.x, size.y / display.y);
                keptAt = at;
                keptSize = size;
            }
        }
        // Which pack, what is done with the whole of it, and what Studio has to say.
        Flow top;
        top.place(0.f);
        ImGui::SetNextItemWidth((std::min)(300.f * s.scale, ImGui::GetContentRegionAvail().x));
        if (ImGui::BeginCombo("##pack", s.chosen.empty() ? "Choose a pack to edit" : s.draft.name.c_str())) {
            // In the player's own folders, as the Play window has them, then those in no folder.
            const auto& lib = packFolders();
            const auto pick = [&](const library::Item& item) {
                if (ImGui::Selectable((item.pack.name + "##" + item.folder.u8string()).c_str(), item.folder == s.chosen)) {
                    chosen = {};
                    s.choose(item.folder);
                }
            };
            bool any = false;
            for (const auto& folder : lib.folders) {
                const auto inside = std::count_if(s.items.begin(), s.items.end(), [&](const auto& i) { return folders::folderOf(lib, packKey(i)) == folder; });
                if (!inside) continue;
                any = true;
                std::string title = folder;
                for (std::size_t at = 0; (at = title.find('/', at)) != std::string::npos; at += 3) title.replace(at, 1, " / ");
                ImGui::SeparatorText(title.c_str());
                for (const auto& item : s.items)
                    if (folders::folderOf(lib, packKey(item)) == folder) pick(item);
            }
            if (any) ImGui::SeparatorText("No folder");
            for (const auto& item : s.items)
                if (folders::folderOf(lib, packKey(item)).empty()) pick(item);
            ImGui::EndCombo();
        }
        top.place(skin::buttonWidth("New"));
        if (skin::button("New")) {
            const auto made = library::newPack("New pack");
            if (made.folder.empty()) s.say(made.error, true);
            else {
                s.refresh();
                chosen = {};
                s.choose(made.folder);
            }
        }
        tip("An empty pack.");
        if (!s.chosen.empty()) {
            top.place(skin::buttonWidth("Duplicate"));
            if (skin::button("Duplicate"))
                if (const auto found = std::find_if(s.items.begin(), s.items.end(), [&](const auto& i) { return i.folder == s.chosen; }); found != s.items.end())
                    s.start("Copying", [item = *found] { return library::duplicatePack(item); });
            top.place(skin::buttonWidth("Export"));
            if (skin::button("Export", {0, 0}, skin::Candy::gold)) {
                s.save();
                std::error_code ignored;
                std::filesystem::create_directories(library::exportsFolder(), ignored);
                const auto target = library::exportsFolder() / std::filesystem::u8path(safeName(s.draft.name) + ".fapspack");
                s.start("Exporting", [folder = s.chosen, pack = s.draft, target] {
                    library::Result result;
                    if (exportPack(folder, pack, target, result.error)) {
                        result.folder = folder;
                        result.pack = pack;
                        result.note = "Saved to " + target.u8string();
                    }
                    return result;
                });
            }
            tip("One file to share, with every animation and sound inside.");
        }
        {
            const std::string note = s.busy() ? s.jobName + "..." : s.message;
            if (!note.empty()) {
                // Beside the buttons while some of it fits there, wrapped onto the lines below.
                top.place((std::min)(ImGui::CalcTextSize(note.c_str()).x, 220.f * s.scale));
                ImGui::AlignTextToFramePadding();
                ImGui::PushStyleColor(ImGuiCol_Text, s.busy() ? skin::gold : s.messageBad ? skin::bad : skin::quiet);
                ImGui::TextWrapped("%s", note.c_str());
                ImGui::PopStyleColor();
            }
        }
        if (!s.chosen.empty()) {
            // Playing, and adding: one row that wraps where the window is narrow.
            Flow tools;
            const float playWide = 82.f * s.scale;
            tools.place(playWide);
            if (s.scene.playing) {
                if (skin::playButton("Pause", {playWide, 0})) stage::pause();
            } else if (skin::playButton("Play", {playWide, 0})) s.play();
            tools.place(skin::buttonWidth("|<"));
            if (skin::button("|<")) {
                s.openScene();
                stage::seek(0.);
            }
            tip("Back to the start");
            if (s.scene.waiting || s.scene.pending) {
                const auto next = s.scene.button + "###next";
                tools.place(skin::buttonWidth(next.c_str()));
                ImGui::BeginDisabled(s.scene.pending);
                if (skin::button(next.c_str(), {0, 0}, skin::Candy::gold)) stage::trigger();
                ImGui::EndDisabled();
            }
            addMenu(tools);
            tools.place(skin::buttonWidth("Undo"));
            ImGui::BeginDisabled(s.undo.empty());
            if (skin::button("Undo")) s.back(false);
            ImGui::EndDisabled();
            tools.place(skin::buttonWidth("Redo"));
            ImGui::BeginDisabled(s.redo.empty());
            if (skin::button("Redo")) s.back(true);
            ImGui::EndDisabled();
            tools.place(skin::buttonWidth("?"));
            skin::button("?");
            tip("Wheel: zoom the timeline.  Shift+wheel: along it.  Ctrl+wheel, or the wheel over the names: up and down.\n"
                "Middle button: drag the timeline.  Alt: no snapping while dragging.  Click or drag the ruler: scrub.\n"
                "Space: play or pause.  Delete: remove the selection.  Ctrl+Z, Ctrl+Y: undo, redo.\n"
                "The bar under the lanes shares the room between them and the controls; double-click it for as the lanes need.\n"
                "Drag the window's edges or its corner to size it.");

            // The lanes take the room they need, the selection's controls the rest - or the share the bar was dragged to.
            const auto rows = rowsOf(s.draft);
            const float room = ImGui::GetContentRegionAvail().y, bar = 12.f * s.scale;
            static float split = -1.f;   // the lanes' share of the room, once the bar is moved
            static float wanted = 0.f;   // how tall the controls were last frame
            const float lanesNeed = rows.height + 2.f, leastControls = (std::min)(80.f * s.scale, room * .3f);
            float lanes = split > 0.f ? room * split : (std::min)(lanesNeed, (std::max)(room * .45f, room - bar - wanted));
            const float lo = (std::min)((std::min)(lanesNeed, 70.f * s.scale), room * .5f), hi = (std::max)(lo, room - bar - leastControls);
            lanes = std::clamp(lanes, lo, hi);
            if (ImGui::BeginChild("lanes", {0, lanes}, ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoScrollWithMouse)) timeline();
            ImGui::EndChild();
            {
                ImGui::InvisibleButton("##split", {ImGui::GetContentRegionAvail().x, bar});
                const bool over = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
                if (over || held) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
                if (held && io.MouseDelta.y != 0.f && room > 1.f) split = std::clamp((lanes + io.MouseDelta.y) / room, .08f, .92f);
                if (over && ImGui::IsMouseDoubleClicked(0)) split = -1.f;
                tip("Drag to share the room between the lanes and the controls. Double-click: as the lanes need.");
                const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
                const float middle = (a.y + b.y) * .5f, centre = (a.x + b.x) * .5f;
                auto* draw = ImGui::GetWindowDrawList();
                draw->AddLine({a.x + 8.f * s.scale, middle}, {b.x - 8.f * s.scale, middle}, over || held ? IM_COL32(236, 112, 140, 200) : lineColour, 1.f * s.scale);
                draw->AddRectFilled({centre - 28.f * s.scale, middle - 2.5f * s.scale}, {centre + 28.f * s.scale, middle + 2.5f * s.scale},
                                    ImGui::GetColorU32(over || held ? skin::gold : skin::coral), 3.f * s.scale);
            }
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0.f, 0.f, 0.f, 0.f});
            if (ImGui::BeginChild("controls", {0, 0}, ImGuiChildFlags_NavFlattened)) {
                properties();
                wanted = ImGui::GetCursorPosY() + ImGui::GetStyle().ItemSpacing.y;
            }
            ImGui::EndChild();
            ImGui::PopStyleColor();
            const auto& keys = ImGui::GetIO();
            if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !keys.WantTextInput) {
                if (ImGui::IsKeyPressed(ImGuiKey_Space, false) && !keys.NavVisible) s.scene.playing ? stage::pause() : s.play();
                if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) && chosen.kind != Kind::none) removeChosen();
                if (keys.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false)) s.back(keys.KeyShift);
                if (keys.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y, false)) s.back(true);
            }
        } else {
            ImGui::TextColored(skin::quiet, "Choose a pack to edit above, or make a New one.");
        }
        skin::sizeGrip();
    }
    skin::end();
}

}
