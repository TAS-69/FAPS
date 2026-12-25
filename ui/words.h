#pragma once

#include "../core/lang.h"
#include "skin.h"
#include "studio.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <string>

// Room for words that are longer in another language. The windows were laid out for English, and in English every one of
// these comes to exactly what it was laid out as.
namespace faps::ui {

// A label (TRL) with one ID in every language, English too. A translated one has its English for an ID of its own ("###"),
// which is not the ID the bare English has: no matter to a button, but a heading's being open and the tab chosen are kept
// by the ID, and would be lost as English is changed for another language.
inline const char* steady(const char* label) {
    static std::map<std::string, std::string> all;
    auto& whole = all[label];
    if (whole.empty()) whole = std::strstr(label, "###") ? std::string(label) : std::string(label) + "###" + label;
    return whole.c_str();
}

// On the line so far, `column` from the window's edge (at 100%); or just behind what stands there, where it reaches further.
inline void beside(float column) {
    const auto* window = ImGui::GetCurrentWindow();
    const float at = column * studio().scale, ends = ImGui::GetItemRectMax().x - window->Pos.x + window->Scroll.x + ImGui::GetStyle().ItemSpacing.x;
    if (!lang::english() && ends > at) ImGui::SameLine();
    else ImGui::SameLine(at);
}

// What the pointer rests on, said beside it; a long one over several lines.
inline void showTip(const char* text) {
    if (ImGui::BeginTooltipEx(ImGuiTooltipFlags_OverridePrevious, ImGuiWindowFlags_None)) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 36.f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

// ImGui::Combo over a table of English items (TR_MARK), each shown in the language chosen. Outside English it is as wide as
// the longest of them needs, where the line has the room.
inline bool combo(const char* label, int* chosen, const char* const* items, int count) {
    const auto item = [](void* all, int i) { return lang::tr(static_cast<const char* const*>(all)[i]); };
    if (!lang::english()) {
        float needs = 0.f;
        for (int i = 0; i < count; ++i) needs = (std::max)(needs, ImGui::CalcTextSize(lang::tr(items[i])).x);
        needs += ImGui::GetStyle().FramePadding.x * 2.f + ImGui::GetFrameHeight();
        const float wide = ImGui::CalcItemWidth();
        ImGui::SetNextItemWidth((std::max)(wide, (std::min)(needs, ImGui::GetContentRegionAvail().x)));
    }
    return ImGui::Combo(label, chosen, item, const_cast<void*>(static_cast<const void*>(items)), count);
}
template <int count> bool combo(const char* label, int* chosen, const char* const (&items)[count]) { return combo(label, chosen, items, count); }

// The windows that keep one width: made for English, and as much wider as another language's words turned out to need, up
// to two fifths more and never past the screen. What is wrapped, and what fills its window, needs nothing.
struct Widened {
    float by = 0.f;      // at 100%
    unsigned words = 0;  // the language it was measured in (lang::generation)
};
inline std::map<std::string, Widened>& widened() {
    static std::map<std::string, Widened> all;
    return all;
}
// How wide a window is to be, at 100%.
inline float widthOf(const char* window, float made) {
    if (lang::english()) return made;
    auto& more = widened()[window];
    if (more.words != lang::generation()) more = {0.f, lang::generation()};
    const float screen = (ImGui::GetIO().DisplaySize.x - 16.f) / studio().scale;
    return (std::max)(made, (std::min)({made + more.by, made * 1.4f, screen}));
}
// Inside it, once all of it is drawn (and inside a part of it that scrolls by itself, before that ends): what stuck out.
inline void noteWidth(const char* window) {
    if (lang::english()) return;
    const auto* here = ImGui::GetCurrentWindow();
    const float out = here->DC.CursorMaxPos.x - here->WorkRect.Max.x;
    if (out > 1.f && !here->SkipItems) widened()[window].by += out / studio().scale;
}

}
