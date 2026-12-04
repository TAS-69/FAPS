#pragma once
#include <Windows.h>

struct ImGuiIO;

namespace ml::input
{








    void Init(HWND hwnd);

    void MenuOpened();
    void MenuClosed();
    void InputModeChanged();
    SHORT AsyncKeyRaw(int key);
    // Mouse movement since the last call, in counts, for the free camera; and whether the right button is down.
    void TakeMouseDelta(float& dx, float& dy);
    bool RightButtonDown();
    // How often numpad Enter went down so far.
    unsigned NumpadEnters();

    void FeedInput(ImGuiIO& io);




    void SetOverlaySize(float w, float h);
}
