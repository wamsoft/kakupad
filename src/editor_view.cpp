#include "editor_view.hpp"

#include <algorithm>
#include <cmath>

#include <chrono>

#include "md_highlight.hpp"
#include "typeset/dl/display_list.hpp"

using namespace typeset;

namespace kakupad {
namespace {

constexpr float kPadLeft = 6.0f;      // between gutter and text
constexpr float kPadTop = 4.0f;

size_t cpToBytes(const std::string& s, size_t cps) {
    size_t i = 0;
    while (i < s.size() && cps > 0) {
        ++i;
        while (i < s.size() && ((unsigned char)s[i] & 0xC0) == 0x80) ++i;
        --cps;
    }
    return i;
}

void fill(SDL_Renderer* r, float x, float y, float w, float h, float d, Uint8 cr, Uint8 cg, Uint8 cb, Uint8 ca) {
    SDL_SetRenderDrawColor(r, cr, cg, cb, ca);
    const SDL_FRect f{x * d, y * d, w * d, h * d};
    SDL_RenderFillRect(r, &f);
}

}  // namespace

EditorView::EditorView(SDL_Renderer* renderer, font::FontSet& fonts) : ren_(renderer), layouter_(fonts) {
    style_.family = {"sans", "sans-ja", "arabic", "hebrew", "emoji", "os-sans-ja", "os-symbol"};
    style_.size = opts_.fontSize;
    style_.code = true;   // tabs expanded by the adapter, LTR, no punctuation squeezing
    numberStyle_.font.family = {"sans"};
    numberStyle_.size = opts_.fontSize * 0.8f;
    numberStyle_.fill = Color::rgb(150, 150, 150);
    layouter_.setShapeCache(std::make_shared<inl::ShapeCache>(64u << 20));

    slots_.resize(ed_.document().lineCount());
    // layout cache contract: old lines [first, first+removed] became new lines [first, first+inserted]
    ed_.addChangeListener([this](const std::vector<ec::TextChange>& chs) {
        for (const auto& c : chs) {
            auto b = slots_.begin() + (ptrdiff_t)c.firstLine;
            auto e = slots_.begin() + (ptrdiff_t)std::min(slots_.size(), c.firstLine + c.removedLines + 1);
            for (auto it = b; it != e; ++it) releaseSlot(*it);
            slots_.erase(b, e);
            slots_.insert(slots_.begin() + (ptrdiff_t)c.firstLine, c.insertedLines + 1, Slot{});
            for (size_t l = c.firstLine; l <= c.firstLine + c.insertedLines && l < slots_.size(); ++l) slots_[l].rows = estimateRows(l);
            prefixValid_ = std::min(prefixValid_, c.firstLine);
            if (!hl_.empty() && c.firstLine < hl_.size()) {
                auto hb = hl_.begin() + (ptrdiff_t)c.firstLine;
                hl_.erase(hb, hl_.begin() + (ptrdiff_t)std::min(hl_.size(), c.firstLine + c.removedLines + 1));
                hl_.insert(hl_.begin() + (ptrdiff_t)c.firstLine, c.insertedLines + 1, {});
            }
        }
        hlEditTick_ = SDL_GetTicks();
        revealPending_ = true;
        dirty_ = true;
    });
    ed_.addSelectionListener([this] {
        upstream_.clear();   // set again by the operation that wants it, right after
        revealPending_ = true;
        dirty_ = true;
    });
    ed_.addCompositionListener([this] {
        // the preedit is spliced into the layout of the caret's line only
        const size_t line = ed_.document().lineOf(ed_.primary().head);
        if (line < slots_.size()) {
            slots_[line].view.reset();
            slots_[line].texDirty = true;
        }
        revealPending_ = true;
        dirty_ = true;
    });
}

EditorView::~EditorView() {
    for (auto& s : slots_) releaseSlot(s);
    for (auto& [n, t] : numbers_) SDL_DestroyTexture(t);
}

void EditorView::releaseSlot(Slot& s) {
    if (s.tex) SDL_DestroyTexture(s.tex);
    s.tex = nullptr;
    s.view.reset();
    s.texDirty = true;
}

void EditorView::invalidateAllTextures() {
    for (auto& s : slots_) s.texDirty = true;
    dirty_ = true;
}

void EditorView::load(std::string text) {
    for (auto& s : slots_) releaseSlot(s);
    slots_.clear();
    hl_.clear();
    hlVersion_ = UINT64_MAX;   // a new document starts again at version 0
    ed_.setText(std::move(text));
    slots_.resize(ed_.document().lineCount());
    for (size_t l = 0; l < slots_.size(); ++l) slots_[l].rows = estimateRows(l);
    prefixValid_ = 0;
    scrollX_ = scrollY_ = 0.0f;
    dirty_ = true;
}

void EditorView::setRect(const SDL_FRect& rect, float density) {
    const bool rescale = density != density_ || rect.w != rect_.w;
    rect_ = rect;
    density_ = density;
    if (rescale) {
        for (auto& [n, t] : numbers_) SDL_DestroyTexture(t);
        numbers_.clear();
        invalidateAllTextures();
    }
    dirty_ = true;
}

bool EditorView::contains(float x, float y) const {
    return x >= rect_.x && x < rect_.x + rect_.w && y >= rect_.y && y < rect_.y + rect_.h;
}

float EditorView::pitch() const { return opts_.fontSize * opts_.lineHeight; }
float EditorView::textLeft() const { return rect_.x + gutter_ + kPadLeft - scrollX_; }
float EditorView::wrapWidth() const { return wrap_ ? std::max(40.0f, rect_.w - gutter_ - kPadLeft - 10.0f) : 0.0f; }

uint32_t EditorView::estimateRows(size_t line) const {
    if (!wrap_) return 1;
    const auto& d = ed_.document();
    const size_t bytes = d.lineEnd(line) - d.lineStart(line);
    // Japanese is 1 em per 3 bytes, Latin about 0.55 em per byte
    return (uint32_t)std::max(1.0f, std::ceil((float)bytes * opts_.fontSize * 0.45f / wrapWidth()));
}

size_t EditorView::rowsBefore(size_t line) {
    const size_t n = slots_.size();
    if (prefix_.size() != n + 1) {
        prefix_.resize(n + 1);
        prefix_[0] = 0;
        prefixValid_ = std::min(prefixValid_, (size_t)0);
    }
    line = std::min(line, n);
    for (size_t k = prefixValid_ + 1; k <= line; ++k) prefix_[k] = prefix_[k - 1] + slots_[k - 1].rows;
    prefixValid_ = std::max(prefixValid_, line);
    return prefix_[line];
}

size_t EditorView::lineAtRow(double row) {
    const size_t n = slots_.size();
    rowsBefore(n);
    if (row <= 0) return 0;
    const auto it = std::upper_bound(prefix_.begin(), prefix_.end(), (size_t)row);
    return std::min(n - 1, (size_t)(it - prefix_.begin()) - 1);
}

void EditorView::setRows(size_t line, uint32_t rows) {
    Slot& s = slots_[line];
    if (s.rows == rows) return;
    // a line wholly above the viewport changed height: keep the screen still
    const float top = pitch() * (float)rowsBefore(line);
    if (top + pitch() * (float)s.rows <= scrollY_ - kPadTop) scrollY_ += pitch() * ((float)rows - (float)s.rows);
    s.rows = rows;
    prefixValid_ = std::min(prefixValid_, line);
}

float EditorView::lineTop(size_t line) { return rect_.y + kPadTop + pitch() * (float)rowsBefore(line) - scrollY_; }

// ---- layout -----------------------------------------------------------------

const ects::LineView& EditorView::view(size_t line) {
    if (slots_.size() != ed_.document().lineCount()) slots_.resize(ed_.document().lineCount());
    Slot& slot = slots_[line];
    const auto& comp = ed_.composition();
    const bool hasComp = comp.active && line == ed_.document().lineOf(ed_.primary().head);
    // document colouring: lex again after an edit; a line whose colours changed (a comment opened above it)
    // is laid out again
    const bool docColors = !lang_.empty();
    if (docColors && hlVersion_ != ed_.document().version() && (!hlLarge() || highlightDue())) rehighlight();
    const uint64_t colorHash = docColors && line < hl_.size() ? hashSpans(hl_[line]) : 0;
    if (!slot.view || hasComp || slot.view->compU16Len || slot.laidWidth != wrapWidth() || slot.colorHash != colorHash) {
        slot.colorHash = colorHash;
        style_.wrapWidth = wrapWidth();
        slot.laidWidth = style_.wrapWidth;
        ects::Splice sp;
        if (hasComp) sp = ects::Splice{ed_.primary().head, comp.text, comp.caret, comp.selectionLength};
        std::vector<ects::ColorSpan> colors;
        if (docColors) {
            if (line < hl_.size()) colors = hl_[line];
        } else if (mode_) {
            mode_->highlight(ed_.document().lineText(line), colors);
        }
        slot.view = ects::layoutLine(layouter_, ed_.document(), line, style_, Point{0, 0}, hasComp ? &sp : nullptr,
                                     colors.empty() ? nullptr : &colors);
        slot.texDirty = true;
        setRows(line, (uint32_t)std::max<size_t>(1, slot.view->frag.lines.size()));
    }
    // a cached layout stays valid while its own text is unchanged, but edits
    // on earlier lines move its absolute offsets
    const size_t start = ed_.document().lineStart(line);
    if (slot.view->byteStart != start) {
        if (slot.view->compAt != SIZE_MAX) slot.view->compAt = slot.view->compAt - slot.view->byteStart + start;
        slot.view->byteStart = start;
        slot.view->invalidateTable();
    }
    slot.view->origin = Point{textLeft(), lineY(line)};
    return *slot.view;
}

std::optional<Rect> EditorView::caretRect(size_t offset, bool upstream) {
    const size_t line = ed_.document().lineOf(offset);
    const auto& v = view(line);
    // The caret table is BiDi-aware. A soft-break offset is in two rows (end of
    // one, start of the next): take the lower row unless the caret is upstream.
    const ects::LineView::VisualLine* row = nullptr;
    float x = 0.0f;
    for (const auto& vl : v.caretTable(ed_.document(), ed_.boundaries())) {
        auto it = std::lower_bound(vl.stops.begin(), vl.stops.end(), offset,
                                   [](const ects::LineView::Stop& s, size_t o) { return s.offset < o; });
        if (it != vl.stops.end() && it->offset == offset) {
            row = &vl;
            x = it->x;
            if (upstream) break;
        }
    }
    if (row) return Rect{v.origin.x + x - 0.75f, v.origin.y + row->centerY - pitch() * 0.42f, 1.5f, pitch() * 0.84f};
    if (auto r = v.caret(offset, 1.5f)) return Rect{r->x, r->y + r->h / 2 - pitch() * 0.42f, r->w, pitch() * 0.84f};
    return Rect{textLeft(), lineY(line) - pitch() * 0.42f, 1.5f, pitch() * 0.84f};
}

std::optional<Rect> EditorView::caretRectFor(const ec::Selection& s) {
    return caretRect(s.head, std::find(upstream_.begin(), upstream_.end(), s.head) != upstream_.end());
}

std::optional<SDL_FRect> EditorView::caretBox(size_t offset) {
    if (auto r = caretRect(offset, std::find(upstream_.begin(), upstream_.end(), offset) != upstream_.end())) return SDL_FRect{r->x, r->y, r->w, r->h};
    return std::nullopt;
}

EditorView::Hit EditorView::hitOffset(float x, float y) {
    const auto& d = ed_.document();
    if (y < lineTop(0)) return Hit{0, false};
    size_t line = lineAtRow((double)(y - rect_.y - kPadTop + scrollY_) / pitch());
    const auto& v = view(line);   // may correct the row count of this line
    const float top = lineTop(line), bottom = top + pitch() * (float)slots_[line].rows;
    if (y >= bottom && line + 1 == d.lineCount()) return Hit{d.length(), false};
    const Point p{x, std::clamp(y, top + 1.0f, bottom - 1.0f)};
    // typeset's hitTest picks the visual row; the offset is the grapheme
    // boundary on that row whose caret is nearest in x
    const auto h = inl::hitTest(v.frag, WritingMode::HorizontalTb, v.origin, p);
    if (!h) return Hit{x < textLeft() ? d.lineStart(line) : d.lineEnd(line), false};
    if (v.compU16Len && h->charIndex >= v.compU16Start && h->charIndex < v.compU16Start + v.compU16Len) return Hit{v.compAt, false};
    const auto& tbl = v.caretTable(d, ed_.boundaries());
    if (h->lineIndex >= tbl.size() || tbl[h->lineIndex].stops.empty()) return Hit{v.toDoc(h->charIndex), false};
    const auto& stops = tbl[h->lineIndex].stops;
    const float px = p.x - v.origin.x;
    size_t best = 0;
    for (size_t k = 1; k < stops.size(); ++k)
        if (std::fabs(stops[k].x - px) < std::fabs(stops[best].x - px)) best = k;
    const bool upstream = best + 1 == stops.size() && h->lineIndex + 1 < tbl.size();
    return Hit{stops[best].offset, upstream};
}

// ---- input --------------------------------------------------------------------

void EditorView::onTextInput(const char* t) {
    if (ed_.composition().active) ed_.commitComposition(t);
    else ed_.insertText(t);
}

void EditorView::onTextEditing(const char* text, int start, int length) {
    const std::string t = text ? text : "";
    if (t.empty()) {
        ed_.cancelComposition();
        return;
    }
    // SDL reports start / length in code points; editorcore wants bytes
    const size_t caret = cpToBytes(t, start < 0 ? t.size() : (size_t)start);
    const size_t selEnd = cpToBytes(t, (size_t)std::max(0, start) + (size_t)std::max(0, length));
    ed_.setComposition(t, caret, selEnd > caret ? selEnd - caret : 0);
}

void EditorView::moveVertical(int rows, bool extend) {
    const auto& d = ed_.document();
    std::vector<float> xs, ys;   // preferred x relative to the text origin (survives horizontal scroll), caret row centre
    for (const auto& s : ed_.selections()) {
        const auto c = caretRectFor(s);
        xs.push_back(!std::isnan(s.preferredX) ? s.preferredX : c->x + c->w / 2 - textLeft());
        ys.push_back(c->y + c->h / 2);
    }
    const float docTop = lineTop(0);
    const float docBottom = lineTop(d.lineCount() - 1) + pitch() * (float)slots_[d.lineCount() - 1].rows;
    std::vector<size_t> up;
    size_t i = 0;
    ed_.moveHeads(
        [&](const ec::Selection&) {
            const float x = xs[i], y = ys[i] + pitch() * (float)rows;
            ++i;
            if (y < docTop) return ec::TextPosition{0};
            if (y >= docBottom) return ec::TextPosition{d.length()};
            const Hit h = hitOffset(textLeft() + x, y);
            if (h.upstream) up.push_back(h.offset);
            return ec::TextPosition{h.offset};
        },
        extend, /*keepPreferredX*/ true);
    for (size_t k = 0; k < xs.size() && k < ed_.selections().size(); ++k) ed_.setPreferredX(k, xs[k]);
    upstream_ = std::move(up);
}

// Home / End with wrapping: to the edge of the caret's row first, then (pressed
// again at that edge) to the edge of the document line.
void EditorView::moveRowEdge(bool end, bool extend) {
    const auto& d = ed_.document();
    std::vector<size_t> up;
    ed_.moveHeads(
        [&](const ec::Selection& s) {
            const auto& v = view(d.lineOf(s.head));
            const auto c = caretRectFor(s);
            const auto& tbl = v.caretTable(d, ed_.boundaries());
            for (size_t r = 0; r < tbl.size(); ++r) {
                if (std::fabs(v.origin.y + tbl[r].centerY - (c->y + c->h / 2)) > pitch() / 2 || tbl[r].stops.empty()) continue;
                const size_t target = end ? tbl[r].stops.back().offset : tbl[r].stops.front().offset;
                if (target != s.head) {
                    if (end && r + 1 < tbl.size()) up.push_back(target);
                    return ec::TextPosition{target};
                }
                break;
            }
            return ec::TextPosition{end ? d.lineEnd(d.lineOf(s.head)) : d.lineStart(d.lineOf(s.head))};
        },
        extend, false);
    upstream_ = std::move(up);
}

bool EditorView::onKey(const SDL_KeyboardEvent& k) {
    if (ed_.composition().active) return true;   // the IME owns the keys while composing
    const bool ctrl = (k.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
    const bool shift = (k.mod & SDL_KMOD_SHIFT) != 0;
    const bool alt = (k.mod & SDL_KMOD_ALT) != 0;
    using ec::Direction;
    using ec::MoveUnit;
    const int page = std::max(1, (int)(rect_.h / pitch()) - 1);   // rows
    switch (k.key) {
        case SDLK_LEFT: ed_.moveLogical(ctrl ? MoveUnit::Word : MoveUnit::Grapheme, Direction::Backward, shift); return true;
        case SDLK_RIGHT: ed_.moveLogical(ctrl ? MoveUnit::Word : MoveUnit::Grapheme, Direction::Forward, shift); return true;
        case SDLK_UP:
            if (alt) ed_.moveLines(Direction::Backward);
            else if (ctrl && shift) ed_.addCursorsOnLines(-1);
            else if (ctrl) onWheel(0, 1);
            else moveVertical(-1, shift);
            return true;
        case SDLK_DOWN:
            if (alt) ed_.moveLines(Direction::Forward);
            else if (ctrl && shift) ed_.addCursorsOnLines(1);
            else if (ctrl) onWheel(0, -1);
            else moveVertical(1, shift);
            return true;
        case SDLK_PAGEUP: moveVertical(-page, shift); return true;
        case SDLK_PAGEDOWN: moveVertical(page, shift); return true;
        case SDLK_HOME:
            if (wrap_ && !ctrl) moveRowEdge(false, shift);
            else ed_.moveLogical(ctrl ? MoveUnit::Document : MoveUnit::LineEdge, Direction::Backward, shift);
            return true;
        case SDLK_END:
            if (wrap_ && !ctrl) moveRowEdge(true, shift);
            else ed_.moveLogical(ctrl ? MoveUnit::Document : MoveUnit::LineEdge, Direction::Forward, shift);
            return true;
        case SDLK_BACKSPACE: ed_.deleteBackward(ctrl ? ec::DeleteUnit::Word : ec::DeleteUnit::Grapheme); return true;
        case SDLK_DELETE: ed_.deleteForward(ctrl ? ec::DeleteUnit::Word : ec::DeleteUnit::Grapheme); return true;
        case SDLK_RETURN:
        case SDLK_KP_ENTER: ed_.insertNewline(); return true;
        case SDLK_TAB:
            if (shift) ed_.unindentLines(opts_.tabWidth);
            else if (std::any_of(ed_.selections().begin(), ed_.selections().end(),
                                 [&](const ec::Selection& s) {
                                     return !s.empty() && ed_.document().lineOf(s.start()) != ed_.document().lineOf(s.end());
                                 }))
                ed_.indentLines(opts_.tabWidth, !opts_.insertSpaces);
            else ed_.insertTab(opts_.insertSpaces, opts_.tabWidth);
            return true;
        case SDLK_ESCAPE:
            if (ed_.selections().size() > 1) ed_.collapseToPrimary();
            else ed_.setCursor(ed_.primary().head);
            return true;
        default: break;
    }
    if (!ctrl) return false;
    switch (k.key) {
        case SDLK_Z: shift ? ed_.redo() : ed_.undo(); return true;
        case SDLK_Y: ed_.redo(); return true;
        case SDLK_A: ed_.selectAll(); return true;
        case SDLK_D: ed_.selectNextOccurrence(); return true;
        case SDLK_L: ed_.selectLineAt(ed_.primary().head); return true;
        case SDLK_C: SDL_SetClipboardText(ed_.copy().c_str()); return true;
        case SDLK_X: SDL_SetClipboardText(ed_.cut().c_str()); return true;
        case SDLK_V:
            if (char* t = SDL_GetClipboardText()) {
                ed_.paste(t);
                SDL_free(t);
            }
            return true;
        case SDLK_K:
            if (shift) { ed_.deleteLines(); return true; }
            return false;
        case SDLK_RIGHTBRACKET: ed_.indentLines(opts_.tabWidth, !opts_.insertSpaces); return true;
        case SDLK_LEFTBRACKET: ed_.unindentLines(opts_.tabWidth); return true;
        default: return false;
    }
}

void EditorView::onMouseDown(float x, float y, int clicks, SDL_Keymod mod) {
    const Hit h = hitOffset(x, y);
    const size_t off = h.offset;
    if (clicks >= 3) ed_.selectLineAt(off);
    else if (clicks == 2) ed_.selectWordAt(off);
    else if (mod & SDL_KMOD_ALT) ed_.addSelection(ec::Selection(off));
    else if (mod & SDL_KMOD_SHIFT) ed_.setSelection(ed_.primary().anchor, off);
    else ed_.setCursor(off);
    if (h.upstream && clicks == 1) upstream_ = {off};
    dragging_ = clicks == 1 && !(mod & SDL_KMOD_ALT);
}

void EditorView::onMouseMove(float x, float y) {
    if (!dragging_) return;
    const Hit h = hitOffset(x, y);
    ed_.setSelection(ed_.primary().anchor, h.offset);
    if (h.upstream) upstream_ = {h.offset};
}

void EditorView::onMouseUp() { dragging_ = false; }

void EditorView::onWheel(float dx, float dy) {
    const float maxY = std::max(0.0f, pitch() * (float)rowsBefore(slots_.size()) - rect_.h * 0.5f);
    scrollY_ = std::clamp(scrollY_ - dy * pitch() * (float)opts_.wheelLines, 0.0f, maxY);
    if (dx != 0.0f && !wrap_) {
        const float nx = std::max(0.0f, scrollX_ + dx * 40.0f);
        if (nx != scrollX_) {
            scrollX_ = nx;
            invalidateAllTextures();
        }
    }
    revealPending_ = false;
    dirty_ = true;
}

void EditorView::setHighlights(std::vector<ec::Range> ranges) {
    highlights_ = std::move(ranges);
    dirty_ = true;
}

void EditorView::revealCaret() {
    const auto r = caretRectFor(ed_.primary());
    if (r->y < rect_.y + kPadTop) scrollY_ -= rect_.y + kPadTop - r->y;
    else if (r->y + r->h + kPadTop * 2 > rect_.y + rect_.h) scrollY_ += r->y + r->h + kPadTop * 2 - (rect_.y + rect_.h);
    scrollY_ = std::max(0.0f, scrollY_);
    if (!wrap_) {   // horizontal: keep the caret inside the text area
        const float textW = rect_.w - gutter_ - kPadLeft;
        const float x = r->x - textLeft();   // relative to the text origin
        float nx = scrollX_;
        if (x < nx) nx = std::max(0.0f, x - textW * 0.25f);
        else if (x > nx + textW - 8.0f) nx = x - textW * 0.75f;
        if (nx != scrollX_) {
            scrollX_ = nx;
            invalidateAllTextures();
        }
    }
    dirty_ = true;
}

void EditorView::setWrap(bool wrap) {
    if (wrap == wrap_) return;
    wrap_ = wrap;
    scrollX_ = 0.0f;
    for (size_t l = 0; l < slots_.size(); ++l) {
        slots_[l].view.reset();
        slots_[l].texDirty = true;
        slots_[l].rows = estimateRows(l);
    }
    prefixValid_ = 0;
    upstream_.clear();
    revealPending_ = true;
    dirty_ = true;
}

void EditorView::setOptions(const Options& o) {
    Options n = o;
    n.fontSize = std::clamp(n.fontSize, 8.0f, 48.0f);
    n.lineHeight = std::clamp(n.lineHeight, 1.0f, 3.0f);
    n.tabWidth = std::clamp(n.tabWidth, 1, 16);
    n.wheelLines = std::clamp(n.wheelLines, 1, 20);
    const bool relayout = n.fontSize != opts_.fontSize || n.lineHeight != opts_.lineHeight || n.tabWidth != opts_.tabWidth;
    const bool redraw = relayout || n.lineNumbers != opts_.lineNumbers || n.highlightLine != opts_.highlightLine;
    opts_ = n;
    ed_.options().autoIndent = n.autoIndent;
    ed_.options().coalesceTyping = n.coalesceTyping;
    if (!redraw) return;
    style_.size = n.fontSize;
    style_.lineHeight = n.lineHeight;
    style_.tabWidth = n.tabWidth;
    numberStyle_.size = n.fontSize * 0.8f;
    for (auto& [num, tex] : numbers_) SDL_DestroyTexture(tex);
    numbers_.clear();
    if (relayout) {
        for (size_t l = 0; l < slots_.size(); ++l) {
            slots_[l].view.reset();
            slots_[l].texDirty = true;
            slots_[l].rows = estimateRows(l);
        }
        prefixValid_ = 0;
        upstream_.clear();
        revealPending_ = true;
    }
    dirty_ = true;
}

void EditorView::setLanguage(const std::string& lang) {
    if (lang == lang_) return;
    lang_ = lang;
    hl_.clear();
    hlVersion_ = UINT64_MAX;
    for (auto& sl : slots_) {
        sl.view.reset();
        sl.texDirty = true;
    }
    dirty_ = true;
}

uint64_t EditorView::hashSpans(const std::vector<ects::ColorSpan>& v) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](uint64_t x) { h = (h ^ x) * 1099511628211ull; };
    for (const auto& s : v) {
        mix(s.from);
        mix(s.to);
        mix(((uint64_t)s.color.r << 24) | ((uint64_t)s.color.g << 16) | ((uint64_t)s.color.b << 8) | s.color.a);
    }
    return h;
}

