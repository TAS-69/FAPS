#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "menu.h"
#include "skin.h"
#include "studio.h"

#include "../vendor/ufbx/ufbx.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace faps::ui::skin {
namespace {

// Pictures kept in the font atlas, sampled down once to the size they are shown at.
struct Picture { int rect = -1, width = 0, height = 0; };
Picture logo, wordmark;
float wordmarkTall = 0.f;

ImU32 colour(const ImVec4& c, float alpha = 1.f) { return ImGui::GetColorU32({c.x, c.y, c.z, c.w * alpha}); }
ImVec4 mix(const ImVec4& a, const ImVec4& b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t}; }

// A rounded box shaded from top to bottom.
void shaded(ImDrawList* draw, ImVec2 from, ImVec2 to, const ImVec4& top, const ImVec4& bottom, float rounding) {
    if (to.x <= from.x || to.y <= from.y) return;
    const int first = draw->VtxBuffer.Size;
    draw->AddRectFilled(from, to, colour(top), (std::min)(rounding, (to.y - from.y) * .5f));
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw, first, draw->VtxBuffer.Size, from, {from.x, to.y}, colour(top), colour(bottom));
}

// A soft round-ended stroke through points.
void stroke(ImDrawList* draw, const std::vector<ImVec2>& points, float radius, ImU32 c) {
    if (points.empty()) return;
    draw->AddPolyline(points.data(), static_cast<int>(points.size()), c, 0, radius * 2.f);
    draw->AddCircleFilled(points.front(), radius, c, 24);
    draw->AddCircleFilled(points.back(), radius, c, 24);
}

void curve(std::vector<ImVec2>& out, ImVec2 a, ImVec2 b, ImVec2 c, ImVec2 d) {
    for (int i = out.empty() ? 0 : 1; i <= 14; ++i) {
        const float t = i / 14.f, u = 1.f - t;
        out.push_back({u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t * t * t * d.x,
                       u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t * t * t * d.y});
    }
}

// The logo's lettering. Each letter is a few strokes in a box one unit tall, leaning as the logo's do.
using Stroke = std::vector<ImVec2>;
const std::vector<std::vector<Stroke>>& letters() {
    static const auto made = [] {
        std::vector<std::vector<Stroke>> out(4);
        out[0] = {{{.10f, .0f}, {.08f, .5f}, {.05f, 1.f}}, {{.10f, .0f}, {.62f, .0f}}, {{.09f, .50f}, {.50f, .48f}}};
        out[1] = {{{.36f, .0f}, {.20f, .5f}, {.04f, 1.f}}, {{.36f, .0f}, {.54f, .5f}, {.70f, 1.f}}, {{.20f, .72f}, {.56f, .72f}}};
        Stroke bowl, snake;
        curve(bowl, {.10f, .0f}, {.86f, -.10f}, {.86f, .66f}, {.09f, .58f});
        out[2] = {{{.10f, .0f}, {.08f, .5f}, {.05f, 1.f}}, bowl};
        curve(snake, {.66f, .12f}, {.50f, -.08f}, {.04f, -.04f}, {.08f, .27f});
        curve(snake, {.08f, .27f}, {.12f, .54f}, {.72f, .42f}, {.68f, .76f});
        curve(snake, {.68f, .76f}, {.62f, 1.08f}, {.14f, 1.06f}, {.04f, .84f});
        out[3] = {snake};
        return out;
    }();
    return made;
}
constexpr float letterWidths[]{.66f, .76f, .74f, .74f};

