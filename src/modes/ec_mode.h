// Document modes: what a kind of document means for the editor.
//
// A mode decides three things (only the first two exist so far):
//   1. colouring in the edit view   highlight(): colour spans per document line.
//                                   The edit view itself stays "beta-gumi" (no
//                                   punctuation squeezing) whatever the mode.
//   2. the preview                  split() groups document lines into blocks,
//                                   build() turns one block into a typeset
//                                   paragraph plus a source map.
//   3. input helpers                (not yet: list continuation, auto indent ...)
//
// Source map: every UTF-16 unit of a block's paragraph text maps back to a byte
// offset in the document, relative to the start of the block's first line.
// Markup that does not appear in the preview (ruby brackets, emphasis marks)
// has no UTF-16 unit; going from the document to the preview, such bytes map
// to the next visible character. This is what lets the preview follow the
// caret and a click in the preview put the caret back into the source.
//
// split() must be local: a block boundary may depend on the lines in the
// range only. Modes whose blocks depend on distant context (fenced code in
// Markdown) will need a "resync" hook; the preview asks the mode to re-split
// exactly the lines of the blocks an edit touched.
#pragma once

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "ec/document.h"
#include "typeset/block/block.hpp"
#include "typeset/inl/paragraph.hpp"
#include "typeset/notation/notation.hpp"
#include "typeset/writing_mode.hpp"

namespace ects {

/// Colour for bytes [from, to) of one document line (offsets relative to the line start).
struct ColorSpan {
    size_t from = 0, to = 0;
    typeset::Color color;
};

/// Document lines [firstLine, firstLine + lineCount) forming one preview block.
struct BlockSpan {
    size_t firstLine = 0;
    size_t lineCount = 1;
};

struct PreviewSettings {
    std::vector<std::string> family;
    float size = 16.0f;
    std::string language = "ja";        // the document's language (also jtypeset's default)
    std::string latinLanguage = "en";   // language given automatically to runs of Latin letters; empty = off
    bool verticalQuotes = true;         // vertical: “ ” in Japanese runs are set as 〝 〟 (the document is not changed)
    int tcyDigits = 2;                  // vertical: runs of up to this many half-width digits are set tate-chu-yoko (0 = off, max 4)
    int uprightCapitals = 0;            // vertical: abbreviations of up to this many capitals (PDF, OS) stand upright letter
                                        // by letter instead of turning sideways (0 = off, max 6)
    typeset::WritingMode wm = typeset::WritingMode::HorizontalTb;
};

/// A UTF-16 range of a block's text set in a language other than the document's (empty: the document's).
using LanguageSpan = typeset::notation::LanguageSpan;

struct PreviewBlock {
    BlockSpan span;
    typeset::inl::Paragraph para;
    std::u16string text;               // para.text(), kept for the source map
    std::vector<uint32_t> u16ToByte;   // size text.size() + 1; byte offsets from lineStart(span.firstLine)
    bool blank = false;                // spacing only (an empty line)
    bool hidden = false;               // a line of notes only (［＃改ページ］ ［＃ここから２字下げ］): takes no space
    std::vector<LanguageSpan> languages;   // from ［＃言語 xx］ notation; sorted, disjoint
    std::vector<typeset::notation::StyleSpan> styles;   // bold / italic / sideline from the notes
    int headingLevel = 0;              // ［＃大見出し］ 1, 中 2, 小 3; 0 = not a heading
    typeset::block::BreakKind breakBefore = typeset::block::BreakKind::Auto;   // ［＃改ページ］ ［＃改段］ (pages only)
    float endIndent = 0.0f;            // pt kept free at the line end (［＃地からN字上げ］), with para aligned to the end

    /// UTF-16 index of the first visible character at or after relByte (markup maps forward).
    size_t toU16(size_t relByte) const;
    /// Byte offset (relative to the block start) of UTF-16 index u.
    size_t toByte(size_t u) const { return u16ToByte[std::min(u, u16ToByte.size() - 1)]; }
};

class Mode {
public:
    virtual ~Mode() = default;
    virtual std::string id() const = 0;
    virtual std::string label() const = 0;

