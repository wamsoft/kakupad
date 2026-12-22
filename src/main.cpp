// kakupad — a text editor for code, Japanese prose and Markdown: editorcore + jtypeset + PocketJS chrome
//
//     kakupad [file]
//     kakupad --selftest DIR [file]   scripted run, screenshots and results.txt in DIR (needs the source tree's tests/)
//     --no-dpi-scale                  ignore the OS display scale (1 pt = 1 window unit)
//     --scale N                       use scale N instead of the OS one (testing HiDPI on any display)
//     --settings PATH                 read / write the settings here
//     --snapshot PNG [--view WxH] [--preview]
//                                     draw one screen (UI included) to PNG without a window and exit (default 1100x720 pt)
//     -v, --version                   print the version and exit
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include "app.hpp"
#include "paths.hpp"
#include "typeset/font/font_files.hpp"

#ifndef KAKUPAD_VERSION
#define KAKUPAD_VERSION "unknown"
#endif

namespace fs = std::filesystem;

namespace {

std::string pathString(const fs::path& p) { return p.u8string(); }

/// The folder holding data/kakupad.pkb: the executable's folder or one of its parents (running from a build folder).
/// The current folder is not looked at (opening a file by association may make it the document's folder).
fs::path findRoot() {
    std::vector<fs::path> candidates;
    if (const char* base = SDL_GetBasePath()) {
        fs::path p = fs::u8path(base);
        for (int i = 0; i < 6 && !p.empty(); ++i) {
            candidates.push_back(p);
            const fs::path parent = p.parent_path();
            if (parent == p) break;
            p = parent;
        }
    }
    for (const fs::path& c : candidates) {
        std::error_code ec;
        if (fs::exists(c / "data" / "kakupad.pkb", ec)) return c;
    }
    throw std::runtime_error("data/kakupad.pkb not found (keep data/ next to the executable)");
}

}  // namespace

int main(int argc, char** argv) {
    kakupad::Options opt;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "-v" || a == "--version") {
            std::printf("kakupad %s\n", KAKUPAD_VERSION);
            return 0;
        }
        if (a == "--selftest" && i + 1 < argc) opt.selftestDir = argv[++i];
        else if (a == "--no-dpi-scale") opt.dpiScale = false, opt.dpiScaleGiven = true;
        else if (a == "--settings" && i + 1 < argc) opt.settingsPath = argv[++i];
        else if (a == "--snapshot" && i + 1 < argc) opt.snapshot = pathString(fs::absolute(fs::u8path(argv[++i])));
        else if (a == "--preview") opt.snapshotPreview = true;
        else if (a == "--view" && i + 1 < argc) {
            int w = 0, h = 0;
            if (std::sscanf(argv[++i], "%dx%d", &w, &h) == 2 && w > 0 && h > 0) opt.width = w, opt.height = h;
        }
        else if (a == "--scale" && i + 1 < argc) opt.forceScale = std::clamp(std::strtof(argv[++i], nullptr), 0.0f, 8.0f);
        else opt.file = a;
    }
    try {
        const fs::path root = findRoot();
        std::error_code ec;
        const fs::path res = root / "data" / "microtex_res";
        const bool configOk = kakupad::setPaths(pathString(root / "data"), fs::is_directory(res, ec) ? pathString(res) : std::string());
        if (configOk) {   // the settings' defaults from the same kakupad.json (if it cannot be read, setPaths has said so)
            const std::string config = typeset::font::appConfigPath();
            std::vector<std::string> warnings;
            opt.defaults = kakupad::Settings::defaults(config, warnings);
            for (const std::string& w : warnings) std::fprintf(stderr, "warning: %s: %s\n", config.c_str(), w.c_str());
        }
        // the portable package (a zip unpacked anywhere) has portable.txt: keep the settings in its settings/ folder
        if (opt.settingsPath.empty() && fs::exists(root / "portable.txt", ec)) {
            fs::create_directories(root / "settings", ec);
            opt.settingsPath = pathString(root / "settings" / "settings.json");
        }
        kakupad::App app(opt);
        return app.run();
    } catch (const std::exception& e) {
        if (!opt.snapshot.empty()) {   // no display to show a box on
            std::fprintf(stderr, "kakupad: %s\n", e.what());
            return 1;
        }
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "kakupad", e.what(), nullptr);
        return 1;
    }
}
