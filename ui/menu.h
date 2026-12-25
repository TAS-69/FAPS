#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace faps::ui {
// Reads settings and opens the library. Call once, before the overlay starts.
void configure(const std::filesystem::path& bin);
// Marks the current window as one that takes the mouse.
void panelBounds(std::size_t index);
// Opens or closes the panel, as its key does.
void showPanel(bool open);

// From any thread, for the SDK: applied on the next frame.
void requestWindow(int window, bool shown);  // 0 F.A.P.S, 1 Play, 2 Studio, 3 Settings
bool windowShown(int window);
void requestChoose(const std::filesystem::path& folder);
void libraryChanged(const std::filesystem::path& folder);  // a pack was changed outside the windows
void setVolume(float value);
void setAudioOffset(float milliseconds);
void setPartnerContacts(bool on);
// The window's own settings for the SDK, by their [Settings] key: InterfaceSize (75 to 200), Volume (0 to 100),
// AudioOffset (-250 to 250 ms), Partners, HoldPlayer, FreeCamera, HideGameHud, ShowCameraHint, FadeWhilePlaying (0 or 1),
// FadeOpacity (5 to 100 %),
// MmdCamera (0 or 1), GameFieldOfView (20 to 120 degrees).
// False for any other key.
bool uiSetting(const char* key, float& value);
bool setUiSetting(const char* key, float value);
// Where the Studio window was left, as shares of the screen ([Studio] in FAPS\Settings.ini), so it comes back alike on any display.
// False when it has not been moved or sized yet.
bool studioPlace(float& x, float& y, float& width, float& height);
void saveStudioPlace(float x, float y, float width, float height);
// The lowest edge of the F.A.P.S and Play windows drawn this frame, in pixels; 0 when neither is open.
float upperWindowsBottom();
// Windows' folder of fonts, with a stroke at its end. The tests give another, as a computer without some of them has it.
std::string& fontFolder();
}
