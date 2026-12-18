#pragma once
// Writing files so that a failure (a full disk, a crash half-way) never leaves the old file cut short.

#include <string>
#include <string_view>

namespace kakupad {

/// Write `bytes` to `path` through a temporary file in the same folder, renamed over the target once
/// it is complete (a symlink is followed: its target is replaced). Returns false, leaving the old
/// file as it was, when anything fails; `error` then says what.
bool writeFileAtomic(const std::string& path, std::string_view bytes, std::string* error = nullptr);

}  // namespace kakupad
