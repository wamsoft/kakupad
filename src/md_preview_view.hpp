// MdPreviewView: the Markdown preview. The whole document is set by jtypeset's
// Markdown converter (typeset_md, the same converter mdyomu reads with) in
// continuous mode at the pane's width: headings, lists, tables, code, maths,
// footnotes, figures and numbering look as they will in mdyomu.
//
// The converter works on the whole document, so an edit is not applied at
// once: the preview is rebuilt when the text has not changed for a moment
// (kSettleMs). A change of width only lays the converted document out again.
// One converter is kept and converts again on each rebuild, so the fonts are opened once; it is made anew
// only when the settings it is built with change (font size, the document's folder).
//
// Source map: the converter gives each top-level block the range of input
// lines it came from (md::SourceRange). Following the caret and clicking in the
// preview go through those ranges, interpolating linearly inside a block — line
// precision, not character precision.
//
// Each block is rasterised into its own texture (a slice of it, for blocks
// taller than a texture may be); scrolling moves textures.
#pragma once

#include <SDL3/SDL.h>

#include <memory>
#include <string>
#include <vector>

#include "ec/editor.h"
#include "md_convert.hpp"
#include "preview_pane.hpp"
#include "typeset/backend/raster.hpp"
#include "typeset/page/flow_layouter.hpp"

namespace kakupad {

namespace md = typeset::md;

class MdPreviewView final : public PreviewPane {
public:
    /// fontDir: the bundled fonts (serif-ja for the body, sans-ja for headings and code).
    MdPreviewView(SDL_Renderer* renderer, ec::Editor& editor, std::string fontDir);
    ~MdPreviewView() override;
    MdPreviewView(const MdPreviewView&) = delete;
    MdPreviewView& operator=(const MdPreviewView&) = delete;

    /// Folder that relative image paths are read from (the document's folder).
    void setBaseDir(std::string dir);
    /// Body text size (pt). Rebuilds when changed.
    void setFontSize(float size);
    /// The text was replaced (a file was opened): rebuild on the next tick without waiting, from the top.
    void reset();
    /// Only an active pane converts (the pane is idle while another mode is shown).
    void setActive(bool active);
    /// The caret marker in the margin (off for the help, which has no caret to show).
    void setShowCaret(bool on) { showCaret_ = on; }

    void setRect(const SDL_FRect& rect, float density) override;
    bool contains(float x, float y) const override;
    void followOffset(size_t offset, float fraction) override;
    void followLine(size_t line) override;
    void onWheel(float dx, float dy) override;
    std::optional<size_t> hit(float x, float y) override;
    bool lineGranular() const override { return true; }
    SDL_FRect rect() const override { return rect_; }
    void draw() override;
    bool dirty() const override { return dirty_; }
    bool tick() override;
    bool pending() const override;

    struct Stats {
        size_t builds = 0;        // conversions (cumulative)
        size_t layouts = 0;       // layouts, with or without conversion (cumulative)
        size_t blocks = 0;        // blocks of the current layout
        double convertMs = 0.0;   // last conversion
        double layoutMs = 0.0;    // last layout
        size_t rasterised = 0;    // block textures rasterised (cumulative)
    };
    const Stats& stats() const { return stats_; }
    /// Converter warnings and errors of the last build.
    const std::vector<std::string>& warnings() const { return warnings_; }
    /// Document line range of the block drawn at pane coordinate y (tests), or {-1, -1}.
    std::pair<int, int> linesAt(float y) const;
    bool built() const { return conv_ != nullptr; }

private:
    struct Tex {
        SDL_Texture* tex = nullptr;
        float a = 0.0f, b = 0.0f;   // block-local range it covers (pt)
    };

    void build();
    void layout();
    void dropTextures();
    double maxScroll() const;
    void clampScroll();
    /// Block index (in doc_.blocks) and position along it (0..1) for document line `line`.
    double posOfLine(size_t line) const;
    md::SourceRange rangeOf(size_t block) const;
    void rasterise(size_t i, float a, float b);

    SDL_Renderer* ren_;
    ec::Editor& ed_;
    std::string fontDir_;
    std::string baseDir_ = ".";
    float fontSize_ = 16.0f;
    bool active_ = false;

    std::unique_ptr<md::Converter> conv_;
    typeset::page::ContinuousDocument doc_;
    std::vector<md::SourceRange> ranges_;   // per Flow block
    std::vector<Tex> tex_;                   // per doc_ block
    std::vector<std::string> warnings_;
    uint64_t builtVersion_ = UINT64_MAX;
    uint64_t seenVersion_ = UINT64_MAX;
    Uint64 changedAt_ = 0;
    bool force_ = true;
    bool recreate_ = true;   // settings the converter is built with changed (font size, document folder)
    bool convOk_ = false;    // the converter holds a whole conversion (a failed one leaves it half done)
    bool layoutDirty_ = false;

    SDL_FRect rect_{};
    float density_ = 1.0f;
    double scroll_ = 0.0;     // document y at the top of the pane
    size_t caretLine_ = 0;
    bool showCaret_ = true;
    bool dirty_ = true;
    typeset::backend::RasterRenderer raster_;
    Stats stats_;
};

}  // namespace kakupad
