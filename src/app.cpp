#include "file_io.hpp"
#include "paths.hpp"
#include "app.hpp"

#include <algorithm>
#include <map>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>

#include "md_highlight.hpp"
#include "typeset/backend/raster.hpp"

namespace {

/// The OS's fonts as the last fallback, for characters the bundled Noto fonts lack
/// (≒ ⦅ ⦆ among the JIS symbols are missing from them). Declared, so a file opens only
/// when a character needs it; a missing file is skipped. Keys: "os-serif-ja", "os-sans-ja", "os-symbol".
void declareSystemFallbacks(typeset::font::FontSet& fonts) {
    struct Candidate {
        const char* key;
        const char* path;
        int index;
    };
    static const Candidate kCandidates[] = {
#if defined(_WIN32)
        {"os-serif-ja", "C:/Windows/Fonts/msmincho.ttc", 0},
        {"os-sans-ja", "C:/Windows/Fonts/msgothic.ttc", 0},
        {"os-symbol", "C:/Windows/Fonts/seguisym.ttf", 0},
#elif defined(__APPLE__)
        {"os-serif-ja", "/System/Library/Fonts/ヒラギノ明朝 ProN.ttc", 0},
        {"os-sans-ja", "/System/Library/Fonts/ヒラギノ角ゴシック W3.ttc", 0},
        {"os-symbol", "/System/Library/Fonts/Apple Symbols.ttf", 0},
#else
        {"os-serif-ja", "/usr/share/fonts/opentype/noto/NotoSerifCJK-Regular.ttc", 0},
        {"os-sans-ja", "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", 0},
        {"os-symbol", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 0},
#endif
    };
    for (const Candidate& c : kCandidates) {
        if (!std::filesystem::exists(std::filesystem::u8path(c.path))) continue;
        typeset::font::FontDeclaration d;
        d.key = c.key;
        d.path = c.path;
        d.faceIndex = c.index;
        fonts.declare(std::move(d));
    }
}

}  // namespace


using json = nlohmann::json;

namespace kakupad {
namespace {

// keep in sync with ui/main.tsx
constexpr float kTopBar = 40.0f;
constexpr float kBottomBar = 26.0f;
constexpr float kPdfPanelW = 360.0f;   // the PDF screen's settings column (keep in sync with ui/main.tsx)
constexpr float kFindW = 520.0f, kFindRowH = 40.0f, kFindMargin = 8.0f;

Uint32 g_fileEvent = 0;   // user event: code 1 = open path, 2 = save path, 3 = PDF path

void SDLCALL dialogDone(void* userdata, const char* const* files, int) {
    if (!files || !files[0]) return;   // cancelled or error
    SDL_Event e{};
    e.type = g_fileEvent;
    e.user.code = (Sint32)(intptr_t)userdata;
    auto* path = new std::string(files[0]);
    e.user.data1 = path;
    if (!SDL_PushEvent(&e)) delete path;   // the event loop frees it otherwise
}

constexpr const char* kTextPattern = "txt;md;c;cpp;h;hpp;js;ts;tsx;json;py;tjs;ks;csv;ini;xml;html;css";
const SDL_DialogFileFilter kFiltersJa[] = {{"テキスト", kTextPattern}, {"すべてのファイル", "*"}};
const SDL_DialogFileFilter kFiltersEn[] = {{"Text", kTextPattern}, {"All files", "*"}};

std::string fileName(const std::string& path) {
    const size_t p = path.find_last_of("/\\");
    return p == std::string::npos ? path : path.substr(p + 1);
}

// remove the last grapheme-ish unit (code point) of a field
void popCodePoint(std::string& s) {
    if (s.empty()) return;
    size_t i = s.size() - 1;
    while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80) --i;
    s.erase(i);
}

}  // namespace

App::App(Options opt) : opt_(std::move(opt)) {}

App::~App() {
    // everything holding textures goes before the renderer that owns them
    view_.reset();
    preview_.reset();
    mdPreview_.reset();
    pageView_.reset();
    helpView_.reset();
    ui_.reset();
    if (ren_) SDL_DestroyRenderer(ren_);
    if (win_) SDL_DestroyWindow(win_);
    if (surface_) SDL_DestroySurface(surface_);
    SDL_Quit();
}

void App::init() {
    const bool snapshot = !opt_.snapshot.empty();
    // we draw the preedit ourselves; the OS shows the candidate window
    SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");
    // a snapshot opens no window, so it runs where there is no display (CI)
    if (!snapshot && !SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(std::string("SDL_Init: ") + SDL_GetError());
    g_fileEvent = SDL_RegisterEvents(1);
    // settings: the self test and the snapshot start from the defaults; the self test keeps its file in its own folder
    settingsPath_ = !opt_.settingsPath.empty() ? opt_.settingsPath
                    : !opt_.selftestDir.empty() ? opt_.selftestDir + "/settings.json"
                    : snapshot                  ? std::string()
                                                : Settings::defaultPath();
    if (opt_.selftestDir.empty()) settings_ = defaults_ = opt_.defaults;
    if ((opt_.selftestDir.empty() && !snapshot) || !opt_.settingsPath.empty()) settings_.load(settingsPath_);
    if (!opt_.dpiScaleGiven) opt_.dpiScale = settings_.dpiScale;
    // the window is created in window coordinates: scale the logical size by the
    // display's content scale (where window coordinates are pixels, as on Windows)
    float s0 = 1.0f;
    if (opt_.forceScale > 0) s0 = opt_.forceScale;
    else if (opt_.dpiScale && !snapshot) s0 = std::max(1.0f, SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()));
    if (snapshot) {
        surface_ = SDL_CreateSurface((int)(opt_.width * s0), (int)(opt_.height * s0), SDL_PIXELFORMAT_ARGB8888);
        if (!surface_) throw std::runtime_error(std::string("SDL_CreateSurface: ") + SDL_GetError());
        ren_ = SDL_CreateSoftwareRenderer(surface_);
        if (!ren_) throw std::runtime_error(std::string("SDL_CreateSoftwareRenderer: ") + SDL_GetError());
    } else {
    win_ = SDL_CreateWindow("kakupad", (int)(opt_.width * s0), (int)(opt_.height * s0), SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!win_) throw std::runtime_error(std::string("SDL_CreateWindow: ") + SDL_GetError());
    SDL_SetWindowMinimumSize(win_, (int)(520 * s0), (int)(320 * s0));
    ren_ = SDL_CreateRenderer(win_, nullptr);
    if (!ren_) throw std::runtime_error(std::string("SDL_CreateRenderer: ") + SDL_GetError());
    SDL_SetRenderVSync(ren_, 1);
    }

    // the bundled fonts (data/, or where kakupad.json points: fontFile); the OS fonts below only fill what they lack
    fonts_.loadFile(fontFile("NotoSans-Regular.ttf"), "sans");
    fonts_.loadFile(fontFile("NotoSansJP-Regular.otf"), "sans-ja");
    fonts_.loadFile(fontFile("NotoSerifJP-Regular.otf"), "serif-ja");
    fonts_.loadFile(fontFile("NotoSerif-Regular.ttf"), "serif");
    fonts_.loadFile(fontFile("NotoSansArabic-Regular.ttf"), "arabic");
    fonts_.loadFile(fontFile("NotoSansHebrew-Regular.ttf"), "hebrew");
    fonts_.loadFile(fontFile("NotoColorEmoji.ttf"), "emoji");
    // bold (［＃太字］, headings) under the same names; opened the first time a bold run needs it
    static const std::pair<const char*, const char*> kBold[] = {{"NotoSerifJP-Bold.otf", "serif-ja"}, {"NotoSansJP-Bold.otf", "sans-ja"}};
    for (const auto& [file, family] : kBold) {
        typeset::font::FontDeclaration bold;
        bold.key = std::string(family) + "-bold";
        bold.path = fontFile(file);
        bold.family = {family};
        bold.weight = 700;
        fonts_.declare(bold);
    }
    declareSystemFallbacks(fonts_);
    view_ = std::make_unique<EditorView>(ren_, fonts_);
    preview_ = std::make_unique<PreviewView>(ren_, fonts_, view_->editor());
    mdPreview_ = std::make_unique<MdPreviewView>(ren_, view_->editor());
    pageView_ = std::make_unique<PageView>(ren_, view_->editor(), fonts_);
    helpEditor_ = std::make_unique<ec::Editor>();
    helpView_ = std::make_unique<MdPreviewView>(ren_, *helpEditor_);
    helpView_->setShowCaret(false);
    codeMode_ = ects::makeCodeMode();
    proseMode_ = ects::makeProseMode();
    markdownMode_ = ects::makeMarkdownMode();
    setMode(codeMode_.get());
    ui_ = std::make_unique<UiLayer>(ren_, dataDir() + "/kakupad.pkb",
                                    std::vector<std::string>{fontFile("NotoSansJP-Regular.otf"), fontFile("NotoSans-Regular.ttf")});
    view_->editor().addChangeListener([this](const std::vector<ec::TextChange>&) {
        updateTitle();
        if (findOpen_) runSearch();
    });
    applySettings();
    layout();
    if (win_) SDL_StartTextInput(win_);
}

