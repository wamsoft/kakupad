// PageView: the preview as pages (the page view), and the PDF that comes from the same pages.
//
// The document is set page by page with jtypeset's FlowLayouter, at the paper size, writing direction,
// margins, columns, running head and page numbers of the settings' ページ tab:
//   prose     every preview block of the mode (one paragraph, or an empty line) becomes one Flow block
//   Markdown  jtypeset's Markdown converter, as in mdyomu; the document's front matter wins over the settings
// The pages are stacked top to bottom in the pane, scaled to its width, and drawn one texture per page.
//
// Like the Markdown preview the whole document is set at once, so an edit is applied once the text has
// been still for a moment (kSettleMs).
//
// Source map: each paragraph on a page records its Flow block (PlacedParagraph::blockIndex).
//   prose     block -> preview block -> document lines; inside the paragraph, character by character
//             (the same mapping as the continuous preview: caret, selection and clicks)
//   Markdown  block -> its input lines (md::SourceRange): the caret follows the block, a click lands on its first line
#pragma once

#include <SDL3/SDL.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ec/editor.h"
#include "ec_mode.h"
#include "md_convert.hpp"
#include "preview_pane.hpp"
#include "typeset/backend/raster.hpp"
#include "typeset/font/font_set.hpp"
#include "typeset/page/flow_layouter.hpp"

namespace kakupad {

/// What the pages look like (from the settings' ページ tab).
struct PageSetup {
    std::string paper = "A5";   // A4 / A5 / B5 / B6 / 文庫 / 新書
    bool vertical = false;
    float fontSize = 10.5f;     // pt
    int marginMm = 0;           // 0 = the paper's default
    int columns = 1;
    bool header = true;         // running head
    bool folio = true;          // page numbers
    bool operator==(const PageSetup& o) const {
        return paper == o.paper && vertical == o.vertical && fontSize == o.fontSize && marginMm == o.marginMm &&
               columns == o.columns && header == o.header && folio == o.folio;
    }
    bool operator!=(const PageSetup& o) const { return !(*this == o); }
};

class PageView final : public PreviewPane {
public:
    /// fonts: the app's font set (prose is set with it); fontDir: the bundled fonts (for the Markdown converter).
    PageView(SDL_Renderer* renderer, ec::Editor& editor, typeset::font::FontSet& fonts, std::string fontDir);
    ~PageView() override;
    PageView(const PageView&) = delete;
    PageView& operator=(const PageView&) = delete;

    /// The mode whose document this is: a prose-like mode (paragraph blocks) or the Markdown mode.
    void setMode(const ects::Mode* mode);
    void setSetup(const PageSetup& setup);
    /// Prose typesetting options shared with the continuous preview (language, vertical quotes, tcy, …).
    void setProseOptions(const ects::PreviewSettings& s);
    /// Running head text when the document has no title of its own (the file name).
    void setTitle(std::string title);
    void setBaseDir(std::string dir);
    /// The text was replaced (a file was opened): rebuild at once, from the top.
    void reset();
    void setActive(bool active);

    /// Fit a whole page into the pane (true) or the page width (false).
    void setFitWhole(bool whole);
    bool fitWhole() const { return fitWhole_; }
    /// Show the page holding document offset at the top (now, or once the pages are set).
    void reveal(size_t offset);
    /// Draw the editor's caret and selection on the pages (off on the PDF screen).
    void setMarks(bool on) { marks_ = on; }

    /// Set the document now if it changed, and write the pages to path. Empty string on success, else the reason.
    std::string exportPdf(const std::string& path);

    void setRect(const SDL_FRect& rect, float density) override;
    SDL_FRect rect() const override { return rect_; }
    bool contains(float x, float y) const override;
    void followOffset(size_t offset, float fraction) override;
    void followLine(size_t line) override;
    void onWheel(float dx, float dy) override;
    std::optional<size_t> hit(float x, float y) override;
    bool lineGranular() const override { return markdown_; }
    void draw() override;
    bool dirty() const override { return dirty_; }
    bool tick() override;
    bool pending() const override;

    struct Stats {
        size_t builds = 0;
        double buildMs = 0.0;     // last conversion + page layout
        size_t rasterised = 0;
    };
    const Stats& stats() const { return stats_; }
    size_t pageCount() const { return pages_.size(); }
    const std::vector<std::string>& warnings() const { return warnings_; }
    /// The page (0-based) shown at pane coordinate y, or -1.
    int pageAt(float y) const;
    /// Screen box of the caret at document offset (prose only; nullopt if not on a page).
    std::optional<SDL_FRect> caretBox(size_t offset) const;

private:
    struct Ref {   // a paragraph on a page
        size_t page;
        const typeset::page::PlacedParagraph* para;
    };
    struct Tex {
        SDL_Texture* tex = nullptr;
        float scale = 0.0f;   // device px per pt it was drawn at
    };

    void build();
    void buildProse(std::vector<typeset::page::Page>& out);
    void buildMarkdown(std::vector<typeset::page::Page>& out);
    void index();
    void dropTextures();
    float scale() const;   // screen pt per page pt
    double pageTop(size_t i) const;
    double docHeight() const;
    void clampScroll();
    /// Screen-document y (pt) of document offset, for following.
    std::optional<double> posOf(size_t offset) const;
    size_t blockOfLine(size_t line) const;   // Flow block holding (or after) a document line

    SDL_Renderer* ren_;
    ec::Editor& ed_;
    typeset::font::FontSet& fonts_;
    std::string fontDir_;
    const ects::Mode* mode_ = nullptr;
    bool markdown_ = false;
    PageSetup setup_;
    ects::PreviewSettings prose_;
    std::string title_;
    std::string baseDir_ = ".";
    bool active_ = false;
    bool fitWhole_ = true;
    bool marks_ = false;
    std::optional<size_t> reveal_;

    std::unique_ptr<typeset::md::Converter> conv_;   // Markdown: kept so fonts are opened once
    bool recreate_ = true;
    std::vector<ects::PreviewBlock> blocks_;         // prose: per Flow block
    std::vector<typeset::md::SourceRange> ranges_;   // Markdown: per Flow block
    std::vector<typeset::page::Page> pages_;
    typeset::Size pageSize_{};
    typeset::WritingMode wm_ = typeset::WritingMode::HorizontalTb;
    std::vector<std::vector<Ref>> byBlock_;          // Flow block -> its paragraphs on the pages, in order
    std::vector<std::string> warnings_;
    std::vector<Tex> tex_;

    uint64_t builtVersion_ = UINT64_MAX;
    uint64_t seenVersion_ = UINT64_MAX;
    Uint64 changedAt_ = 0;
    bool force_ = true;

    SDL_FRect rect_{};
    float density_ = 1.0f;
    double scroll_ = 0.0;
    bool dirty_ = true;
    typeset::backend::RasterRenderer raster_;
    Stats stats_;
};

}  // namespace kakupad
