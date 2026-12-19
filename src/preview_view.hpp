// PreviewView: the read-only preview of a mode (ects::Mode::build), set with the
// full composition the edit view leaves out — for prose, JLReq punctuation
// squeezing, kinsoku, justification, ruby and emphasis dots — horizontally or
// vertically (right to left).
//
// Blocks (paragraphs) are built and laid out lazily: only the blocks that are
// on screen, or that scrolling / following has to measure, are ever laid out;
// the rest use an estimated extent. An edit re-splits only the blocks whose
// lines it touched (TextChange line mapping), so typing re-lays out one block.
// Each block is rasterised into its own texture; scrolling moves textures.
//
// Scroll position is an anchor (block, offset into it) rather than a pixel
// position, so estimates being replaced by real extents never move what is on
// screen. Positions run along the "block axis": down for horizontal writing,
// right-to-left for vertical writing.
#pragma once

#include <SDL3/SDL.h>

#include <memory>
#include <optional>
#include <vector>

#include "ec/editor.h"
#include "ec_mode.h"
#include "preview_pane.hpp"
#include "typeset/backend/raster.hpp"
#include "typeset/font/font_set.hpp"
#include "typeset/inl/paragraph.hpp"

namespace kakupad {

class PreviewView final : public PreviewPane {
public:
    PreviewView(SDL_Renderer* renderer, typeset::font::FontSet& fonts, ec::Editor& editor);
    ~PreviewView();
    PreviewView(const PreviewView&) = delete;
    PreviewView& operator=(const PreviewView&) = delete;

    /// Mode providing the blocks (nullptr or a mode without preview: nothing to show).
    void setMode(const ects::Mode* mode);
    /// Rebuild every block from the document (after Editor::setText).
    void reset();

    void setRect(const SDL_FRect& rect, float density) override;
    bool contains(float x, float y) const override;
    void setVertical(bool v);
    /// Font size (pt) and the prose options; re-lays out when anything changed. Family and direction are kept.
    void setOptions(float size, const std::string& latinLanguage, bool verticalQuotes, int tcyDigits, int uprightCapitals);
    const ects::PreviewSettings& settings() const { return settings_; }
    bool vertical() const { return typeset::isVertical(settings_.wm); }

    /// Scroll so that the preview line holding document offset `offset` sits at
    /// `fraction` (0..1) of the pane along the block axis.
    void followOffset(size_t offset, float fraction) override;
    /// Scroll so that the block holding document line `line` starts the pane.
    void followLine(size_t line) override;
    void onWheel(float dx, float dy) override;
    /// Document offset under a window point (nullopt outside the text).
    std::optional<size_t> hit(float x, float y) override;
    float overshoot(float x, float y) const override;
    SDL_FRect rect() const override { return rect_; }
    /// Caret rectangle of a document offset as last drawn (window points), for tests.
    std::optional<SDL_FRect> caretBox(size_t offset);

    /// Draw into the current render target.
    void draw() override;
    bool dirty() const override { return dirty_; }

    struct Stats {
        size_t blocks = 0;      // current block count
        size_t laidOut = 0;     // paragraphs laid out (cumulative)
        size_t rasterised = 0;  // block textures rasterised (cumulative)
    };
    const Stats& stats() const { return stats_; }

private:
    struct Block {
        ects::BlockSpan span;
        std::optional<ects::PreviewBlock> src;
        uint64_t ctx = 0;              // the mode's contextKey when src was built
        std::optional<typeset::inl::ParagraphFragment> frag;
        float extent = 0.0f;           // along the block axis (pt), valid when frag is set
        SDL_Texture* tex = nullptr;
        float texA = 0.0f, texB = 0.0f;   // block-axis range the texture covers (block coordinates)
        bool texDirty = true;
    };
    struct Placement {
        size_t index;
        float pos;   // block start along the axis, from the pane start (pt)
    };

    void onChanges(const std::vector<ec::TextChange>& chs);
    size_t blockOfLine(size_t line) const;
    void ensureLaid(size_t i);
    float extentOf(size_t i);          // real extent if laid out, otherwise an estimate
    float estimate(size_t i) const;
    void normalizeAnchor();
    void invalidateLayout();
    void release(Block& b);
    float pitch() const { return settings_.size * 1.8f; }
    float paneLen() const;
    float lineLen() const;
    typeset::Point originAt(float pos) const;   // first line origin of a block starting at pos
    void rasterise(Block& b, float a, float bEnd);
    void drawOverlay(const Placement& pl);

    SDL_Renderer* ren_;
    ec::Editor& ed_;
    typeset::inl::ParagraphLayouter layouter_;
    typeset::backend::RasterRenderer raster_;
    const ects::Mode* mode_ = nullptr;
    ects::PreviewSettings settings_;
    std::vector<Block> blocks_;
    std::vector<Placement> placed_;
    size_t anchor_ = 0;
    float anchorOff_ = 0.0f;
    SDL_FRect rect_{0, 0, 0, 0};
    float density_ = 1.0f;
    bool dirty_ = true;
    Stats stats_;
};

}  // namespace kakupad