// Pixels per logical pt. Window coordinates are points on macOS (pixel density 2
// on Retina) but pixels on Windows, where the OS scale shows up only as the
// display scale; SDL_GetWindowDisplayScale covers both (density x content scale).
float App::contentScale() const {
    if (!win_) return opt_.forceScale > 0 ? opt_.forceScale : 1.0f;   // --snapshot
    int ww = 0, wh = 0, pw = 0, ph = 0;
    SDL_GetWindowSize(win_, &ww, &wh);
    SDL_GetWindowSizeInPixels(win_, &pw, &ph);
    const float density = ww > 0 ? (float)pw / (float)ww : 1.0f;
    if (opt_.forceScale > 0) return opt_.forceScale * density;
    if (!opt_.dpiScale) return density;
    const float s = SDL_GetWindowDisplayScale(win_);
    return s > 0 ? std::max(s, density) : density;
}

void App::toLogical(SDL_Event& e) const {
    const float k = 1.0f / winPerPt_;
    switch (e.type) {
        case SDL_EVENT_MOUSE_MOTION: e.motion.x *= k; e.motion.y *= k; break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: e.button.x *= k; e.button.y *= k; break;
        case SDL_EVENT_MOUSE_WHEEL: e.wheel.mouse_x *= k; e.wheel.mouse_y *= k; break;
        default: break;
    }
}

void App::layout() {
    int ww = 0, wh = 0, pw = 0, ph = 0;
    if (win_) {
        SDL_GetWindowSize(win_, &ww, &wh);
        SDL_GetWindowSizeInPixels(win_, &pw, &ph);
    } else if (surface_) {   // --snapshot: one window unit per pixel
        ww = pw = surface_->w;
        wh = ph = surface_->h;
    }
    density_ = contentScale();
    winPerPt_ = pw > 0 ? density_ * (float)ww / (float)pw : 1.0f;
    winW_ = (int)std::floor((float)pw / density_);
    winH_ = (int)std::floor((float)ph / density_);
    const float h = (float)winH_ - kTopBar - kBottomBar;
    view_->setRect(SDL_FRect{0.0f, kTopBar, editorWidth(), h}, density_);
    if (previewOpen_) pane().setRect(SDL_FRect{editorWidth(), kTopBar, (float)winW_ - editorWidth(), h}, density_);
    if (helpOpen_) helpView_->setRect(helpRect(), density_);
    if (pdfOpen_) pageView_->setRect(SDL_FRect{kPdfPanelW, kTopBar, std::max(100.0f, (float)winW_ - kPdfPanelW), h}, density_);
    needFrame_ = true;
}

float App::editorWidth() const { return previewOpen_ ? std::floor((float)winW_ * 0.5f) : (float)winW_; }

void App::activatePanes() {
    pageView_->setActive(pdfOpen_);
    mdPreview_->setActive(previewOpen_ && mode_ && mode_->wholeDocumentPreview());
}

void App::openPdf(bool open) {
    if (open && !mode_->hasPreview()) return;
    if (open && settingsOpen_) openSettings(false);
    if (open && helpOpen_) openHelp(false);
    pdfOpen_ = open;
    if (open) {
        focus_ = Focus::Editor;
        preedit_.clear();
        pageView_->reveal(view_->editor().primary().head);   // open at the page with the caret
    }
    activatePanes();
    forceSync_ = true;
    if (ren_) layout();
    needFrame_ = true;
}

void App::pdfDialog() {
    if (!mode_->hasPreview()) return;
    static const SDL_DialogFileFilter pdf[] = {{"PDF", "pdf"}};
    std::string def;
    if (!path_.empty()) def = std::filesystem::u8path(path_).replace_extension(".pdf").u8string();
    SDL_ShowSaveFileDialog(dialogDone, (void*)(intptr_t)3, win_, pdf, 1, def.empty() ? nullptr : def.c_str());
}

void App::exportPdf(const std::string& target) {
    std::string path = target;
    if (std::filesystem::u8path(path).extension().empty()) path += ".pdf";
    const std::string err = pageView_->exportPdf(path);
    if (err.empty()) setStatus(tr("PDF に書き出しました: ", "exported PDF: ") + fileName(path) + " (" + std::to_string(pageView_->pageCount()) + tr(" ページ)", " pages)"));
    else setStatus(tr("PDF に書き出せません: ", "cannot export PDF: ") + err);
}

void App::dragPreview(float x, float y) {
    if (!previewOpen_) return;
    // a point outside the pane selects up to the pane's edge
    const SDL_FRect r = pane().rect();
    x = std::clamp(x, r.x + 2.0f, r.x + r.w - 2.0f);
    y = std::clamp(y, r.y + 1.0f, r.y + r.h - 1.0f);
    const auto off = pane().hit(x, y);
    if (!off) return;   // between blocks: keep the last
    auto& ed = view_->editor();
    const auto& d = ed.document();
    size_t anchor = previewAnchor_, head = *off;
    if (pane().lineGranular()) {   // whole lines: forward takes the line under the point, backward the anchor's line
        const size_t la = d.lineOf(anchor), lh = d.lineOf(head);
        const auto after = [&](size_t l) { return l + 1 < d.lineCount() ? d.lineStart(l + 1) : d.length(); };
        if (lh >= la) {
            anchor = d.lineStart(la);
            head = after(lh);
        } else {
            anchor = after(la);
            head = d.lineStart(lh);
        }
    }
    if (ed.primary().anchor == anchor && ed.primary().head == head && ed.selections().size() == 1) return;
    ed.setSelection(anchor, head);
    previewDriven_ = true;
}

PreviewPane& App::pane() const {
    if (mode_ && mode_->wholeDocumentPreview()) return *mdPreview_;
    return *preview_;
}

bool App::inPreview(float x, float y) const {
    return !settingsOpen_ && !pdfOpen_ && !langPickerOpen_ && !encPickerOpen_ && !helpOpen_ && previewOpen_ && pane().contains(x, y) && !inEditor(x, y);
}

SDL_FRect App::findRect() const {
    const float w = std::min(kFindW, editorWidth() - 2 * kFindMargin);
    return SDL_FRect{editorWidth() - kFindMargin - w, kTopBar + kFindMargin, w, kFindRowH * (showReplace_ ? 2.0f : 1.0f) + 8.0f};
}

