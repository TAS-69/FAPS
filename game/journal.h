#pragma once

// What a scene changed that would outlast it if the game closed or crashed mid-scene - an outfit part hidden, a witch's
// Hex Appeal outfit changed - kept on disk (FAPS\Put back.txt) for as long as it is in effect. A scene that ends or is
// stopped puts its changes back and they leave the file; whatever is still in it when the game starts again is put
// back once the world is up.

#include <string>
#include <vector>

namespace faps::journal {

// A change that is to be put back: `token` names it for drop(), `undo` says how, as tab-separated fields (see
// actions::putBack). Any thread.
void keep(const std::string& token, const std::string& undo);
void drop(const std::string& token);

// Game thread, every frame. Once the world has been up a few seconds, puts back what an earlier session left changed,
// trying again for a while for characters not loaded yet.
void tick();

}