// Draws F.A.P.S with its top left at `at`; returns how wide it came out.
float lettering(ImDrawList* draw, ImVec2 at, float height) {
    const float thick = height * .122f, gap = height * .13f;
    const auto& shapes = letters();
    const auto layer = [&](float radius, float dotRadius, ImU32 c, ImVec2 offset) {
        float x = at.x + thick;
        for (std::size_t l = 0; l < shapes.size(); ++l) {
            for (const auto& shape : shapes[l]) {
                auto points = shape;
                for (auto& p : points) p = {x + p.x * height + offset.x, at.y + thick + p.y * (height - thick * 2) + offset.y};
                stroke(draw, points, radius, c);
            }
            x += letterWidths[l] * height + gap;
            if (l + 1 < shapes.size()) {
                draw->AddCircleFilled({x + thick * .6f + offset.x, at.y + height - thick * 1.2f + offset.y}, dotRadius, c, 20);
                x += thick * 2.2f + gap * 1.4f;
            }
        }
        return x - at.x;
    };
    const float rim = (std::max)(2.f, height * .085f);
    layer(thick + rim, thick * 1.2f + rim, colour(outline), {0, rim * .4f});
    layer(thick + rim, thick * 1.2f + rim, colour(outline), {0, 0});
    const int first = draw->VtxBuffer.Size;
    const float width = layer(thick, thick * 1.2f, colour(coralTop), {0, 0});
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw, first, draw->VtxBuffer.Size, {at.x, at.y}, {at.x, at.y + height}, colour(coralTop), colour(coral));
    // Light along the tops.
    float x = at.x + thick;
    for (std::size_t l = 0; l < shapes.size(); ++l) {
        const auto& main = shapes[l].back().size() > 5 ? shapes[l].back() : shapes[l].front();
        const std::size_t take = main.size() > 5 ? main.size() / 5 : 2;
        std::vector<ImVec2> points;
        for (std::size_t i = 0; i < take; ++i)
            points.push_back({x + main[i].x * height - thick * .30f, at.y + thick + main[i].y * (height - thick * 2) - thick * .28f});
        if (main.size() <= 5 && points.size() == 2) points[1] = {points[0].x + (points[1].x - points[0].x) * .6f, points[0].y + (points[1].y - points[0].y) * .6f};
        stroke(draw, points, thick * .20f, colour(cream, .85f));
        x += letterWidths[l] * height + gap;
        if (l + 1 < shapes.size()) {
            draw->AddCircleFilled({x + thick * .30f, at.y + height - thick * 1.55f}, thick * .24f, colour(cream, .85f), 10);
            x += thick * 2.2f + gap * 1.4f;
        }
    }
    return width;
}

void frame(ImVec2 from, ImVec2 to, float s) {
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRectFullScreen();
    // The inside, then three rings around it that do not overlap it or each other: drawn see-through (see fade), the
    // window is as see-through as each of them, not darker where they would have been laid one over another.
    const int inside = draw->VtxBuffer.Size;
    shaded(draw, {from.x + 8.f * s, from.y + 8.f * s}, {to.x - 8.f * s, to.y - 8.f * s}, rgb(86, 26, 90), night, 14.f * s);
    backdrop(draw, inside, draw->VtxBuffer.Size);
    const auto ring = [&](float middle, float thick, const ImVec4& top, const ImVec4& bottom) {
        const int first = draw->VtxBuffer.Size;
        draw->AddRect({from.x + middle * s, from.y + middle * s}, {to.x - middle * s, to.y - middle * s}, colour(top), (22.f - middle) * s, 0, thick * s);
        if (top.x != bottom.x || top.y != bottom.y || top.z != bottom.z)
            ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw, first, draw->VtxBuffer.Size, from, {from.x, to.y}, colour(top), colour(bottom));
    };
    ring(7.f, 2.f, outline, outline);
    ring(4.f, 4.f, coralTop, coral);
    ring(1.f, 2.f, outline, outline);
    // Light along the ribbon.
    draw->AddLine({from.x + 26.f * s, from.y + 3.4f * s}, {to.x - 60.f * s, from.y + 3.4f * s}, colour(cream, .75f), 1.6f * s);
    draw->AddCircleFilled({to.x - 50.f * s, from.y + 3.6f * s}, 1.1f * s, colour(cream, .75f));
    draw->PopClipRect();
}

// The round close button. Returns true when pressed.
bool cross(ImVec2 centre, float radius) {
    ImGui::SetCursorScreenPos({centre.x - radius, centre.y - radius});
    const bool pressed = ImGui::InvisibleButton("##close", {radius * 2, radius * 2});
    const bool over = ImGui::IsItemHovered();
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddCircleFilled(centre, radius + 1.5f, colour(outline), 24);
    const int first = draw->VtxBuffer.Size;
    draw->AddCircleFilled(centre, radius, colour(coralTop), 24);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw, first, draw->VtxBuffer.Size, {centre.x, centre.y - radius}, {centre.x, centre.y + radius},
        colour(over ? cream : coralTop), colour(over ? coralTop : coral));
    const float arm = radius * .38f, thick = (std::max)(1.5f, radius * .24f);
    draw->AddLine({centre.x - arm, centre.y - arm}, {centre.x + arm, centre.y + arm}, colour(outline), thick);
    draw->AddLine({centre.x - arm, centre.y + arm}, {centre.x + arm, centre.y - arm}, colour(outline), thick);
    return pressed;
}

