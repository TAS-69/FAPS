#pragma once

#include "../game/library.h"
#include "../game/stage.h"

#include <filesystem>
#include <functional>
#include <future>
#include <string>
#include <vector>

#include <imgui.h>

// What the windows share.
namespace faps::ui {

struct Studio {
    float scale = 1.f;
    ImFont* body = nullptr;
    ImFont* title = nullptr;
    ImFont* strong = nullptr;

    std::vector<library::Item> items;
    std::filesystem::path chosen;        // the pack being played or edited
    Pack draft;                          // that pack as edited
    bool mainOpen = false, playOpen = false, studioOpen = false, settingsOpen = false;
    bool anyOpen() const { return mainOpen || playOpen || studioOpen || settingsOpen; }

    std::vector<Character> nearby;
    std::vector<std::uintptr_t> cast;    // per role
    stage::Status scene;

    std::future<library::Result> job;    // an import, one at a time
    std::string jobName;
    std::string message;
    bool messageBad = false;

    std::vector<Pack> undo, redo;
    bool dirty = false;
    double savedAt = 0.;

    void say(std::string text, bool bad = false) { message = std::move(text); messageBad = bad; }
    void refresh();
    void choose(const std::filesystem::path& folder);
    void remember();      // before a change, for undo
    void changed();       // after one: plays and saves it
    void save();
    void back(bool forward);
    void start(std::string name, std::function<library::Result()> work);
    bool busy() const { return job.valid(); }
    void play(double from = -1.);
    void openScene();     // opens the scene without playing, for scrubbing
    stage::Cast castOf(std::size_t role) const;
    void fillCast();
};
Studio& studio();

// Asks for files on a thread of its own; the result comes back through `done` on the render thread.
void pickFiles(const wchar_t* title, const wchar_t* label, const wchar_t* patterns, bool several,
               std::function<void(std::vector<std::filesystem::path>)> done);
void pollPickers();
bool picking();

bool inputText(const char* label, std::string& value, const char* hint = nullptr);
void tip(const char* text);

void drawStudio();

}
