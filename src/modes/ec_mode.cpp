#include "ec_mode.h"

#include <algorithm>
#include <cctype>
#include <mutex>

#include "ec/utf8.h"

using namespace typeset;

namespace ects {

size_t PreviewBlock::toU16(size_t relByte) const {
    // u16ToByte is non-decreasing; markup bytes have no unit and resolve to the next visible one
    const auto it = std::lower_bound(u16ToByte.begin(), u16ToByte.end(), (uint32_t)relByte);
    return std::min((size_t)(it - u16ToByte.begin()), text.size());
}

std::vector<BlockSpan> Mode::split(const ec::Document& doc, size_t fromLine, size_t toLine) const {
    (void)doc;
    std::vector<BlockSpan> out;
    out.reserve(toLine - fromLine);
    for (size_t l = fromLine; l < toLine; ++l) out.push_back(BlockSpan{l, 1});
    return out;
}

PreviewBlock Mode::build(const ec::Document& doc, BlockSpan span, const PreviewSettings& s) const {
    PreviewBlock b;
    b.span = span;
    const std::string line = doc.lineText(span.firstLine);
    for (size_t i = 0; i < line.size();) {
        size_t len = 1;
        const uint32_t cp = ec::utf8::decode(line, i, len);
        const std::u16string u = ec::utf8::toUtf16(std::string_view(line).substr(i, len));
        b.text += u;
        b.u16ToByte.insert(b.u16ToByte.end(), u.size(), (uint32_t)i);
        (void)cp;
        i += len;
    }
    b.u16ToByte.push_back((uint32_t)line.size());
    b.blank = b.text.empty();
    TextStyle ts;
    ts.font.family = s.family;
    ts.size = s.size;
    ts.language = s.language;
    b.para = inl::Paragraph::plain(b.text, ts);
    return b;
}

// ---- code ---------------------------------------------------------------------

namespace {

class CodeMode final : public Mode {
public:
    std::string id() const override { return "code"; }
    std::string label() const override { return "コード"; }
};

// ---- prose --------------------------------------------------------------------
//
// The notation itself is jtypeset's (typeset/notation): this part only turns a parsed line into a
// preview block and keeps the notes that run over several lines (［＃ここから…］) per line start.

namespace notation = typeset::notation;

const Color kMarkup = Color::rgb(160, 160, 160);
const Color kRuby = Color::rgb(20, 125, 140);
const Color kEmphasis = Color::rgb(170, 80, 40);
const Color kNote = Color::rgb(130, 130, 175);

Color markupColor(notation::MarkupKind k) {
    switch (k) {
    case notation::MarkupKind::Ruby: return kRuby;
    case notation::MarkupKind::Emphasis: return kEmphasis;
    case notation::MarkupKind::Note: return kNote;
    default: return kMarkup;
    }
}

/// The parts of a block that notation's helpers look at.
notation::Line lineOf(const PreviewBlock& b) {
    notation::Line l;
    l.text = b.text;
    l.annotations = b.para.annotations;
    l.languages = b.languages;
    return l;
}

/// FNV-1a over the fields of a State (0 for the empty state, so plain text costs nothing).
uint64_t stateKey(const notation::State& st) {
    if (st == notation::State{}) return 0;
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](const void* p, size_t n) {
        for (size_t i = 0; i < n; ++i) h = (h ^ ((const unsigned char*)p)[i]) * 1099511628211ull;
    };
    const unsigned char flags = (unsigned char)((st.bold ? 1 : 0) | (st.italic ? 2 : 0) | (st.indent ? 4 : 0) | (st.endAlignEm ? 8 : 0));
    mix(&flags, 1);
    mix(&st.indentEm, sizeof st.indentEm);
    mix(&st.wrapIndentEm, sizeof st.wrapIndentEm);
    const float end = st.endAlignEm.value_or(0.0f);
    mix(&end, sizeof end);
    return h | 1;   // never 0
}

}  // namespace

