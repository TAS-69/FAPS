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

    // Kliffhanger's chromatic aberration this frame, from 0 (none) to 1.
    float AberrationStrength();
    // The screen grade this frame (Kliffhanger's effect saturation, exposure
    // and temperature), applied with the aberration pass.
    struct ScreenGrade {
        float saturation = 1.f, exposure = 1.f, gain[3] = {1.f, 1.f, 1.f};
        bool on = false;
    };
    ScreenGrade CurrentGrade();
}