// Above this size a whole-document lexing takes tens of milliseconds: wait for a pause in typing, and keep
// the old colours of the lines that did not change meanwhile. Beyond kHighlightMax there is no colouring.
constexpr size_t kHighlightLarge = 256u << 10;
constexpr size_t kHighlightMax = 8u << 20;
constexpr uint64_t kHighlightPauseMs = 200;

bool EditorView::hlLarge() const { return ed_.document().length() > kHighlightLarge; }

bool EditorView::highlightDue() const {
    return !lang_.empty() && hlVersion_ != ed_.document().version() && hlLarge() &&
           SDL_GetTicks() - hlEditTick_ >= kHighlightPauseMs;
}

void EditorView::rehighlight() {
    const auto& d = ed_.document();
    hlVersion_ = d.version();
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<typeset::md::HighlightSpan> spans;
    hl_.assign(d.lineCount(), {});
    if (d.length() > kHighlightMax || !typeset::md::highlightCode(d.text(), lang_, spans)) return;
    size_t line = 0;
    for (const auto& s : spans) {
        const auto look = typeset::md::tokenAppearance(s.cls);
        if (!look.hasColor) continue;
        // a token may run over several lines (a block comment): cut it at each line's end
        size_t at = s.begin;
        while (at < s.end) {
            while (line + 1 < d.lineCount() && d.lineStart(line + 1) <= at) ++line;
            const size_t start = d.lineStart(line);
            const size_t lineEnd = start + d.lineText(line).size();
            const size_t to = std::min(s.end, lineEnd);
            if (to > at) hl_[line].push_back(ects::ColorSpan{at - start, to - start, look.color});
            if (line + 1 >= d.lineCount()) break;
            at = std::max(to, d.lineStart(line + 1));
        }
    }
    hlMs_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

void EditorView::setMode(const ects::Mode* mode) {
    mode_ = mode;
    for (auto& sl : slots_) {
        sl.view.reset();
        sl.texDirty = true;
    }
    dirty_ = true;
}

size_t EditorView::firstVisibleLine() const {
    auto* self = const_cast<EditorView*>(this);   // the row prefix is a lazily filled cache
    return self->lineAtRow((double)(scrollY_ - kPadTop) / pitch() + 0.5);
}

float EditorView::caretFraction() {
    if (rect_.h <= 0) return 0.5f;
    const auto c = caretRectFor(ed_.primary());
    return (c->y + c->h / 2 - rect_.y) / rect_.h;
}

size_t EditorView::caretLine() const { return ed_.document().lineOf(ed_.primary().head); }

size_t EditorView::caretColumn() const {
    const auto& d = ed_.document();
    const size_t head = ed_.primary().head;
    size_t col = 0;
    for (size_t o = d.lineStart(d.lineOf(head)); o < head; o = ed_.boundaries().nextGrapheme(d, o)) ++col;
    return col;
}

// ---- drawing ------------------------------------------------------------------

void EditorView::rasterLine(size_t line, Slot& s, float a, float b) {
    const auto& v = view(line);
    const float wPt = rect_.w - gutter_;
    dl::DisplayList page;
    page.page = Size{wPt, b - a};
    inl::emitParagraph(page, v.frag, WritingMode::HorizontalTb, Point{kPadLeft - scrollX_, pitch() * 0.5f - a});
    backend::RasterOptions ro;
    ro.dpi = 72.0f * density_;
    ro.background = Color{0, 0, 0, 0};
    const backend::Bitmap bmp = raster_.render(page, ro);
    if (s.tex) {
        float tw = 0, th = 0;
        SDL_GetTextureSize(s.tex, &tw, &th);
        if ((int)tw != bmp.width || (int)th != bmp.height) {
            SDL_DestroyTexture(s.tex);
            s.tex = nullptr;
        }
    }
    if (!s.tex) {
        s.tex = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, bmp.width, bmp.height);
        SDL_SetTextureBlendMode(s.tex, SDL_BLENDMODE_BLEND);
    }
    SDL_UpdateTexture(s.tex, nullptr, bmp.argb.data(), bmp.width * 4);
    s.texA = a;
    s.texB = b;
    s.texDirty = false;
    ++rasterised_;
}

