#pragma once

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <string>

// The flags beside the languages of F.A.P.S's windows, drawn from lines and boxes: a language is told by its flag by
// somebody who can read nothing else on the screen. A language without one here (a player's own table may be for any) has
// a globe.
namespace faps::ui::flags {

inline void star(ImDrawList* draw, ImVec2 at, float size, ImU32 colour, float turned = 0.f) {
    ImVec2 tips[10];
    for (int i = 0; i < 10; ++i) {
        const float angle = turned - 1.5707963f + i * .62831853f, far_ = i % 2 ? size * .382f : size;
        tips[i] = {at.x + far_ * std::cos(angle), at.y + far_ * std::sin(angle)};
    }
    draw->AddConcavePolyFilled(tips, 10, colour);
}

inline void draw(ImDrawList* list, ImVec2 from, ImVec2 to, const std::string& code) {
    const float w = to.x - from.x, h = to.y - from.y;
    const auto at = [&](float x, float y) { return ImVec2(from.x + w * x, from.y + h * y); };
    constexpr ImU32 white = IM_COL32(255, 255, 255, 255);
    struct Stripes {
        const char* code;
        bool upright;
        ImU32 first, second, third;
    };
    static constexpr Stripes stripes[]{
        {"de", false, IM_COL32(20, 20, 20, 255), IM_COL32(221, 0, 0, 255), IM_COL32(255, 206, 0, 255)},
        {"fr", true, IM_COL32(0, 38, 84, 255), white, IM_COL32(206, 17, 38, 255)},
        {"it", true, IM_COL32(0, 140, 69, 255), white, IM_COL32(205, 33, 42, 255)},
        {"nl", false, IM_COL32(174, 28, 40, 255), white, IM_COL32(33, 70, 139, 255)},
        {"hu", false, IM_COL32(206, 41, 57, 255), white, IM_COL32(71, 112, 80, 255)},
        {"ro", true, IM_COL32(0, 43, 127, 255), IM_COL32(252, 209, 22, 255), IM_COL32(206, 17, 38, 255)},
        {"ru", false, white, IM_COL32(0, 57, 166, 255), IM_COL32(213, 43, 30, 255)},
        {"bg", false, white, IM_COL32(0, 150, 110, 255), IM_COL32(214, 38, 18, 255)},
    };
    const auto language = code.substr(0, code.find('-'));
    // A country's own kind of a language ("pt-BR") is not told by another country's flag.
    const bool plain = code.size() == language.size() || code == "zh-Hans" || code == "zh-CN" || code == "en-GB";
    list->PushClipRect(from, to, true);
    bool drawn = plain;
    if (plain && language == "en") {
        list->AddRectFilled(from, to, IM_COL32(1, 33, 105, 255));
        list->AddLine(at(0, 0), at(1, 1), white, h * .24f);
        list->AddLine(at(1, 0), at(0, 1), white, h * .24f);
        constexpr ImU32 red = IM_COL32(200, 16, 46, 255);
        list->AddLine(at(0, 0), at(1, 1), red, h * .09f);
        list->AddLine(at(1, 0), at(0, 1), red, h * .09f);
        const auto cross = [&](float half, ImU32 colour) {
            list->AddRectFilled({from.x + w * .5f - h * half, from.y}, {from.x + w * .5f + h * half, to.y}, colour);
            list->AddRectFilled({from.x, from.y + h * (.5f - half)}, {to.x, from.y + h * (.5f + half)}, colour);
        };
        cross(.17f, white);
        cross(.1f, red);
    } else if (plain && language == "zh") {
        constexpr ImU32 yellow = IM_COL32(255, 222, 0, 255);
        list->AddRectFilled(from, to, IM_COL32(222, 41, 16, 255));
        star(list, at(.2f, .32f), h * .2f, yellow);
        for (const auto& place : {ImVec2(.38f, .14f), ImVec2(.46f, .27f), ImVec2(.46f, .45f), ImVec2(.38f, .58f)}) star(list, at(place.x, place.y), h * .075f, yellow, .4f);
    } else if (plain && language == "es") {
        list->AddRectFilled(from, to, IM_COL32(170, 21, 27, 255));
        list->AddRectFilled(at(0, .25f), at(1, .75f), IM_COL32(241, 191, 0, 255));
    } else if (plain && (language == "pl" || language == "uk" || language == "id")) {
        const bool polish = language == "pl", blue = language == "uk";
        list->AddRectFilled(from, at(1, .5f), polish ? white : blue ? IM_COL32(0, 87, 183, 255) : IM_COL32(206, 17, 38, 255));
        list->AddRectFilled(at(0, .5f), to, polish ? IM_COL32(220, 20, 60, 255) : blue ? IM_COL32(255, 215, 0, 255) : white);
    } else if (plain && language == "ja") {
        list->AddRectFilled(from, to, white);
        list->AddCircleFilled(at(.5f, .5f), h * .3f, IM_COL32(188, 0, 45, 255));
    } else {
        drawn = false;
        for (const auto& one : stripes) {
            if (!plain || language != one.code) continue;
            drawn = true;
            const ImU32 colours[]{one.first, one.second, one.third};
            for (int i = 0; i < 3; ++i)
                list->AddRectFilled(one.upright ? at(i / 3.f, 0) : at(0, i / 3.f), one.upright ? at((i + 1) / 3.f, 1) : at(1, (i + 1) / 3.f), colours[i]);
        }
    }
    if (!drawn) {
        constexpr ImU32 line = IM_COL32(255, 255, 255, 230);
        list->AddRectFilled(from, to, IM_COL32(74, 122, 160, 255));
        const float round = h * .4f, thick = (std::max)(1.f, h * .07f);
        list->AddCircle(at(.5f, .5f), round, line, 0, thick);
        list->AddEllipse(at(.5f, .5f), {round * .45f, round}, line, 0.f, 0, thick);
        list->AddLine({from.x + w * .5f - round, from.y + h * .5f}, {from.x + w * .5f + round, from.y + h * .5f}, line, thick);
    }
    list->PopClipRect();
    list->AddRect(from, to, IM_COL32(40, 20, 30, 200), 0.f, 0, (std::max)(1.f, h * .06f));
}

}
