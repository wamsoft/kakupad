#include "ec_typeset.h"

#include <algorithm>
#include <cmath>

#include "ec/utf8.h"

namespace ects {
using namespace typeset;

LineView layoutLine(inl::ParagraphLayouter& layouter, const ec::Document& doc, size_t line, const LineStyle& st,
                    Point origin, const Splice* splice,
                    const std::vector<ColorSpan>* colors) {
    LineView v;
    v.line = line;
    v.byteStart = doc.lineStart(line);
    v.utf8 = doc.lineText(line);
    v.byteToU16.assign(v.utf8.size() + 1, 0);
    for (size_t i = 0; i < v.utf8.size();) {
        size_t len = 1;
        const uint32_t cp = ec::utf8::decode(v.utf8, i, len);
        const uint32_t u = (uint32_t)v.u16.size();
        for (size_t k = 0; k < len; ++k) v.byteToU16[i + k] = u;
        if (cp == '\t' && st.code) {
            // expand to the next tab stop (columns counted in UTF-16 units)
            const size_t n = (size_t)st.tabWidth - (v.u16.size() % (size_t)st.tabWidth);
            v.u16.append(n, u' ');
            v.u16ToByte.insert(v.u16ToByte.end(), n, (uint32_t)i);
        } else if (cp >= 0x10000) {
            v.u16.push_back((char16_t)(0xD800 + ((cp - 0x10000) >> 10)));
            v.u16.push_back((char16_t)(0xDC00 + ((cp - 0x10000) & 0x3FF)));
            v.u16ToByte.push_back((uint32_t)i);
            v.u16ToByte.push_back((uint32_t)i);
        } else {
            v.u16.push_back((char16_t)cp);
            v.u16ToByte.push_back((uint32_t)i);
        }
        i += len;
    }
    v.byteToU16[v.utf8.size()] = (uint32_t)v.u16.size();
    v.u16ToByte.push_back((uint32_t)v.utf8.size());

    TextStyle ts;
    ts.font.family = st.family;
    ts.size = st.size;
    ParagraphStyle ps;
    ps.align = Align::Start;
    ps.lineBreak.justify = false;
    ps.tabWidth = st.tabWidth;
    if (st.code) {
        ps.direction = Direction::Ltr;
        ps.preserveSpaces = true;
        ps.spacing.punctuationSpacing = false;
        ps.spacing.latinGap = false;
        ps.spacing.kanjiSkipStretch = 0.0f;
        ps.lineBreak.strategy = LineBreakStrategy::Greedy;
    } else {
        ps.direction = Direction::Auto;
        ps.preserveSpaces = true;
    }
    ps.lineHeight = st.lineHeight;
    inl::Paragraph para;
    para.style = ps;
    // one style id per UTF-16 unit of the line: 0 = base, then one per colour span
    std::vector<TextStyle> styles{ts};
    std::vector<uint16_t> ids(v.u16.size(), 0);
    if (colors) {
        for (const auto& c : *colors) {
            if (c.from >= c.to || c.from >= v.utf8.size()) continue;
            TextStyle cs = ts;
            cs.fill = c.color;
            styles.push_back(cs);
            const size_t a = v.byteToU16[c.from], b = v.byteToU16[std::min(c.to, v.utf8.size())];
            for (size_t u = a; u < b; ++u) ids[u] = (uint16_t)(styles.size() - 1);
        }
    }
    std::u16string text = v.u16;
    if (splice && splice->at >= v.byteStart && splice->at <= v.byteStart + v.utf8.size() && !splice->text.empty()) {
        // the preedit is spliced in: underlined, the clause being converted with a thick underline
        v.compAt = splice->at;
        v.compU16Start = v.byteToU16[splice->at - v.byteStart];
        const std::u16string comp = ec::utf8::toUtf16(splice->text);
        v.compU16Len = comp.size();
        v.compCaretU16 = ec::utf8::utf16Length(std::string_view(splice->text).substr(0, splice->caret));
        TextStyle us = ts;
        us.underline = TextDecoration{};
        TextStyle thick = ts;
        thick.underline = TextDecoration{};
        thick.underline->thickness = ts.size * 0.12f;
        styles.push_back(us);
        const uint16_t usId = (uint16_t)(styles.size() - 1);
        styles.push_back(thick);
        const uint16_t thickId = (uint16_t)(styles.size() - 1);
        const size_t selEnd = std::min(splice->text.size(), splice->caret + splice->selLength);
        const size_t a = v.compCaretU16;
        const size_t b = ec::utf8::utf16Length(std::string_view(splice->text).substr(0, selEnd));
        std::vector<uint16_t> compIds(comp.size(), usId);
        if (splice->selLength && b > a)
            for (size_t u = a; u < b && u < comp.size(); ++u) compIds[u] = thickId;
        text.insert(v.compU16Start, comp);
        ids.insert(ids.begin() + (ptrdiff_t)v.compU16Start, compIds.begin(), compIds.end());
    }
    for (size_t i = 0; i < text.size();) {
        size_t j = i + 1;
        while (j < text.size() && ids[j] == ids[i]) ++j;
        para.runs.push_back(inl::InlineRun{text.substr(i, j - i), styles[ids[i]]});
        i = j;
    }
    if (para.runs.empty()) para.runs.push_back(inl::InlineRun{std::u16string(), ts});
    const inl::ConstantLineShape shape(st.wrapWidth > 0 ? st.wrapWidth : 1.0e7f);
    v.frag = layouter.layout(para, WritingMode::HorizontalTb, shape);
    v.origin = origin;
    return v;
}

std::optional<Rect> LineView::caret(size_t docOffset, float thickness) const {
    return inl::caretRect(frag, WritingMode::HorizontalTb, origin, toU16(docOffset), 0, thickness);
}

const std::vector<LineView::VisualLine>& LineView::caretTable(const ec::Document& doc,
                                                              const ec::ITextBoundaries& b) const {
    if (tableBuilt_) return table_;
    tableBuilt_ = true;
    table_.clear();
    const WritingMode wm = WritingMode::HorizontalTb;
    const Point zero{0.0f, 0.0f};
    for (size_t li = 0; li < frag.lines.size(); ++li) {
        const auto boxes = inl::charBoxes(frag, wm, li);   // visual order
        const Point lo = inl::lineOriginOf(frag, wm, zero, li);
        VisualLine vl;
        vl.centerY = lo.y;
        // logical index -> caret x: a character's caret is at its logical start
        // edge (left in LTR runs, right in RTL runs; a box is RTL when its
        // visual right neighbour has a smaller index)
        std::vector<std::pair<size_t, float>> starts, ends;
        for (size_t k = 0; k < boxes.size(); ++k) {
            const Rect r = boxes[k].rect(wm, lo);
            const size_t ci = boxes[k].charIndex;
            bool rtl = false;
            if (k + 1 < boxes.size() && boxes[k + 1].charIndex != ci) rtl = boxes[k + 1].charIndex < ci;
            else if (k > 0 && boxes[k - 1].charIndex != ci) rtl = boxes[k - 1].charIndex > ci;
            starts.push_back({ci, rtl ? r.right() : r.x});
            ends.push_back({ci, rtl ? r.x : r.right()});
        }
        std::sort(starts.begin(), starts.end(), [](auto& p, auto& q) { return p.first < q.first; });
        auto xOfStart = [&](size_t u) -> const float* {
            auto it = std::lower_bound(starts.begin(), starts.end(), u, [](auto& p, size_t v) { return p.first < v; });
            return it != starts.end() && it->first == u ? &it->second : nullptr;
        };
        const auto& L = frag.lines[li];
        const size_t uEnd = std::min(L.charEnd, u16.size() + compU16Len);
        // walk the line's grapheme boundaries in document order
        const size_t from = toDoc(L.charStart);
        const size_t to = std::min(toDoc(uEnd), byteStart + utf8.size());
        for (size_t off = from;;) {
            const size_t u = toU16(off);
            if (const float* x = xOfStart(u)) {
                vl.stops.push_back({off, *x});
            } else {
                // no character starts here (line end, or a cluster's glyph went
                // to an earlier index): use the end edge of the logically
                // previous character
                const std::pair<size_t, float>* best = nullptr;
                for (const auto& e : ends)
                    if (e.first < u && (!best || e.first > best->first)) best = &e;
                if (best) vl.stops.push_back({off, best->second});
            }
            if (off >= to) break;
            off = b.nextGrapheme(doc, off);
        }
        table_.push_back(std::move(vl));
    }
    return table_;
}

std::optional<size_t> LineView::hit(const ec::Document& doc, const ec::ITextBoundaries& b, Point p) const {
    // typeset's hitTest picks the visual line; the offset is the grapheme
    // boundary whose caret is nearest in x on that line. This does not rely
    // on per-glyph boxes (colour emoji boxes overlap their neighbours) nor on
    // the before/after half (which assumes LTR glyph order).
    const auto h = inl::hitTest(frag, WritingMode::HorizontalTb, origin, p);
    if (!h) return std::nullopt;
    if (compU16Len && h->charIndex >= compU16Start && h->charIndex < compU16Start + compU16Len) return compAt;
    const auto& tbl = caretTable(doc, b);
    if (h->lineIndex >= tbl.size() || tbl[h->lineIndex].stops.empty()) return toDoc(h->charIndex);
    const float px = p.x - origin.x;
    const Stop* best = nullptr;
    for (const auto& s : tbl[h->lineIndex].stops)
        if (!best || std::fabs(s.x - px) < std::fabs(best->x - px)) best = &s;
    return best->offset;
}

std::vector<Rect> LineView::rects(size_t from, size_t to) const {
    const size_t lineEnd = byteStart + utf8.size();
    from = std::max(from, byteStart);
    to = std::min(to, lineEnd);
    if (from >= to) return {};
    return inl::rectsFor(frag, WritingMode::HorizontalTb, origin, toU16(from), toU16(to));
}

}  // namespace ects
