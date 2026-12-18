#include "ec_mode.h"

#include <algorithm>
#include <cctype>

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

constexpr char32_t kBar = U'｜', kAsciiBar = U'|', kOpen = U'《', kClose = U'》';
constexpr size_t kMaxBase = 20, kMaxRuby = 30, kMaxEmphasis = 100;

bool isKanji(char32_t c) {
    return (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) || (c >= 0xF900 && c <= 0xFAFF) ||
           (c >= 0x20000 && c <= 0x3FFFF) || c == U'々' || c == U'〆' || c == U'〇' || c == U'ヶ';
}

bool isBlankChar(char32_t c) { return c == U' ' || c == U'\t' || c == U'\u3000'; }

struct Cp {
    char32_t c;
    uint32_t pos, len;
};

const Color kMarkup = Color::rgb(160, 160, 160);
const Color kRuby = Color::rgb(20, 125, 140);
const Color kEmphasis = Color::rgb(170, 80, 40);

constexpr char32_t kTagOpen = U'［', kTagHash = U'＃', kTagClose = U'］';
constexpr size_t kMaxTag = 40;

/// "言語 en" / "言語:en" / "言語　en-US" → code. Codes are BCP 47-ish: letters, digits and hyphens.
bool parseLanguageTag(const std::string& tag, std::string& code) {
    const std::string head = "言語";
    if (tag.compare(0, head.size(), head) != 0) return false;
    size_t i = head.size();
    const std::string fullSpace = "\u3000", fullColon = "：";
    bool sep = false;
    while (i < tag.size()) {
        if (tag[i] == ' ' || tag[i] == ':') { ++i; sep = true; continue; }
        if (tag.compare(i, fullSpace.size(), fullSpace) == 0) { i += fullSpace.size(); sep = true; continue; }
        if (tag.compare(i, fullColon.size(), fullColon) == 0) { i += fullColon.size(); sep = true; continue; }
        break;
    }
    if (!sep || i >= tag.size()) return false;
    code = tag.substr(i);
    if (code.size() > 35 || !std::isalpha((unsigned char)code[0])) return false;
    for (char ch : code)
        if (!std::isalnum((unsigned char)ch) && ch != '-' && ch != '_') return false;
    return true;
}

