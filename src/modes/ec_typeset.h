// Adapter: one editorcore document line -> one jtypeset paragraph.
// editorcore speaks UTF-8 byte offsets within the document; typeset::inl
// speaks UTF-16 indices within the paragraph. This keeps the two index
// spaces apart and snaps typeset answers back to grapheme boundaries.
#pragma once
#include <optional>
#include <string>
#include <vector>

#include "ec/boundaries.h"
#include "ec/document.h"
#include "ec_mode.h"
#include "typeset/inl/paragraph.hpp"

namespace ects {

struct LineStyle {
    std::vector<std::string> family;
    float size = 14.0f;
    float lineHeight = 1.5f;      // times the size
    float wrapWidth = 0.0f;       // 0 = no wrapping
    int tabWidth = 4;
    /// Code mode: the adapter expands tabs itself (keeping an exact index map),
    /// the paragraph is LTR, and JLReq punctuation squeezing / CJK-Latin gaps
    /// are off so every grapheme boundary has its own caret x.
    /// Prose mode: jtypeset defaults (JLReq spacing, Auto direction, tabs to typeset).
    bool code = true;
};

/// Text shown in a line but not part of the document (IME preedit).
struct Splice {
    size_t at = 0;          // document offset where it appears
    std::string text;       // UTF-8
    size_t caret = 0;       // caret inside text (bytes)
    size_t selLength = 0;   // clause the IME is converting, after the caret (bytes): thick underline
};

struct LineView {
    size_t line = 0;
    size_t byteStart = 0;               // document offset of the line start (refresh when earlier lines change)
    std::string utf8;                    // line content without the break
    std::u16string u16;
    std::vector<uint32_t> byteToU16;     // size utf8.size()+1 (continuation bytes map to their scalar)
    std::vector<uint32_t> u16ToByte;     // size u16.size()+1 (low surrogate maps to its scalar)
    typeset::inl::ParagraphFragment frag;
    typeset::Point origin;               // first line origin (left, centre line y)
    // splice (preedit) occupying paragraph indices [compU16Start, compU16Start+compU16Len)
    size_t compAt = SIZE_MAX;            // document offset of the splice
    size_t compU16Start = 0, compU16Len = 0, compCaretU16 = 0;

    /// paragraph index of a document offset (an offset at the splice point maps before it)
    size_t toU16(size_t docOffset) const {
        const size_t u = byteToU16[docOffset - byteStart];
        return docOffset > compAt ? u + compU16Len : u;
    }
    /// document offset of a paragraph index (indices inside the splice map to the splice point)
    size_t toDoc(size_t u16Index) const {
        if (compU16Len && u16Index > compU16Start) {
            if (u16Index < compU16Start + compU16Len) return compAt;
            u16Index -= compU16Len;
        }
        return byteStart + u16ToByte[u16Index];
    }

    /// Caret stops of one visual line, built in O(glyphs) from charBoxes:
    /// every grapheme boundary on the line with the x of its caret.
    struct Stop { size_t offset; float x; };
    struct VisualLine { float centerY; std::vector<Stop> stops; };
    const std::vector<VisualLine>& caretTable(const ec::Document& doc, const ec::ITextBoundaries& b) const;

    /// caret rectangle for a document offset on this line
    std::optional<typeset::Rect> caret(size_t docOffset, float thickness = 1.0f) const;
    /// point -> document offset, snapped to a grapheme boundary
    std::optional<size_t> hit(const ec::Document& doc, const ec::ITextBoundaries& b, typeset::Point p) const;
    /// selection rectangles for [from, to) clipped to this line
    std::vector<typeset::Rect> rects(size_t from, size_t to) const;
    /// drop the caret table (it stores document offsets; call after byteStart moves)
    void invalidateTable() { tableBuilt_ = false; table_.clear(); }

private:
    mutable std::vector<VisualLine> table_;   // relative to origin (x - origin.x, y - origin.y)
    mutable bool tableBuilt_ = false;
};

LineView layoutLine(typeset::inl::ParagraphLayouter& layouter, const ec::Document& doc, size_t line,
                    const LineStyle& style, typeset::Point origin, const Splice* splice = nullptr,
                    const std::vector<ColorSpan>* colors = nullptr);

}  // namespace ects
