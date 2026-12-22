// kakupad application: window, PocketJS chrome (UiLayer), the text area
// (EditorView), find / replace, files, and the UI <-> app protocol.
//
// Protocol (same shape as mdyomu): app -> UI sends the whole State as
// {"type":"state","value":State}; UI -> app sends one Command object per line.
// The UI has no text input of its own: the find / replace fields are edited by
// the app (SDL text events) and their text is part of the state.
#pragma once

#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "typeset/text/encoding.hpp"
#include "ec_mode.h"
#include "editor_view.hpp"
#include "md_preview_view.hpp"
#include "page_view.hpp"
#include "preview_view.hpp"
#include "settings.hpp"
#include "typeset/font/font_set.hpp"
#include "ui_layer.hpp"

namespace kakupad {

struct Options {
    std::string file;         // open at start
    std::string selftestDir;  // run the scripted self test, write screenshots here, exit
    bool snapshotPreview = false;   // --preview: the snapshot shows the preview (prose / Markdown)
    std::string snapshot;     // draw one screen without a window (software renderer) to this PNG, exit (CI smoke test)
    int width = 1100, height = 720;   // logical size (pt)
    // HiDPI: scale everything by the OS display scale (200% -> drawn at 2x with the
    // same layout). Off: one logical pt per window coordinate, as before.
    bool dpiScale = true;
    bool dpiScaleGiven = false;       // --no-dpi-scale was given: it wins over the settings
    float forceScale = 0.0f;          // > 0: use this scale instead of the OS one (testing)
    Settings defaults;                // the settings' defaults (Settings::defaults; the self test uses the built-in ones)
    std::string settingsPath;         // --settings PATH (default: Settings::defaultPath(); the self test uses its folder)
};

class App {
public:
    explicit App(Options opt);
    ~App();
    int run();

private:
    enum class Focus { Editor, FindQuery, FindReplace };

    void init();
    void layout();
    void frame();
    void handleEvent(const SDL_Event& e);
    void handleKey(const SDL_KeyboardEvent& k);
    void handleCommand(const nlohmann::json& cmd);
    nlohmann::json uiState() const;
    bool inEditor(float x, float y) const;
    bool inPreview(float x, float y) const;
    bool inDocument(float x, float y) const { return inEditor(x, y) || inPreview(x, y); }
    float editorWidth() const;
    void loadText(std::string text);
    void setMode(const ects::Mode* mode);
    void updateCodeLanguage();   // code mode: colour by the file's language, or the one chosen
    void chooseLanguage(const std::string& choice);   // "auto" (from the file name), "none", or a language
    bool encPickerOpen_ = false;                    // the encoding list (status bar)
    std::string langChoice_ = "auto";               // for this document; opening a file sets it back to auto
    bool langPickerOpen_ = false;
    void setPreview(bool open);
    void syncPreview();
    SDL_FRect findRect() const;

    // files
    void openDialog();
    ec::SearchQuery searchQuery() const;   // the find box's query
    void saveDialog();
    /// Open a file; `force` reads it in that encoding instead of detecting one (reopening in another encoding).
    bool openFile(const std::string& path, std::optional<typeset::text::TextEncoding> force = std::nullopt);
    void reopenInEncoding(const std::string& key);
    void saveInEncoding(const std::string& key);
    static std::string encodingKey(typeset::text::TextEncoding e);
    bool saveFile(const std::string& path);
    bool confirmDiscard();
    void updateTitle();

    // find / replace
    void openFind(bool replace);
    void closeFind();
    void runSearch();
    void stepSearch(bool back);
    void replaceOne();
    void replaceAll();
    std::string& field();

    // settings
    void applySettings();
    void changeSetting(const std::string& key, const nlohmann::json& value);
    void openSettings(bool open);

    void setStatus(std::string s);
    bool screenshot(const std::string& path);
    bool selftestStep(int step);