void parseProseLine(std::string_view line, bool vertical, PreviewBlock& b, std::vector<ColorSpan>* spans, int tcyDigits,
                    notation::State* state) {
    notation::Options o;
    o.vertical = vertical;
    o.tcyDigits = std::clamp(tcyDigits, 0, 4);
    o.aozora = true;
    notation::State local;
    notation::Line l = notation::parseLine(line, state ? *state : local, o, spans != nullptr);
    if (spans)
        for (const auto& m : l.markup) spans->push_back(ColorSpan{m.begin, m.end, markupColor(m.kind)});
    b.text = std::move(l.text);
    b.u16ToByte = std::move(l.sourceOfUnit);
    b.para.annotations = std::move(l.annotations);
    b.languages = std::move(l.languages);
    b.styles = std::move(l.styles);
    b.blank = l.role == notation::LineRole::Blank;
    b.hidden = l.role == notation::LineRole::Hidden;
    b.headingLevel = l.role == notation::LineRole::Heading ? std::clamp(l.headingLevel, 1, 3) : 0;
    b.breakBefore = l.pageBreakBefore     ? typeset::block::BreakKind::Page
                    : l.columnBreakBefore ? typeset::block::BreakKind::Column
                                          : typeset::block::BreakKind::Auto;
    b.para.style.firstLineIndent = l.indentEm;
    b.para.style.hangingIndent = l.wrapIndentEm;
    b.endIndent = l.endAlignEm ? *l.endAlignEm : -1.0f;   // em for now; build() makes it pt
}

std::vector<std::pair<size_t, size_t>> uprightAbbreviations(const PreviewBlock& b, int maxLetters) {
    return notation::uprightAbbreviations(lineOf(b), maxLetters);
}

std::vector<LanguageSpan> languageRuns(const PreviewBlock& b, const std::string& latinLanguage) {
    return notation::languageRuns(lineOf(b), latinLanguage);
}

namespace {

class ProseMode final : public Mode {
public:
    std::string id() const override { return "prose"; }
    std::string label() const override { return "文章"; }
    bool hasPreview() const override { return true; }

    void highlight(std::string_view line, std::vector<ColorSpan>& out) const override {
        PreviewBlock scratch;
        parseProseLine(line, false, scratch, &out);
    }

    uint64_t contextKey(const ec::Document& doc, size_t line) const override { return stateKey(stateAt(doc, line)); }

