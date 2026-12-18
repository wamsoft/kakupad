// EditorView: the text area. Owns an ec::Editor, lays out document lines with
// jtypeset (one paragraph per line, through ects::LineView) and draws them with
// an SDL_Renderer.
//
// Drawing is incremental: every document line has its own texture holding only
// its glyphs (transparent background). A texture is re-rasterised only when the
// line's text changes (TextChange line mapping), when the IME preedit is spliced
// into it, or when the horizontal scroll / scale changes. Vertical scrolling just
// moves textures. Selections, carets, search hits and the current-line band are
// plain SDL rectangles under / over the text, so moving the caret never
// re-rasterises anything.
//
// Wrapping: with wrap on, a document line takes as many rows as its layout
// has visual lines. Row counts are known only for lines that were laid out;
// the others use an estimate from their byte length, and the vertical
// position of a line is the prefix sum of the rows above it (recomputed
// lazily from the first changed line). When a line above the viewport turns
// out taller or shorter than estimated, the scroll position is adjusted by the
// difference so that nothing on screen moves.
//
// A caret at a soft line break could be drawn at the end of the upper row or
// the start of the lower one. It is drawn at the start of the lower row unless
// it got there by vertical movement, End, or a click past the end of the upper
// row ("upstream" affinity, remembered per caret offset until the selection
// changes some other way).
#pragma once

#include <SDL3/SDL.h>

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "ec/editor.h"
#include "ec_typeset.h"
#include "typeset/backend/raster.hpp"
#include "typeset/font/font_set.hpp"
#include "typeset/inl/paragraph.hpp"

namespace kakupad {

class EditorView {
public:
    EditorView(SDL_Renderer* renderer, typeset::font::FontSet& fonts);
    ~EditorView();
    EditorView(const EditorView&) = delete;
    EditorView& operator=(const EditorView&) = delete;

    ec::Editor& editor() { return ed_; }
    const ec::Editor& editor() const { return ed_; }

    /// Replace the whole document (scroll to top, clears history).
    void load(std::string text);

    /// Viewport in window points, and the window's pixel density.
    void setRect(const SDL_FRect& rect, float density);
    bool contains(float x, float y) const;

    // ---- input (window points) ---------------------------------------------
    void onTextInput(const char* utf8);
    void onTextEditing(const char* utf8, int start, int length);
    /// Editing / movement keys. Returns false for keys it does not handle.
    bool onKey(const SDL_KeyboardEvent& k);
    void onMouseDown(float x, float y, int clicks, SDL_Keymod mod);
    void onMouseMove(float x, float y);
    void onMouseUp();
    void onWheel(float dx, float dy);

    /// Wrap lines at the width of the text area.
    void setWrap(bool wrap);
    bool wrap() const { return wrap_; }
    /// What the user can set for the edit view (kakupad's settings dialog, Editor tab).
    struct Options {
        float fontSize = 15.0f;      // pt; 8..48
        float lineHeight = 1.5f;     // times the font size; 1.0..3.0
        int tabWidth = 4;            // columns a tab advances, and one indent level (1..16)
        bool insertSpaces = false;   // Tab and indent insert spaces instead of a tab
        bool autoIndent = true;      // a new line copies the previous line's indent (editorcore)
        bool coalesceTyping = true;  // undo takes back a run of typing at once (editorcore)
        bool lineNumbers = true;
        bool highlightLine = true;   // band behind each caret's row
        int wheelLines = 3;          // rows per wheel notch (1..20)
    };
    void setOptions(const Options& o);
    const Options& options() const { return opts_; }
    float fontSize() const { return opts_.fontSize; }

    /// Mode colouring the lines (nullptr: none). Re-lays out every line.
    void setMode(const ects::Mode* mode);
    /// Colour the whole document with jtypeset's Lexilla highlighter for this language (a fence name such as
    /// "cpp"); empty: the mode's line colouring. Lexers keep state across lines (comments, strings), so the
    /// document is lexed as a whole whenever it changes, before any line is laid out.
    void setLanguage(const std::string& lang);
    const std::string& language() const { return lang_; }
    double lastHighlightMs() const { return hlMs_; }
    bool highlightDueForTest() const { return highlightDue(); }
    size_t linesColoured(size_t line) const { return line < hl_.size() ? hl_[line].size() : 0; }
    /// The document colouring of a line (lexing again first if the text changed). For the self test.
    std::vector<ects::ColorSpan> documentColors(size_t line) {
        if (!lang_.empty() && hlVersion_ != ed_.document().version()) rehighlight();
        return line < hl_.size() ? hl_[line] : std::vector<ects::ColorSpan>{};
    }