bool isLatinLetter(char16_t c) {
    return (c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z') || (c >= 0x00C0 && c <= 0x024F && c != 0x00D7 && c != 0x00F7) ||
           (c >= 0x1E00 && c <= 0x1EFF);
}
/// Characters that join Latin words into one run: ASCII spaces, digits and punctuation,
/// Latin-1 punctuation, the curly quotes and the hyphens up to the en dash.
bool isLatinJoiner(char16_t c) {
    return (c >= 0x20 && c <= 0x7E) || (c >= 0xA0 && c <= 0xBF) || (c >= 0x2010 && c <= 0x2013) || (c >= 0x2018 && c <= 0x201F);
}
/// May stand before the first letter of a Latin run (opening quotes and brackets).
bool isLatinLead(char16_t c) {
    return c == u'"' || c == u'\'' || c == u'(' || c == u'[' || c == 0x2018 || c == 0x201C || c == 0x00AB;
}
/// May stand after the last letter (closing quotes, apostrophes, sentence punctuation, digits,
/// and the + # / of C++, C# and URLs).
bool isLatinTail(char16_t c) {
    return c == u'"' || c == u'\'' || c == u')' || c == u']' || c == u'.' || c == u',' || c == u'!' || c == u'?' ||
           c == u':' || c == u';' || c == u'+' || c == u'#' || c == u'/' || c == 0x2019 || c == 0x201D || c == 0x00BB ||
           (c >= u'0' && c <= u'9');
}
bool isAsciiDigit(char16_t c) { return c >= u'0' && c <= u'9'; }

bool isAsciiAlnum(char16_t c) { return (c >= u'0' && c <= u'9') || (c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z'); }

void addTateChuYoko(PreviewBlock& b, int maxDigits) {
    const std::u16string& t = b.text;
    auto overlapsRuby = [&](size_t s, size_t e) {
        for (const auto& a : b.para.annotations)
            if (a.type == inl::AnnotationType::Ruby && a.start < e && s < a.end) return true;
        return false;
    };
    for (size_t i = 0; i < t.size();) {
        size_t j = i;
        if (t[i] >= u'0' && t[i] <= u'9') {
            while (j < t.size() && t[j] >= u'0' && t[j] <= u'9') ++j;
            const bool before = i > 0 && (isAsciiAlnum(t[i - 1]) || t[i - 1] == u'.' || t[i - 1] == u',');
            const bool after = j < t.size() && (isAsciiAlnum(t[j]) || t[j] == u'.' || t[j] == u',');
            if (j - i <= (size_t)std::max(0, maxDigits) && !before && !after && !overlapsRuby(i, j))
                b.para.annotations.push_back(inl::Annotation::tateChuYoko(i, j));
            i = j;
        } else if ((t[i] == u'!' || t[i] == u'?') && i + 1 < t.size() && (t[i + 1] == u'!' || t[i + 1] == u'?')) {
            j = i + 2;
            const bool more = (i > 0 && (t[i - 1] == u'!' || t[i - 1] == u'?')) || (j < t.size() && (t[j] == u'!' || t[j] == u'?'));
            if (!more && !overlapsRuby(i, j)) b.para.annotations.push_back(inl::Annotation::tateChuYoko(i, j));
            i = j;
        } else {
            ++i;
        }
    }
}

}  // namespace

void parseProseLine(std::string_view line, bool vertical, PreviewBlock& b, std::vector<ColorSpan>* spans, int tcyDigits) {
    std::vector<Cp> cps;
    for (size_t i = 0; i < line.size();) {
        size_t len = 1;
        const uint32_t c = ec::utf8::decode(line, i, len);
        cps.push_back(Cp{(char32_t)c, (uint32_t)i, (uint32_t)len});
        i += len;
    }
    const uint32_t lineEnd = (uint32_t)line.size();
    auto posOf = [&](size_t k) { return k < cps.size() ? cps[k].pos : lineEnd; };
    auto markup = [&](size_t k0, size_t k1, Color c) {   // code points [k0, k1)
        if (spans && k1 > k0) spans->push_back(ColorSpan{posOf(k0), posOf(k1), c});
    };
    b.text.clear();
    b.u16ToByte.clear();
    size_t kanjiRun = SIZE_MAX;   // u16 index where the trailing run of kanji starts
    auto emit = [&](const Cp& cp) {
        const size_t u = b.text.size();
        if (cp.c >= 0x10000) {
            b.text.push_back((char16_t)(0xD800 + ((cp.c - 0x10000) >> 10)));
            b.text.push_back((char16_t)(0xDC00 + ((cp.c - 0x10000) & 0x3FF)));
            b.u16ToByte.push_back(cp.pos);
            b.u16ToByte.push_back(cp.pos);
        } else {
            b.text.push_back((char16_t)cp.c);
            b.u16ToByte.push_back(cp.pos);
        }
        if (isKanji(cp.c)) {
            if (kanjiRun == SIZE_MAX) kanjiRun = u;
        } else {
            kanjiRun = SIZE_MAX;
        }
    };
    auto rubyText = [&](size_t k0, size_t k1) {
        std::u16string r;
        for (size_t k = k0; k < k1; ++k) r += ec::utf8::toUtf16(line.substr(cps[k].pos, cps[k].len));
        return r;
    };
    // closing 》 for an opening 《 at k (ruby text in between: 1..kMaxRuby, no brackets); SIZE_MAX if none
    auto findClose = [&](size_t k) -> size_t {
        for (size_t m = k + 1; m < cps.size() && m - k - 1 <= kMaxRuby; ++m) {
            if (cps[m].c == kClose) return m > k + 1 ? m : SIZE_MAX;
            if (cps[m].c == kOpen || cps[m].c == kBar || cps[m].c == kAsciiBar) return SIZE_MAX;
        }
        return SIZE_MAX;
    };

    b.languages.clear();
    size_t langStart = SIZE_MAX;   // u16 index where an open ［＃言語 xx］ span starts
    std::string langCode;
    auto closeLanguage = [&]() {
        if (langStart != SIZE_MAX && b.text.size() > langStart)
            b.languages.push_back(LanguageSpan{langStart, b.text.size(), langCode});
        langStart = SIZE_MAX;
    };

    size_t k = 0;
    while (k < cps.size()) {
        const char32_t c = cps[k].c;
        if (c == kTagOpen && k + 1 < cps.size() && cps[k + 1].c == kTagHash) {   // ［＃…］
            size_t end = SIZE_MAX;
            for (size_t m = k + 2; m < cps.size() && m - k <= kMaxTag; ++m)
                if (cps[m].c == kTagClose) { end = m; break; }
            if (end != SIZE_MAX) {
                const std::string tag(line.substr(cps[k + 2].pos, cps[end].pos - cps[k + 2].pos));
                std::string code;
                if (tag == "言語終わり") {
                    markup(k, end + 1, kMarkup);
                    closeLanguage();
                    kanjiRun = SIZE_MAX;
                    k = end + 1;
                    continue;
                }
                if (parseLanguageTag(tag, code)) {
                    markup(k, end + 1, kMarkup);
                    closeLanguage();
                    langStart = b.text.size();
                    langCode = code;
                    kanjiRun = SIZE_MAX;
                    k = end + 1;
                    continue;
                }
            }
        }
        if (c == kBar || c == kAsciiBar) {
            if (k + 1 < cps.size() && cps[k + 1].c == kOpen) {   // escaped 《
                markup(k, k + 1, kMarkup);
                emit(cps[k + 1]);
                kanjiRun = SIZE_MAX;
                k += 2;
                continue;
            }
            size_t open = SIZE_MAX;
            for (size_t m = k + 1; m < cps.size() && m - k - 1 <= kMaxBase; ++m) {
                if (cps[m].c == kOpen) { open = m; break; }
                if (cps[m].c == kClose || cps[m].c == kBar || cps[m].c == kAsciiBar) break;
            }
            const size_t close = open != SIZE_MAX && open > k + 1 ? findClose(open) : SIZE_MAX;
            if (close != SIZE_MAX) {
                markup(k, k + 1, kMarkup);
                const size_t u0 = b.text.size();
                for (size_t m = k + 1; m < open; ++m) emit(cps[m]);
                b.para.annotations.push_back(inl::Annotation::ruby(u0, b.text.size(), rubyText(open + 1, close)));
                markup(open, open + 1, kMarkup);
                markup(open + 1, close, kRuby);
                markup(close, close + 1, kMarkup);
                kanjiRun = SIZE_MAX;
                k = close + 1;
                continue;
            }
            emit(cps[k++]);
            continue;
        }
        if (c == kOpen) {
            if (k + 1 < cps.size() && cps[k + 1].c == kOpen) {   // 《《emphasis》》
                size_t end = SIZE_MAX;
                for (size_t m = k + 2; m + 1 < cps.size() && m - k - 2 <= kMaxEmphasis; ++m) {
                    if (cps[m].c == kClose && cps[m + 1].c == kClose) { end = m; break; }
                    if (cps[m].c == kOpen) break;
                }
                if (end != SIZE_MAX && end > k + 2) {
                    markup(k, k + 2, kMarkup);
                    const size_t u0 = b.text.size();
                    for (size_t m = k + 2; m < end; ++m) emit(cps[m]);
                    b.para.annotations.push_back(inl::Annotation::emphasis(u0, b.text.size()));
                    markup(k + 2, end, kEmphasis);
                    markup(end, end + 2, kMarkup);
                    kanjiRun = SIZE_MAX;
                    k = end + 2;
                    continue;
                }
            } else if (kanjiRun != SIZE_MAX) {   // 漢字《かんじ》
                const size_t close = findClose(k);
                if (close != SIZE_MAX) {
                    b.para.annotations.push_back(inl::Annotation::ruby(kanjiRun, b.text.size(), rubyText(k + 1, close)));
                    markup(k, k + 1, kMarkup);
                    markup(k + 1, close, kRuby);
                    markup(close, close + 1, kMarkup);
                    kanjiRun = SIZE_MAX;
                    k = close + 1;
                    continue;
                }
            }
        }
        emit(cps[k++]);
    }
    closeLanguage();
    b.u16ToByte.push_back(lineEnd);
    b.blank = std::all_of(cps.begin(), cps.end(), [](const Cp& cp) { return isBlankChar(cp.c); });
    if (vertical) addTateChuYoko(b, std::min(tcyDigits, 4));
}

std::vector<std::pair<size_t, size_t>> uprightAbbreviations(const PreviewBlock& b, int maxLetters) {
    std::vector<std::pair<size_t, size_t>> out;
    if (maxLetters <= 0) return out;
    const std::u16string& t = b.text;
    auto isCap = [](char16_t c) { return c >= u'A' && c <= u'Z'; };
    auto isAsciiLetter = [](char16_t c) { return (c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z'); };
    auto covered = [&](size_t s, size_t e) {
        for (const auto& a : b.para.annotations)
            if ((a.type == inl::AnnotationType::Ruby || a.type == inl::AnnotationType::TateChuYoko) && a.start < e && s < a.end)
                return true;
        return false;
    };
    for (size_t i = 0; i < t.size();) {
        if (!isCap(t[i])) { ++i; continue; }
        size_t j = i;
        while (j < t.size() && isCap(t[j])) ++j;
        // the neighbours, and the nearest letters across spaces and punctuation, must not be ASCII letters or digits:
        // PDFs, iOS, Wi-Fi and "He said I am" stay sideways
        size_t before = i, after = j;
        const bool touches = (i > 0 && (isAsciiAlnum(t[i - 1]) || t[i - 1] == u'-')) || (j < t.size() && (isAsciiAlnum(t[j]) || t[j] == u'-'));
        // look past spaces and ASCII punctuation (". I", "I, ") for the nearest letter
        auto skippable = [&](char16_t c) { return c == u' ' || (c < 0x80 && std::ispunct((unsigned char)c) && c != u'('); };
        while (before > 0 && skippable(t[before - 1])) --before;
        while (after < t.size() && skippable(t[after])) ++after;
        const bool phrase = (before < i && before > 0 && isAsciiLetter(t[before - 1])) || (after > j && after < t.size() && isAsciiLetter(t[after]));
        if (j - i <= (size_t)maxLetters && !touches && !phrase && !covered(i, j)) out.emplace_back(i, j);
        i = j;
    }
    return out;
}

std::vector<LanguageSpan> languageRuns(const PreviewBlock& b, const std::string& latinLanguage) {
    const std::u16string& t = b.text;
    std::vector<LanguageSpan> spans = b.languages;   // the notation's, then the automatic ones in the gaps
    if (!latinLanguage.empty()) {
        std::vector<LanguageSpan> autoSpans;
        size_t gapStart = 0;
        auto scanGap = [&](size_t from, size_t to) {
            for (size_t i = from; i < to;) {
                if (!isLatinLetter(t[i]) && !isLatinJoiner(t[i])) { ++i; continue; }
                size_t j = i;
                while (j < to && (isLatinLetter(t[j]) || isLatinJoiner(t[j]))) ++j;
                // [i, j) is a stretch of Latin letters and joiners; keep it from its first to its last letter
                size_t first = i, last = j;
                while (first < j && !isLatinLetter(t[first])) ++first;
                while (last > first && !isLatinLetter(t[last - 1])) --last;
                if (first < last) {
                    // digits written onto the word (1990s, 3D) belong to it; then the opening quotes and brackets
                    while (first > i && isAsciiDigit(t[first - 1])) --first;
                    while (first > i && isLatinLead(t[first - 1])) --first;
                    while (last < j && isLatinTail(t[last])) ++last;
                    autoSpans.push_back(LanguageSpan{first, last, latinLanguage});
                }
                i = j;
            }
        };
        for (const LanguageSpan& s : b.languages) {
            scanGap(gapStart, s.start);
            gapStart = s.end;
        }
        scanGap(gapStart, t.size());
        spans.insert(spans.end(), autoSpans.begin(), autoSpans.end());
        std::sort(spans.begin(), spans.end(), [](const LanguageSpan& a, const LanguageSpan& c) { return a.start < c.start; });
    }
    // fill the gaps with the document's language (empty)
    std::vector<LanguageSpan> runs;
    size_t at = 0;
    for (const LanguageSpan& s : spans) {
        if (s.start > at) runs.push_back(LanguageSpan{at, s.start, {}});
        runs.push_back(s);
        at = s.end;
    }
    if (at < t.size() || runs.empty()) runs.push_back(LanguageSpan{at, t.size(), {}});
    return runs;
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

    PreviewBlock build(const ec::Document& doc, BlockSpan span, const PreviewSettings& s) const override {
        PreviewBlock b;
        b.span = span;
        const bool vertical = isVertical(s.wm);
        parseProseLine(doc.lineText(span.firstLine), vertical, b, nullptr, s.tcyDigits);
        TextStyle ts;
        ts.font.family = s.family;
        ts.size = s.size;
        ts.language = s.language;
        ParagraphStyle ps;
        ps.align = Align::Justify;
        ps.lineHeight = 1.8f;
        ps.lineBreak.strategy = LineBreakStrategy::Greedy;   // real time; Knuth-Plass is an option for export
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
        // runs split at the language runs and at the abbreviations set upright
        const auto upright = vertical ? uprightAbbreviations(b, std::min(s.uprightCapitals, 6))
                                      : std::vector<std::pair<size_t, size_t>>{};
        for (const LanguageSpan& r : runs) {
            size_t at = r.start;
            auto push = [&](size_t from, size_t to, bool up) {
                if (to <= from) return;
                inl::InlineRun run{b.text.substr(from, to - from), ts};
                if (!r.language.empty()) run.style.language = r.language;
                if (up) run.style.orientation = TextOrientation::Upright;
                b.para.runs.push_back(std::move(run));
            };
            for (const auto& u : upright) {
                if (u.second <= at || u.first >= r.end) continue;
                const size_t us = std::max(u.first, at), ue = std::min(u.second, r.end);
                push(at, us, false);
                push(us, ue, true);
                at = ue;
            }
            push(at, r.end, false);
        }
        b.para.style = ps;
        return b;
    }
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