    /// Colour spans for one line of the edit view (appended to out, sorted, disjoint).
    virtual void highlight(std::string_view line, std::vector<ColorSpan>& out) const {
        (void)line;
        (void)out;
    }

    virtual bool hasPreview() const { return false; }
    /// What a line's preview depends on besides its own text (prose: the ［＃ここから…］ notes above it). A block
    /// built when this was different must be built again. 0 when nothing.
    virtual uint64_t contextKey(const ec::Document& doc, size_t line) const {
        (void)doc;
        (void)line;
        return 0;
    }
    /// The preview is the whole document set by the host (Markdown: jtypeset's converter), not split() / build().
    virtual bool wholeDocumentPreview() const { return false; }
    /// Group lines [fromLine, toLine) into blocks covering exactly that range. Default: one block per line.
    virtual std::vector<BlockSpan> split(const ec::Document& doc, size_t fromLine, size_t toLine) const;
    virtual PreviewBlock build(const ec::Document& doc, BlockSpan span, const PreviewSettings& s) const;
};

/// Program text: no preview, no colouring yet.
std::unique_ptr<Mode> makeCodeMode();

/// Markdown. The preview is the whole document, set by jtypeset's Markdown converter in the host
/// (wholeDocumentPreview). The mode colours the edit view line by line: headings, list markers, quotes,
/// fences, code spans, emphasis marks, links, HTML comments and the front matter fence. Lines inside a fenced
/// code block are not known to a single line, so they are coloured like any other line.
std::unique_ptr<Mode> makeMarkdownMode();

/// Japanese prose. One document line is one paragraph; an empty line is a blank block.
/// Preview: JLReq composition (punctuation squeezing, kinsoku, justification,
/// Japanese-Latin spacing), horizontal or vertical. The notation is jtypeset's
/// (typeset/notation, docs/text-notation.md): ruby ｜親文字《るび》 and 漢字《かんじ》,
/// emphasis 《《傍点》》, the escape ｜《, Aozora Bunko notes ［＃…］ (headings, emphasis and sidelines,
/// indents, end alignment, page breaks, bold, tate-chu-yoko …) and the language notes ［＃言語 xx］.
/// Notes spanning lines (［＃ここから２字下げ］ … ［＃ここで字下げ終わり］) carry over to the lines below.
/// In vertical writing, runs of one or two half-width digits (PreviewSettings::tcyDigits) and !? / !! / ?!
/// are set upright (tate-chu-yoko); short capital abbreviations can stand upright (PreviewSettings::uprightCapitals).
/// Runs of Latin letters (with the spaces, digits and quotes between and around them) are
/// given PreviewSettings::latinLanguage unless the notation already set their language.
/// In vertical writing, “ ” in Japanese runs are shown as 〝 〟 (PreviewSettings::verticalQuotes); quotes
/// around a Latin run stay and turn sideways with it.
std::unique_ptr<Mode> makeProseMode();

/// The language runs of a parsed block: the notation's spans plus the automatic Latin ones,
/// covering [0, text.size()) in order. Runs in the document's language carry an empty language.
std::vector<LanguageSpan> languageRuns(const PreviewBlock& b, const std::string& latinLanguage);

/// Parse one prose line (exposed for tests). Fills text / u16ToByte / annotations / languages / styles and the
/// line's role of the block. In vertical writing, runs of 1..tcyDigits half-width digits become tate-chu-yoko.
/// `state` is the notes open at the line start (［＃ここから…］); it is left as they are at the line end.
void parseProseLine(std::string_view line, bool vertical, PreviewBlock& out, std::vector<ColorSpan>* spans = nullptr,
                    int tcyDigits = 2, typeset::notation::State* state = nullptr);

/// Abbreviations to set upright in vertical writing: runs of 1..maxLetters capital letters (A-Z) that are not
/// part of a longer word or of an English phrase (no ASCII letter or digit next to them, even across spaces).
/// Sorted UTF-16 ranges [start, end) of b.text, outside tate-chu-yoko and ruby.
std::vector<std::pair<size_t, size_t>> uprightAbbreviations(const PreviewBlock& b, int maxLetters);

}  // namespace ects
