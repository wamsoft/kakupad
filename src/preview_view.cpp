#include "preview_view.hpp"

#include <algorithm>
#include <cmath>

#include "ec/utf8.h"
#include "typeset/dl/display_list.hpp"

using namespace typeset;

namespace kakupad {
namespace {

constexpr float kPad = 18.0f;          // pane inset (pt)
constexpr float kMaxTexPx = 8000.0f;   // larger blocks are rasterised as visible slices

void fill(SDL_Renderer* r, float x, float y, float w, float h, float d, Uint8 cr, Uint8 cg, Uint8 cb, Uint8 ca) {
    SDL_SetRenderDrawColor(r, cr, cg, cb, ca);
    const SDL_FRect f{x * d, y * d, w * d, h * d};
    SDL_RenderFillRect(r, &f);
}

}  // namespace

PreviewView::PreviewView(SDL_Renderer* renderer, font::FontSet& fonts, ec::Editor& editor)
    : ren_(renderer), ed_(editor), layouter_(fonts) {
    settings_.family = {"serif-ja", "serif", "emoji", "os-serif-ja", "os-symbol"};
    settings_.size = 16.0f;
    layouter_.setShapeCache(std::make_shared<inl::ShapeCache>(64u << 20));
    ed_.addChangeListener([this](const std::vector<ec::TextChange>& chs) { onChanges(chs); });
    ed_.addSelectionListener([this] { dirty_ = true; });
}

PreviewView::~PreviewView() {
    for (auto& b : blocks_) release(b);
}

void PreviewView::release(Block& b) {
    if (b.tex) SDL_DestroyTexture(b.tex);
    b.tex = nullptr;
    b.texDirty = true;
}

void PreviewView::setMode(const ects::Mode* mode) {
    mode_ = mode && mode->hasPreview() ? mode : nullptr;
    reset();
}

void PreviewView::reset() {
    for (auto& b : blocks_) release(b);
    blocks_.clear();
    anchor_ = 0;
    anchorOff_ = 0.0f;
    if (mode_) {
        for (const auto& s : mode_->split(ed_.document(), 0, ed_.document().lineCount())) blocks_.push_back(Block{s});
    }
    stats_.blocks = blocks_.size();
    dirty_ = true;
}

void PreviewView::invalidateLayout() {
    for (auto& b : blocks_) {
        b.frag.reset();
        b.texDirty = true;
    }
    dirty_ = true;
}

void PreviewView::setRect(const SDL_FRect& rect, float density) {
    const bool relayout = rect.w != rect_.w || rect.h != rect_.h;   // line length follows the pane
    const bool rescale = density != density_;
    rect_ = rect;
    density_ = density;
    if (relayout) invalidateLayout();
    else if (rescale)
        for (auto& b : blocks_) b.texDirty = true;
    dirty_ = true;
}

bool PreviewView::contains(float x, float y) const {
    return x >= rect_.x && x < rect_.x + rect_.w && y >= rect_.y && y < rect_.y + rect_.h;
}

void PreviewView::setVertical(bool v) {
    const WritingMode wm = v ? WritingMode::VerticalRl : WritingMode::HorizontalTb;
    if (wm == settings_.wm) return;
    settings_.wm = wm;
    for (auto& b : blocks_) b.src.reset();   // tate-chu-yoko depends on the direction
    invalidateLayout();
}

void PreviewView::setOptions(float size, const std::string& latinLanguage, bool verticalQuotes, int tcyDigits,
                             int uprightCapitals) {
    size = std::clamp(size, 8.0f, 48.0f);
    auto& st = settings_;
    if (st.size == size && st.latinLanguage == latinLanguage && st.verticalQuotes == verticalQuotes &&
        st.tcyDigits == tcyDigits && st.uprightCapitals == uprightCapitals)
        return;
    st.size = size;
    st.latinLanguage = latinLanguage;
    st.verticalQuotes = verticalQuotes;
    st.tcyDigits = tcyDigits;
    st.uprightCapitals = uprightCapitals;
    for (auto& b : blocks_) b.src.reset();   // the paragraphs carry the style
    invalidateLayout();
}

float PreviewView::paneLen() const { return vertical() ? rect_.w : rect_.h; }
float PreviewView::lineLen() const { return std::max(40.0f, (vertical() ? rect_.h : rect_.w) - 2 * kPad); }

// ---- blocks ------------------------------------------------------------------------

size_t PreviewView::blockOfLine(size_t line) const {
    auto it = std::upper_bound(blocks_.begin(), blocks_.end(), line,
                               [](size_t l, const Block& b) { return l < b.span.firstLine; });
    return it == blocks_.begin() ? 0 : (size_t)(it - blocks_.begin()) - 1;
}

void PreviewView::onChanges(const std::vector<ec::TextChange>& chs) {
    if (!mode_) return;
    const auto& doc = ed_.document();
    for (const auto& c : chs) {
        if (blocks_.empty()) {
            reset();
            return;
        }
        // old lines [first, first + removed] became new lines [first, first + inserted]
        const size_t i0 = blockOfLine(c.firstLine);
        const size_t i1 = blockOfLine(c.firstLine + c.removedLines);
        const size_t from = blocks_[i0].span.firstLine;
        const size_t oldEnd = blocks_[i1].span.firstLine + blocks_[i1].span.lineCount;
        const ptrdiff_t delta = (ptrdiff_t)c.insertedLines - (ptrdiff_t)c.removedLines;
        const size_t newEnd = std::min(doc.lineCount(), (size_t)((ptrdiff_t)oldEnd + delta));
        for (size_t i = i0; i <= i1; ++i) release(blocks_[i]);
        blocks_.erase(blocks_.begin() + (ptrdiff_t)i0, blocks_.begin() + (ptrdiff_t)i1 + 1);
        std::vector<Block> fresh;
        for (const auto& s : mode_->split(doc, from, newEnd)) fresh.push_back(Block{s});
        const size_t n = fresh.size();
        blocks_.insert(blocks_.begin() + (ptrdiff_t)i0, std::make_move_iterator(fresh.begin()), std::make_move_iterator(fresh.end()));
        for (size_t i = i0 + n; i < blocks_.size(); ++i) blocks_[i].span.firstLine = (size_t)((ptrdiff_t)blocks_[i].span.firstLine + delta);
        // keep the anchor on the same content
        if (anchor_ > i1) anchor_ = anchor_ - (i1 - i0 + 1) + n;
        else if (anchor_ >= i0) anchor_ = std::min(i0, blocks_.empty() ? 0 : blocks_.size() - 1);
    }
    // a note running over lines (［＃ここから２字下げ］) changes the blocks below the edit too
    for (auto& b : blocks_) {
        if (!b.src || mode_->contextKey(doc, b.span.firstLine) == b.ctx) continue;
        b.src.reset();
        b.frag.reset();
        b.texDirty = true;
    }
    stats_.blocks = blocks_.size();
    dirty_ = true;
}

void PreviewView::ensureLaid(size_t i) {
    Block& b = blocks_[i];
    if (b.frag) return;
    if (!b.src) {
        b.src = mode_->build(ed_.document(), b.span, settings_);
        b.ctx = mode_->contextKey(ed_.document(), b.span.firstLine);
    }
    const inl::ConstantLineShape shape(std::max(20.0f, lineLen() - b.src->endIndent));
    b.frag = layouter_.layout(b.src->para, settings_.wm, shape);
    b.extent = b.src->hidden ? 0.0f : b.src->blank || b.frag->lines.empty() ? pitch() : b.frag->blockExtent();
    b.texDirty = true;
    ++stats_.laidOut;
}

float PreviewView::estimate(size_t i) const {
    const auto& d = ed_.document();
    const Block& b = blocks_[i];
    const size_t last = b.span.firstLine + b.span.lineCount - 1;
    const size_t bytes = d.lineEnd(std::min(last, d.lineCount() - 1)) - d.lineStart(b.span.firstLine);
    // Japanese is 3 bytes per em, Latin about 1 byte per half em: ~0.4 em per byte is a fair middle
    const float len = (float)bytes * settings_.size * 0.4f;
    return std::max(1.0f, std::ceil(len / lineLen())) * pitch();
}

float PreviewView::extentOf(size_t i) { return blocks_[i].frag ? blocks_[i].extent : estimate(i); }

void PreviewView::normalizeAnchor() {
    if (blocks_.empty()) return;
    anchor_ = std::min(anchor_, blocks_.size() - 1);
    ensureLaid(anchor_);
    while (anchorOff_ < 0 && anchor_ > 0) {
        --anchor_;
        ensureLaid(anchor_);
        anchorOff_ += blocks_[anchor_].extent;
    }
    if (anchor_ == 0 && anchorOff_ < 0) anchorOff_ = 0;
    while (anchor_ + 1 < blocks_.size() && anchorOff_ >= blocks_[anchor_].extent) {
        anchorOff_ -= blocks_[anchor_].extent;
        ++anchor_;
        ensureLaid(anchor_);
    }
    if (anchor_ + 1 == blocks_.size()) anchorOff_ = std::min(anchorOff_, std::max(0.0f, blocks_[anchor_].extent - pitch()));
}

// ---- scrolling ------------------------------------------------------------------------

void PreviewView::followOffset(size_t offset, float fraction) {
    if (!mode_ || blocks_.empty()) return;
    const auto& d = ed_.document();
    const size_t i = blockOfLine(d.lineOf(offset));
    ensureLaid(i);
    const Block& b = blocks_[i];
    const size_t bs = d.lineStart(b.span.firstLine);
    const size_t u = b.src->toU16(offset - bs);
    size_t li = 0;
    for (size_t k = 0; k < b.frag->lines.size(); ++k)
        if (b.frag->lines[k].charStart <= u) li = k;
    const float pos = b.frag->lines.empty() ? pitch() / 2 : b.frag->lineCenterOffset(li) + pitch() / 2;
    anchor_ = i;
    anchorOff_ = kPad + pos - std::clamp(fraction, 0.1f, 0.9f) * paneLen();
    normalizeAnchor();
    dirty_ = true;
}

void PreviewView::followLine(size_t line) {
    if (!mode_ || blocks_.empty()) return;
    anchor_ = blockOfLine(line);
    anchorOff_ = 0.0f;
    normalizeAnchor();
    dirty_ = true;
}

void PreviewView::onWheel(float dx, float dy) {
    if (!mode_) return;
    anchorOff_ += (-dy + (vertical() ? -dx : 0.0f)) * pitch() * 3;
    normalizeAnchor();
    dirty_ = true;
}

// ---- geometry ----------------------------------------------------------------------

Point PreviewView::originAt(float pos) const {
    if (vertical()) return Point{rect_.x + rect_.w - pos - pitch() / 2, rect_.y + kPad};
    return Point{rect_.x + kPad, rect_.y + pos + pitch() / 2};
}

float PreviewView::overshoot(float x, float y) const {
    if (!vertical()) return PreviewPane::overshoot(x, y);
    // vertical: lines advance right to left
    return x >= rect_.x + rect_.w ? rect_.x + rect_.w - x : x < rect_.x ? rect_.x - x : 0.0f;
}

std::optional<size_t> PreviewView::hit(float x, float y) {
    if (!mode_ || !contains(x, y)) return std::nullopt;
    const float along = vertical() ? rect_.x + rect_.w - x : y - rect_.y;
    const auto& d = ed_.document();
    for (const auto& pl : placed_) {
        Block& b = blocks_[pl.index];
        if (along < pl.pos || along >= pl.pos + b.extent) continue;
        const size_t bs = d.lineStart(b.span.firstLine);
        if (b.src->blank || b.src->hidden || b.frag->lines.empty()) return bs;
        auto h = inl::hitTest(*b.frag, settings_.wm, originAt(pl.pos), Point{x, y});
        if (!h) return bs;
        size_t off = bs + b.src->toByte(h->charIndex);
        if (h->after && h->charIndex < b.src->text.size()) {
            size_t len = 1;
            ec::utf8::decode(d.text(off, 4), 0, len);
            off += len;
        }
        return std::min(off, d.length());
    }
    return std::nullopt;
}

std::optional<SDL_FRect> PreviewView::caretBox(size_t offset) {
    const auto& d = ed_.document();
    for (const auto& pl : placed_) {
        Block& b = blocks_[pl.index];
        const size_t bs = d.lineStart(b.span.firstLine);
        const size_t be = d.lineEnd(std::min(d.lineCount() - 1, b.span.firstLine + b.span.lineCount - 1));
        if (offset < bs || offset > be || b.src->blank || b.src->hidden) continue;
        if (auto r = inl::caretRect(*b.frag, settings_.wm, originAt(pl.pos), b.src->toU16(offset - bs), 0, 2.0f))
            return SDL_FRect{r->x, r->y, r->w, r->h};
    }
    return std::nullopt;
}

// ---- drawing -------------------------------------------------------------------------

void PreviewView::rasterise(Block& b, float a, float e) {
    const float w = vertical() ? e - a : rect_.w;
    const float h = vertical() ? rect_.h : e - a;
    dl::DisplayList page;
    page.page = Size{w, h};
    if (!b.src->blank && !b.src->hidden && !b.frag->lines.empty()) {
        const Point local = vertical() ? Point{e - pitch() / 2, kPad} : Point{kPad, -a + pitch() / 2};
        inl::emitParagraph(page, *b.frag, settings_.wm, local);
    }
    backend::RasterOptions ro;
    ro.dpi = 72.0f * density_;
    ro.background = Color{0, 0, 0, 0};
    const backend::Bitmap bmp = raster_.render(page, ro);
    if (b.tex) {
        float tw = 0, th = 0;
        SDL_GetTextureSize(b.tex, &tw, &th);
        if ((int)tw != bmp.width || (int)th != bmp.height) {
            SDL_DestroyTexture(b.tex);
            b.tex = nullptr;
        }
    }
    if (!b.tex) {
        b.tex = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, bmp.width, bmp.height);
        SDL_SetTextureBlendMode(b.tex, SDL_BLENDMODE_BLEND);
    }
    SDL_UpdateTexture(b.tex, nullptr, bmp.argb.data(), bmp.width * 4);
    b.texA = a;
    b.texB = e;
    b.texDirty = false;
    ++stats_.rasterised;
}

