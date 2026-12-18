#include "file_io.hpp"

#include <filesystem>
#include <fstream>
#include <system_error>

namespace fs = std::filesystem;

namespace kakupad {

bool writeFileAtomic(const std::string& path, std::string_view bytes, std::string* error) {
    auto fail = [&](const std::string& why) {
        if (error) *error = why;
        return false;
    };
    std::error_code ec;
    fs::path target = fs::u8path(path);
    if (fs::is_symlink(target, ec)) {   // replace what the link points at, keep the link
        const fs::path resolved = fs::canonical(target, ec);
        if (!ec) target = resolved;
    }
    if (fs::is_directory(target, ec)) return fail("is a folder");
    fs::path tmp = target;
    tmp += ".kakupad-tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return fail("cannot create " + tmp.u8string());
        out.write(bytes.data(), (std::streamsize)bytes.size());
        out.flush();
        out.close();   // a write error may only show here (a full disk)
        if (out.fail()) {
            fs::remove(tmp, ec);
            return fail("write failed");
        }
    }
    // keep the old file's permissions (POSIX: an executable script stays executable)
    const fs::file_status old = fs::status(target, ec);
    if (!ec && fs::exists(old)) fs::permissions(tmp, old.permissions(), ec);
    fs::rename(tmp, target, ec);   // replaces the old file (MoveFileEx with REPLACE_EXISTING on Windows)
    if (ec) {
        const std::string why = ec.message();
        fs::remove(tmp, ec);
        return fail("cannot replace the file: " + why);
    }
    return true;
}

}  // namespace kakupad
