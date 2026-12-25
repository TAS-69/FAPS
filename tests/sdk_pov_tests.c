/* First person and the close-character switch as another mod sees them: plain C against faps.h and the built FAPS.asi,
 * loaded outside the game as sdk_tests.c loads it. The new settings are there by name, with their ranges and as made;
 * they are listed after every setting that was there before, so a setting's number is still what it was; they are
 * kept to their ranges; and without a scene the camera is still the game's. The same for the three settings that
 * correct MMD cameras, which come just before first person's. sdk_pov_tests.exe <FAPS.asi> - in a folder of its own, as
 * a Settings. key that is changed is saved beside the exe (FAPS\Settings.ini). */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "../sdk/include/faps.h"

static int failures;
static void check(int ok, const char* what) {
    if (ok) return;
    ++failures;
    printf("FAILED: %s\n", what);
}

/* The values a mod may have built against stay what they were, and first person takes the next. */
typedef char camera_values_stay[FAPS_CAMERA_GAME == 0 && FAPS_CAMERA_USER == 1 && FAPS_CAMERA_MMD == 2 && FAPS_CAMERA_SHOT == 3 &&
                                FAPS_CAMERA_MOD == 4 && FAPS_CAMERA_POV == 5 ? 1 : -1];

struct Expected {
    const char* key;
    int kind;
    double low, high, fallback;
};
static const struct Expected expected[] = {
    {"Settings.FirstPerson", FAPS_SETTING_SWITCH, 0., 1., 0.},
    {"Settings.FirstPersonRole", FAPS_SETTING_NUMBER, 0., 16., 0.},
    {"Settings.FirstPersonHeadTracking", FAPS_SETTING_SWITCH, 0., 1., 1.},
    {"Settings.FirstPersonTurnWithHead", FAPS_SETTING_SWITCH, 0., 1., 1.},
    {"Settings.FirstPersonEyeUp", FAPS_SETTING_NUMBER, -100., 100., 0.},
    {"Settings.FirstPersonEyeForward", FAPS_SETTING_NUMBER, -100., 100., 0.},
    {"Settings.FirstPersonEyeSide", FAPS_SETTING_NUMBER, -100., 100., 0.},
    {"Settings.FirstPersonSensitivity", FAPS_SETTING_NUMBER, 0., 10., 1.},
    {"Settings.FirstPersonInvertY", FAPS_SETTING_SWITCH, 0., 1., 0.},
    {"Settings.FirstPersonLookYaw", FAPS_SETTING_NUMBER, 0., 180., 90.},
    {"Settings.FirstPersonLookPitch", FAPS_SETTING_NUMBER, 0., 90., 60.},
    {"Settings.FirstPersonSmoothing", FAPS_SETTING_NUMBER, 0., .5, 0.},
    {"Settings.FirstPersonAboveFloor", FAPS_SETTING_SWITCH, 0., 1., 1.},
    {"Settings.FirstPersonFloorMargin", FAPS_SETTING_NUMBER, 0., 100., 5.},
    {"Settings.FirstPersonHideHeadgear", FAPS_SETTING_SWITCH, 0., 1., 1.},
    {"Settings.FirstPersonHideHead", FAPS_SETTING_SWITCH, 0., 1., 0.},
    {"Settings.KeepCloseCharacters", FAPS_SETTING_SWITCH, 0., 1., 1.},
};
/* MMD cameras corrected, as every pack has it, and their own lens: listed in this order, after 1.0.5's and just before first person's. */
static const struct Expected corrected[] = {
    {"Settings.MmdCameraCorrect", FAPS_SETTING_SWITCH, 0., 1., 0.},
    {"Settings.MmdCameraAuto", FAPS_SETTING_SWITCH, 0., 1., 1.},
    {"Settings.MmdCameraOffset", FAPS_SETTING_NUMBER, -60., 60., 0.},
    {"Settings.MmdCameraLens", FAPS_SETTING_SWITCH, 0., 1., 1.},
};
/* Exact alignment and packs looping: listed in this order, after 1.0.5's and just before the MMD camera correction. */
static const struct Expected playing[] = {
    {"Settings.ExactAlignment", FAPS_SETTING_SWITCH, 0., 1., 0.},
    {"Settings.LoopPacks", FAPS_SETTING_SWITCH, 0., 1., 0.},
};
/* Stages moving on, what hiding the HUD hides and the free camera's feel: in this order, just before exact alignment. */
static const struct Expected eased[] = {
    {"Settings.AutoNext", FAPS_SETTING_NUMBER, 0., 2., 0.},
    {"Settings.AutoNextLaps", FAPS_SETTING_NUMBER, 1., 50., 3.},
    {"Settings.AutoNextSeconds", FAPS_SETTING_NUMBER, 1., 600., 15.},
    {"Settings.HudHidesGame", FAPS_SETTING_SWITCH, 0., 1., 1.},
    {"Settings.HudHidesNext", FAPS_SETTING_SWITCH, 0., 1., 0.},
    {"Settings.HudHidesNotes", FAPS_SETTING_SWITCH, 0., 1., 0.},
    {"Settings.KeysPage", FAPS_SETTING_NUMBER, 0., 2., 0.},
    {"Settings.FreeCameraSpeed", FAPS_SETTING_NUMBER, .25, 4., 1.},
    {"Settings.FreeCameraSensitivity", FAPS_SETTING_NUMBER, .1, 5., 1.},
};
/* The faces a player chose: the last of the simulation settings, just before those. */
static const struct Expected faces[] = {
    {"Simulation.FaceChoice", FAPS_SETTING_NUMBER, 0., 2., 0.},
    {"Simulation.FaceGentle", FAPS_SETTING_NUMBER, .1, 1., .5},
};
/* The window's own settings as 1.0.5 lists them, in its order, from number 0. */
static const char* const before[] = {
    "Settings.InterfaceSize", "Settings.Volume", "Settings.AudioOffset", "Settings.Partners", "Settings.CastReach", "Settings.BlockGameInput",
    "Settings.HoldPlayer", "Settings.FreeCamera", "Settings.HideGameHud", "Settings.ShowCameraHint", "Settings.FadeWhilePlaying",
    "Settings.FadeOpacity", "Settings.MmdCamera", "Settings.GameFieldOfView", "Settings.PackShots", "Settings.CameraTakeBack",
    "Settings.ScreenEffects",
};