    PreviewBlock build(const ec::Document& doc, BlockSpan span, const PreviewSettings& s) const override {
        PreviewBlock b;
        b.span = span;
        const bool vertical = isVertical(s.wm);
        notation::State st = stateAt(doc, span.firstLine);
        parseProseLine(doc.lineText(span.firstLine), vertical, b, nullptr, s.tcyDigits, &st);
        TextStyle ts;
        ts.font.family = s.family;
        ts.size = s.size;
        ts.language = s.language;
        if (b.headingLevel > 0) {
            const float scale[4] = {1.0f, 1.35f, 1.15f, 1.05f};
            ts.size = s.size * scale[b.headingLevel];
            ts.font.weight = 700;
        }
        ParagraphStyle ps;
        ps.align = Align::Justify;
        ps.lineHeight = 1.8f * s.size / ts.size;   // a heading keeps the body's line pitch where it fits
        ps.lineBreak.strategy = LineBreakStrategy::Greedy;   // real time; Knuth-Plass is an option for export
        ps.firstLineIndent = b.para.style.firstLineIndent;
        ps.hangingIndent = b.para.style.hangingIndent;
        if (b.endIndent >= 0.0f) {
            ps.align = Align::End;
            b.endIndent *= ts.size;
        } else {
            b.endIndent = 0.0f;
        }
        // JLReq: punctuation squeezing, kinsoku, Japanese-Latin spacing (all on by default)
        b.para.runs.clear();
        const std::vector<LanguageSpan> runs = languageRuns(b, s.latinLanguage);
        if (vertical && s.verticalQuotes) {
            // Japanese vertical text writes double quotes as 〝 〟: fonts have vertical forms for these, while
            // “ ” would turn sideways (or, in some fonts, only one of them would stand). Same length, so the source map holds
            for (const LanguageSpan& r : runs) {
                if (!r.language.empty() && r.language.compare(0, 2, "ja") != 0) continue;
                for (size_t i = r.start; i < r.end; ++i) {
                    if (b.text[i] == u'\u201C') b.text[i] = u'\u301D';
                    else if (b.text[i] == u'\u201D') b.text[i] = u'\u301F';
                }
            }
        }
        // runs split at the language runs, the bold / italic / sideline spans and the abbreviations set upright
        const auto upright = vertical ? uprightAbbreviations(b, std::min(s.uprightCapitals, 6))
                                      : std::vector<std::pair<size_t, size_t>>{};
        std::vector<size_t> cuts{0, b.text.size()};
        for (const auto& r : runs) cuts.insert(cuts.end(), {r.start, r.end});
        for (const auto& y : b.styles) cuts.insert(cuts.end(), {y.start, y.end});
        for (const auto& u : upright) cuts.insert(cuts.end(), {u.first, u.second});
        std::sort(cuts.begin(), cuts.end());
        cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
        for (size_t k = 0; k + 1 < cuts.size(); ++k) {
            const size_t from = cuts[k], to = cuts[k + 1];
            if (from >= to || to > b.text.size()) continue;
            inl::InlineRun run{b.text.substr(from, to - from), ts};
            for (const auto& r : runs)
                if (r.start <= from && to <= r.end && !r.language.empty()) run.style.language = r.language;
            for (const auto& y : b.styles) {
                if (!(y.start <= from && to <= y.end)) continue;
                if (y.style == notation::SpanStyle::Bold) run.style.font.weight = 700;
                else if (y.style == notation::SpanStyle::Italic) run.style.font.italic = true;
                else run.style.underline = TextDecoration{};
            }
            for (const auto& u : upright)
                if (u.first <= from && to <= u.second) run.style.orientation = TextOrientation::Upright;
            b.para.runs.push_back(std::move(run));
        }
        b.para.style = ps;
        return b;
    }

private:
    /// The notes open at the start of `line`. Lines without ［＃ cannot change them, so only those are parsed;
    /// the starts of all lines are kept for one version of the document.
    notation::State stateAt(const ec::Document& doc, size_t line) const {
        std::lock_guard<std::mutex> lock(mu_);
        if (cacheDoc_ != &doc || cacheVersion_ != doc.version() || starts_.size() != doc.lineCount()) {
            cacheDoc_ = &doc;
            cacheVersion_ = doc.version();
            starts_.clear();
            starts_.reserve(doc.lineCount());
            notation::State st;
            static const std::string kNoteOpen = "［＃";
            for (size_t l = 0; l < doc.lineCount(); ++l) {
                starts_.push_back(st);
                const std::string text = doc.lineText(l);
                if (text.find(kNoteOpen) != std::string::npos) notation::parseLine(text, st);
            }
        }
        return line < starts_.size() ? starts_[line] : notation::State{};
    }

    mutable std::mutex mu_;
    mutable const ec::Document* cacheDoc_ = nullptr;
    mutable uint64_t cacheVersion_ = 0;
    mutable std::vector<notation::State> starts_;
};

}  // namespace

namespace {

class MarkdownMode final : public Mode {
public:
    std::string id() const override { return "markdown"; }
    std::string label() const override { return "Markdown"; }
    bool hasPreview() const override { return true; }
    bool wholeDocumentPreview() const override { return true; }

