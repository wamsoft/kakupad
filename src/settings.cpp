#include "settings.hpp"

#include <limits>

#include "file_io.hpp"
#include "paths.hpp"
#include "typeset/font/font_files.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <type_traits>

namespace kakupad {

void Settings::normalize() {
    editorFontSize = std::clamp(editorFontSize, 8.0f, 48.0f);
    editorLineHeight = std::clamp(std::round(editorLineHeight * 10.0f) / 10.0f, 1.0f, 3.0f);
    tabWidth = std::clamp(tabWidth, 1, 16);
    wheelLines = std::clamp(wheelLines, 1, 20);
    previewFontSize = std::clamp(previewFontSize, 8.0f, 48.0f);
    tcyDigits = std::clamp(tcyDigits, 0, 4);
    uprightCapitals = std::clamp(uprightCapitals, 0, 6);
    if (uiLanguage != "ja" && uiLanguage != "en") uiLanguage = "auto";
    static const char* const papers[] = {"A4", "A5", "B5", "B6", "文庫", "新書"};
    if (std::find(std::begin(papers), std::end(papers), pagePaper) == std::end(papers)) pagePaper = "A5";
    pageFontSize = std::clamp(std::round(pageFontSize * 2.0f) / 2.0f, 7.0f, 20.0f);
    pageMargin = pageMargin == 0 ? 0 : std::clamp(pageMargin, 5, 40);
    pageColumns = std::clamp(pageColumns, 1, 3);
}

nlohmann::json Settings::toJson() const {
    return nlohmann::json{
        {"editorFontSize", editorFontSize}, {"editorLineHeight", editorLineHeight}, {"tabWidth", tabWidth},
        {"insertSpaces", insertSpaces},     {"autoIndent", autoIndent},           {"coalesceTyping", coalesceTyping},
        {"lineNumbers", lineNumbers},       {"highlightLine", highlightLine},     {"wheelLines", wheelLines},
        {"wrapCode", wrapCode},             {"codeColors", codeColors},             {"wrapProse", wrapProse},
        {"previewFontSize", previewFontSize}, {"previewVertical", previewVertical},
        {"autoEnglish", autoEnglish},       {"verticalQuotes", verticalQuotes},   {"tcyDigits", tcyDigits},
        {"uprightCapitals", uprightCapitals}, {"uiLanguage", uiLanguage}, {"dpiScale", dpiScale},
        {"pagePaper", pagePaper},           {"pageVertical", pageVertical},       {"pageFontSize", pageFontSize},
        {"pageMargin", pageMargin},         {"pageColumns", pageColumns},         {"pageHeader", pageHeader},
        {"pageFolio", pageFolio},
    };
}

namespace {
template <class T>
void take(const nlohmann::json& j, const char* key, T& v) {
    auto it = j.find(key);
    if (it == j.end()) return;
    if constexpr (std::is_same_v<T, bool>) {
        if (it->is_boolean()) v = it->get<bool>();
    } else if constexpr (std::is_same_v<T, std::string>) {
        if (it->is_string()) v = it->get<std::string>();
    } else if constexpr (std::is_integral_v<T>) {
        // only in-range numbers: a float such as 1e300 cast to int is undefined behaviour
        if (it->is_number_integer()) {
            const long long n = it->get<long long>();
            if (n >= (long long)std::numeric_limits<T>::min() && n <= (long long)std::numeric_limits<T>::max()) v = (T)n;
        } else if (it->is_number_float()) {
            const double d = it->get<double>();
            if (std::isfinite(d) && d >= (double)std::numeric_limits<T>::min() && d <= (double)std::numeric_limits<T>::max())
                v = (T)std::llround(d);
        }
    } else {
        if (it->is_number() && std::isfinite(it->get<double>())) v = it->get<T>();
    }
}

// Blanks // and /* */ comments and trailing commas (line and column stay the same)
std::string stripJsonComments(std::string s) {
    size_t comma = std::string::npos;   // the last significant character, if it is a comma
    for (size_t i = 0; i < s.size();) {
        const char c = s[i];
        if (c == '"') {
            comma = std::string::npos;
            for (++i; i < s.size() && s[i] != '"'; ++i) {
                if (s[i] == '\\') ++i;
            }
            ++i;
        } else if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') {
            while (i < s.size() && s[i] != '\n') s[i++] = ' ';
        } else if (c == '/' && i + 1 < s.size() && s[i + 1] == '*') {
            const size_t e = s.find("*/", i + 2);
            if (e == std::string::npos) return s;   // unterminated: left alone, so parsing fails
            for (; i < e + 2; ++i) {
                if (s[i] != '\n') s[i] = ' ';
            }
        } else {
            if (c == ',') {
                comma = i;
            } else if ((c == ']' || c == '}') && comma != std::string::npos) {
                s[comma] = ' ';
                comma = std::string::npos;
            } else if (!std::isspace(static_cast<unsigned char>(c))) {
                comma = std::string::npos;
            }
            ++i;
        }
    }
    return s;
}

// Files from before settingsVersion hold every value. A value the user never touched cannot be told
// from a chosen one there, so what equals the built-in default counts as untouched.
nlohmann::json changedOnly(const nlohmann::json& old) {
    Settings s;
    s.fromJson(old);
    return s.changesFrom(Settings{});
}
}  // namespace