static int same(double a, double b) { return a - b < 1e-6 && b - a < 1e-6; }

int wmain(int argc, wchar_t** argv) {
    HMODULE faps;
    Faps_GetApi_t get;
    const FapsApi* api;
    uint32_t i, count, lastOld = 0, firstNew = 0xffffffffu;
    size_t k;
    int found[sizeof expected / sizeof expected[0]] = {0};
    uint32_t correctedAt[sizeof corrected / sizeof corrected[0]] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};
    uint32_t playingAt[sizeof playing / sizeof playing[0]] = {0xffffffffu, 0xffffffffu};
    if (argc < 2) return 2;
    faps = LoadLibraryW(argv[1]);
    check(faps != NULL, "FAPS.asi loads");
    if (!faps) return 1;
    get = (Faps_GetApi_t)(void*)GetProcAddress(faps, "Faps_GetApi");
    api = get ? get(FAPS_VERSION) : NULL;
    check(api != NULL, "the table is there");
    if (!api) return 1;

    count = api->setting_count();
    for (i = 0; i < count; ++i) {
        FapsSettingInfo info;
        memset(&info, 0, sizeof info);
        info.size = sizeof info;
        if (!api->setting_info(i, &info)) continue;
        if (i < sizeof before / sizeof before[0]) check(strcmp(info.key, before[i]) == 0, "the settings listed before keep their numbers");
        for (k = 0; k < sizeof expected / sizeof expected[0]; ++k) {
            if (strcmp(info.key, expected[k].key) != 0) continue;
            found[k] = 1;
            if (i < firstNew) firstNew = i;
            check(info.kind == expected[k].kind && same(info.low, expected[k].low) && same(info.high, expected[k].high) &&
                      same(info.fallback, expected[k].fallback) && same(info.value, expected[k].fallback),
                  "a new setting is listed with its kind, its range and as made");
            check(strcmp(info.group, k + 1 < sizeof expected / sizeof expected[0] ? "First person" : "Settings") == 0,
                  "first person's settings are in a group of their own, the close-character switch with the window's");
            break;
        }
        if (k == sizeof expected / sizeof expected[0]) lastOld = i;
        for (k = 0; k < sizeof corrected / sizeof corrected[0]; ++k) {
            if (strcmp(info.key, corrected[k].key) != 0) continue;
            check(correctedAt[k] == 0xffffffffu, "a setting of the MMD cameras is listed once");
            correctedAt[k] = i;
            check(info.kind == corrected[k].kind && same(info.low, corrected[k].low) && same(info.high, corrected[k].high) &&
                      same(info.fallback, corrected[k].fallback) && same(info.value, corrected[k].fallback),
                  "a setting of the MMD camera correction is listed with its kind, its range and as made");
            check(strcmp(info.group, "Settings") == 0 && info.label[0] != 0, "and with the window's own settings, under a name");
        }
    }
    for (i = 0; i < count; ++i) {
        FapsSettingInfo info;
        memset(&info, 0, sizeof info);
        info.size = sizeof info;
        if (!api->setting_info(i, &info)) continue;
        for (k = 0; k < sizeof playing / sizeof playing[0]; ++k) {
            if (strcmp(info.key, playing[k].key) != 0) continue;
            check(playingAt[k] == 0xffffffffu, "exact alignment and looping are listed once each");
            playingAt[k] = i;
            check(info.kind == playing[k].kind && same(info.low, playing[k].low) && same(info.high, playing[k].high) &&
                      same(info.fallback, playing[k].fallback) && same(info.value, playing[k].fallback) && strcmp(info.group, "Settings") == 0 && info.label[0] != 0,
                  "as switches, off as made, with the window's own settings and under a name");
        }
    }
    for (k = 0; k < sizeof expected / sizeof expected[0]; ++k) check(found[k], "every new setting is listed");
    check(firstNew != 0xffffffffu && firstNew > lastOld && firstNew + sizeof expected / sizeof expected[0] == count,
          "the new settings come after every one that was there before, and are the last");
    for (k = 0; k < sizeof corrected / sizeof corrected[0]; ++k)
        check(correctedAt[k] != 0xffffffffu && correctedAt[k] == firstNew - (uint32_t)(sizeof corrected / sizeof corrected[0] - k),
              "the MMD camera correction's three are listed in their order, just before first person's and after all of 1.0.5's");
    for (k = 0; k < sizeof playing / sizeof playing[0]; ++k)
        check(playingAt[k] != 0xffffffffu && playingAt[k] == correctedAt[0] - (uint32_t)(sizeof playing / sizeof playing[0] - k),
              "exact alignment and looping are listed in their order, just before those");
    {
        const uint32_t easedCount = (uint32_t)(sizeof eased / sizeof eased[0]), facesCount = (uint32_t)(sizeof faces / sizeof faces[0]);
        const uint32_t from = playingAt[0] - easedCount - facesCount;
        for (i = 0; i < easedCount + facesCount; ++i) {
            const struct Expected* want = i < facesCount ? &faces[i] : &eased[i - facesCount];
            FapsSettingInfo info;
            memset(&info, 0, sizeof info);
            info.size = sizeof info;
            check(api->setting_info(from + i, &info) && strcmp(info.key, want->key) == 0, "the faces chosen, then stages moving on, what hiding the HUD hides and the free camera's feel, just before exact alignment");
            check(info.kind == want->kind && same(info.low, want->low) && same(info.high, want->high) && same(info.fallback, want->fallback) &&
                      same(info.value, want->fallback) && info.label[0] != 0,
                  "each with its kind and its range, and as made");
        }
    }

    /* By key: read as made, changed at once, kept to their ranges, and put back. */
    {
        double value = -1.;
        check(api->get_setting("Settings.FirstPerson", &value) && value == 0., "first person is off as made");
        check(api->get_setting("Settings.KeepCloseCharacters", &value) && value == 1., "keeping close characters drawn is on as made");
        for (k = 0; k < sizeof playing / sizeof playing[0]; ++k)
            check(api->get_setting(playing[k].key, &value) && value == 0. && api->set_setting(playing[k].key, 1., 0) &&
                      api->get_setting(playing[k].key, &value) && value == 1. && api->set_setting(playing[k].key, 0., 0) &&
                      api->get_setting(playing[k].key, &value) && value == 0.,
                  "exact alignment and looping are switched on and off by key");
        check(api->get_setting("Settings.FirstPersonTurnWithHead", &value) && value == 1., "a level horizon turns with the head as made");
        check(api->set_setting("Settings.FirstPerson", 1., 0) && api->get_setting("Settings.FirstPerson", &value) && value == 1., "first person is switched on by key");
        check(api->set_setting("Settings.FirstPersonRole", 2., 0) && api->get_setting("Settings.FirstPersonRole", &value) && value == 2., "and whose eyes chosen");
        check(api->set_setting("Settings.FirstPersonEyeForward", 4.5, 0) && api->get_setting("Settings.FirstPersonEyeForward", &value) && same(value, 4.5),
              "the eye is moved by half centimetres");
        check(api->set_setting("Settings.FirstPersonEyeUp", 500., 0) && api->get_setting("Settings.FirstPersonEyeUp", &value) && value == 100., "kept to its range above");
        check(api->set_setting("Settings.FirstPersonSmoothing", -3., 0) && api->get_setting("Settings.FirstPersonSmoothing", &value) && value == 0., "and below");
        check(api->set_setting("Settings.FirstPersonLookYaw", 135., 0) && api->get_setting("Settings.FirstPersonLookYaw", &value) && value == 135., "a look limit is set");
        check(!api->set_setting("Settings.FirstPersonNoSuchThing", 1., 0) && !api->get_setting("Settings.FirstPersonNoSuchThing", &value), "an unknown key is refused");
        for (k = 0; k < sizeof expected / sizeof expected[0]; ++k) {
            check(api->set_setting(expected[k].key, expected[k].fallback, 0) && api->get_setting(expected[k].key, &value) && same(value, expected[k].fallback),
                  "every one is put back as made");
        }
        check(api->get_setting("Settings.PackShots", &value) && value == 1. && api->get_setting("Settings.FreeCamera", &value) && value == 1.,
              "and the settings beside them are as they were");
    }
    /* MMD cameras corrected, by key: off as made, with Auto ticked for when it is switched on and no offset. */
    {
        double value = -1.;
        check(api->get_setting("Settings.MmdCameraCorrect", &value) && value == 0., "MMD cameras are not corrected as made");
        check(api->get_setting("Settings.MmdCameraAuto", &value) && value == 1. && api->get_setting("Settings.MmdCameraOffset", &value) && value == 0.,
              "Auto is ticked and the offset is none as made");
        check(api->set_setting("Settings.MmdCameraCorrect", 1., 0) && api->get_setting("Settings.MmdCameraCorrect", &value) && value == 1., "the correction is switched on by key");
        check(api->get_setting("Settings.MmdCameraAuto", &value) && value == 1. && api->get_setting("Settings.MmdCamera", &value) && value == 0.,
              "which changes neither Auto nor whether MMD cameras direct the view");
        check(api->set_setting("Settings.MmdCameraAuto", 0., 0) && api->get_setting("Settings.MmdCameraAuto", &value) && value == 0., "Auto is unticked by key");
        check(api->set_setting("Settings.MmdCameraOffset", -12., 0) && api->get_setting("Settings.MmdCameraOffset", &value) && same(value, -12.), "the offset is set in centimetres");
        check(api->set_setting("Settings.MmdCameraOffset", 500., 0) && api->get_setting("Settings.MmdCameraOffset", &value) && value == 60., "kept to its range above");
        check(api->set_setting("Settings.MmdCameraOffset", -500., 0) && api->get_setting("Settings.MmdCameraOffset", &value) && value == -60., "and below");
        for (k = 0; k < sizeof corrected / sizeof corrected[0]; ++k)
            check(api->set_setting(corrected[k].key, corrected[k].fallback, 0) && api->get_setting(corrected[k].key, &value) && same(value, corrected[k].fallback),
                  "each of the three is put back as made");
        check(api->get_setting("Settings.FirstPerson", &value) && value == 0. && api->get_setting("Settings.PackShots", &value) && value == 1.,
              "and the settings beside them are as they were");
    }
    /* Without a scene nobody has the view but the game, first person asked for or not. */
    {
        FapsCameraState camera;
        memset(&camera, 0, sizeof camera);
        camera.size = sizeof camera;
        api->set_setting("Settings.FirstPerson", 1., 0);
        check(!api->camera_state(&camera) && camera.who == FAPS_CAMERA_GAME && !camera.live, "first person asked for with no scene: the camera is still the game's");
        api->set_setting("Settings.FirstPerson", 0., 0);
    }
    printf(failures ? "%d SDK first-person and MMD camera checks failed\n" : "SDK first-person and MMD camera checks passed\n", failures);
    return failures ? 1 : 0;
}
