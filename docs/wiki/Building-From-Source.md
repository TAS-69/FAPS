# Building from source

*Advanced guide, for contributors.*

## What you need

- Windows x64
- Visual Studio 2022 with the **Desktop development with C++** workload (MSVC x64 tools, the Windows SDK, `ml64`)
- Python 3 with Pillow (Pillow only for the showcase cards)
- For the in-game checks: Crimson Desert and DMM

## Building

From any prompt, in the repository's folder:

| Command | What it does |
| --- | --- |
| `build.cmd` | Builds `build\FAPS.asi` carrying the dev number, runs every offline test, writes `build\FAPS-<dev>-dev.zip` |
| `build.cmd notests` | The same without the tests, for a quick look |
| `build.cmd release` | Builds with the release number, runs every test, writes `build\FAPS-<release>.zip`. Refuses `notests` |
| `build.cmd fast`, `build.cmd release fast` | The same with every test, five at a time instead of one after another, each in a copy of the tree (`tools\suites.py`) |

Every build also writes the SDK on its own, `build\FAPS-SDK-<version>.zip`. `build.cmd` finds Visual Studio itself
(`tools\vs.cmd`). `package.py` checks the number inside the ASI before writing the packages, so a dev ASI can never end
up in a release ZIP, and that no folder of your own computer is written in it.

## The packages

| In `FAPS-<version>.zip` (the mod) | |
| --- | --- |
| `mod.json` | DMM's description of the mod |
| `FAPS\FAPS.asi` | The mod |
| `FAPS\FAPS.ini` | The shipped defaults |
| `FAPS\README.md`, `CHANGELOG.md`, `LICENSE.txt` | |
| `FAPS\SDK\` | The SDK: `README.md`, `include\faps.h` and `examples\` |
| `FAPS\NOTICE-*` | Every third-party notice |

| In `FAPS-SDK-<version>.zip` (for mod authors; not a mod) | |
| --- | --- |
| `FAPS-SDK\README.md`, `LICENSE.txt` | What it is, how to use it, Zero-Clause BSD |
| `FAPS-SDK\include\faps.h` | The SDK |
| `FAPS-SDK\examples\` | `register_action.c`, `own_trigger_button.c`, `live_hold.c`, `follow_camera.c`, `walk_along.c` |

## Tests

All run by `build.cmd`, or one at a time. These are the main ones; the rest are the other `tests\run_*.cmd`. Only
`run_hold_matrix.cmd` (every hold, every way round) is not in the build, so run that one yourself:

| Test | Checks |
| --- | --- |
| `tests\run_pack_tests.cmd` | Packs, sharing, damaged and hostile files, the clock, sections and triggers |
| `tests\run_sound_tests.cmd` | Sound decoding, speed and the clock |
| `tests\run_fit_tests.cmd [files]` | Import, fitting to the installed game's four playable skeletons, and every hold spot reaching |
| `tests\run_sim_tests.cmd` | The simulated skeleton: limits, gravity, holds, cuts and stuck holds |
| `tests\run_stage_tests.cmd` | The scene runtime with two characters in a pretend game: placing, partners, holds, finding holds, events |
| `tests\run_windows_tests.cmd` | F.A.P.S's windows as a player has them, and what comes in between: imports finishing, files that can't be written or are damaged |
| `tests\run_factory_tests.cmd` | The swap chain slot beside another overlay, in either order |
| `tests\run_sdk_tests.cmd` | The SDK from plain C, against the built `FAPS.asi` (SDK 1 and SDK 2) |
| `tests\run_address_check.cmd` | Every game address against the installed executable |

Tools that are not part of the build:

| Tool | What it does |
| --- | --- |
| `tests\run_ui_preview.cmd <folder>` | Draws the interface into pictures. `FAPS_PREVIEW_SIZE=w,h` for another display, `FAPS_PREVIEW_FADE=1` for faded windows |
| `tests\ingame_sdk\build_sdk_check.cmd` | A test ASI that drives SDK 2 inside the game: install it through DMM beside F.A.P.S, press **numpad .** with the windows closed, read `FAPS-SDK-Check.log` in bin64. (Not numpad 0: Witching Hour uses it to dismiss every witch) |
| `tools\version.py` | The dev and release numbers (see [Versioning](Versioning)), and `FAPS.asi`'s version resource |
| `tools\showcase\make_cards.py` | The showcase cards in `docs\showcase`, from in-game screenshots |
| `tools\wiki_sync.py <clone>` | Copies this wiki's source (`docs\wiki`) and its pictures into a clone of the GitHub wiki |
| `tools\hdrshot` | Captures the game window from its HDR frame, mapped to SDR as it looks on screen |

## Layout

| Folder | What is in it |
| --- | --- |
| `core` | No game code: import, fitting, the simulated skeleton, packs, holds, timeline |
| `game` | The game layer: addresses, poses, the scene runtime, sound, outfits, camera, settings |
| `ui` | The interface: windows, the Studio, the skin |
| `overlay` | The DirectX 12 and input layer, shared with Hex Appeal |
| `sdk` | `faps.h` and the examples |
| `vendor` | MinHook, ufbx, cgltf, Dear ImGui |
| `tests` | Everything above |
| `docs` | Design notes, test notes, showcase cards and this wiki's source |

## Contributing

Issues and pull requests are welcome. Please run `build.cmd` (with tests) before sending a change, and say what you
checked in game. My own code is Zero-Clause BSD, and contributions are taken under the same licence.
