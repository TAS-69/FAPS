#pragma once

#include <filesystem>

// Who is a child and who is grown, by the installed game's own files (core/census.h).
namespace faps::people {

// Reads them on a thread of its own, once, and has all of F.A.P.S go by them from then on (core/children.h).
void start(const std::filesystem::path& gameFolder);

}