SDL_Texture* EditorView::numberTexture(size_t number) {
    auto it = numbers_.find(number);
    if (it != numbers_.end()) return it->second;
    if (numbers_.size() > 4000) {
        for (auto& [n, t] : numbers_) SDL_DestroyTexture(t);
        numbers_.clear();
    }
    const std::string s = std::to_string(number);
    ParagraphStyle ps;
    ps.align = Align::End;
    const inl::Paragraph p = inl::Paragraph::plain(std::u16string(s.begin(), s.end()), numberStyle_, ps);
    const auto frag = layouter_.layout(p, WritingMode::HorizontalTb, inl::ConstantLineShape(gutter_ - 8.0f));
    dl::DisplayList page;
    page.page = Size{gutter_, pitch()};
    inl::emitParagraph(page, frag, WritingMode::HorizontalTb, Point{0.0f, pitch() * 0.5f});
    backend::RasterOptions ro;
    ro.dpi = 72.0f * density_;
    ro.background = Color{0, 0, 0, 0};
    const backend::Bitmap bmp = raster_.render(page, ro);
    SDL_Texture* t = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, bmp.width, bmp.height);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_UpdateTexture(t, nullptr, bmp.argb.data(), bmp.width * 4);
    numbers_[number] = t;
    return t;
}

