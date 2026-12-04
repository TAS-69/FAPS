#pragma once
#include <atomic>
#include <array>
#include <Windows.h>

namespace ml
{


    inline constexpr ULONG_PTR shortcutInputTag = 0x4D414354;



    struct State
    {
        std::atomic<bool> sendingShortcut{false};
        std::atomic<bool> menuOpen{false};
        std::atomic<bool> mouseActive{false};
        std::atomic<bool> textEditing{false};
        std::atomic<bool> blockGameInput{true};
        std::atomic<bool> closeRequested{false};  // the game window was asked to close: whatever holds input lets go
        struct PanelBounds {
            std::atomic<float> left{0}, top{0}, right{0}, bottom{0};
        };
        std::array<PanelBounds, 6> panels;
        std::atomic<DWORD> renderTid{0};


        std::atomic<unsigned> padShortcut{0};




        std::atomic<DWORD> lastDrawAt{0};










        bool Visible() const
        {
            if (!menuOpen) return false;
            const DWORD drawn = lastDrawAt.load();
            return drawn && (GetTickCount() - drawn) < 500;
        }
        bool PointerOver(float x,float y) const {
            if (!Visible()) return false;
            for (const auto& panel : panels)
                if (x >= panel.left && x < panel.right && y >= panel.top && y < panel.bottom) return true;
            return false;
        }
        bool BlocksGameInput() const {return Visible()&&blockGameInput;}
        bool CapturesKeyboard() const {return Visible()&&(blockGameInput||textEditing);}
        bool Captures() const {return Visible()&&(blockGameInput||mouseActive);}



        static bool ForegroundIsOurs()
        {
            DWORD pid = 0;
            GetWindowThreadProcessId(GetForegroundWindow(), &pid);
            return pid == GetCurrentProcessId();
        }

        static State& Get()
        {
            static State s;
            return s;
        }
    };
}
