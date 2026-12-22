#pragma once
// Where the app's files are, found at run time (see main.cpp): data/ next to the executable or a parent of it.

#include <string>

namespace kakupad {

/// data/: the UI package, the manual and the fonts
const std::string& dataDir();
/// MicroTeX's resources (data/microtex_res in a package; empty: the converter's build-time default)
const std::string& mathResDir();
/// false if kakupad.json exists but cannot be read (already reported on stderr)
bool setPaths(std::string dataDir, std::string mathResDir);
/// A bundled font file by name: looked for in JTYPESET_FONT_PATH, then the "fonts" of kakupad.json next to the
/// executable (relative to that file), then data/. Falls back to data/<name> when none has it
std::string fontFile(const std::string& name);

}  // namespace kakupad