bool App::inEditor(float x, float y) const {
    if (settingsOpen_ || pdfOpen_ || langPickerOpen_ || encPickerOpen_ || helpOpen_) return false;   // the settings box / PDF screen / language list cover it
    if (findOpen_) {
        const SDL_FRect f = findRect();
        if (x >= f.x && x < f.x + f.w && y >= f.y && y < f.y + f.h) return false;
    }
    return view_->contains(x, y);
}

// ---- modes and preview ------------------------------------------------------------

void App::loadText(std::string text) {
    view_->load(std::move(text));
    preview_->reset();   // setText does not send change notifications
    mdPreview_->reset();
    pageView_->reset();
    forceSync_ = true;
}

namespace {

/// The languages the code colouring offers: the highlighter's name, the name shown, and the file extensions
/// (lower case, no dot) that pick it. One table for the choice from the file name and for the picker.
struct CodeLanguage {
    const char* key;
    const char* label;
    std::vector<std::string> exts;
};

const std::vector<CodeLanguage>& codeLanguages() {
    static const std::vector<CodeLanguage> all = [] {
        std::vector<CodeLanguage> v = {
            {"c", "C", {"c"}},
            {"cpp", "C++", {"cpp", "cc", "cxx", "c++", "h", "hpp", "hh", "hxx", "inl", "ipp", "cu", "mm", "hlsl", "glsl"}},
            {"cs", "C#", {"cs"}},
            {"java", "Java", {"java"}},
            {"js", "JavaScript", {"js", "mjs", "cjs", "jsx", "tjs"}},
            {"ts", "TypeScript", {"ts", "tsx", "mts", "cts"}},
            {"go", "Go", {"go"}},
            {"python", "Python", {"py", "pyi", "pyw"}},
            {"rust", "Rust", {"rs"}},
            {"lua", "Lua", {"lua"}},
            {"ruby", "Ruby", {"rb"}},
            {"perl", "Perl", {"pl", "pm"}},
            {"sql", "SQL", {"sql"}},
            {"bash", "Shell", {"sh", "bash", "zsh", "ksh"}},
            {"powershell", "PowerShell", {"ps1", "psm1", "psd1"}},
            {"bat", "Batch", {"bat", "cmd"}},
            {"cmake", "CMake", {"cmake"}},
            {"make", "Makefile", {"mk", "mak"}},
            {"json", "JSON", {"json", "jsonc", "json5"}},
            {"yaml", "YAML", {"yaml", "yml"}},
            {"toml", "TOML", {"toml"}},
            {"ini", "INI", {"ini", "cfg", "conf", "properties", "editorconfig", "gitconfig"}},
            {"xml", "XML", {"xml", "svg", "xaml", "plist", "xsd", "xsl", "props", "targets", "vcxproj", "csproj", "resx"}},
            {"html", "HTML", {"html", "htm", "xhtml", "vue", "svelte"}},
            {"css", "CSS", {"css"}},
            {"scss", "SCSS", {"scss"}},
            {"less", "Less", {"less"}},
            {"diff", "Diff", {"diff", "patch"}},
            {"markdown", "Markdown", {}},
        };
        // keep what this build's highlighter knows
        v.erase(std::remove_if(v.begin(), v.end(), [](const CodeLanguage& l) { return !typeset::md::highlightSupports(l.key); }),
                v.end());
        return v;
    }();
    return all;
}

const CodeLanguage* findCodeLanguage(const std::string& key) {
    for (const auto& l : codeLanguages())
        if (key == l.key) return &l;
    return nullptr;
}

/// The language for a file name: a few whole names, else by the extension. Empty when none fits.
std::string codeLanguageFor(const std::string& path) {
    if (path.empty()) return {};
    const auto p = std::filesystem::u8path(path);
    auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        return s;
    };
    const std::string name = lower(p.filename().u8string());
    std::string want;
    if (name == "cmakelists.txt") want = "cmake";
    else if (name == "makefile" || name == "gnumakefile") want = "make";
    else if (name == ".gitignore" || name == ".gitattributes") want = "ini";
    if (!want.empty()) return findCodeLanguage(want) ? want : std::string();
    std::string ext = lower(p.extension().u8string());
    if (ext.empty()) return {};
    ext.erase(0, 1);
    for (const auto& l : codeLanguages())
        for (const auto& e : l.exts)
            if (e == ext) return l.key;
    return {};
}

}  // namespace

void App::updateCodeLanguage() {
    std::string lang;
    if (mode_ == codeMode_.get()) {
        if (langChoice_ == "auto") lang = settings_.codeColors ? codeLanguageFor(path_) : std::string();
        else if (langChoice_ != "none") lang = langChoice_;
    }
    view_->setLanguage(lang);
}

void App::chooseLanguage(const std::string& choice) {
    langChoice_ = choice == "none" || findCodeLanguage(choice) ? choice : std::string("auto");
    langPickerOpen_ = false;
    if (mode_ != codeMode_.get() && langChoice_ != "none") setMode(codeMode_.get());   // a language means code
    updateCodeLanguage();
    needFrame_ = true;
}

void App::setMode(const ects::Mode* mode) {
    mode_ = mode;
    view_->setMode(mode);
    view_->setWrap(wrapChoice_ >= 0 ? wrapChoice_ == 1 : mode->hasPreview() ? settings_.wrapProse : settings_.wrapCode);
    preview_->setMode(mode->wholeDocumentPreview() ? nullptr : mode);
    pageView_->setMode(mode->hasPreview() ? mode : nullptr);
    if (!mode->hasPreview()) pdfOpen_ = false;   // code mode has no pages
    updateCodeLanguage();
    activatePanes();
    if (ren_) layout();   // the new mode may preview in the other pane
    if (!mode->hasPreview()) setPreview(false);
    forceSync_ = true;
    needFrame_ = true;
}

void App::setPreview(bool open) {
    if (open && !mode_->hasPreview()) return;
    previewOpen_ = open;
    activatePanes();
    forceSync_ = true;
    if (ren_) layout();
}

// Keep the preview on the caret: follow it when it moves or the text changes,
// follow the top line when the editor is only scrolled. A caret placed from the
// preview does not move the preview.
void App::syncPreview() {
    if (!previewOpen_) return;
    const auto& ed = view_->editor();
    const size_t head = ed.primary().head;
    const uint64_t ver = ed.document().version();
    if (previewDriven_) {
        previewDriven_ = false;
    } else if (forceSync_ || head != syncHead_ || ver != syncVersion_) {
        pane().followOffset(head, view_->caretFraction());
    } else if (view_->scrollY() != syncScroll_) {
        pane().followLine(view_->firstVisibleLine());
    }
    forceSync_ = false;
    syncHead_ = head;
    syncVersion_ = ver;
    syncScroll_ = view_->scrollY();
}

// ---- files --------------------------------------------------------------------

