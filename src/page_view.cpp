#include "paths.hpp"
#include "page_view.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>

#include "ec/utf8.h"
#include "typeset/backend/pdf_writer.hpp"
#include "typeset/text/utf.hpp"

namespace kakupad {

using namespace typeset;
namespace md = typeset::md;

namespace {

constexpr Uint64 kSettleMs = 300;
constexpr float kGap = 16.0f;    // between pages and around them (screen pt)
constexpr float kSide = 16.0f;

void fill(SDL_Renderer* r, float x, float y, float w, float h, float dn, Uint8 cr, Uint8 cg, Uint8 cb, Uint8 ca) {
    SDL_SetRenderDrawColor(r, cr, cg, cb, ca);
    const SDL_FRect f{x * dn, y * dn, w * dn, h * dn};
    SDL_RenderFillRect(r, &f);
}

Size paperSize(const std::string& name) {
    if (name == "A4") return page::paper::A4;
    if (name == "B5") return page::paper::B5;
    if (name == "B6") return page::paper::B6;
    if (name == "文庫") return page::paper::Bunko;
    if (name == "新書") return page::paper::Shinsho;
    return page::paper::A5;
}

md::Value fontEntry(const std::string& path, const std::string& key, const char* family = nullptr, int weight = 0) {
    md::Value m = md::Value::makeMap();
    m.set("path", md::Value::makeString(path));
    m.set("key", md::Value::makeString(key));
    if (family) {
        md::Value f = md::Value::makeList();
        f.list.push_back(md::Value::makeString(family));
        m.set("family", f);
        m.set("weight", md::Value::makeNumber(weight));
    }
    m.set("lazy", md::Value::makeBool(true));
    return m;
}

page::RunningText runningText(const std::string& text, std::vector<std::string> family, float size, Align align, Pt offset) {
    TextStyle ts;
    ts.font.family = std::move(family);
    ts.size = size;
    ParagraphStyle ps;
    ps.align = align;
    ps.firstLineIndent = 0.0f;
    page::RunningText rt;
    rt.para = inl::Paragraph::plain(text::utf8ToUtf16(text), ts, ps);
    rt.offset = offset;
    return rt;
}

}  // namespace

PageView::PageView(SDL_Renderer* renderer, ec::Editor& editor, font::FontSet& fonts, std::string fontDir)
    : ren_(renderer), ed_(editor), fonts_(fonts), fontDir_(std::move(fontDir)) {
    prose_.family = {"serif-ja", "serif", "emoji", "os-serif-ja", "os-symbol"};
}

PageView::~PageView() { dropTextures(); }

void PageView::setMode(const ects::Mode* mode) {
    if (mode == mode_) return;
    mode_ = mode;
    markdown_ = mode && mode->wholeDocumentPreview();
    force_ = true;
}

void PageView::setSetup(const PageSetup& setup) {
    if (setup == setup_) return;
    setup_ = setup;
    force_ = recreate_ = true;
}

void PageView::setProseOptions(const ects::PreviewSettings& s) {
    const ects::PreviewSettings old = prose_;
    prose_.language = s.language;
    prose_.latinLanguage = s.latinLanguage;
    prose_.verticalQuotes = s.verticalQuotes;
    prose_.tcyDigits = s.tcyDigits;
    prose_.uprightCapitals = s.uprightCapitals;
    if (old.language != prose_.language || old.latinLanguage != prose_.latinLanguage ||
        old.verticalQuotes != prose_.verticalQuotes || old.tcyDigits != prose_.tcyDigits ||
        old.uprightCapitals != prose_.uprightCapitals)
        force_ = true;
}

void PageView::setTitle(std::string title) {
    if (title == title_) return;
    title_ = std::move(title);
    force_ = true;
}

void PageView::setBaseDir(std::string dir) {
    if (dir.empty()) dir = ".";
    if (dir == baseDir_) return;
    baseDir_ = std::move(dir);
    force_ = recreate_ = true;
}

void PageView::reset() {
    force_ = true;
    scroll_ = 0.0;
}

void PageView::setActive(bool active) {
    if (active == active_) return;
    active_ = active;
    if (active) dirty_ = true;
}

bool PageView::pending() const { return active_ && (force_ || ed_.document().version() != builtVersion_); }

bool PageView::tick() {
    if (!active_) return false;
    const uint64_t version = ed_.document().version();
    const Uint64 now = SDL_GetTicks();
    if (version != seenVersion_) {
        seenVersion_ = version;
        changedAt_ = now;
    }
    if (force_ || (version != builtVersion_ && now - changedAt_ >= kSettleMs)) {
        build();
        return true;
    }
    return false;
}

// ---- setting the pages -----------------------------------------------------------------

void PageView::build() {
    builtVersion_ = ed_.document().version();
    force_ = false;
    if (!mode_) return;
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<page::Page> out;
    try {
        warnings_.clear();
        if (markdown_) buildMarkdown(out);
        else buildProse(out);
    } catch (const std::exception& e) {
        warnings_.push_back(std::string("error: ") + e.what());
        return;   // keep the last pages
    }
    pages_ = std::move(out);
    pageSize_ = pages_.empty() ? Size{} : pages_.front().dl.page;
    stats_.buildMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    ++stats_.builds;
    index();
    dropTextures();
    tex_.resize(pages_.size());
    clampScroll();
    dirty_ = true;
    if (reveal_) reveal(*reveal_);
}

void PageView::buildProse(std::vector<page::Page>& out) {
    ects::PreviewSettings s = prose_;
    s.size = setup_.fontSize;
    s.wm = setup_.vertical ? WritingMode::VerticalRl : WritingMode::HorizontalTb;
    wm_ = s.wm;
    const ec::Document& doc = ed_.document();
    blocks_.clear();
    block::Flow flow;
    block::BreakKind pendingBreak = block::BreakKind::Auto;
    for (const ects::BlockSpan& span : mode_->split(doc, 0, doc.lineCount())) {
        ects::PreviewBlock b = mode_->build(doc, span, s);
        // a break note (［＃改ページ］) stands on a line of its own or at the head of the line it breaks before
        if (b.breakBefore != block::BreakKind::Auto && (pendingBreak == block::BreakKind::Auto || b.breakBefore == block::BreakKind::Page))
            pendingBreak = b.breakBefore;
        block::BlockStyle bs;
        if (!b.hidden) {
            bs.breakBefore = pendingBreak;
            pendingBreak = block::BreakKind::Auto;
        }
        if (b.hidden) {   // notes only: no space, but one block per line keeps the flow's blocks in step with blocks_
            flow.add(block::SpacerBlock{0.0f, {}});
        } else if (b.blank) {   // an empty line: one line of space (an ideographic space sets a line of the right pitch)
            TextStyle ts;
            ts.font.family = s.family;
            ts.size = s.size;
            ParagraphStyle ps;
            ps.lineHeight = b.para.style.lineHeight;
            ps.firstLineIndent = 0.0f;
            flow.addParagraph(inl::Paragraph::plain(u"\u3000", ts, ps), bs);
        } else {
            inl::Paragraph p = b.para;
            p.style.lineBreak.strategy = LineBreakStrategy::KnuthPlass;   // pages: the whole paragraph is weighed
            bs.endIndent = b.endIndent;
            bs.keepWithNext = b.headingLevel > 0;
            flow.addParagraph(std::move(p), bs);
        }
        blocks_.push_back(std::move(b));
    }
    page::PageSequence seq;
    page::PageMaster& m = seq.master;
    m.size = paperSize(setup_.paper);
    const float margin = (setup_.marginMm > 0 ? (float)setup_.marginMm
                                              : (setup_.paper == "A4" || setup_.paper == "B5") ? 20.0f : 16.0f) * kMm;
    m.margin = page::Margins{margin, margin, margin, margin};
    m.writingMode = s.wm;
    m.columns = setup_.columns;
    m.columnGap = 2.0f * setup_.fontSize;   // 段間は 2 字（決めないと段がくっつく。Markdown の既定と同じ）
    const std::vector<std::string> sans = {"sans-ja", "sans", "emoji"};
    if (setup_.header) m.header = runningText(title_, sans, setup_.fontSize * 0.8f, Align::Start, 8.0f * kMm);
    if (setup_.folio) m.footer = runningText("{page}", sans, setup_.fontSize * 0.8f, Align::Center, 10.0f * kMm);
    page::FlowLayouter layouter(fonts_);
    out = layouter.layout(flow, seq);
}

void PageView::buildMarkdown(std::vector<page::Page>& out) {
    if (recreate_ || !conv_) {
        // the settings are the converter's starting options: the document's front matter is applied over them
        md::Options o;
        o.paper = setup_.paper;
        o.writing = setup_.vertical ? "vertical" : "horizontal";
        o.size = setup_.fontSize;
        if (setup_.marginMm > 0) o.margin = md::Value::makeNumber(setup_.marginMm);
        o.columns = setup_.columns;
        if (!setup_.folio) o.hasFooter = false;
        if (!setup_.header) {   // no running head unless the document asks for one
            o.hasHeader = true;
            o.header.clear();
        }
        md::Value overrides = md::Value::makeMap();
        md::Value fonts = md::Value::makeList();
        fonts.list.push_back(fontEntry(fontDir_ + "/NotoSerifJP-Regular.otf", "serif"));
        fonts.list.push_back(fontEntry(fontDir_ + "/NotoSansJP-Regular.otf", "sans"));
        fonts.list.push_back(fontEntry(fontDir_ + "/NotoSerifJP-Bold.otf", "serif-bold", "serif", 700));
        fonts.list.push_back(fontEntry(fontDir_ + "/NotoSansJP-Bold.otf", "sans-bold", "sans", 700));
        fonts.list.push_back(fontEntry(fontDir_ + "/NotoColorEmoji.ttf", "emoji"));
        overrides.set("fonts", fonts);
        if (!mathResDir().empty()) {
            md::Value math = md::Value::makeMap();
            math.set("res_dir", md::Value::makeString(mathResDir()));
            overrides.set("math", math);
        }
        conv_ = std::make_unique<md::Converter>(o, baseDir_, overrides, md::Safety::untrusted());
        recreate_ = false;
    }
    conv_->convert(ed_.text());
    ranges_ = conv_->sourceRanges();
    page::PageSequence seq = conv_->pageSequence();
    wm_ = seq.master.writingMode;
    // a document without a title of its own gets the file name as its running head
    if (setup_.header && !seq.master.header && !title_.empty())
        seq.master.header = runningText(title_, {"sans", "emoji"}, (float)conv_->options().size * 0.8f, Align::Start, 8.0f * kMm);
    out = conv_->layout(seq);
    warnings_ = conv_->warnings();
}

void PageView::index() {
    const size_t n = markdown_ ? ranges_.size() : blocks_.size();
    byBlock_.assign(n, {});
    for (size_t p = 0; p < pages_.size(); ++p)
        for (const page::PlacedParagraph& pp : pages_[p].paragraphs)
            if (pp.role == page::PlacedParagraph::Role::Body && pp.blockIndex < n) byBlock_[pp.blockIndex].push_back(Ref{p, &pp});
}

std::string PageView::exportPdf(const std::string& path) {
    if (force_ || ed_.document().version() != builtVersion_ || pages_.empty()) build();
    if (pages_.empty()) return warnings_.empty() ? std::string("no pages") : warnings_.back();
    backend::PdfWriter w;
    if (markdown_ && conv_) {
        if (!conv_->options().title.empty()) w.setTitle(conv_->options().title);
        if (!conv_->options().author.empty()) w.setAuthor(conv_->options().author);
    } else if (!title_.empty()) {
        w.setTitle(title_);
    }
    w.setCreator("kakupad");
    for (const page::Page& p : pages_) w.addPage(p.dl);
    for (const std::string& s : w.warnings()) warnings_.push_back("pdf: " + s);
    if (!w.save(path)) return "cannot write " + path;
    return {};
}

// ---- geometry ----------------------------------------------------------------------------

float PageView::scale() const {
    if (pageSize_.w <= 0) return 1.0f;
    float s = (rect_.w - 2 * kSide) / pageSize_.w;
    if (fitWhole_) s = std::min(s, (rect_.h - 2 * kGap) / pageSize_.h);
    return std::max(0.1f, s);
}

void PageView::setFitWhole(bool whole) {
    if (whole == fitWhole_) return;
    // keep the page at the top of the pane in view
    const double step = pageSize_.h * scale() + kGap;
    const double page = step > 0 ? scroll_ / step : 0.0;
    fitWhole_ = whole;
    dropTextures();
    tex_.resize(pages_.size());
    scroll_ = page * (pageSize_.h * scale() + kGap);
    clampScroll();
    dirty_ = true;
}

void PageView::reveal(size_t offset) {
    reveal_ = offset;
    if (!pages_.empty() && !force_ && ed_.document().version() == builtVersion_) {
        if (auto y = posOf(offset)) {
            const double step = pageSize_.h * scale() + kGap;
            scroll_ = pageTop((size_t)std::max(0.0, std::floor((*y - kGap) / step))) - kGap;
        }
        reveal_.reset();
        clampScroll();
        dirty_ = true;
    }
}

double PageView::pageTop(size_t i) const { return kGap + (double)i * (pageSize_.h * scale() + kGap); }

double PageView::docHeight() const { return pageTop(pages_.size()); }

void PageView::clampScroll() { scroll_ = std::clamp(scroll_, 0.0, std::max(0.0, docHeight() - rect_.h * 0.5)); }

int PageView::pageAt(float y) const {
    if (pages_.empty()) return -1;
    const double d = scroll_ + (y - rect_.y);
    const double step = pageSize_.h * scale() + kGap;
    const int p = (int)std::floor((d - kGap) / step);
    if (p < 0 || p >= (int)pages_.size() || d - pageTop(p) > pageSize_.h * scale()) return -1;
    return p;
}

void PageView::setRect(const SDL_FRect& rect, float density) {
    const bool rescale = rect.w != rect_.w || density != density_;
    rect_ = rect;
    density_ = density;
    if (rescale) dropTextures(), tex_.resize(pages_.size());
    clampScroll();
    dirty_ = true;
}

bool PageView::contains(float x, float y) const {
    return x >= rect_.x && x < rect_.x + rect_.w && y >= rect_.y && y < rect_.y + rect_.h;
}

size_t PageView::blockOfLine(size_t line) const {
    if (markdown_) {
        for (size_t i = 0; i < ranges_.size(); ++i) {
            const md::SourceRange& r = ranges_[i];
            if (r.valid() && (int)line < r.end) return i;
        }
        return ranges_.empty() ? 0 : ranges_.size() - 1;
    }
    // prose: the last block starting at or before the line
    size_t lo = 0, hi = blocks_.size();
    while (hi - lo > 1) {
        const size_t mid = (lo + hi) / 2;
        if (blocks_[mid].span.firstLine <= line) lo = mid;
        else hi = mid;
    }
    return lo;
}

std::optional<double> PageView::posOf(size_t offset) const {
    if (pages_.empty() || byBlock_.empty()) return std::nullopt;
    const auto& d = ed_.document();
    const size_t line = d.lineOf(std::min(offset, d.length()));
    size_t bi = blockOfLine(line);
    const float s = scale();
    if (!markdown_ && bi < blocks_.size() && !byBlock_[bi].empty()) {
        const ects::PreviewBlock& b = blocks_[bi];
        const size_t rel = offset - std::min(offset, d.lineStart(b.span.firstLine));
        const size_t u = b.toU16(rel);
        for (const Ref& r : byBlock_[bi])
            if (auto c = inl::caretRect(r.para->frag, r.para->writingMode, r.para->origin, u, 0, 1.0f))
                return pageTop(r.page) + (c->y + c->h / 2) * s;
    }
    // the block's first paragraph, or the next block that has one (rules and pictures have none)
    for (; bi < byBlock_.size(); ++bi)
        if (!byBlock_[bi].empty()) {
            const Ref& r = byBlock_[bi].front();
            return pageTop(r.page) + r.para->origin.y * s;
        }
    return std::nullopt;
}

std::optional<SDL_FRect> PageView::caretBox(size_t offset) const {
    if (markdown_ || pages_.empty()) return std::nullopt;
    const auto& d = ed_.document();
    const size_t bi = blockOfLine(d.lineOf(std::min(offset, d.length())));
    if (bi >= blocks_.size() || bi >= byBlock_.size()) return std::nullopt;
    const ects::PreviewBlock& b = blocks_[bi];
    const size_t u = b.toU16(offset - std::min(offset, d.lineStart(b.span.firstLine)));
    const float s = scale(), px = rect_.x + (rect_.w - pageSize_.w * s) / 2;
    for (const Ref& r : byBlock_[bi])
        if (auto c = inl::caretRect(r.para->frag, r.para->writingMode, r.para->origin, u, 0, 1.0f))
            return SDL_FRect{px + c->x * s, rect_.y + (float)(pageTop(r.page) - scroll_) + c->y * s, std::max(1.5f, c->w * s),
                             std::max(1.5f, c->h * s)};
    return std::nullopt;
}

void PageView::followOffset(size_t offset, float fraction) {
    if (auto y = posOf(offset)) scroll_ = *y - rect_.h * fraction;
    clampScroll();
    dirty_ = true;
}

void PageView::followLine(size_t line) {
    const auto& d = ed_.document();
    if (auto y = posOf(d.lineStart(std::min(line, d.lineCount() - 1)))) scroll_ = *y - kGap;
    clampScroll();
    dirty_ = true;
}

void PageView::onWheel(float, float dy) {
    scroll_ -= dy * 3.0f * 18.0f;
    clampScroll();
    dirty_ = true;
}

std::optional<size_t> PageView::hit(float x, float y) {
    if (!contains(x, y)) return std::nullopt;
    const int p = pageAt(y);
    if (p < 0) return std::nullopt;
    const float s = scale(), px = rect_.x + (rect_.w - pageSize_.w * s) / 2;
    const Point pt{(x - px) / s, (float)((scroll_ + (y - rect_.y) - pageTop(p)) / s)};
    const auto& d = ed_.document();
    for (const page::PlacedParagraph& pp : pages_[p].paragraphs) {
        if (pp.role != page::PlacedParagraph::Role::Body || pp.blockIndex >= byBlock_.size()) continue;
        const auto h = inl::hitTest(pp.frag, pp.writingMode, pp.origin, pt);
        if (!h) continue;
        if (markdown_) {
            const md::SourceRange r = ranges_[pp.blockIndex];
            if (!r.valid()) continue;
            // inside the block: in proportion to the character's place in the paragraph
            size_t len = 1;
            for (const Ref& ref : byBlock_[pp.blockIndex]) len = std::max(len, ref.para->frag.charEnd);
            const int n = std::max(1, r.end - r.begin);
            const int line = r.begin + std::min(n - 1, (int)((double)h->charIndex / (double)len * n));
            return d.lineStart(std::min((size_t)line, d.lineCount() - 1));
        }
        const ects::PreviewBlock& b = blocks_[pp.blockIndex];
        const size_t bs = d.lineStart(b.span.firstLine);
        if (b.blank) return bs;
        size_t off = bs + b.toByte(h->charIndex);
        if (h->after && h->charIndex < b.text.size()) {
            size_t len = 1;
            ec::utf8::decode(d.text(off, 4), 0, len);
            off += len;
        }
        return std::min(off, d.length());
    }
    return std::nullopt;
}

// ---- drawing ------------------------------------------------------------------------------

void PageView::dropTextures() {
    for (Tex& t : tex_)
        if (t.tex) SDL_DestroyTexture(t.tex);
    tex_.clear();
}

void PageView::draw() {
    const float dn = density_;
    const SDL_Rect clip{(int)(rect_.x * dn), (int)(rect_.y * dn), (int)std::ceil(rect_.w * dn), (int)std::ceil(rect_.h * dn)};
    SDL_SetRenderClipRect(ren_, &clip);
    SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_BLEND);
    fill(ren_, rect_.x, rect_.y, rect_.w, rect_.h, dn, 214, 217, 222, 255);
    fill(ren_, rect_.x, rect_.y, 1.0f, rect_.h, dn, 190, 194, 200, 255);
    if (pages_.empty() && active_) {
        SDL_SetRenderClipRect(ren_, nullptr);
        dirty_ = false;
        return;
    }
    const float s = scale(), pw = pageSize_.w * s, ph = pageSize_.h * s;
    const float px = rect_.x + (rect_.w - pw) / 2;
    const double y0 = scroll_, y1 = scroll_ + rect_.h;
    const float rs = s * dn;   // device px per page pt
    for (size_t i = 0; i < pages_.size() && i < tex_.size(); ++i) {
        const double top = pageTop(i);
        Tex& t = tex_[i];
        if (top + ph < y0 - ph || top > y1 + ph) {   // far from view: let the texture go
            if (t.tex) {
                SDL_DestroyTexture(t.tex);
                t.tex = nullptr;
            }
            continue;
        }
        if (top + ph < y0 || top > y1) continue;
        const float sy = rect_.y + (float)(top - scroll_);
        fill(ren_, px + 2, sy + 2, pw, ph, dn, 150, 155, 165, 120);   // shadow
        fill(ren_, px, sy, pw, ph, dn, 255, 255, 255, 255);
        if (!t.tex || t.scale != rs) {
            if (t.tex) SDL_DestroyTexture(t.tex);
            const int w = std::max(1, (int)std::ceil(pageSize_.w * rs)), h = std::max(1, (int)std::ceil(pageSize_.h * rs));
            std::vector<uint32_t> buf((size_t)w * (size_t)h, 0u);
            raster_.render(pages_[i].dl, buf.data(), w, h, w, Matrix::scaling(rs, rs));
            t.tex = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
            SDL_SetTextureBlendMode(t.tex, SDL_BLENDMODE_BLEND);
            SDL_UpdateTexture(t.tex, nullptr, buf.data(), w * 4);
            t.scale = rs;
            ++stats_.rasterised;
        }
        const SDL_FRect dst{std::round(px * dn), std::round(sy * dn), std::ceil(pageSize_.w * rs), std::ceil(pageSize_.h * rs)};
        SDL_RenderTexture(ren_, t.tex, nullptr, &dst);
    }
    // selection and caret
    if (!marks_) {
        SDL_SetRenderClipRect(ren_, nullptr);
        dirty_ = false;
        return;
    }
    const auto& d = ed_.document();
    for (const auto& sel : ed_.selections()) {
        if (!markdown_ && !sel.empty()) {
            const size_t b0 = blockOfLine(d.lineOf(sel.start())), b1 = blockOfLine(d.lineOf(sel.end()));
            for (size_t bi = b0; bi <= b1 && bi < blocks_.size() && bi < byBlock_.size(); ++bi) {
                const ects::PreviewBlock& b = blocks_[bi];
                if (b.blank) continue;
                const size_t bs = d.lineStart(b.span.firstLine);
                const size_t ua = sel.start() > bs ? b.toU16(sel.start() - bs) : 0;
                const size_t ub = b.toU16(sel.end() - std::min(sel.end(), bs));
                for (const Ref& r : byBlock_[bi]) {
                    const float sy = rect_.y + (float)(pageTop(r.page) - scroll_);
                    if (sy > rect_.y + rect_.h || sy + ph < rect_.y) continue;
                    for (const Rect& q : inl::rectsFor(r.para->frag, r.para->writingMode, r.para->origin, ua, ub))
                        fill(ren_, px + q.x * s, sy + q.y * s, q.w * s, q.h * s, dn, 120, 170, 245, 100);
                }
            }
        }
    }
    const size_t head = ed_.primary().head;
    if (auto c = caretBox(head)) {
        fill(ren_, c->x, c->y, c->w, c->h, dn, 210, 60, 50, 230);
    } else if (markdown_) {
        if (auto y = posOf(head)) {
            const float cy = rect_.y + (float)(*y - scroll_);
            if (cy > rect_.y - 20 && cy < rect_.y + rect_.h) fill(ren_, px - 8.0f, cy - 2.0f, 3.0f, 14.0f, dn, 56, 132, 220, 220);
        }
    }
    SDL_SetRenderClipRect(ren_, nullptr);
    dirty_ = false;
}

}  // namespace kakupad
