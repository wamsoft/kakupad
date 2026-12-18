#pragma once
// Where the app's files are, found at run time (see main.cpp): data/ next to the executable or a parent of it.

#include <string>

namespace kakupad {

/// data/: the UI package, the manual and the fonts
const std::string& dataDir();
/// MicroTeX's resources (data/microtex_res in a package; empty: the converter's build-time default)
const std::string& mathResDir();
void setPaths(std::string dataDir, std::string mathResDir);

}  // namespace kakupad