bool App::openFile(const std::string& path, std::optional<typeset::text::TextEncoding> force) {
    std::error_code fsErr;
    if (!std::filesystem::is_regular_file(std::filesystem::u8path(path), fsErr)) {   // a folder, a device, missing
        setStatus(tr("ファイルではありません: ", "not a file: ") + path);
        return false;
    }
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in) {
        setStatus(tr("開けません: ", "cannot open: ") + path);
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    // UTF-8 (with or without a BOM), UTF-16 with a BOM, otherwise Shift_JIS; saving writes the same encoding back
    typeset::text::DecodedText dec = typeset::text::decodeText(ss.str(), force);
    std::string text = std::move(dec.utf8);
    encoding_ = dec.encoding;
    // .txt is prose, .md Markdown; everything else is treated as code for now
    std::string ext = std::filesystem::u8path(path).extension().u8string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    const bool cmakeLists = std::filesystem::u8path(path).filename() == "CMakeLists.txt";
    setMode(ext == ".txt" && !cmakeLists ? proseMode_.get() : ext == ".md" || ext == ".markdown" ? markdownMode_.get() : codeMode_.get());
    mdPreview_->setBaseDir(std::filesystem::absolute(std::filesystem::u8path(path)).parent_path().u8string());
    pageView_->setBaseDir(std::filesystem::absolute(std::filesystem::u8path(path)).parent_path().u8string());
    loadText(std::move(text));
    path_ = path;
    langChoice_ = "auto";   // a new file: its own language again
    updateCodeLanguage();
    hits_.clear();
    if (findOpen_) runSearch();
    updateTitle();
    std::string note;
    if (encoding_ != typeset::text::TextEncoding::Utf8) note = std::string(" (") + typeset::text::encodingName(encoding_) + ")";
    if (dec.invalid > 0)
        note += tr("（読めない文字 ", " (") + std::to_string(dec.invalid) + tr(" 個を � にしました）", " unreadable characters shown as �)");
    setStatus(tr("開きました: ", "opened ") + fileName(path) + note);
    return true;
}

bool App::saveFile(const std::string& path) {
    size_t unmappable = 0;
    std::string bytes = typeset::text::encodeText(view_->editor().text(), encoding_, &unmappable);
    if (unmappable > 0) {   // Shift_JIS has no such character: never write '?' silently
        const std::string what = std::string(typeset::text::encodingName(encoding_)) +
                                 tr(" で表せない文字が ", " cannot hold ") + std::to_string(unmappable) +
                                 tr(" 個あります。", " characters of this document.");
        bool toUtf8 = false;
        if (opt_.selftestDir.empty()) {
            const SDL_MessageBoxButtonData buttons[] = {
                {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, tr("キャンセル", "Cancel")},
                {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, tr("UTF-8 で保存", "Save as UTF-8")},
            };
            const SDL_MessageBoxData data{SDL_MESSAGEBOX_WARNING, win_, "kakupad", what.c_str(), 2, buttons, nullptr};
            int which = 0;
            toUtf8 = SDL_ShowMessageBox(&data, &which) && which == 1;
        }
        if (!toUtf8) {
            setStatus(tr("保存しませんでした: ", "not saved: ") + what);
            return false;
        }
        encoding_ = typeset::text::TextEncoding::Utf8;
        bytes = view_->editor().text();
    }
    std::string why;
    if (!writeFileAtomic(path, bytes, &why)) {   // the old file stays as it was
        setStatus(tr("保存できません（", "cannot save (") + why + "): " + path);
        return false;
    }
    path_ = path;
    updateCodeLanguage();   // saved under a new name
    view_->editor().markSaved();
    updateTitle();
    setStatus(tr("保存しました: ", "saved ") + fileName(path));
    return true;
}

namespace {

/// The keys the UI uses for the encodings.
const std::pair<const char*, typeset::text::TextEncoding> kEncodings[] = {
    {"utf-8", typeset::text::TextEncoding::Utf8},       {"utf-8-bom", typeset::text::TextEncoding::Utf8Bom},
    {"utf-16le", typeset::text::TextEncoding::Utf16LE}, {"utf-16be", typeset::text::TextEncoding::Utf16BE},
    {"shift_jis", typeset::text::TextEncoding::ShiftJis},
};

std::optional<typeset::text::TextEncoding> encodingOfKey(const std::string& key) {
    for (const auto& [k, e] : kEncodings)
        if (key == k) return e;
    return std::nullopt;
}

}  // namespace

std::string App::encodingKey(typeset::text::TextEncoding e) {
    for (const auto& [k, v] : kEncodings)
        if (v == e) return k;
    return "utf-8";
}

// Read the file again from the disk in another encoding (the detection guessed wrong). Unsaved edits are lost,
// so they are confirmed first.
void App::reopenInEncoding(const std::string& key) {
    encPickerOpen_ = false;
    needFrame_ = true;
    if (path_.empty()) {
        setStatus(tr("ファイルから開いた文書だけ開き直せます", "only a document opened from a file can be reopened"));
        return;
    }
    if (!confirmDiscard()) return;
    const auto force = key == "auto" ? std::nullopt : encodingOfKey(key);
    const std::string path = path_;
    if (openFile(path, force))
        setStatus(tr("開き直しました: ", "reopened ") + fileName(path) + " (" + typeset::text::encodingName(encoding_) + ")");
}

// Save in another encoding: from now on the document is written in it. A document with a file is saved at once.
void App::saveInEncoding(const std::string& key) {
    encPickerOpen_ = false;
    needFrame_ = true;
    const auto e = encodingOfKey(key);
    if (!e) return;
    const typeset::text::TextEncoding before = encoding_;
    encoding_ = *e;
    if (path_.empty()) {
        setStatus(std::string(tr("保存するときの文字コード: ", "will be saved as ")) + typeset::text::encodingName(encoding_));
        return;
    }
    if (!saveFile(path_)) {
        if (encoding_ == *e) encoding_ = before;   // not saved: the file is still in the old one
        return;
    }
    setStatus(tr("保存しました: ", "saved ") + fileName(path_) + " (" + typeset::text::encodingName(encoding_) + ")");
}

void App::openDialog() {
    if (!confirmDiscard()) return;
    openConfirmedVersion_ = view_->editor().document().version();   // what the user agreed to drop
    SDL_ShowOpenFileDialog(dialogDone, (void*)(intptr_t)1, win_, lang_ == "en" ? kFiltersEn : kFiltersJa, 2, nullptr, false);
}

void App::saveDialog() { SDL_ShowSaveFileDialog(dialogDone, (void*)(intptr_t)2, win_, lang_ == "en" ? kFiltersEn : kFiltersJa, 2, path_.empty() ? nullptr : path_.c_str()); }

bool App::confirmDiscard() {
    if (!view_->editor().isModified() || !opt_.selftestDir.empty()) return true;
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, tr("キャンセル", "Cancel")},
        {0, 1, tr("保存しない", "Discard")},
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 2, tr("保存する", "Save")},
    };
    const SDL_MessageBoxData data{SDL_MESSAGEBOX_WARNING, win_, "kakupad",
                                  tr("保存していない変更があります。", "The document has unsaved changes."), 3, buttons, nullptr};
    int which = 0;
    if (!SDL_ShowMessageBox(&data, &which)) return false;
    if (which == 1) return true;
    if (which == 2) {
        if (!path_.empty()) return saveFile(path_);
        saveDialog();   // asynchronous: keep the document this time
        return false;
    }
    return false;
}

void App::updateTitle() {
    std::string t = (path_.empty() ? std::string(tr("無題", "untitled")) : fileName(path_));
    pageView_->setTitle(path_.empty() ? t : std::filesystem::u8path(path_).stem().u8string());
    if (view_->editor().isModified()) t = "* " + t;
    SDL_SetWindowTitle(win_, (t + " - kakupad").c_str());
}

void App::setStatus(std::string s) {
    status_ = std::move(s);
    needFrame_ = true;
}

// ---- find / replace -------------------------------------------------------------

std::string& App::field() { return focus_ == Focus::FindReplace ? replacement_ : query_; }

void App::openFind(bool replace) {
    findOpen_ = true;
    showReplace_ = replace || showReplace_;
    focus_ = replace && !query_.empty() ? Focus::FindReplace : Focus::FindQuery;
    // seed the query with a single-line selection
    const auto& s = view_->editor().primary();
    if (!s.empty()) {
        const auto& d = view_->editor().document();
        if (d.lineOf(s.start()) == d.lineOf(s.end())) query_ = d.text(s.start(), s.end() - s.start());
    }
    preedit_.clear();
    runSearch();
}