    Options opt_;
    SDL_Window* win_ = nullptr;
    SDL_Surface* surface_ = nullptr;
    uint64_t openConfirmedVersion_ = 0;   // document version when the open dialog's discard question was answered   // --snapshot: the software renderer draws here instead of a window
    SDL_Renderer* ren_ = nullptr;
    typeset::font::FontSet fonts_;
    std::unique_ptr<UiLayer> ui_;
    std::unique_ptr<EditorView> view_;
    std::unique_ptr<PreviewView> preview_;      // prose: blocks built by the mode
    std::unique_ptr<MdPreviewView> mdPreview_;  // Markdown: the whole document by jtypeset's converter
    std::unique_ptr<PageView> pageView_;        // the page view (prose and Markdown) and PDF export
    // help: the manual (data/manual.<ja|en>.md) set by the Markdown preview over its own document
    std::unique_ptr<ec::Editor> helpEditor_;
    std::unique_ptr<MdPreviewView> helpView_;
    bool helpOpen_ = false;
    std::string helpLang_;
    void openHelp(bool open);
    SDL_FRect helpRect() const;
    bool pdfOpen_ = false;                      // the PDF export screen (page settings on the left, the pages on the right)
    void openPdf(bool open);
    void pdfDialog();
    void exportPdf(const std::string& path);
    void activatePanes();
    /// The pane the current mode previews in.
    PreviewPane& pane() const;
    std::unique_ptr<ects::Mode> codeMode_, proseMode_, markdownMode_;
    const ects::Mode* mode_ = nullptr;
    bool previewOpen_ = false;
    int wrapChoice_ = -1;            // -1: the mode's default (prose wraps), 0 / 1: the user's choice
    bool previewPress_ = false;
    bool previewDriven_ = false;     // the caret was just placed from the preview: don't re-follow
    size_t previewAnchor_ = 0;       // where a drag in the preview started (document offset)
    float pressX_ = 0, pressY_ = 0;  // where it was pressed (a drag starts once the pointer leaves it)
    bool previewDragging_ = false;
    // self test (drag)
    float dragFrom_ = 0, dragTo_ = 0;
    size_t dragHeadBefore_ = 0, proseA_ = 0, proseB_ = 0;
    int dragFrames_ = 0;
    /// Extend the selection from previewAnchor_ to the point (a drag in the preview).
    void dragPreview(float x, float y);
    bool forceSync_ = true;
    size_t syncHead_ = SIZE_MAX;
    uint64_t syncVersion_ = 0;
    float syncScroll_ = -1.0f;
    float density_ = 1.0f;          // pixels per logical pt (what the views and the UI draw with)
    float winPerPt_ = 1.0f;         // window coordinates per logical pt (mouse events, IME area)
    float contentScale() const;
    void toLogical(SDL_Event& e) const;
    int winW_ = 0, winH_ = 0;
    float mouseX_ = -1, mouseY_ = -1;
    bool uiPress_ = false, editorPress_ = false;
    bool running_ = true;
    bool needFrame_ = true;
    Uint64 lastActivity_ = 0;

    // file
    std::string path_;
    typeset::text::TextEncoding encoding_ = typeset::text::TextEncoding::Utf8;   // read from the file, kept on save

    // find
    Focus focus_ = Focus::Editor;
    bool findOpen_ = false, showReplace_ = false;
    bool caseSensitive_ = false, regex_ = false, wholeWord_ = false;
    std::string query_, replacement_, preedit_;
    std::vector<ec::Range> hits_;
    int current_ = -1;
    std::string findError_;

    Settings settings_;
    std::string settingsPath_;
    Settings defaults_;
    bool settingsOpen_ = false;
    std::string lang_ = "ja";   // the UI language in use ("ja" / "en")
    const char* tr(const char* ja, const char* en) const { return lang_ == "en" ? en : ja; }
    std::string settingsTab_ = "editor";   // "editor" | "viewer" | "system" (kept while the app runs)

    std::string status_;
    size_t lastRaster_ = 0;
    size_t previewLaid_ = 0;   // self test bookkeeping
    std::vector<float> wrapRows_;
    bool repeatStep_ = false;
};

}  // namespace kakupad
