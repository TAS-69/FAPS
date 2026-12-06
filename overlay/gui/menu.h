#pragma once

namespace ml::gui
{

    void InitStyle(float scale);



    bool FontsNeedRebuild();
    void RebuildFonts();


    void SetDisplayHeight(float height);

    void PollToggle();

    bool WantsDraw();



    void FeedInput();

    void Render();

    // The screen effects this frame (a pack's Effects row and other mods'), as
    // the screen pass takes them (aberration.hlsl's Params). Off: the pass
    // is not drawn at all.
    struct ScreenPass {
        bool on = false, grading = false;
        float aberration = 0.f;  // 0 to 1
        float saturation = 1.f, exposure = 1.f, gain[3] = {1.f, 1.f, 1.f};
        float contrast = 1.f, hue = 0.f, vignette = 0.f, bars = 0.f;
        float fade[4] = {0.f, 0.f, 0.f, 0.f};  // colour (linear, 1 the game's white) and how far
        float tint[4] = {1.f, 1.f, 1.f, 0.f};  // colour and how far
        float blur = 0.f, focusBlur = 0.f, focus[2] = {.5f, .5f}, focusRadius = 0.f, focusFeather = 0.f;
    };
    ScreenPass CurrentScreen(float aspect);
}