void App::closeFind() {
    findOpen_ = false;
    focus_ = Focus::Editor;
    preedit_.clear();
    hits_.clear();
    view_->setHighlights({});
    needFrame_ = true;
}

ec::SearchQuery App::searchQuery() const {
    ec::SearchQuery q;
    q.pattern = query_;
    q.caseSensitive = caseSensitive_;
    q.regex = regex_;
    q.wholeWord = wholeWord_;
    return q;
}

void App::runSearch() {
    findError_.clear();
    hits_.clear();
    current_ = -1;
    if (!query_.empty()) {
        const ec::SearchQuery q = searchQuery();
        try {
            hits_ = view_->editor().findAll(q);
        } catch (const std::regex_error& e) {
            findError_ = std::string(tr("正規表現の誤り: ", "regex error: ")) + e.what();
        }
        // current = first hit at or after the caret
        const size_t from = view_->editor().primary().start();
        for (size_t i = 0; i < hits_.size(); ++i)
            if (hits_[i].start >= from) {
                current_ = (int)i;
                break;
            }
        if (current_ < 0 && !hits_.empty()) current_ = 0;
    }
    view_->setHighlights(hits_);
    needFrame_ = true;
}

void App::stepSearch(bool back) {
    if (hits_.empty()) return;
    // from the current selection, so that editing in between is respected
    auto& ed = view_->editor();
    const size_t from = back ? ed.primary().start() : ed.primary().end();
    int idx = -1;
    if (back) {
        for (int i = (int)hits_.size() - 1; i >= 0; --i)
            if (hits_[(size_t)i].end <= from) { idx = i; break; }
        if (idx < 0) idx = (int)hits_.size() - 1;
    } else {
        for (size_t i = 0; i < hits_.size(); ++i)
            if (hits_[i].start >= from) { idx = (int)i; break; }
        if (idx < 0) idx = 0;
    }
    current_ = idx;
    ed.setSelection(hits_[(size_t)idx].start, hits_[(size_t)idx].end);
    needFrame_ = true;
}

void App::replaceOne() {
    auto& ed = view_->editor();
    const auto sel = ed.primary().range();
    const bool onHit = std::any_of(hits_.begin(), hits_.end(), [&](const ec::Range& r) { return r.start == sel.start && r.end == sel.end; });
    if (!onHit) {
        stepSearch(false);
        return;
    }
    std::string repl = replacement_;
    if (regex_) {
        // expand $1 etc. against this match, in its context (lookahead, \b, ^ and $ see the text around it)
        try {
            repl = ed.expandReplacement(searchQuery(), ec::Range{sel.start, sel.end}, replacement_);
        } catch (const std::regex_error&) {
        }
    }
    ed.replaceRange(sel, repl);
    stepSearch(false);
}

void App::replaceAll() {
    if (query_.empty()) return;
    const ec::SearchQuery q = searchQuery();
    try {
        const size_t n = view_->editor().replaceAll(q, replacement_);
        setStatus(lang_ == "en" ? std::to_string(n) + " replaced" : std::to_string(n) + " 件置換しました");
    } catch (const std::regex_error& e) {
        findError_ = std::string(tr("正規表現の誤り: ", "regex error: ")) + e.what();
    }
    runSearch();
}

// ---- UI protocol ------------------------------------------------------------------

json App::uiState() const {
    const auto& ed = view_->editor();
    size_t selected = 0;
    for (const auto& s : ed.selections()) selected += s.end() - s.start();
    const char* nl = ed.document().newlineStyle() == ec::NewlineStyle::CRLF ? "CRLF"
                     : ed.document().newlineStyle() == ec::NewlineStyle::CR ? "CR" : "LF";
    json find = {
        {"open", findOpen_},
        {"replace", showReplace_},
        {"query", query_},
        {"replacement", replacement_},
        {"preedit", preedit_},
        {"field", focus_ == Focus::FindReplace ? "replace" : focus_ == Focus::FindQuery ? "query" : ""},
        {"count", hits_.size()},
        {"current", current_},
        {"caseSensitive", caseSensitive_},
        {"regex", regex_},
        {"wholeWord", wholeWord_},
        {"error", findError_},
    };
    return json{
        {"width", winW_},
        {"height", winH_},
        {"top", kTopBar},
        {"bottom", kBottomBar},
        {"title", path_.empty() ? std::string() : fileName(path_)},   // empty: the UI shows "untitled" in its language
        {"lang", lang_},
        {"modified", ed.isModified()},
        {"canUndo", ed.canUndo()},
        {"canRedo", ed.canRedo()},
        {"line", view_->caretLine() + 1},
        {"column", view_->caretColumn() + 1},
        {"carets", ed.selections().size()},
        {"selected", selected},
        {"newline", nl},
        {"encoding", typeset::text::encodingName(encoding_)},
        {"status", status_},
        {"find", find},
        {"editorWidth", editorWidth()},
        {"mode", mode_->id()},
        {"modeLabel", mode_->label()},
        {"codeLanguage", view_->language()},
        {"codeLanguageLabel", findCodeLanguage(view_->language()) ? findCodeLanguage(view_->language())->label : ""},
        {"langChoice", langChoice_},
        {"langAuto", [&] {
            const std::string k = codeLanguageFor(path_);
            return findCodeLanguage(k) ? std::string(findCodeLanguage(k)->label) : std::string();
        }()},
        {"langPickerOpen", langPickerOpen_},
        {"encPickerOpen", encPickerOpen_},
        {"encodingKey", encodingKey(encoding_)},
        {"canReopen", !path_.empty()},
        {"languages", [] {
            json a = json::array();
            for (const auto& l : codeLanguages()) a.push_back({{"key", l.key}, {"label", l.label}});
            return a;
        }()},
        {"hasPreview", mode_->hasPreview()},
        {"preview", previewOpen_},
        {"pdfOpen", pdfOpen_},
        {"helpOpen", helpOpen_},
        {"pdfFit", pageView_->fitWhole() ? "page" : "width"},
        {"pageMarkdown", mode_->wholeDocumentPreview()},
        {"pageCount", (int)pageView_->pageCount()},
        {"vertical", preview_->vertical()},
        {"canVertical", !mode_->wholeDocumentPreview()},
        {"wrap", view_->wrap()},
        {"settingsOpen", settingsOpen_},
        {"settingsTab", settingsTab_},
        {"settings", settings_.toJson()},
        {"settingsPath", settingsPath_},
        {"version", KAKUPAD_VERSION},
        {"dpiLocked", opt_.dpiScaleGiven || opt_.forceScale > 0},
    };
}

// ---- settings ---------------------------------------------------------------------

void App::applySettings() {
    const std::string lang = settings_.resolvedLanguage();
    if (lang != lang_) status_.clear();   // the last message is in the old language
    lang_ = lang;
    if (codeMode_) updateCodeLanguage();
    if (helpOpen_) openHelp(true);   // the manual in the new language
    if (win_) updateTitle();
    EditorView::Options eo;
    eo.fontSize = settings_.editorFontSize;
    eo.lineHeight = settings_.editorLineHeight;
    eo.tabWidth = settings_.tabWidth;
    eo.insertSpaces = settings_.insertSpaces;
    eo.autoIndent = settings_.autoIndent;
    eo.coalesceTyping = settings_.coalesceTyping;
    eo.lineNumbers = settings_.lineNumbers;
    eo.highlightLine = settings_.highlightLine;
    eo.wheelLines = settings_.wheelLines;
    view_->setOptions(eo);
    if (mode_ && wrapChoice_ < 0) view_->setWrap(mode_ == proseMode_.get() ? settings_.wrapProse : settings_.wrapCode);
    preview_->setOptions(settings_.previewFontSize, settings_.autoEnglish ? "en" : "", settings_.verticalQuotes,
                         settings_.tcyDigits, settings_.uprightCapitals);
    preview_->setVertical(settings_.previewVertical);
    mdPreview_->setFontSize(settings_.previewFontSize);
    PageSetup ps;
    ps.paper = settings_.pagePaper;
    ps.vertical = settings_.pageVertical;
    ps.fontSize = settings_.pageFontSize;
    ps.marginMm = settings_.pageMargin;
    ps.columns = settings_.pageColumns;
    ps.header = settings_.pageHeader;
    ps.folio = settings_.pageFolio;
    pageView_->setSetup(ps);
    ects::PreviewSettings po;
    po.latinLanguage = settings_.autoEnglish ? "en" : "";
    po.verticalQuotes = settings_.verticalQuotes;
    po.tcyDigits = settings_.tcyDigits;
    po.uprightCapitals = settings_.uprightCapitals;
    pageView_->setProseOptions(po);
    if (!opt_.dpiScaleGiven && opt_.dpiScale != settings_.dpiScale) {
        opt_.dpiScale = settings_.dpiScale;
        if (ren_) layout();
    }
    forceSync_ = true;
    needFrame_ = true;
}

