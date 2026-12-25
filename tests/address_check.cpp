// Resolves the mod's addresses against the installed game on disk.
#include "../game/addresses.h"

#include <cstdio>

namespace ml::Log { void Write(const char*, const char*, ...) {} }

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    const auto a = faps::resolveAddresses(argv[1]);
    std::printf("build %08x: %s %s%s%s\n", a.stamp, a.ready ? "ready" : "NOT READY", a.detail.c_str(),
        a.missing.empty() ? "" : "; optional missing: ", a.missing.c_str());
    if (!a.learned.empty()) std::printf("  learned in game instead (no RTTI or code on this build): %s\n", a.learned.c_str());
    const auto show = [](const char* name, unsigned long long value) { std::printf("  %-16s %llx\n", name, value); };
    show("control", a.control);
    show("manager", a.manager);
    show("container", a.container);
    show("player", a.player);
    show("actor", a.actor);
    show("owner", a.owner);
    show("managerGlobal", a.managerGlobal);
    show("characterTable", a.characterTable);
    show("frame", a.frame);
    show("frame site", a.frameSites[0]);
    show("frame site", a.frameSites[1]);
    show("helpers", a.helpers);
    show("helper site", a.helperSites[0]);
    show("helper site", a.helperSites[1]);
    show("upload", a.upload);
    show("upload site", a.uploadSite);
    show("buildAiEvent", a.buildAiEvent);
    show("waitStart", a.waitStart);
    show("waitEnd", a.waitEnd);
    show("partSet", a.partSet);
    show("partGet", a.partGet);
    show("intern", a.intern);
    show("internTable", a.internTable);
    show("cameraPose", a.cameraPose);
    show("cameraScene", a.cameraScene);
    show("cameraCurrent", a.cameraCurrent);
    show("worldRoot", a.worldRoot);
    show("cameraManager", a.cameraManager);
    show("partSwitch", a.partSwitch);
    for (std::uint32_t i = 0; i < a.partSwitchSiteCount; ++i) show("partSwitch site", a.partSwitchSites[i]);
    show("itemTransform", a.itemTransform);
    show("nodeWorld", a.nodeWorld);
    show("renderHud", a.renderHud);
    show("HUD site", a.hudSite);
    show("lensComposer", a.lensComposer);
    // 7e0 on every build seen (Kliffhanger's two and 6b2386b5): the composer stands just after the camera's pose update.
    if (a.lensComposer && a.cameraPose) show("lens - pose", a.lensComposer - a.cameraPose);
    show("lens hide flag", a.lensHideFlag);
    for (std::uint32_t i = 0; i < a.lensSiteCount; ++i) show("lens site", a.lensSites[i]);
    return a.ready && a.missing.empty() ? 0 : 1;
}