void PreviewView::drawOverlay(const Placement& pl) {
    const float dn = density_;
    Block& b = blocks_[pl.index];
    const auto& d = ed_.document();
    const size_t bs = d.lineStart(b.span.firstLine);
    const size_t be = d.lineEnd(std::min(d.lineCount() - 1, b.span.firstLine + b.span.lineCount - 1));
    const Point org = originAt(pl.pos);
    const bool hasText = !b.src->blank && !b.src->hidden && !b.frag->lines.empty();
    const auto& sels = ed_.selections();
    for (size_t si = 0; si < sels.size(); ++si) {
        const auto& s = sels[si];
        const bool caretHere = s.head >= bs && s.head <= be;
        if (si == ed_.primaryIndex() && caretHere) {   // current paragraph band
            if (vertical()) fill(ren_, rect_.x + rect_.w - pl.pos - b.extent, rect_.y, b.extent, rect_.h, dn, 120, 150, 200, 22);
            else fill(ren_, rect_.x, rect_.y + pl.pos, rect_.w, b.extent, dn, 120, 150, 200, 22);
        }
        if (!s.empty() && hasText && s.end() > bs && s.start() < be + 1) {
            const size_t ua = b.src->toU16(std::max(s.start(), bs) - bs);
            const size_t ub = b.src->toU16(std::min(s.end(), be) - bs);
            for (const auto& r : inl::rectsFor(*b.frag, settings_.wm, org, ua, ub))
                fill(ren_, r.x, r.y, r.w, r.h, dn, 120, 170, 245, 100);
        }
        if (!caretHere) continue;
        std::optional<Rect> c;
        if (hasText) c = inl::caretRect(*b.frag, settings_.wm, org, b.src->toU16(s.head - bs), 0, 2.0f);
        if (!c) c = vertical() ? Rect{org.x - settings_.size / 2, org.y, settings_.size, 2.0f}
                               : Rect{org.x, org.y - settings_.size / 2, 2.0f, settings_.size};
        fill(ren_, c->x, c->y, c->w, c->h, dn, 210, 60, 50, 230);
    }
}