void App::changeSetting(const std::string& key, const json& value) {
    Settings& s = settings_;
    auto step = [&](float& v, float d) { if (value.is_number()) v += value.get<float>() * d; };
    auto stepInt = [&](int& v) { if (value.is_number()) v += value.get<int>(); };
    auto flip = [&](bool& v) { v = value.is_boolean() ? value.get<bool>() : !v; };
    if (key == "editorFontSize") step(s.editorFontSize, 1.0f);
    else if (key == "editorLineHeight") step(s.editorLineHeight, 0.1f);
    else if (key == "tabWidth") stepInt(s.tabWidth);
    else if (key == "wheelLines") stepInt(s.wheelLines);
    else if (key == "insertSpaces") flip(s.insertSpaces);
    else if (key == "autoIndent") flip(s.autoIndent);
    else if (key == "coalesceTyping") flip(s.coalesceTyping);
    else if (key == "lineNumbers") flip(s.lineNumbers);
    else if (key == "highlightLine") flip(s.highlightLine);
    else if (key == "codeColors") flip(s.codeColors);
    else if (key == "wrapCode" || key == "wrapProse") {
        flip(key == "wrapCode" ? s.wrapCode : s.wrapProse);
        wrapChoice_ = -1;   // the new default replaces this session's Alt+Z choice
    }
    else if (key == "previewFontSize") step(s.previewFontSize, 1.0f);
    else if (key == "previewVertical") flip(s.previewVertical);
    else if (key == "autoEnglish") flip(s.autoEnglish);
    else if (key == "verticalQuotes") flip(s.verticalQuotes);
    else if (key == "tcyDigits") stepInt(s.tcyDigits);
    else if (key == "uprightCapitals") stepInt(s.uprightCapitals);
    else if (key == "dpiScale") flip(s.dpiScale);
    else if (key == "pagePaper") { if (value.is_string()) s.pagePaper = value.get<std::string>(); }
    else if (key == "pageVertical") flip(s.pageVertical);
    else if (key == "pageFontSize") step(s.pageFontSize, 0.5f);
    else if (key == "pageMargin") {   // 0 (auto) <-> 5..40
        int dir = value.is_number() ? (value.get<double>() < 0 ? -1 : 1) : 1;
        s.pageMargin = s.pageMargin == 0 ? (dir > 0 ? 5 : 0) : (s.pageMargin == 5 && dir < 0 ? 0 : s.pageMargin + dir);
    }
    else if (key == "pageColumns") stepInt(s.pageColumns);
    else if (key == "pageHeader") flip(s.pageHeader);
    else if (key == "pageFolio") flip(s.pageFolio);
    else if (key == "uiLanguage") { if (value.is_string()) s.uiLanguage = value.get<std::string>(); }
    else if (key == "reset") {
        s = defaults_;
        wrapChoice_ = -1;
    }
    else return;
    s.normalize();
    applySettings();
    if (!s.save(settingsPath_, defaults_)) setStatus(tr("設定を書き込めません: ", "cannot write settings: ") + settingsPath_);
}

SDL_FRect App::helpRect() const {
    const float w = std::min((float)winW_, 920.0f);   // a readable measure, centred
    return SDL_FRect{std::floor(((float)winW_ - w) / 2), kTopBar, w, (float)winH_ - kTopBar - kBottomBar};
}

void App::openHelp(bool open) {
    if (open) {
        if (settingsOpen_) openSettings(false);
        if (pdfOpen_) openPdf(false);
        langPickerOpen_ = false;
        encPickerOpen_ = false;
        focus_ = Focus::Editor;
        preedit_.clear();
        // the manual in the UI language; read again when that changes
        const std::string lang = lang_ == "ja" ? "ja" : "en";
        if (lang != helpLang_) {
            const std::string path = dataDir() + "/manual." + lang + ".md";
            std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
            std::ostringstream ss;
            ss << in.rdbuf();
            helpEditor_->setText(in ? ss.str() : std::string("# Help\n\nmissing: ") + path + "\n");
            helpView_->setBaseDir(dataDir());
            helpView_->reset();
            helpLang_ = lang;
        }
        helpView_->setRect(helpRect(), density_);
    }
    helpOpen_ = open;
    helpView_->setActive(open);
    needFrame_ = true;
}

void App::openSettings(bool open) {
    settingsOpen_ = open;
    if (open) {
        focus_ = Focus::Editor;
        preedit_.clear();
    }
    needFrame_ = true;
}

void App::handleCommand(const json& cmd) {
    const std::string type = cmd.value("type", "");
    auto& ed = view_->editor();
    if (type == "open") openDialog();
    else if (type == "save") { if (path_.empty()) saveDialog(); else saveFile(path_); }
    else if (type == "saveAs") saveDialog();
    else if (type == "help") openHelp(cmd.value("open", !helpOpen_));
    else if (type == "pdf") openPdf(cmd.value("open", !pdfOpen_));
    else if (type == "langPicker") {
        langPickerOpen_ = cmd.value("open", !langPickerOpen_);
        if (langPickerOpen_) encPickerOpen_ = false;
        needFrame_ = true;
    }
    else if (type == "language") chooseLanguage(cmd.value("value", std::string("auto")));
    else if (type == "encPicker") {
        encPickerOpen_ = cmd.value("open", !encPickerOpen_);
        if (encPickerOpen_) langPickerOpen_ = false;
        needFrame_ = true;
    }
    else if (type == "reopenEncoding") reopenInEncoding(cmd.value("value", std::string("auto")));
    else if (type == "saveEncoding") saveInEncoding(cmd.value("value", std::string("utf-8")));
    else if (type == "pdfSave") pdfDialog();
    else if (type == "pdfFit") {
        pageView_->setFitWhole(cmd.value("fit", std::string("page")) == "page");
        needFrame_ = true;
    }
    else if (type == "undo") ed.undo();
    else if (type == "redo") ed.redo();
    else if (type == "find") {
        if (cmd.value("open", true)) openFind(cmd.value("replace", false));
        else closeFind();
    } else if (type == "findField") {
        focus_ = cmd.value("field", "query") == "replace" ? Focus::FindReplace : Focus::FindQuery;
        preedit_.clear();
    } else if (type == "findStep") stepSearch(cmd.value("back", false));
    else if (type == "findOption") {
        const std::string key = cmd.value("key", "");
        if (key == "case") caseSensitive_ = !caseSensitive_;
        else if (key == "regex") regex_ = !regex_;
        else if (key == "word") wholeWord_ = !wholeWord_;
        else if (key == "replace") showReplace_ = !showReplace_;
        runSearch();
    } else if (type == "replaceOne") replaceOne();
    else if (type == "replaceAll") replaceAll();
    else if (type == "focusEditor") focus_ = Focus::Editor;
    else if (type == "preview") setPreview(!previewOpen_);
    else if (type == "wrap") { wrapChoice_ = view_->wrap() ? 0 : 1; view_->setWrap(wrapChoice_ == 1); }
    else if (type == "vertical") changeSetting("previewVertical", json());
    else if (type == "settings") openSettings(cmd.value("open", !settingsOpen_));
    else if (type == "settingsTab") {
        const std::string tab = cmd.value("tab", "");
        if (tab == "editor" || tab == "viewer" || tab == "system") settingsTab_ = tab;
    }
    else if (type == "setting") changeSetting(cmd.value("key", ""), cmd.contains("value") ? cmd["value"] : json());
    else if (type == "mode")   // code -> prose -> Markdown -> code
        setMode(mode_ == codeMode_.get() ? proseMode_.get() : mode_ == proseMode_.get() ? markdownMode_.get() : codeMode_.get());
    needFrame_ = true;
}