nlohmann::json Settings::changesFrom(const Settings& base) const {
    const nlohmann::json mine = toJson(), b = base.toJson();
    nlohmann::json out = nlohmann::json::object();
    for (const auto& [key, v] : mine.items()) {
        if (v != b[key]) out[key] = v;
    }
    return out;
}

Settings Settings::defaults(const std::string& config, std::vector<std::string>& warnings) {
    Settings st;
    const auto path = std::filesystem::u8path(config);
    std::error_code ec;
    if (config.empty() || !std::filesystem::exists(path, ec)) return st;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        warnings.push_back("cannot open");
        return st;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    const nlohmann::json j = nlohmann::json::parse(stripJsonComments(ss.str()), nullptr, false);   // skips a BOM
    if (j.is_discarded()) {
        warnings.push_back("not valid JSON");
        return st;
    }
    const auto it = j.find("defaults");
    if (it == j.end()) return st;
    if (!it->is_object()) {
        warnings.push_back("\"defaults\" must be an object");
        return st;
    }
    const nlohmann::json known = st.toJson();
    for (const auto& [key, v] : it->items()) {
        if (!known.contains(key)) {
            warnings.push_back("\"defaults\": no such setting: \"" + key + "\"");
            continue;
        }
        // try each one alone: unless it comes out as written (type, range, known value), it is not used
        Settings next = st;
        next.fromJson(nlohmann::json{{key, v}});
        const nlohmann::json got = next.toJson()[key];
        const bool same = got.is_number() && v.is_number() ? std::abs(got.get<double>() - v.get<double>()) < 1e-4 : got == v;
        if (same) st = next;
        else warnings.push_back("\"defaults\": unusable value for \"" + key + "\": " +
                                v.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    }
    return st;
}

void Settings::fromJson(const nlohmann::json& j) {
    if (!j.is_object()) return;
    take(j, "editorFontSize", editorFontSize);
    take(j, "editorLineHeight", editorLineHeight);
    take(j, "tabWidth", tabWidth);
    take(j, "insertSpaces", insertSpaces);
    take(j, "autoIndent", autoIndent);
    take(j, "coalesceTyping", coalesceTyping);
    take(j, "lineNumbers", lineNumbers);
    take(j, "highlightLine", highlightLine);
    take(j, "wheelLines", wheelLines);
    take(j, "wrapCode", wrapCode);
    take(j, "codeColors", codeColors);
    take(j, "wrapProse", wrapProse);
    take(j, "previewFontSize", previewFontSize);
    take(j, "previewVertical", previewVertical);
    take(j, "autoEnglish", autoEnglish);
    take(j, "verticalQuotes", verticalQuotes);
    take(j, "tcyDigits", tcyDigits);
    take(j, "uprightCapitals", uprightCapitals);
    take(j, "uiLanguage", uiLanguage);
    take(j, "dpiScale", dpiScale);
    take(j, "pagePaper", pagePaper);
    take(j, "pageVertical", pageVertical);
    take(j, "pageFontSize", pageFontSize);
    take(j, "pageMargin", pageMargin);
    take(j, "pageColumns", pageColumns);
    take(j, "pageHeader", pageHeader);
    take(j, "pageFolio", pageFolio);
    normalize();
}

std::string Settings::defaultPath() {
    char* dir = SDL_GetPrefPath("wamsoft", "kakupad");
    if (!dir) return {};
    std::string path = std::string(dir) + "settings.json";
    SDL_free(dir);
    return path;
}

std::string Settings::resolvedLanguage() const {
    if (uiLanguage == "ja" || uiLanguage == "en") return uiLanguage;
    std::string lang = "en";
    int n = 0;
    if (SDL_Locale** locales = SDL_GetPreferredLocales(&n)) {
        if (n > 0 && locales[0] && locales[0]->language && std::string(locales[0]->language) == "ja") lang = "ja";
        SDL_free(locales);
    }
    return lang;
}

bool Settings::load(const std::string& path) {
    if (path.empty()) return false;
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    const nlohmann::json j = nlohmann::json::parse(ss.str(), nullptr, false);
    if (j.is_discarded()) return false;
    fromJson(j.is_object() && j.contains("settingsVersion") ? j : changedOnly(j));
    return true;
}

bool Settings::save(const std::string& path, const Settings& base) const {
    if (path.empty()) return false;
    const auto p = std::filesystem::u8path(path);
    std::error_code ec;
    if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path(), ec);
    nlohmann::json j = changesFrom(base);
    j["settingsVersion"] = 2;
    return writeFileAtomic(path, j.dump(2) + "\n");
}

}  // namespace kakupad

namespace kakupad {
namespace {
std::string g_dataDir, g_mathResDir;
std::vector<std::string> g_fontDirs;
}
const std::string& dataDir() { return g_dataDir; }
const std::string& mathResDir() { return g_mathResDir; }
bool setPaths(std::string data, std::string mathRes) {
    g_dataDir = std::move(data);
    g_mathResDir = std::move(mathRes);
    std::string configError;
    g_fontDirs = typeset::font::appFontDirs("JTYPESET_FONT_PATH", &configError);
    if (!configError.empty()) std::fprintf(stderr, "warning: cannot read the font settings: %s\n", configError.c_str());
    g_fontDirs.push_back(g_dataDir);
    return configError.empty();
}
std::string fontFile(const std::string& name) {
    const std::string found = typeset::font::findFontFile(name, g_fontDirs);
    return found.empty() ? g_dataDir + "/" + name : found;
}
}  // namespace kakupad