    void highlight(std::string_view line, std::vector<ColorSpan>& out) const override {
        const Color mark = Color::rgb(150, 150, 150);       // markup that is not text
        const Color heading = Color::rgb(25, 80, 160);
        const Color code = Color::rgb(150, 70, 20);
        const Color link = Color::rgb(60, 110, 190);
        const Color quote = Color::rgb(90, 120, 90);
        const Color list = Color::rgb(130, 60, 150);
        const size_t n = line.size();
        size_t i = 0;
        while (i < n && i < 3 && line[i] == ' ') ++i;   // up to three spaces keep a block marker a marker
        auto add = [&](size_t from, size_t to, Color c) {
            if (from < to) out.push_back(ColorSpan{from, std::min(to, n), c});
        };
        // whole-line forms
        if (line.substr(i, 3) == "```" || line.substr(i, 3) == "~~~") return add(0, n, mark);
        if (i == 0 && (line == "---" || line == "***" || line == "___")) return add(0, n, mark);
        if (line.substr(i, 4) == "<!--") return add(0, n, mark);
        if (i < n && line[i] == '#') {
            size_t h = i;
            while (h < n && line[h] == '#') ++h;
            if (h - i <= 6 && (h == n || line[h] == ' ')) {
                add(i, h, mark);
                add(h, n, heading);
                return;
            }
        }
        // block markers, possibly nested: quotes and list markers
        std::vector<ColorSpan> spans;
        size_t p = i;
        for (;;) {
            if (p < n && line[p] == '>') {
                spans.push_back(ColorSpan{p, p + 1, quote});
                ++p;
                if (p < n && line[p] == ' ') ++p;
                continue;
            }
            break;
        }
        while (p < n && line[p] == ' ') ++p;
        if (p + 1 < n && (line[p] == '-' || line[p] == '*' || line[p] == '+') && line[p + 1] == ' ') {
            spans.push_back(ColorSpan{p, p + 1, list});
            p += 2;
            if (line.substr(p, 3) == "[ ]" || line.substr(p, 3) == "[x]" || line.substr(p, 3) == "[X]") {
                spans.push_back(ColorSpan{p, p + 3, list});
                p += 3;
            }
        } else {
            size_t d = p;
            while (d < n && d - p < 9 && line[d] >= '0' && line[d] <= '9') ++d;
            if (d > p && d + 1 < n && (line[d] == '.' || line[d] == ')') && line[d + 1] == ' ') {
                spans.push_back(ColorSpan{p, d + 1, list});
                p = d + 2;
            }
        }
        // inline: code spans, links / images, emphasis marks
        while (p < n) {
            const char c = line[p];
            if (c == '\\' && p + 1 < n) {
                p += 2;
                continue;
            }
            if (c == '`') {
                size_t ticks = p;
                while (ticks < n && line[ticks] == '`') ++ticks;
                const std::string_view fence = line.substr(p, ticks - p);
                const size_t close = line.find(fence, ticks);
                if (close == std::string_view::npos) {
                    p = ticks;
                    continue;
                }
                spans.push_back(ColorSpan{p, close + fence.size(), code});
                p = close + fence.size();
                continue;
            }
            if (c == '[' || (c == '!' && p + 1 < n && line[p + 1] == '[')) {
                const size_t open = c == '!' ? p + 1 : p;
                const size_t close = line.find(']', open + 1);
                if (close != std::string_view::npos && close + 1 < n && line[close + 1] == '(') {
                    const size_t end = line.find(')', close + 2);
                    if (end != std::string_view::npos) {
                        spans.push_back(ColorSpan{p, open + 1, mark});
                        spans.push_back(ColorSpan{open + 1, close, link});
                        spans.push_back(ColorSpan{close, end + 1, mark});
                        p = end + 1;
                        continue;
                    }
                }
            }
            if (c == '*' || c == '_' || c == '~') {
                size_t r = p;
                while (r < n && line[r] == c) ++r;
                // a run of the marker next to text (not a lone "_" inside a word like snake_case)
                const bool inWord = c == '_' && p > 0 && r < n && std::isalnum((unsigned char)line[p - 1]) &&
                                    std::isalnum((unsigned char)line[r]);
                if (!inWord && (c != '~' || r - p >= 2)) spans.push_back(ColorSpan{p, r, mark});
                p = r;
                continue;
            }
            if (c == '<' && line.substr(p, 4) == "<!--") {
                const size_t end = line.find("-->", p + 4);
                const size_t e = end == std::string_view::npos ? n : end + 3;
                spans.push_back(ColorSpan{p, e, mark});
                p = e;
                continue;
            }
            ++p;
        }
        for (const ColorSpan& s : spans) add(s.from, s.to, s.color);
    }
};

}  // namespace

std::unique_ptr<Mode> makeMarkdownMode() { return std::make_unique<MarkdownMode>(); }
std::unique_ptr<Mode> makeCodeMode() { return std::make_unique<CodeMode>(); }
std::unique_ptr<Mode> makeProseMode() { return std::make_unique<ProseMode>(); }

}  // namespace ects