void candy(ImDrawList* draw, ImVec2 from, ImVec2 to, Candy kind, bool over, bool held) {
    const float s = studio().scale, round = (std::min)((to.y - from.y) * .5f, 15.f * s);
    ImVec4 top, bottom;
    switch (kind) {
    case Candy::coral: top = coralTop; bottom = coral; break;
    case Candy::gold: top = rgb(255, 236, 170); bottom = rgb(246, 182, 66); break;
    default: top = cream; bottom = lavender; break;
    }
    if (over) {
        top = mix(top, {1, 1, 1, 1}, .45f);
        bottom = mix(bottom, {1, 1, 1, 1}, .3f);
    }
    if (held) std::swap(top, bottom);
    draw->AddRectFilled({from.x, from.y + 1.f * s}, {to.x, to.y + 2.f * s}, colour(outline), round);
    draw->AddRectFilled(from, to, colour(outline), round);
    const float in = 1.8f * s;
    shaded(draw, {from.x + in, from.y + in}, {to.x - in, to.y - in}, top, bottom, round - in);
    if (!held && to.x - from.x > round * 2.4f) {
        const float y = from.y + in + 1.4f * s;
        draw->AddRectFilled({from.x + round * .95f, y}, {to.x - round * 1.5f, y + 2.f * s}, colour({1, 1, 1, 1}, kind == Candy::cloud ? .8f : .55f), 2.f * s);
        draw->AddCircleFilled({to.x - round * 1.15f, y + 1.f * s}, 1.2f * s, colour({1, 1, 1, 1}, kind == Candy::cloud ? .8f : .55f));
    }
}

void focusRing(ImVec2 from, ImVec2 to) {
    if (!ImGui::IsItemFocused() || !ImGui::GetIO().NavVisible) return;
    const float s = studio().scale;
    ImGui::GetWindowDrawList()->AddRect({from.x - 2 * s, from.y - 2 * s}, {to.x + 2 * s, to.y + 3 * s}, colour(gold), 16.f * s, 0, 2.f * s);
}

ImFont* strong() { return studio().strong ? studio().strong : studio().body; }

}

