#pragma once

// Whether F.A.P.S is in the game. The ASI loader in bin64 loads every .asi into each process started from there, the game's
// crash reporter (crashpad_handler.exe) too: there F.A.P.S does nothing at all - no thread, hook or file - and its SDK
// answers no one.
namespace faps {
bool hostIsGame();
}
