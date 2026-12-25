# SDK quick start

*For mod authors.*

F.A.P.S has an SDK so other mods can use it: play packs, press triggers, cast characters, add holds and facial expressions
while a scene plays, read and change every setting, add their own actions to the Studio, do F.A.P.S's outfit actions their
own way, and listen to what happens.

![For mod authors](images/11-sdk.jpg)

Everything is in **`faps.h`**, in the separate SDK download (`FAPS-SDK-1.0.6.zip`, under Optional files on Nexus), in
the main download's `SDK` folder, and [in the repository](https://github.com/TAS-69/FAPS/blob/main/sdk/include/faps.h).
It is plain C, works from C and C++ (and anything that can call C), and there is **nothing to link**: you find F.A.P.S's
function table at runtime. The SDK is Zero-Clause BSD like the rest of my code, so copy what you need.

## 1. Find F.A.P.S

```c
#include <windows.h>
#include <stddef.h>
#include "faps.h"

static const FapsApi* faps;

int connect_faps(void) {
    HMODULE module = GetModuleHandleW(L"FAPS.asi");
    Faps_GetApi_t get = module ? (Faps_GetApi_t)(void*)GetProcAddress(module, "Faps_GetApi") : NULL;
    faps = get ? get(FAPS_VERSION) : NULL;
    return faps != NULL;
}
```

Call it **outside DllMain**, once F.A.P.S is loaded: from your own thread after a short wait, or the first time your mod
needs it. If F.A.P.S is not loaded yet, try again later. F.A.P.S is optional for your mod this way: without it, `connect_faps`
simply returns 0.

## 2. Check the version

`Faps_GetApi(version)` returns the table for any SDK version from 1 up to F.A.P.S's own, and null for a newer one than
F.A.P.S knows. The table only ever grows at the end, so check its **size** before using a call of a later SDK:

```c
/* Needs SDK 2 (FAPS 1.0): add_hold and the rest. */
int has_sdk2 = faps->size > offsetof(FapsApi, compatibility);
```

A mod built against SDK 1 keeps working with F.A.P.S 1.0 without a rebuild.

## 3. Do something

```c
/* Play a pack of the library by id or name, on the player. */
void* cast[1] = { faps->player() };
faps->play_pack("Studio test duet", cast, 1);

/* Press the scene's trigger, as numpad + would. */
faps->trigger();

/* Is anything playing? Structures with a size field: set it first. */
FapsState state;
state.size = sizeof state;
if (faps->get_state(&state) && state.playing) { /* ... */ }
```

## Rules of the road

- **Threads.** Every call may come from any thread, unless `faps.h` says otherwise. The calls that read files
  (`import_files`, `install_pack`, `export_pack`, `add_animation`, `add_game_clip`, `add_sound`) block while they work:
  call them from a thread of your own, never the game's.
- **Callbacks** (actions, handlers, listeners) are called **on the game's thread**, with nothing of F.A.P.S held, so any
  call may be made from them. Keep them quick. An exception in a listener is caught and does not take the game down,
  but please do not rely on it.
- **Strings** are UTF-8. Strings F.A.P.S gives you are valid only during the call. Strings in F.A.P.S's structures are cut
  short rather than overrun.
- **Sizes.** Structures with a `size` field (`FapsState`, `FapsPackInfo`, `FapsBody`, `FapsSettingInfo`,
  `FapsHoldInfo`, `FapsBodyState`): set `size` to `sizeof` before passing them in.
- **Results.** Calls that can fail return 1 on success and 0 otherwise, unless they say they return a count or an id.
- **Packs** are named by their id, or by their name when no id matches.
- **Roles** are numbered from 0. Hold numbers in events count a pack's holds from 1.

## Plain exports

For scripts and other languages, `FAPS.asi` also exports three functions you can call without the table:

| Export | What it does |
| --- | --- |
| `int Faps_Trigger(void)` | Presses the trigger the scene waits for. 1 when something was waiting |
| `int Faps_TriggerNamed(const char* section_or_button)` | The same, only for that section name or button wording |
| `int Faps_IsWaiting(void)` | 1 while a section waits for its trigger |

## Versions

| SDK | F.A.P.S | Added |
| --- | --- | --- |
| 1 | test builds | Actions, playing packs, triggers, state, listeners, the library, packs as JSON, playback, windows, characters, bodies, outfits, handlers, volume and audio offset |
| 2 | 1.0 | Settings by name, live holds, live expressions, sections, simulated body state, body spots and faces by name, event listeners with details, compatibility; calves in `FapsBody` |
| 3 | 1.0.2 | The camera: who has it, your own rigs, cuts to placed shots, events 11 to 13; carried objects; screen effects |
| 4 | 1.0.4 | Scenes that leave the player free and walk along with their cast, holds from outside the scene, the scene's speed, `castable`, where a character stands, short steps, frame listeners |

## Next

- [SDK reference](SDK-Reference): every call.
- [SDK events](SDK-Events): what you can listen to, and in what order.
- [SDK examples](SDK-Examples): five complete examples and some recipes.
