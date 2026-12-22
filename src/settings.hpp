// kakupad user settings: kept in a JSON file (by default settings.json in the SDL pref
// folder, %APPDATA%\kakupad on Windows), read at start and written on every change. Only what
// differs from the defaults is written; the defaults are the values below, overlaid with
// "defaults" in kakupad.json next to the executable.
#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace kakupad {

struct Settings {
    // edit view
    float editorFontSize = 15.0f;    // pt
    float editorLineHeight = 1.5f;   // times the font size (1.0..3.0)
    int tabWidth = 4;                // columns per tab and per indent level (1..16)
    bool insertSpaces = false;       // Tab / indent insert spaces
    bool autoIndent = true;          // a new line keeps the indent
    bool coalesceTyping = true;      // undo takes back a run of typing at once
    bool lineNumbers = true;
    bool highlightLine = true;       // band behind the caret's row
    int wheelLines = 3;              // rows per wheel notch (1..20)
    bool wrapCode = false;           // wrap by default in code mode
    bool codeColors = true;          // colour code by its language (Lexilla), chosen from the file name
    bool wrapProse = true;           // wrap by default in prose mode
    // preview
    float previewFontSize = 16.0f;   // pt
    bool previewVertical = false;
    bool autoEnglish = true;         // runs of Latin letters are set as English ("en")
    bool verticalQuotes = true;      // vertical: “ ” in Japanese runs are set as 〝 〟
    int tcyDigits = 2;               // vertical: tate-chu-yoko up to this many digits (0..4)
    int uprightCapitals = 0;         // vertical: capital abbreviations up to this many letters stand upright (0..6)
    // pages (the page view and PDF; in Markdown the document's front matter wins)
    std::string pagePaper = "A5";    // A4 / A5 / B5 / B6 / 文庫 / 新書
    bool pageVertical = false;       // vertical writing on the page
    float pageFontSize = 10.5f;      // pt (7..20, steps of 0.5)
    int pageMargin = 0;              // mm on every side (0 = the paper's default)
    int pageColumns = 1;             // 1..3
    bool pageHeader = true;          // running head: the title (or the file name)
    bool pageFolio = true;           // page numbers
    // system
    std::string uiLanguage = "auto"; // "auto" (follow the OS), "ja" or "en"
    bool dpiScale = true;            // follow the OS display scale

    /// Clamp every value into its range.
    void normalize();
    nlohmann::json toJson() const;
    /// Values missing from j keep their current value; values of the wrong type are ignored.
    void fromJson(const nlohmann::json& j);
    /// Only the values that differ from base.
    nlohmann::json changesFrom(const Settings& base) const;

    /// The built-in defaults overlaid with "defaults" in config (kakupad.json; it may be missing).
    /// Unknown keys and unusable values are skipped and reported in warnings.
    static Settings defaults(const std::string& config, std::vector<std::string>& warnings);

    /// The default file: settings.json in the SDL pref folder (empty if there is none).
    static std::string defaultPath();
    /// "ja" or "en": uiLanguage, or for "auto" the OS's preferred language (Japanese -> ja, anything else -> en).
    std::string resolvedLanguage() const;
    /// Read path over the current values; false (settings unchanged) if it does not exist or does not parse.
    bool load(const std::string& path);
    /// Write what differs from base to path (creating its folder); false on failure.
    bool save(const std::string& path, const Settings& base) const;
};

}  // namespace kakupad