void EditorView::dropFarTextures(size_t first, size_t last) {
    // keep memory bounded: textures of lines far from the viewport are released
    const size_t margin = 200;
    for (size_t i = 0; i < slots_.size(); ++i) {
        if (i + margin >= first && i <= last + margin) continue;
        if (slots_[i].tex) {
            SDL_DestroyTexture(slots_[i].tex);
            slots_[i].tex = nullptr;
            slots_[i].texDirty = true;
        }
    }
}

size_t EditorView::draw() {
    const size_t before = rasterised_;
    const auto& d = ed_.document();
    if (highlightDue()) rehighlight();
    if (slots_.size() != d.lineCount()) slots_.resize(d.lineCount());
    // gutter width follows the number of digits
    const float digits = (float)std::to_string(d.lineCount()).size();
    const float g = opts_.lineNumbers ? std::max(3.0f, digits) * opts_.fontSize * 0.62f + 16.0f : 4.0f;
    if (std::fabs(g - gutter_) > 0.5f) {
        gutter_ = g;
        for (auto& [n, t] : numbers_) SDL_DestroyTexture(t);
        numbers_.clear();
        invalidateAllTextures();
    }
    if (revealPending_) {
        revealPending_ = false;
        revealCaret();
    }
    const float dn = density_;
    SDL_Rect clip{(int)(rect_.x * dn), (int)(rect_.y * dn), (int)std::ceil(rect_.w * dn), (int)std::ceil(rect_.h * dn)};
    SDL_SetRenderClipRect(ren_, &clip);
    SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_BLEND);
    fill(ren_, rect_.x, rect_.y, rect_.w, rect_.h, dn, 253, 253, 250, 255);
    fill(ren_, rect_.x, rect_.y, gutter_, rect_.h, dn, 243, 243, 239, 255);

    // visible lines; laying them out may correct estimated row counts (and the
    // scroll position for lines above), so settle that before drawing anything
    size_t first = 0, last = 0;
    for (int pass = 0; pass < 4; ++pass) {
        const float before = scrollY_;
        first = lineAtRow((double)(scrollY_ - kPadTop) / pitch());
        last = first;
        while (last < d.lineCount() && lineTop(last) < rect_.y + rect_.h) view(last++);
        if (scrollY_ == before) break;
    }
    const float textX0 = rect_.x + gutter_;   // left edge of the text area
    const SDL_Rect textClip{(int)(textX0 * dn), clip.y, (int)std::ceil((rect_.w - gutter_) * dn), clip.h};
    auto rowBand = [&](size_t li, const Rect& rc) {   // top of the row a rect sits on
        const float top = lineTop(li);
        return top + std::floor((rc.y + rc.h / 2 - top) / pitch()) * pitch();
    };

    // current row band(s)
    for (const auto& s : ed_.selections()) {
        if (!opts_.highlightLine) break;
        const size_t li = d.lineOf(s.head);
        if (li < first || li >= last) continue;
        const auto c = caretRectFor(s);
        fill(ren_, textX0, rowBand(li, *c), rect_.w - gutter_, pitch(), dn, 238, 243, 252, 255);
    }
    SDL_SetRenderClipRect(ren_, &textClip);
    // search hits
    for (auto it = std::lower_bound(highlights_.begin(), highlights_.end(), d.lineStart(first),
                                    [](const ec::Range& r, size_t o) { return r.end <= o; });
         it != highlights_.end() && it->start < (last < d.lineCount() ? d.lineStart(last) : d.length() + 1); ++it) {
        for (size_t li = std::max(first, d.lineOf(it->start)); li <= d.lineOf(it->end) && li < last; ++li) {
            for (const auto& rc : view(li).rects(it->start, it->end))
                fill(ren_, rc.x, rowBand(li, rc) + 2, rc.w, pitch() - 4, dn, 255, 214, 102, 150);
        }
    }
    // selections
    for (const auto& s : ed_.selections()) {
        if (s.empty()) continue;
        const auto r = s.range();
        const size_t l0 = std::max(first, d.lineOf(r.start)), l1 = std::min(last ? last - 1 : 0, d.lineOf(r.end));
        for (size_t li = l0; li <= l1 && li < last; ++li) {
            const auto& v = view(li);
            auto rects = v.rects(r.start, r.end);
            if (r.end > d.lineEnd(li)) {   // the selection includes this line's break
                const auto c = caretRect(d.lineEnd(li));
                rects.push_back(Rect{c->x, c->y, opts_.fontSize * 0.4f, c->h});
            }
            for (const auto& rc : rects) fill(ren_, rc.x, rowBand(li, rc), rc.w, pitch(), dn, 120, 170, 245, 110);
        }
    }
    // text: one texture per line, re-rasterised only when dirty; a line taller
    // than a texture may be is rasterised as the visible slice
    const float margin = pitch();
    for (size_t li = first; li < last; ++li) {
        Slot& s = slots_[li];
        view(li);
        const float top = lineTop(li);
        const float h = pitch() * (float)s.rows;
        float a = 0.0f, b = h;
        if (h * dn > 8000.0f) {
            a = std::max(0.0f, rect_.y - top - margin);
            b = std::min(h, rect_.y + rect_.h - top + margin);
            if (s.tex && !s.texDirty && (a < s.texA || b > s.texB)) s.texDirty = true;
            if (s.tex && !s.texDirty) a = s.texA, b = s.texB;
            else a = std::max(0.0f, a - 400.0f), b = std::min(h, b + 400.0f);
        }
        if (!s.tex || s.texDirty) rasterLine(li, s, a, b);
        float tw = 0, th = 0;
        SDL_GetTextureSize(s.tex, &tw, &th);
        const SDL_FRect dst{textX0 * dn, std::round((top + s.texA) * dn), tw, th};
        SDL_RenderTexture(ren_, s.tex, nullptr, &dst);
    }
    // carets
    const auto& comp = ed_.composition();
    for (size_t i = 0; i < ed_.selections().size(); ++i) {
        const auto& s = ed_.selections()[i];
        const size_t li = d.lineOf(s.head);
        std::optional<Rect> c;
        if (comp.active && i == ed_.primaryIndex()) {
            const auto& v = view(li);
            if (auto r = inl::caretRect(v.frag, WritingMode::HorizontalTb, v.origin, v.compU16Start + v.compCaretU16, 0, 1.5f))
                c = Rect{r->x, r->y + r->h / 2 - pitch() * 0.42f, r->w, pitch() * 0.84f};
        }
        if (!c) c = caretRectFor(s);
        if (i == ed_.primaryIndex()) imeArea_ = SDL_Rect{(int)c->x, (int)c->y, 1, (int)c->h};
        if (li < first || li >= last) continue;
        const bool primary = i == ed_.primaryIndex();
        fill(ren_, c->x, c->y, c->w, c->h, dn, primary ? 20 : 200, primary ? 20 : 60, primary ? 20 : 60, 255);
    }
    // gutter numbers (on the first row of each line)
    SDL_SetRenderClipRect(ren_, &clip);
    for (size_t li = first; opts_.lineNumbers && li < last; ++li) {
        SDL_Texture* t = numberTexture(li + 1);
        float tw = 0, th = 0;
        SDL_GetTextureSize(t, &tw, &th);
        const SDL_FRect dst{rect_.x * dn, std::round(lineTop(li) * dn), tw, th};
        SDL_RenderTexture(ren_, t, nullptr, &dst);
    }
    SDL_SetRenderClipRect(ren_, nullptr);
    dropFarTextures(first, last);
    dirty_ = false;
    return rasterised_ - before;
}

}  // namespace kakupad