void style(float s) {
    auto& look = ImGui::GetStyle();
    look = ImGuiStyle();
    ImGui::StyleColorsDark();
    look.WindowRounding = 22;
    look.ChildRounding = look.PopupRounding = 12;
    look.FrameRounding = look.GrabRounding = look.TabRounding = look.ScrollbarRounding = 10;
    look.WindowPadding = {22, 18};
    look.FramePadding = {11, 5};
    look.ItemSpacing = {8, 8};
    look.ScrollbarSize = 12;
    look.GrabMinSize = 16;
    look.WindowBorderSize = 0;
    look.ChildBorderSize = look.PopupBorderSize = 2;
    look.FrameBorderSize = 1;
    look.DisabledAlpha = .5f;
    auto* c = look.Colors;
    c[ImGuiCol_WindowBg] = {0, 0, 0, 0};
    c[ImGuiCol_ChildBg] = well;
    c[ImGuiCol_PopupBg] = rgb(58, 16, 64, .98f);
    c[ImGuiCol_Border] = rgb(236, 112, 140);
    c[ImGuiCol_Text] = cream;
    c[ImGuiCol_TextDisabled] = quiet;
    c[ImGuiCol_TextSelectedBg] = rgb(247, 92, 124, .6f);
    c[ImGuiCol_FrameBg] = well;
    c[ImGuiCol_FrameBgHovered] = rgb(64, 18, 70);
    c[ImGuiCol_FrameBgActive] = rgb(88, 28, 92);
    c[ImGuiCol_Button] = coral;
    c[ImGuiCol_ButtonHovered] = coralTop;
    c[ImGuiCol_ButtonActive] = rose;
    c[ImGuiCol_Header] = rgb(247, 92, 124, .62f);
    c[ImGuiCol_HeaderHovered] = rgb(255, 158, 154, .45f);
    c[ImGuiCol_HeaderActive] = rgb(206, 52, 104, .9f);
    // Tabs in the same pink as highlighted rows and folders: the one open as a chosen row, the others softer.
    c[ImGuiCol_Tab] = rgb(247, 92, 124, .25f);
    c[ImGuiCol_TabHovered] = rgb(255, 158, 154, .55f);
    c[ImGuiCol_TabSelected] = c[ImGuiCol_Header];
    c[ImGuiCol_TabSelectedOverline] = coralTop;
    c[ImGuiCol_TabDimmed] = c[ImGuiCol_Tab];
    c[ImGuiCol_TabDimmedSelected] = c[ImGuiCol_TabSelected];
    c[ImGuiCol_TabDimmedSelectedOverline] = coralTop;
    c[ImGuiCol_CheckMark] = gold;
    c[ImGuiCol_SliderGrab] = coral;
    c[ImGuiCol_SliderGrabActive] = coralTop;
    c[ImGuiCol_ScrollbarBg] = {0, 0, 0, 0};
    c[ImGuiCol_ScrollbarGrab] = rgb(236, 112, 140, .8f);
    c[ImGuiCol_ScrollbarGrabHovered] = coralTop;
    c[ImGuiCol_ScrollbarGrabActive] = rose;
    c[ImGuiCol_Separator] = rgb(236, 112, 140, .5f);
    c[ImGuiCol_ResizeGrip] = rgb(236, 112, 140, .35f);
    c[ImGuiCol_ResizeGripHovered] = coralTop;
    c[ImGuiCol_ResizeGripActive] = coral;
    c[ImGuiCol_NavCursor] = gold;
    look.ScaleAllSizes(s);
}

namespace {
struct Source { std::vector<unsigned char> rgba; int width = 0, height = 0; };
// A picture from the module's resources, as tools\make_logo.py writes it.
bool readArt(int id, Source& out) {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&logo), &module);
    const auto found = FindResourceW(module, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
    const auto held = found ? LoadResource(module, found) : nullptr;
    const auto* bytes = held ? static_cast<const unsigned char*>(LockResource(held)) : nullptr;
    const std::size_t size = bytes ? SizeofResource(module, found) : 0;
    std::uint32_t head[3]{};
    if (size <= sizeof head) return false;
    std::memcpy(head, bytes, sizeof head);
    out.width = static_cast<int>(head[0]);
    out.height = static_cast<int>(head[1]);
    if (out.width < 1 || out.height < 1 || out.width > 4096 || out.height > 4096 || head[2] > size - sizeof head) return false;
    out.rgba.resize(std::size_t(out.width) * out.height * 4);
    ufbx_inflate_input input{};
    input.total_size = head[2];
    input.data = bytes + sizeof head;
    input.data_size = head[2];
    ufbx_inflate_retain retain{};
    return ufbx_inflate(out.rgba.data(), out.rgba.size(), &input, &retain) == static_cast<ptrdiff_t>(out.rgba.size());
}

// Box-filtered down into its place in the atlas, colour weighted by coverage so edges stay clean.
void blit(const Source& source, const Picture& picture, unsigned char* pixels, int tw) {
    const auto* spot = ImGui::GetIO().Fonts->GetCustomRectByIndex(picture.rect);
    const int wide = source.width, high = source.height;
    for (int y = 0; y < picture.height; ++y)
        for (int x = 0; x < picture.width; ++x) {
            const int x0 = x * wide / picture.width, x1 = (std::max)(x0 + 1, (x + 1) * wide / picture.width);
            const int y0 = y * high / picture.height, y1 = (std::max)(y0 + 1, (y + 1) * high / picture.height);
            float sum[4]{};
            int count = 0;
            for (int sy = y0; sy < (std::min)(y1, high); ++sy)
                for (int sx = x0; sx < (std::min)(x1, wide); ++sx) {
                    const auto* p = &source.rgba[(std::size_t(sy) * wide + sx) * 4];
                    for (int n = 0; n < 3; ++n) sum[n] += p[n] * p[3] / 255.f;
                    sum[3] += p[3];
                    ++count;
                }
            auto* out = pixels + (std::size_t(spot->Y + y) * tw + spot->X + x) * 4;
            for (int n = 0; n < 3; ++n) out[n] = static_cast<unsigned char>(sum[3] > 0 ? std::clamp(sum[n] * 255.f / sum[3], 0.f, 255.f) : 0.f);
            out[3] = static_cast<unsigned char>(count ? sum[3] / count : 0.f);
        }
}

