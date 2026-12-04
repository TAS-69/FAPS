# Third-party notices for the Kliffhanger plugin

Kliffhanger builds everything it needs from this repository. The code below comes from other projects, and their terms remain in force. The package script copies each notice into the DMM package.

| Component | Where | Terms |
| --- | --- | --- |
| DX12 overlay and controller hooks, adapted from [Trinity](https://github.com/XeTrinityz/Trinity) by XeTrinityz | `overlay/hooks/` | MIT, Copyright (c) 2026 XeTrinityz. The text below applies. |
| Overlay adaptation carried through Master Looter | `overlay/` | MIT, Copyright (c) 2026 Seth. Full text in `overlay/licenses/OVERLAY-LICENSE.txt`. |
| Overlay and input subset of [ModActivator](https://github.com/Alzucard/ModActivator), commit `abc673c6e7a4ebf44c3e4273088d6331f3ad9a43` | `overlay/hooks/input.cpp`, `overlay/core/` | MIT-0. Full text in `overlay/licenses/ModActivator-MIT-0.txt`. |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.91.5, with the precompiled-shader DX12 backend adaptation | `vendor/imgui/`, `overlay/gui/` | MIT, Copyright (c) 2014-2024 Omar Cornut. Full text in `vendor/imgui/LICENSE.txt`. |
| [MinHook](https://github.com/TsudaKageyu/minhook) with the Hacker Disassembler Engine | `vendor/minhook/` | BSD 2-Clause, Copyright (C) 2009-2017 Tsuda Kageyu; HDE Copyright (c) 2008-2009 Vyacheslav Patkov. Full text in `vendor/minhook/LICENSE.txt`. |
| Native interaction layout and call-site approach from FAPS and the Hex Appeal 1.0.6 interaction reference | `src/game_layout.h`, `src/native_interaction.*` | Zero-Clause BSD, Copyright (C) 2026 TAS-69. Full text in `package/NOTICE-Game-Layout.txt`. |
| Camera route ported from FAPS | `src/native_camera.*`, `src/game_layout.h` | Zero-Clause BSD, Copyright (C) 2026 TAS-69. Full text in `package/NOTICE-Game-Layout.txt`. |
| Pose upload route, model layout, archive index reader, clip readers, face blend and body posing ported from FAPS | `src/motion.*`, `src/clips.*`, `src/game_archive.*`, `src/game_layout.h` | Zero-Clause BSD, Copyright (C) 2026 TAS-69. Full text in `package/NOTICE-Game-Layout.txt`. |
| Camera, scene node and lens layout from [World Builder](https://github.com/Moon-yungg/crimson-desert-world-builder) by Moon-yungg, carried through FAPS | `src/native_camera.*`, `src/game_layout.h` | MIT, Copyright (c) 2026 Moon-yungg. Full text in `package/NOTICE-World-Builder.txt`. |
| [Vollkorn](https://github.com/FAlthausen/Vollkorn-Typeface) by Friedrich Althausen: Medium, Medium Italic, Bold and Bold Italic, unmodified from `fonts/ttf` on the master branch (fetched 2026-11-28) | `package/fonts/`, shipped as `Kliffhanger/Fonts/` | SIL Open Font License 1.1, Copyright 2017 The Vollkorn Project Authors. Full text in `package/fonts/OFL.txt`, shipped beside the fonts. |

The characterinfo lookup path in `src/game_layout.h` (the table global and the actor component offsets) was read from the Crimson Desert 2.05.01 executable for Kliffhanger. No game code or assets are redistributed.

## Trinity overlay (MIT)

MIT License

Copyright (c) 2026 XeTrinityz

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
