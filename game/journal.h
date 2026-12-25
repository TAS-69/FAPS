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
// While one of these is about, changes are written to the file once, as it goes: a whole cast undressed at once is some
// hundreds of parts, and one write of the file each would be felt.
struct Together {
    Together();
    ~Together();
    Together(const Together&) = delete;
    Together& operator=(const Together&) = delete;
};

// Game thread, every frame. Once the world has been up a few seconds, puts back what an earlier session left changed,
// trying again for a while for characters not loaded yet. What Hex Appeal has to put back is asked of it from the start,
// time and again until it says that it did: it keeps its choices from one session to the next, and is not ready to be
// asked until a while after the world is up.
void tick();

// For what is asked of Hex Appeal, by the line it has here. Any thread.
// Whether a line is still to be put back from an earlier session.
bool owes(const std::string& line);
// Whether a change of this session's, not put back yet, has a line that begins so.
bool holds(const std::string& start);
// It is put back, or can never be: the line goes.
void settled(const std::string& line);
// This session's change was to go back and Hex Appeal did not do it: it is asked again, as for one from an earlier session.
void again(const std::string& token);
// The line that begins so, taken out, for a scene that is about to change the same thing again: how it was before is what
// the earlier session found, and not what it left behind. Empty when there is none.
std::string takeOver(const std::string& start);

}