// Text sits in the middle of its line by its capitals: each font's glyphs are moved so a capital's middle is the
// line's middle. Fonts put room for descenders below, which leaves words looking low in buttons and boxes.
void centreText() {
    for (auto* font : ImGui::GetIO().Fonts->Fonts) {
        const auto* capital = font->FindGlyphNoFallback('H');
        if (!capital) continue;
        const float shift = std::round(font->FontSize * .5f - (capital->Y0 + capital->Y1) * .5f);
        if (shift == 0.f) continue;
        for (auto& glyph : font->Glyphs) {
            glyph.Y0 += shift;
            glyph.Y1 += shift;
        }
    }
}

bool draw(const Picture& picture, ImDrawList* list, ImVec2 at) {
    if (picture.rect < 0) return false;
    auto& fonts = *ImGui::GetIO().Fonts;
    ImVec2 a, b;
    fonts.CalcCustomRectUV(fonts.GetCustomRectByIndex(picture.rect), &a, &b);
    list->AddImage(fonts.TexID, at, {at.x + picture.width, at.y + picture.height}, a, b);
    return true;
}
}

void art(float s, std::size_t extra) {
    auto& fonts = *ImGui::GetIO().Fonts;
    logo = wordmark = {};
    Source big, word;
    const bool haveLogo = readArt(101, big), haveWord = readArt(102, word);
    fonts.TexDesiredWidth = 2048;
    if (extra) {
        // Direct3D takes no picture longer than 16384 either way, and a height rounded up to a power of two would double
        // what a large one takes. Three fonts, two at 16 and one at 20, each character with a pixel round it.
        const float body = 16.f * s + 2.f, title = 20.f * s + 2.f, area = static_cast<float>(extra + 1500) * (2.f * body * body + title * title);
        fonts.Flags |= ImFontAtlasFlags_NoPowerOfTwoHeight;
        fonts.TexDesiredWidth = area > 4096.f * 12000.f ? 8192 : area > 2048.f * 6000.f ? 4096 : 2048;
    } else fonts.Flags &= ~ImFontAtlasFlags_NoPowerOfTwoHeight;
    if (haveLogo) {
        logo.width = (std::min)(big.width, static_cast<int>(400.f * s));
        logo.height = (std::max)(1, big.height * logo.width / big.width);
        logo.rect = fonts.AddCustomRectRegular(logo.width, logo.height);
    }
    if (haveWord) {
        // The window headings' F.A.P.S, at the height they are drawn.
        wordmarkTall = 34.f * s;
        wordmark.height = (std::min)(word.height, static_cast<int>(std::round(wordmarkTall)));
        wordmark.width = (std::max)(1, word.width * wordmark.height / word.height);
        wordmark.rect = fonts.AddCustomRectRegular(wordmark.width, wordmark.height);
    }
    unsigned char* pixels = nullptr;
    int tw = 0, th = 0;
    fonts.GetTexDataAsRGBA32(&pixels, &tw, &th);
    for (auto* picture : {&logo, &wordmark})
        if (picture->rect >= 0 && (!pixels || !fonts.GetCustomRectByIndex(picture->rect)->IsPacked())) picture->rect = -1;
    if (pixels && logo.rect >= 0) blit(big, logo, pixels, tw);
    if (pixels && wordmark.rect >= 0) blit(word, wordmark, pixels, tw);
    centreText();
}

