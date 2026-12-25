#pragma once

#include <imgui.h>

#include <cstddef>
#include <string>

// The look, taken from the logo: plum outlines, coral candy, cream and lavender, gold light.
namespace faps::ui::skin {

constexpr ImVec4 rgb(int r, int g, int b, float a = 1.f) { return {r / 255.f, g / 255.f, b / 255.f, a}; }
constexpr ImVec4 outline = rgb(58, 12, 62), plum = rgb(78, 22, 82), night = rgb(44, 12, 52), well = rgb(34, 8, 42), cream = rgb(255, 241, 232),
                 lavender = rgb(216, 188, 224), coralTop = rgb(255, 158, 154), coral = rgb(247, 92, 124), rose = rgb(206, 52, 104), gold = rgb(255, 205, 92),
                 quiet = rgb(206, 172, 212), bad = rgb(255, 150, 110), good = rgb(255, 214, 120);

enum class Candy { cloud, coral, gold };

// Colours and rounding for ImGui's own widgets.
void style(float scale);
// Call once the fonts are added: builds the atlas with the logo in it. `extra` is how many characters each font has beyond
// its own, when they are a language's (Chinese has thousands): a few names' are not worth telling.
void art(float scale, std::size_t extra = 0);
// Text in capitals, in any script that has them, as the headings are drawn.
std::string capitals(const char* text);

// A framed window with its heading: the F.A.P.S lettering beside `heading`, or the logo when there is none.
bool begin(const char* id, const char* heading, bool* open, std::size_t panel, ImGuiWindowFlags flags = 0);
void end();

bool button(const char* label, const ImVec2& size = {0, 0}, Candy candy = Candy::cloud);
// The play or pause button: a coral button that stays as it is while the windows fade (see fade).
bool playButton(const char* label, const ImVec2& size = {0, 0});
// While a scene plays: every F.A.P.S window, its parts and children, drawn at `shown` of itself - all but what keep()
// marked this frame, left as it is, and what backdrop() marked, the large fills behind everything, which go on fading
// to nothing as `shown` comes down to `least`. Call once a frame, after every window is drawn; 1 leaves them as drawn.
void keep(ImDrawList* list, int fromVertex, int toVertex);
void backdrop(ImDrawList* list, int fromVertex, int toVertex);
void fade(float shown, float least);
// The size grip at the window's bottom right, over its frame, where the drag that resizes it is taken.
void sizeGrip();
// A wide button that opens and closes a panel, with its key.
bool panelButton(const char* label, const char* key, bool on);
// What a button of this label takes, for laying rows out.
float buttonWidth(const char* label);
// And one of a width of its own (in pixels), which only a longer word of another language widens.
float buttonWidth(const char* label, float made);

void sparkle(ImDrawList* draw, ImVec2 centre, float radius, ImU32 colour);
// A clip on the timeline.
void block(ImDrawList* draw, ImVec2 from, ImVec2 to, const ImVec4& colour, bool selected);

}
