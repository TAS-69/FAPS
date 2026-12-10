#pragma once

// Two numbers, kept apart.
// - The dev number goes up with every build made for testing locally: 0.6.3, 0.6.4 ...
// - The release number goes up only when a release is published: 1.0.0, 1.0.1 ... 1.0.9, 1.1.0 ... every digit below
//   10. A build made with `build.cmd release` carries it; any other build carries the dev number and says so.
// tools\version.py moves either one on. The package script reads these values, so keep them plain string literals.
#define FAPS_DEV_VERSION_TEXT "0.6.100"
#define FAPS_RELEASE_VERSION_TEXT "1.0.5"

#ifdef FAPS_RELEASE
#define FAPS_VERSION_TEXT FAPS_RELEASE_VERSION_TEXT
#else
#define FAPS_VERSION_TEXT FAPS_DEV_VERSION_TEXT " dev"
#endif