std::string capitals(const char* text) {
    std::string upper = text;
    for (auto& c : upper) if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    if (std::all_of(upper.begin(), upper.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; })) return upper;
    const auto wide = lang::wide(text);
    std::wstring large(wide.size() * 2, L'\0');
    const int size = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, wide.c_str(), static_cast<int>(wide.size()), large.data(), static_cast<int>(large.size()), nullptr, nullptr, 0);
    if (size <= 0) return upper;
    std::string out(static_cast<std::size_t>(size) * 3, '\0');
    out.resize(static_cast<std::size_t>((std::max)(0, WideCharToMultiByte(CP_UTF8, 0, large.data(), size, out.data(), static_cast<int>(out.size()), nullptr, nullptr))));
    return out;
}

namespace {
// The window being drawn has its rows cut off at its frame (begin), till end().
bool framed = false;
}

bool begin(const char* id, const char* heading, bool* open, std::size_t panel, ImGuiWindowFlags flags) {
    const float s = studio().scale;
    const bool drawn = ImGui::Begin(id, nullptr, flags | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse);
    if (!drawn) return false;
    // Kept on the screen: a window left past its edge - a smaller display, a lower resolution, a smaller interface -
    // comes back far enough in to be taken hold of.
    {
        const auto display = ImGui::GetIO().DisplaySize;
        const auto at = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        const float keepIn = 160.f * s;
        const ImVec2 to{std::clamp(at.x, (std::min)(0.f, keepIn - size.x), (std::max)(0.f, display.x - keepIn)),
                        std::clamp(at.y, 0.f, (std::max)(0.f, display.y - 60.f * s))};
        if ((to.x != at.x || to.y != at.y) && !ImGui::IsMouseDown(0)) ImGui::SetWindowPos(to);
    }
    panelBounds(panel);
    const auto from = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    const ImVec2 to{from.x + size.x, from.y + size.y};
    frame(from, to, s);
    auto* draw = ImGui::GetWindowDrawList();
    const auto start = ImGui::GetCursorScreenPos();
    const float tall = 30.f * s;
    const float reach = ImGui::GetCurrentWindow()->DC.CursorMaxPos.x;
    if (cross({to.x - 26.f * s, from.y + 27.f * s}, 10.f * s) && open) *open = false;
    // It stands in the window's frame, which is no sign of a line that has no room (noteWidth in words.h).
    if (!lang::english()) ImGui::GetCurrentWindow()->DC.CursorMaxPos.x = reach;
    ImGui::SetCursorScreenPos(start);
    // Whatever is drawn from here on ends inside the frame: the frame is drawn first, and would be drawn over.
    ImGui::PushClipRect({from.x + 8.f * s, from.y + 8.f * s}, {to.x - 8.f * s, to.y - 8.f * s}, true);
    framed = true;
    if (!heading) {
        if (logo.rect >= 0) {
            const float x = std::floor(from.x + (size.x - logo.width) * .5f);
            skin::draw(logo, draw, {x, start.y});
            ImGui::Dummy({static_cast<float>(logo.width), static_cast<float>(logo.height)});
        } else {
            const float width = lettering(draw, {start.x, start.y}, 64.f * s);
            ImGui::Dummy({width, 70.f * s});
        }
        return true;
    }
    // The F.A.P.S lettering, drawn from its picture; strokes only when the picture is missing.
    float width = 0.f;
    float drop = 0.f;
    if (wordmark.rect >= 0) {
        drop = (tall - wordmark.height) * .5f;
        skin::draw(wordmark, draw, {std::floor(start.x), std::floor(start.y + drop)});
        width = static_cast<float>(wordmark.width);
    } else width = lettering(draw, start, tall);
    ImGui::PushFont(studio().title);
    const auto upper = capitals(heading);
    const auto text = ImGui::CalcTextSize(upper.c_str());
    // The heading sits on a ribbon like the logo's.
    const ImVec2 a{start.x + width + 14.f * s, start.y + 1.f * s}, b{a.x + text.x + 64.f * s, a.y + tall - 1.f * s};
    draw->AddRectFilled(a, b, colour(outline), 14.f * s);
    shaded(draw, {a.x + 1.5f * s, a.y + 1.5f * s}, {b.x - 1.5f * s, b.y - 1.5f * s}, coralTop, coral, 13.f * s);
    draw->AddRectFilled({a.x + 4.f * s, a.y + 4.f * s}, {b.x - 4.f * s, b.y - 4.f * s}, colour(outline), 11.f * s);
    const float middle = (a.y + b.y) * .5f;
    sparkle(draw, {a.x + 18.f * s, middle}, 6.f * s, colour(cream));
    sparkle(draw, {b.x - 18.f * s, middle}, 6.f * s, colour(cream));
    draw->AddText({a.x + 32.f * s, middle - text.y * .5f}, colour(cream), upper.c_str());
    ImGui::PopFont();
    ImGui::Dummy({width + text.x + 80.f * s, tall + 4.f * s});
    return true;
}