void PreviewView::draw() {
    const float dn = density_;
    fill(ren_, rect_.x, rect_.y, rect_.w, rect_.h, dn, 251, 249, 243, 255);
    fill(ren_, rect_.x, rect_.y, 1.0f, rect_.h, dn, 200, 200, 195, 255);
    placed_.clear();
    if (!mode_ || blocks_.empty()) {
        dirty_ = false;
        return;
    }
    SDL_Rect clip{(int)(rect_.x * dn) + 1, (int)(rect_.y * dn), (int)std::ceil(rect_.w * dn) - 1, (int)std::ceil(rect_.h * dn)};
    SDL_SetRenderClipRect(ren_, &clip);
    SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_BLEND);
    normalizeAnchor();
    // blocks before the anchor that still show, then forward until the pane is full
    size_t i = anchor_;
    float pos = kPad - anchorOff_;
    while (i > 0 && pos > 0) {
        --i;
        ensureLaid(i);
        pos -= blocks_[i].extent;
    }
    const float len = paneLen();
    for (; i < blocks_.size() && pos < len; ++i) {
        ensureLaid(i);
        placed_.push_back(Placement{i, pos});
        pos += blocks_[i].extent;
    }
    const float margin = pitch() * 0.6f;   // ruby and emphasis may reach outside the line box
    for (const auto& pl : placed_) {
        Block& b = blocks_[pl.index];
        float a = -margin, e = b.extent + margin;
        if ((e - a) * dn > kMaxTexPx) {   // huge paragraph: only the visible slice
            a = std::max(a, -pl.pos - margin);
            e = std::min(e, len - pl.pos + margin);
            if (b.tex && !b.texDirty && (a < b.texA || e > b.texB)) b.texDirty = true;
            if (b.texDirty) {
                a = std::floor(a / 200.0f) * 200.0f - 200.0f;   // some slack, so small scrolls reuse it
                e = std::min(b.extent + margin, std::ceil(e / 200.0f) * 200.0f + 200.0f);
            }
        }
        if (!b.tex || b.texDirty) rasterise(b, a, e);
        float tw = 0, th = 0;
        SDL_GetTextureSize(b.tex, &tw, &th);
        SDL_FRect dst;
        if (vertical()) dst = SDL_FRect{std::round((rect_.x + rect_.w - pl.pos - b.texB) * dn), rect_.y * dn, tw, th};
        else dst = SDL_FRect{rect_.x * dn, std::round((rect_.y + pl.pos + b.texA) * dn), tw, th};
        drawOverlay(pl);
        SDL_RenderTexture(ren_, b.tex, nullptr, &dst);
    }
    SDL_SetRenderClipRect(ren_, nullptr);
    // keep memory bounded
    const size_t first = placed_.front().index, last = placed_.back().index;
    for (size_t k = 0; k < blocks_.size(); ++k)
        if ((k + 100 < first || k > last + 100) && blocks_[k].tex) release(blocks_[k]);
    dirty_ = false;
}

}  // namespace kakupad
