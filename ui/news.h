#pragma once

#include "../core/lang.h"

#include <initializer_list>

// "What's new" in F.A.P.S's first window (ui/menu.cpp drawNews): what a player will notice in this version, in a line or two
// each. Written here by hand when a version is made ready - the full list is CHANGELOG.md - so it
// is there with no connection and nothing is ever fetched.
namespace faps::ui::news {

// F.A.P.S's wiki, its first page, for the button beside it: opened in the player's own browser, and only when pressed.
constexpr const wchar_t* wiki = L"https://github.com/TAS-69/FAPS/wiki";

// In three groups, each with its title; one with nothing in it this time is left empty, and has no title either.
struct Group {
    const char* title;
    std::initializer_list<const char*> lines;
};
// Translators: the titles of What's new's three lists.
inline const Group groups[]{
    {TR_MARK("New"),
     {
         TR_MARK("Find a pack: sort by eight things, filter by tags, length and how many people, and keep favourites and tags of your own."),
         TR_MARK("Who may take part: keep a part for someone, a woman, a man or yourself, and save a whole cast to put back with a click."),
         TR_MARK("Hide everyone's gear: one button takes the whole cast's outfits, underwear and weapons out of the picture, and the end of the scene puts them back."),
         TR_MARK("First person: watch a scene through any character's own eyes."),
         TR_MARK("Loop smoothly: a pack goes round until you stop it, with no break where it starts again."),
         TR_MARK("Exact alignment: everyone moves exactly as the animation has them."),
         TR_MARK("Stages: go to any of them, step back one, or have them move on by themselves."),
         TR_MARK("Speed: play slower or faster, and step through a scene a frame at a time."),
         TR_MARK("Faces: softer ones, or a mild one for whoever the scene gives none."),
         TR_MARK("MMD cameras that film too high or too low can be corrected."),
         TR_MARK("Skyrim scenes bring their sounds with them. Import the ones you have once more to get theirs."),
         TR_MARK("Languages: F.A.P.S's windows follow the game's language (German, French and Chinese so far). The flag above changes it."),
         TR_MARK("The Controls button above shows F.A.P.S's keys, to change them. Wiki / guides opens the wiki in your browser."),
         TR_MARK("The mouse wheel sets how fast the free camera flies. That and its mouse sensitivity are in Settings too."),
     }},
    {TR_MARK("Changed"),
     {
         TR_MARK("The Studio's timeline is rebuilt: drag nearly everything by hand, zoom and scrub with sound, and move, copy or split several blocks at once."),
         TR_MARK("MMD cameras film through their own field of view, so close-ups, zooms and tilts look as they do in MMD."),
         TR_MARK("Hide the game's HUD while you film: choose in Settings what it hides, F.A.P.S's camera keys, Next button and notes too. The Play window has the same tick."),
         TR_MARK("Anyone near can be chosen at once, harpies too, and Fill in casts the parts that are left with whoever is nearest."),
         TR_MARK("Characters stay in the picture when the camera comes close."),
     }},
    {TR_MARK("Fixed"),
     {
         TR_MARK("Animations exported from Blender no longer come in reversed, and need no rest pose. Import yours once more."),
         TR_MARK("Standing women have straight legs, and their heels are on the floor."),
         TR_MARK("Clips that overlap blend as the Studio draws them, without a snap."),
         TR_MARK("The last Next works at the first press. Now and then it took two."),
         TR_MARK("Keys set in game stay through updates. If you had changed yours in FAPS.ini, set them once more with Controls."),
         TR_MARK("Hex Appeal's witches get their outfits back after a crash in the middle of a scene."),
         TR_MARK("What doesn't fit in F.A.P.S's windows scrolls inside their outline."),
     }},
};

}