void end() {
    if (framed) ImGui::PopClipRect();
    framed = false;
    ImGui::End();
}

float buttonWidth(const char* label, float made) { return lang::english() ? made : (std::max)(made, buttonWidth(label)); }

float buttonWidth(const char* label) {
    ImGui::PushFont(strong());
    const float width = ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.f;
    ImGui::PopFont();
    return width;
}

bool button(const char* label, const ImVec2& size, Candy kind) {
    ImGui::PushFont(strong());
    const auto text = ImGui::CalcTextSize(label, nullptr, true);
    ImVec2 box = size;
    if (box.x <= 0) box.x = box.x < 0 ? ImGui::GetContentRegionAvail().x : text.x + ImGui::GetStyle().FramePadding.x * 2.f;
    // A width that was chosen for the English word is a least width for another language's.
    if (!lang::english()) box.x = (std::max)(box.x, text.x + ImGui::GetStyle().FramePadding.x * 2.f);
    if (box.y <= 0) box.y = ImGui::GetFrameHeight();
    const bool pressed = ImGui::InvisibleButton(label, box, ImGuiButtonFlags_EnableNav);
    const auto from = ImGui::GetItemRectMin(), to = ImGui::GetItemRectMax();
    auto* draw = ImGui::GetWindowDrawList();
    const bool held = ImGui::IsItemActive();
    candy(draw, from, to, kind, ImGui::IsItemHovered(), held);
    focusRing(from, to);
    const float y = from.y + (box.y - text.y) * .5f + (held ? 1.f : 0.f), x = from.x + (box.x - text.x) * .5f;
    draw->AddText({x, y}, colour(outline), label, ImGui::FindRenderedTextEnd(label));
    ImGui::PopFont();
    return pressed;
}

bool playButton(const char* label, const ImVec2& size) {
    auto* list = ImGui::GetWindowDrawList();
    const int from = list->VtxBuffer.Size;
    const bool pressed = button(label, size, Candy::coral);
    keep(list, from, list->VtxBuffer.Size);
    return pressed;
}

namespace {
// Vertices marked this frame: kept as drawn, or a backdrop.
struct Marked {
    ImDrawList* list;
    int from, to;
    bool kept;
};
std::vector<Marked> marked;
}

void keep(ImDrawList* list, int fromVertex, int toVertex) {
    if (list && toVertex > fromVertex) marked.push_back({list, fromVertex, toVertex, true});
}

void backdrop(ImDrawList* list, int fromVertex, int toVertex) {
    if (list && toVertex > fromVertex) marked.push_back({list, fromVertex, toVertex, false});
}