    // scroll state, for keeping the preview in step
    float scrollY() const { return scrollY_; }
    size_t firstVisibleLine() const;
    /// Where the primary caret sits in the viewport, 0 (top) .. 1 (bottom).
    float caretFraction();

    // for tests: caret box of a document offset, document offset at a point, rows of a line
    std::optional<SDL_FRect> caretBox(size_t offset);
    size_t offsetAt(float x, float y) { return hitOffset(x, y).offset; }
    size_t rowsOf(size_t line) { view(line); return slots_[line].rows; }

    /// Search hits to highlight (sorted, disjoint).
    void setHighlights(std::vector<ec::Range> ranges);
    /// Scroll so that the primary caret is visible.
    void revealCaret();

    /// Draw into the current render target. Returns the number of lines re-rasterised.
    size_t draw();
    /// Something changed since the last draw.
    bool dirty() const { return dirty_ || highlightDue(); }
    void touch() { dirty_ = true; }

    /// Caret rectangle of the primary selection in window points (for SDL_SetTextInputArea).
    SDL_Rect imeArea() const { return imeArea_; }

    // status
    size_t caretLine() const;     // 0-based
    size_t caretColumn() const;   // 0-based, in grapheme clusters
    size_t rasterisedLines() const { return rasterised_; }

private:
    struct Slot {
        std::optional<ects::LineView> view;
        SDL_Texture* tex = nullptr;
        bool texDirty = true;
        uint32_t rows = 1;           // visual rows (estimated until laid out)
        float laidWidth = -1.0f;     // wrap width the view was laid out for
        float texA = 0.0f, texB = 0.0f;   // line-local y range the texture covers
        uint64_t colorHash = 0;      // the document colouring the view was laid out with
    };
    struct Hit {
        size_t offset = 0;
        bool upstream = false;       // at the end of a row that wraps (draw the caret there)
    };

    float pitch() const;
    float textLeft() const;            // x of text start in window points (after gutter, minus scroll)
    float lineTop(size_t line);         // top of a line's first row in window points
    float lineY(size_t line) { return lineTop(line) + pitch() / 2; }   // centre of its first row
    float wrapWidth() const;
    uint32_t estimateRows(size_t line) const;
    size_t rowsBefore(size_t line);
    size_t lineAtRow(double row);
    void setRows(size_t line, uint32_t rows);
    const ects::LineView& view(size_t line);
    std::optional<typeset::Rect> caretRect(size_t offset, bool upstream = false);
    std::optional<typeset::Rect> caretRectFor(const ec::Selection& s);
    Hit hitOffset(float x, float y);
    void moveRowEdge(bool end, bool extend);
    void moveVertical(int lines, bool extend);
    void releaseSlot(Slot& s);
    void rasterLine(size_t line, Slot& s, float a, float b);
    SDL_Texture* numberTexture(size_t number);
    void dropFarTextures(size_t first, size_t last);
    void invalidateAllTextures();

    SDL_Renderer* ren_;
    typeset::inl::ParagraphLayouter layouter_;
    typeset::backend::RasterRenderer raster_;
    ects::LineStyle style_;
    const ects::Mode* mode_ = nullptr;
    std::string lang_;
    std::vector<std::vector<ects::ColorSpan>> hl_;   // per line, from the last whole-document lexing
    uint64_t hlVersion_ = UINT64_MAX;
    double hlMs_ = 0.0;
    uint64_t hlEditTick_ = 0;   // when the text last changed (large documents are lexed once typing pauses)
    bool hlLarge() const;
    bool highlightDue() const;
    void rehighlight();
    static uint64_t hashSpans(const std::vector<ects::ColorSpan>& v);
    typeset::TextStyle numberStyle_;
    ec::Editor ed_;
    std::vector<Slot> slots_;
    std::vector<size_t> prefix_;        // prefix_[i] = rows of lines < i, valid up to prefixValid_
    size_t prefixValid_ = 0;
    std::vector<size_t> upstream_;      // caret offsets drawn at the end of the upper row
    bool wrap_ = false;    std::unordered_map<size_t, SDL_Texture*> numbers_;
    std::vector<ec::Range> highlights_;
    SDL_FRect rect_{0, 0, 0, 0};
    float density_ = 1.0f;
    Options opts_;
    float scrollX_ = 0.0f, scrollY_ = 0.0f;
    float gutter_ = 48.0f;
    bool dirty_ = true;
    bool dragging_ = false;
    bool revealPending_ = false;
    SDL_Rect imeArea_{0, 0, 1, 1};
    size_t rasterised_ = 0;
};

}  // namespace kakupad