// ---- events -----------------------------------------------------------------------

void App::handleKey(const SDL_KeyboardEvent& k) {
    const bool ctrl = (k.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
    const bool shift = (k.mod & SDL_KMOD_SHIFT) != 0;
    if (k.key == SDLK_F1) {   // F1: help
        openHelp(!helpOpen_);
        return;
    }
    if (ctrl && k.key == SDLK_COMMA) {   // Ctrl+,: settings
        if (helpOpen_) openHelp(false);
        openSettings(!settingsOpen_);
        return;
    }
    if (settingsOpen_) {   // the settings box is modal: Esc closes it, the rest is ignored
        if (k.key == SDLK_ESCAPE) openSettings(false);
        return;
    }
    if (helpOpen_) {   // the help screen: Esc closes, the page keys scroll
        if (k.key == SDLK_ESCAPE) openHelp(false);
        else if (k.key == SDLK_PAGEDOWN || k.key == SDLK_PAGEUP) helpView_->onWheel(0.0f, k.key == SDLK_PAGEDOWN ? -8.0f : 8.0f);
        else if (k.key == SDLK_DOWN || k.key == SDLK_UP) helpView_->onWheel(0.0f, k.key == SDLK_DOWN ? -1.0f : 1.0f);
        else if (k.key == SDLK_HOME) helpView_->followLine(0);
        needFrame_ = true;
        return;
    }
    if (langPickerOpen_ || encPickerOpen_) {   // the language and encoding lists too
        if (k.key == SDLK_ESCAPE) {
            langPickerOpen_ = false;
            encPickerOpen_ = false;
            needFrame_ = true;
        }
        return;
    }
    if (pdfOpen_) {   // so is the PDF screen
        if (k.key == SDLK_ESCAPE) openPdf(false);
        else if (k.key == SDLK_PAGEDOWN || k.key == SDLK_PAGEUP) pageView_->onWheel(0.0f, k.key == SDLK_PAGEDOWN ? -8.0f : 8.0f);
        return;
    }
    // global shortcuts
    if (ctrl) {
        switch (k.key) {
            case SDLK_O: openDialog(); return;
            case SDLK_S: shift || path_.empty() ? saveDialog() : (void)saveFile(path_); return;
            case SDLK_F: openFind(false); return;
            case SDLK_H: openFind(true); return;
            case SDLK_Q: if (confirmDiscard()) running_ = false; return;
            case SDLK_V:
                if (shift) {   // Ctrl+Shift+V: preview
                    setPreview(!previewOpen_);
                    return;
                }
                break;
            default: break;
        }
    }
    if (k.key == SDLK_Z && (k.mod & SDL_KMOD_ALT)) {   // Alt+Z: wrap
        handleCommand(nlohmann::json{{"type", "wrap"}});
        return;
    }
    if (k.key == SDLK_F3) {
        if (!findOpen_) openFind(false);
        stepSearch(shift);
        return;
    }
    if (focus_ != Focus::Editor) {
        if (!preedit_.empty()) return;   // the IME owns the keys while composing
        std::string& f = field();
        switch (k.key) {
            case SDLK_ESCAPE: closeFind(); return;
            case SDLK_RETURN:
            case SDLK_KP_ENTER:
                if (focus_ == Focus::FindReplace) ctrl ? replaceAll() : replaceOne();
                else stepSearch(shift);
                return;
            case SDLK_TAB:
                focus_ = (focus_ == Focus::FindQuery && showReplace_) ? Focus::FindReplace : Focus::FindQuery;
                needFrame_ = true;
                return;
            case SDLK_BACKSPACE:
                popCodePoint(f);
                if (focus_ == Focus::FindQuery) runSearch();
                needFrame_ = true;
                return;
            case SDLK_DOWN: focus_ = Focus::Editor; needFrame_ = true; return;
            default: break;
        }
        if (ctrl && k.key == SDLK_V) {
            if (char* t = SDL_GetClipboardText()) {
                std::string s = t;
                SDL_free(t);
                s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return c == '\r' || c == '\n'; }), s.end());
                f += s;
                if (focus_ == Focus::FindQuery) runSearch();
            }
        }
        needFrame_ = true;
        return;
    }
    if (k.key == SDLK_ESCAPE && findOpen_ && view_->editor().selections().size() == 1 && view_->editor().primary().empty()) {
        closeFind();
        return;
    }
    view_->onKey(k);
}

