# F.A.P.S SDK 4

The SDK for mod authors who want to use F.A.P.S from their own mod: play packs, press triggers, cast characters, add
holds and facial expressions while a scene plays, read and change every setting, add their own actions to the Studio,
do F.A.P.S's outfit actions their own way, and listen to what happens.

**This is not a mod and does NOT need to be installed to play.** Players only need the main F.A.P.S download. This
package is for people writing their own ASI mods; the same files are also in the main download's `SDK` folder.

## What is in it

| File | |
| --- | --- |
| `include/faps.h` | The whole SDK: every call, structure and constant, documented in the header |
| `examples/register_action.c` | Offers your own action ("Dim the lights") on every pack's timeline |
| `examples/own_trigger_button.c` | Your own Next button in place of F.A.P.S's on-screen one |
| `examples/live_hold.c` | SDK 2: a hold and a facial expression added while a scene plays, settings by name, events |
| `examples/follow_camera.c` | SDK 3: a camera of your own that follows the player, and a cut to the pack's close-up |
| `examples/walk_along.c` | SDK 4: the player takes an NPC's hand and they walk along together, the player still playing |
| `LICENSE.txt` | Zero-Clause BSD |

## Using it

It is plain C (C++ works too) and there is nothing to link: you find F.A.P.S's function table at runtime.

```c
#include <windows.h>
#include "faps.h"

HMODULE module = GetModuleHandleW(L"FAPS.asi");
Faps_GetApi_t get = module ? (Faps_GetApi_t)(void*)GetProcAddress(module, "Faps_GetApi") : NULL;
const FapsApi* faps = get ? get(FAPS_VERSION) : NULL;   /* NULL when F.A.P.S is not loaded */
```

Call it outside `DllMain`, once F.A.P.S is loaded. Check `faps->size` before using a call of a later SDK, so your mod
also works with an older F.A.P.S. A mod built against SDK 1 keeps working with F.A.P.S 1.0 without a rebuild.

The full guide is on the wiki:

- [SDK quick start](https://github.com/TAS-69/FAPS/wiki/SDK-Quick-Start): finding F.A.P.S, threads, versions
- [SDK reference](https://github.com/TAS-69/FAPS/wiki/SDK-Reference): every call
- [SDK events](https://github.com/TAS-69/FAPS/wiki/SDK-Events): what you can listen to, and in what order
- [SDK examples](https://github.com/TAS-69/FAPS/wiki/SDK-Examples): the five examples explained, plus recipes

## Versions

| SDK | F.A.P.S | |
| --- | --- | --- |
| 1 | test builds | Actions, packs, triggers, state, listeners, library, playback, windows, characters, bodies, outfits |
| 2 | 1.0.0 | Settings by name, live holds and expressions, sections, simulated bodies, spots and faces, event listeners |
| 3 | 1.0.2 | The camera (who has the view, rigs of your own, cuts to shots), carried objects, screen effects |
| 4 | 1.0.4 | Scenes that leave the player to the game and walk along with their cast, a hand held from outside the scene, the scene's speed, whether F.A.P.S would cast someone, where a character stands, steps for a walking NPC, a listener once a frame |

## Licence

Zero-Clause BSD, like the rest of my F.A.P.S code: copy it into your mod, change it, ship it, no need to ask. Credit is
welcome but not required. If your mod needs F.A.P.S, please list it as a requirement on your page.

-TASx69