void fade(float shown, float least) {
    std::vector<Marked> ranges;
    ranges.swap(marked);
    auto* context = ImGui::GetCurrentContext();
    if (!context || shown >= .999f) return;
    shown = std::clamp(shown, 0.f, 1.f);
    // The fills behind everything go from as drawn to nothing as the windows fade: a faded window is its outline and
    // what is in it, the scene showing through the rest.
    const float behind = least >= .999f ? shown : shown * std::clamp((shown - least) / (1.f - least), 0.f, 1.f);
    std::sort(ranges.begin(), ranges.end(), [](const Marked& a, const Marked& b) { return a.list != b.list ? a.list < b.list : a.from < b.from; });
    for (ImGuiWindow* window : context->Windows) {
        if (!window->Active || !window->DrawList) continue;
        // F.A.P.S's windows are "###faps..."; their children share their root. Popups and tooltips are left alone: they
        // are only there while something is being chosen.
        const ImGuiWindow* root = window->RootWindow ? window->RootWindow : window;
        if (!root->Name || std::strncmp(root->Name, "###faps", 7) != 0) continue;
        auto& vertices = window->DrawList->VtxBuffer;
        auto range = std::find_if(ranges.begin(), ranges.end(), [&](const Marked& m) { return m.list == window->DrawList; });
        for (int i = 0; i < vertices.Size; ++i) {
            while (range != ranges.end() && range->list == window->DrawList && i >= range->to) ++range;
            const bool inRange = range != ranges.end() && range->list == window->DrawList && i >= range->from;
            if (inRange && range->kept) continue;
            const float by = inRange ? behind : shown;
            auto& c = vertices[i].col;
            const auto alpha = static_cast<ImU32>(((c & IM_COL32_A_MASK) >> IM_COL32_A_SHIFT) * by + .5f);
            c = (c & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
        }
    }
}

void sizeGrip() {
    const float s = studio().scale;
    const auto at = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    const ImVec2 corner{at.x + size.x, at.y + size.y};
    // ImGui takes the drag in the corner; this shows where. Three strokes along the frame's rounded corner.
    const auto mouse = ImGui::GetIO().MousePos;
    const float reach = 28.f * s;
    const bool over = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                      mouse.x > corner.x - reach && mouse.y > corner.y - reach && mouse.x <= corner.x && mouse.y <= corner.y;
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRectFullScreen();
    const auto tone = colour(over ? gold : cream, over ? 1.f : .7f);
    for (int k = 0; k < 3; ++k) {
        const float o = (6.f + 5.f * k) * s;
        draw->AddLine({corner.x - o - 3.f * s, corner.y - 6.f * s}, {corner.x - 6.f * s, corner.y - o - 3.f * s}, tone, 1.6f * s);
    }
    draw->PopClipRect();
}

bool panelButton(const char* label, const char* key, bool on) {
    const float s = studio().scale;
    const ImVec2 box{ImGui::GetContentRegionAvail().x, 40.f * s};
    const bool pressed = ImGui::InvisibleButton(label, box, ImGuiButtonFlags_EnableNav);
    const auto from = ImGui::GetItemRectMin(), to = ImGui::GetItemRectMax();
    auto* draw = ImGui::GetWindowDrawList();
    candy(draw, from, to, on ? Candy::coral : Candy::cloud, ImGui::IsItemHovered(), ImGui::IsItemActive());
    focusRing(from, to);
    const float middle = (from.y + to.y) * .5f;
    sparkle(draw, {from.x + 24.f * s, middle}, 7.f * s, colour(on ? gold : coral));
    ImGui::PushFont(studio().title);
    draw->AddText({from.x + 42.f * s, middle - ImGui::GetFontSize() * .5f}, colour(outline), label, ImGui::FindRenderedTextEnd(label));
    ImGui::PopFont();
    if (key && *key) {
        const auto text = ImGui::CalcTextSize(key);
        const ImVec2 a{to.x - text.x - 30.f * s, middle - text.y * .5f - 3.f * s}, b{to.x - 12.f * s, middle + text.y * .5f + 3.f * s};
        draw->AddRectFilled(a, b, colour(outline), 10.f * s);
        draw->AddText({a.x + 9.f * s, middle - text.y * .5f}, colour(cream), key);
    }
    return pressed;
}

void sparkle(ImDrawList* draw, ImVec2 c, float r, ImU32 col) {
    const float w = r * .27f;
    draw->AddQuadFilled({c.x, c.y - r}, {c.x + w, c.y}, {c.x, c.y + r}, {c.x - w, c.y}, col);
    draw->AddQuadFilled({c.x - r, c.y}, {c.x, c.y - w}, {c.x + r, c.y}, {c.x, c.y + w}, col);
}

void block(ImDrawList* draw, ImVec2 from, ImVec2 to, const ImVec4& tone, bool selected) {
    const float s = studio().scale, round = 8.f * s;
    draw->AddRectFilled(from, to, colour(selected ? gold : outline), round);
    const float in = selected ? 2.f * s : 1.4f * s;
    shaded(draw, {from.x + in, from.y + in}, {to.x - in, to.y - in}, mix(tone, {1, 1, 1, 1}, .22f), tone, round - in);
    if (to.x - from.x > round * 3.f)
        draw->AddRectFilled({from.x + round, from.y + in + 1.2f * s}, {to.x - round, from.y + in + 2.8f * s}, colour({1, 1, 1, 1}, .38f), 2.f * s);
}

}