void App::handleEvent(const SDL_Event& raw) {
    SDL_Event ev = raw;
    toLogical(ev);   // the app works in logical pt
    const SDL_Event& e = ev;
    if (e.type == g_fileEvent) {
        auto* path = static_cast<std::string*>(e.user.data1);
        if (e.user.code == 1) {
            // edits made while the dialog was open were not covered by the question asked before it
            const bool editedSince = view_->editor().document().version() != openConfirmedVersion_;
            if (!editedSince || confirmDiscard()) openFile(*path);
        }
        else if (e.user.code == 3) exportPdf(*path);
        else saveFile(*path);
        delete path;
        return;
    }
    switch (e.type) {
        case SDL_EVENT_QUIT:
            if (confirmDiscard()) running_ = false;
            break;
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: layout(); break;
        case SDL_EVENT_WINDOW_EXPOSED: needFrame_ = true; break;
        case SDL_EVENT_DROP_FILE:
            if (e.drop.data && confirmDiscard()) openFile(e.drop.data);
            break;
        case SDL_EVENT_TEXT_INPUT:
            if (settingsOpen_ || pdfOpen_ || langPickerOpen_ || encPickerOpen_ || helpOpen_) break;
            if (focus_ == Focus::Editor) view_->onTextInput(e.text.text);
            else {
                preedit_.clear();
                field() += e.text.text;
                if (focus_ == Focus::FindQuery) runSearch();
            }
            break;
        case SDL_EVENT_TEXT_EDITING:
            if (settingsOpen_ || pdfOpen_ || langPickerOpen_ || helpOpen_) break;
            if (focus_ == Focus::Editor) view_->onTextEditing(e.edit.text, e.edit.start, e.edit.length);
            else preedit_ = e.edit.text ? e.edit.text : "";
            break;
        case SDL_EVENT_KEY_DOWN: handleKey(e.key); break;
        case SDL_EVENT_MOUSE_MOTION:
            mouseX_ = e.motion.x;
            mouseY_ = e.motion.y;
            if (editorPress_) view_->onMouseMove(e.motion.x, e.motion.y);
            if (previewPress_ && !previewDragging_ && std::hypot(e.motion.x - pressX_, e.motion.y - pressY_) >= 4.0f)
                previewDragging_ = true;
            if (previewPress_ && previewDragging_) dragPreview(e.motion.x, e.motion.y);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            mouseX_ = e.button.x;
            mouseY_ = e.button.y;
            if (e.button.button != SDL_BUTTON_LEFT) break;
            if (inEditor(e.button.x, e.button.y)) {
                focus_ = Focus::Editor;
                preedit_.clear();
                editorPress_ = true;
                view_->onMouseDown(e.button.x, e.button.y, e.button.clicks, SDL_GetModState());
            } else if (inPreview(e.button.x, e.button.y)) {
                focus_ = Focus::Editor;
                preedit_.clear();
                previewPress_ = true;
                previewDragging_ = false;
                pressX_ = e.button.x;
                pressY_ = e.button.y;
                auto& ed = view_->editor();
                if (SDL_GetModState() & SDL_KMOD_SHIFT) {   // shift: extend the current selection
                    previewAnchor_ = ed.primary().anchor;
                    previewDragging_ = true;
                    dragPreview(e.button.x, e.button.y);
                } else if (auto off = pane().hit(e.button.x, e.button.y)) {
                    previewAnchor_ = *off;
                    ed.setCursor(*off);
                    previewDriven_ = true;
                } else {
                    previewAnchor_ = ed.primary().head;
                }
            } else {
                uiPress_ = true;
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (e.button.button != SDL_BUTTON_LEFT) break;
            if (editorPress_) view_->onMouseUp();
            editorPress_ = false;
            previewPress_ = false;
            uiPress_ = false;
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            if (inEditor(e.wheel.mouse_x, e.wheel.mouse_y)) {
                const bool shift = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
                view_->onWheel(shift ? -e.wheel.y : e.wheel.x, shift ? 0.0f : e.wheel.y);
            } else if (inPreview(e.wheel.mouse_x, e.wheel.mouse_y)) {
                pane().onWheel(e.wheel.x, e.wheel.y);
            } else if (helpOpen_) {
                helpView_->onWheel(e.wheel.x, e.wheel.y);
            } else if (pdfOpen_ && pageView_->contains(e.wheel.mouse_x, e.wheel.mouse_y)) {
                pageView_->onWheel(e.wheel.x, e.wheel.y);
            } else {
                ui_->addScroll(-e.wheel.x * 40.0f, -e.wheel.y * 40.0f);
            }
            break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE: mouseX_ = mouseY_ = -1; break;
        default: break;
    }
    needFrame_ = true;
    lastActivity_ = SDL_GetTicks();
}

void App::frame() {
    if (ui_->setState(uiState())) needFrame_ = true;
    // the UI sees the pointer only outside the text area (or while a UI press is held)
    const bool editorPointer = editorPress_ || previewPress_ || (!uiPress_ && inDocument(mouseX_, mouseY_));
    ui_->setPointer(editorPointer ? -1.0f : mouseX_, editorPointer ? -1.0f : mouseY_, uiPress_);
    if (ui_->tick()) needFrame_ = true;
    json cmd;
    while (ui_->receive(cmd)) handleCommand(cmd);
    if (previewOpen_ && pane().tick()) needFrame_ = true;   // the Markdown preview rebuilds once the text settles
    if (pdfOpen_ && pageView_->tick()) needFrame_ = true;
    if (helpOpen_ && helpView_->tick()) needFrame_ = true;
    // a drag held past the preview's edge scrolls it, faster the further out
    if (previewOpen_ && previewPress_ && previewDragging_ && mouseX_ >= 0) {
        const float over = pane().overshoot(mouseX_, mouseY_);
        if (over != 0.0f) {
            const float speed = std::min(1.0f, std::fabs(over) / 60.0f) * 0.25f;   // wheel notches per frame
            pane().onWheel(0.0f, over < 0 ? speed : -speed);
            dragPreview(mouseX_, mouseY_);
            needFrame_ = true;
        }
    }
    if (!needFrame_ && !view_->dirty() && !(previewOpen_ && pane().dirty()) && !(pdfOpen_ && pageView_->dirty()) &&
        !(helpOpen_ && helpView_->dirty())) return;
    ui_->setState(uiState());

    SDL_SetRenderDrawColor(ren_, 0xE2, 0xE8, 0xF0, 0xFF);
    SDL_RenderClear(ren_);
    if (helpOpen_) {
        helpView_->draw();   // the help screen takes the text area
    } else if (pdfOpen_) {
        pageView_->draw();   // the PDF screen takes the text area; the settings column is the UI's
    } else {
        lastRaster_ += view_->draw();   // accumulated; the self test reads and resets it
        syncPreview();
        if (previewOpen_) pane().draw();
    }
    ui_->draw(density_);
    SDL_RenderPresent(ren_);
    // candidate window placement: the editor caret, or the find field
    SDL_Rect area = view_->imeArea();
    if (focus_ != Focus::Editor) {
        const SDL_FRect f = findRect();
        area = SDL_Rect{(int)f.x + 8, (int)(f.y + (focus_ == Focus::FindReplace ? kFindRowH : 0.0f) + 6), 200, (int)kFindRowH - 12};
    }
    area = SDL_Rect{(int)(area.x * winPerPt_), (int)(area.y * winPerPt_), std::max(1, (int)(area.w * winPerPt_)), (int)(area.h * winPerPt_)};
    SDL_SetTextInputArea(win_, &area, 0);
    needFrame_ = false;
}

bool App::screenshot(const std::string& path) {
    SDL_Surface* s = SDL_RenderReadPixels(ren_, nullptr);
    if (!s) return false;
    SDL_Surface* c = SDL_ConvertSurface(s, SDL_PIXELFORMAT_ARGB8888);
    SDL_DestroySurface(s);
    if (!c) return false;
    typeset::backend::Bitmap bmp;
    bmp.width = c->w;
    bmp.height = c->h;
    bmp.argb.resize((size_t)c->w * (size_t)c->h);
    for (int y = 0; y < c->h; ++y)
        std::memcpy(bmp.row(y), (const uint8_t*)c->pixels + (size_t)y * (size_t)c->pitch, (size_t)c->w * 4);
    SDL_DestroySurface(c);
    return typeset::backend::savePng(bmp, path);
}

int App::run() {
    init();
    if (!opt_.file.empty()) openFile(opt_.file);
    updateTitle();
    if (!opt_.snapshot.empty()) {
        if (opt_.snapshotPreview) setPreview(true);
        // let the UI take the state and the previews build (they rebuild once the text has settled)
        for (int i = 0; i < 600; ++i) {
            frame();
            const bool busy = needFrame_ || view_->dirty() || (previewOpen_ && pane().pending()) ||
                              (pdfOpen_ && pageView_->pending()) || (helpOpen_ && helpView_->pending());
            if (i >= 10 && !busy) break;
            SDL_Delay(10);
        }
        if (!screenshot(opt_.snapshot)) throw std::runtime_error("cannot write " + opt_.snapshot);
        std::printf("%s\n", opt_.snapshot.c_str());
        return 0;
    }
    int step = 0;
    while (running_) {
        SDL_Event e;
        // wake at 60 Hz while something is moving, otherwise sleep until an event
        const bool busy = needFrame_ || view_->dirty() || SDL_GetTicks() - lastActivity_ < 500 || (previewOpen_ && pane().pending()) ||
                          (pdfOpen_ && pageView_->pending()) || (helpOpen_ && helpView_->pending());
        if (opt_.selftestDir.empty() ? SDL_WaitEventTimeout(&e, busy ? 16 : 250) : SDL_PollEvent(&e)) {
            do handleEvent(e);
            while (SDL_PollEvent(&e));
        }
        frame();
        if (!opt_.selftestDir.empty()) {
            // render the current state, then run the next scripted step
            needFrame_ = true;
            frame();
            if (!selftestStep(step)) running_ = false;
            if (!repeatStep_) ++step;
            repeatStep_ = false;
        }
    }
    return 0;
}

}  // namespace kakupad
