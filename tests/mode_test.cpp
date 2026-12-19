// Tests for the prose mode parser and source map (no fonts or window needed).
#include <cstdio>
#include <string>

#include "ec/document.h"
#include "ec/utf8.h"
#include "ec_mode.h"

using namespace ects;
using typeset::inl::AnnotationType;

static int g_fail = 0, g_checks = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        ++g_checks;                                                      \
        if (!(c)) {                                                      \
            ++g_fail;                                                    \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);     \
        }                                                                \
    } while (0)

static std::string u8(const std::u16string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        uint32_t c = s[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < s.size()) c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00);
        if (c < 0x80) out += (char)c;
        else if (c < 0x800) out += (char)(0xC0 | (c >> 6)), out += (char)(0x80 | (c & 0x3F));
        else if (c < 0x10000) out += (char)(0xE0 | (c >> 12)), out += (char)(0x80 | ((c >> 6) & 0x3F)), out += (char)(0x80 | (c & 0x3F));
        else out += (char)(0xF0 | (c >> 18)), out += (char)(0x80 | ((c >> 12) & 0x3F)), out += (char)(0x80 | ((c >> 6) & 0x3F)), out += (char)(0x80 | (c & 0x3F));
    }
    return out;
}

static PreviewBlock parse(const std::string& s, bool vertical = false, std::vector<ColorSpan>* spans = nullptr) {
    PreviewBlock b;
    parseProseLine(s, vertical, b, spans);
    return b;
}

// the source map must be non-decreasing, end at the line length, and every
// visible unit must point at the same character in the source
static void checkMap(const std::string& s, const PreviewBlock& b) {
    CHECK(b.u16ToByte.size() == b.text.size() + 1);
    CHECK(b.u16ToByte.back() == s.size());
    for (size_t i = 1; i < b.u16ToByte.size(); ++i) CHECK(b.u16ToByte[i - 1] <= b.u16ToByte[i]);
    for (size_t u = 0; u < b.text.size(); ++u) {
        if (b.text[u] >= 0xDC00 && b.text[u] < 0xE000) continue;
        size_t len = 1;
        const uint32_t c = ec::utf8::decode(s, b.u16ToByte[u], len);
        uint32_t t = b.text[u];
        if (t >= 0xD800 && t < 0xDC00) t = 0x10000 + ((t - 0xD800) << 10) + (b.text[u + 1] - 0xDC00);
        CHECK(c == t);
    }
}

int main() {
    {   // bar ruby
        const std::string s = "これは｜明日《あした》の話";
        auto b = parse(s);
        CHECK(u8(b.text) == "これは明日の話");
        CHECK(b.para.annotations.size() == 1);
        CHECK(b.para.annotations[0].type == AnnotationType::Ruby);
        CHECK(b.para.annotations[0].start == 3 && b.para.annotations[0].end == 5);
        CHECK(u8(b.para.annotations[0].text) == "あした");
        checkMap(s, b);
        // markup maps forward: the byte of ｜ resolves to 明
        CHECK(b.toU16(std::string("これは").size()) == 3);
        // the ruby text resolves to the character after 》
        CHECK(b.toU16(std::string("これは｜明日《あ").size()) == 5);
    }
    {   // ascii bar
        auto b = parse("|Tokyo《とうきょう》");
        CHECK(u8(b.text) == "Tokyo");
        CHECK(b.para.annotations.size() == 1 && b.para.annotations[0].end == 5);
    }
    {   // automatic kanji base
        const std::string s = "吾輩《わがはい》は猫である";
        auto b = parse(s);
        CHECK(u8(b.text) == "吾輩は猫である");
        CHECK(b.para.annotations.size() == 1);
        CHECK(b.para.annotations[0].start == 0 && b.para.annotations[0].end == 2);
        checkMap(s, b);
    }
    {   // kana before 《 is not a base: literal
        auto b = parse("ひらがな《かな》");
        CHECK(u8(b.text) == "ひらがな《かな》");
        CHECK(b.para.annotations.empty());
    }
    {   // only the trailing kanji run is the base
        auto b = parse("この見当《けんとう》");
        CHECK(b.para.annotations.size() == 1 && b.para.annotations[0].start == 2 && b.para.annotations[0].end == 4);
    }
    {   // emphasis
        const std::string s = "それは《《本当》》だ";
        std::vector<ColorSpan> spans;
        auto b = parse(s, false, &spans);
        CHECK(u8(b.text) == "それは本当だ");
        CHECK(b.para.annotations.size() == 1 && b.para.annotations[0].type == AnnotationType::Emphasis);
        CHECK(b.para.annotations[0].start == 3 && b.para.annotations[0].end == 5);
        CHECK(spans.size() == 3);
        checkMap(s, b);
    }
    {   // escape
        auto b = parse("記号｜《です");
        CHECK(u8(b.text) == "記号《です");
        CHECK(b.para.annotations.empty());
    }
    {   // unclosed / too long stays literal
        CHECK(u8(parse("漢字《かんじ").text) == "漢字《かんじ");
        CHECK(u8(parse("｜漢字").text) == "｜漢字");
        CHECK(parse("漢字《》").para.annotations.empty());
    }
    {   // surrogate pairs and emoji keep the map consistent
        const std::string s = "𠮷野家《よしのや》で😀";
        auto b = parse(s);
        checkMap(s, b);
        CHECK(b.para.annotations.size() == 1 && b.para.annotations[0].start == 0 && b.para.annotations[0].end == 4);
    }
    {   // tate-chu-yoko only in vertical, for 1-2 digits and !? pairs
        auto h = parse("12月25日、2026年!?");
        CHECK(h.para.annotations.empty());
        auto v = parse("12月25日、2026年!?", true);
        size_t tcy = 0;
        for (const auto& a : v.para.annotations) tcy += a.type == AnnotationType::TateChuYoko;
        CHECK(tcy == 3);   // 12, 25, !? (2026 is too long)
    }
    {   // blank lines
        CHECK(parse("").blank);
        CHECK(parse("\xE3\x80\x80 ").blank);
        CHECK(!parse("\xE3\x80\x80あ").blank);
    }
    {   // language notation: the tag is markup, the text between gets the language
        std::vector<ColorSpan> spans;
        const std::string s = "これは［＃言語 zh］你好［＃言語終わり］です";
        auto b = parse(s, false, &spans);
        CHECK(u8(b.text) == "これは你好です");
        CHECK(b.languages.size() == 1);
        CHECK(b.languages[0].start == 3 && b.languages[0].end == 5 && b.languages[0].language == "zh");
        CHECK(spans.size() == 2);   // both tags grey
        checkMap(s, b);
        // not closed: to the end of the line. Other separators. A new tag closes the previous one
        auto open = parse("あ［＃言語:fr］été");
        CHECK(open.languages.size() == 1 && open.languages[0].start == 1 && open.languages[0].end == 4 &&
              open.languages[0].language == "fr");
        auto two = parse("［＃言語\u3000de］A［＃言語 fr］B");
        CHECK(two.languages.size() == 2 && two.languages[0].end == 1 && two.languages[1].start == 1 &&
              two.languages[1].language == "fr");
        // other notes are Aozora Bunko's: not shown, even the ones not understood; a broken language tag sets nothing
        CHECK(u8(parse("［＃傍点］あ").text) == "あ");
        CHECK(parse("［＃言語］あ").languages.empty());
        CHECK(parse("［＃言語 1x］あ").languages.empty());
    }
    {   // automatic Latin runs, with the quotes and spaces around and between the words
        auto b = parse("彼は\u201CHello, world!\u201Dと言った。2026年のcomputer typesetting（組版）");
        auto runs = languageRuns(b, "en");
        std::vector<std::string> en;
        for (const auto& r : runs)
            if (r.language == "en") en.push_back(u8(b.text.substr(r.start, r.end - r.start)));
        CHECK(en.size() == 2);
        CHECK(en.size() == 2 && en[0] == "\u201CHello, world!\u201D");
        CHECK(en.size() == 2 && en[1] == "computer typesetting");
        // the runs cover the text in order
        size_t at = 0;
        for (const auto& r : runs) {
            CHECK(r.start == at);
            at = r.end;
        }
        CHECK(at == b.text.size());
        // digits alone are not Latin; off when the language is empty
        CHECK(languageRuns(parse("1\u20132、12月"), "en").size() == 1);
        CHECK(languageRuns(b, "").size() == 1);
        // it's / A-B keep together
        auto it = parse("それはit\u2019s A-Bだ");
        auto r2 = languageRuns(it, "en");
        CHECK(r2.size() == 3 && u8(it.text.substr(r2[1].start, r2[1].end - r2[1].start)) == "it\u2019s A-B");
    }
    {   // the edges of the automatic runs: C++ C#, URLs, digits written onto a word
        auto latin = [](const std::string& line) {
            auto b = parse(line);
            std::string out;
            for (const auto& r : languageRuns(b, "en")) {
                const std::string t = u8(b.text.substr(r.start, r.end - r.start));
                out += r.language.empty() ? t : "[" + t + "]";
            }
            return out;
        };
        CHECK(latin("C++やC#で書く") == "[C++]や[C#]で書く");
        CHECK(latin("URLはhttps://example.com/です") == "[URL]は[https://example.com/]です");
        CHECK(latin("1990sの音楽") == "[1990s]の音楽");
        CHECK(latin("3Dプリンタ") == "[3D]プリンタ");
        CHECK(latin("2026年のcomputer") == "2026年の[computer]");   // digits apart from the word stay
        CHECK(latin("第3章 Introduction") == "第3章 [Introduction]");
        CHECK(latin("[Wi-Fi]") == "[[Wi-Fi]]");
    }
    {   // the notation wins over the automatic runs: ja keeps Latin Japanese, other codes replace en
        auto b = parse("ABC［＃言語 ja］DEF［＃言語終わり］GHI");
        auto runs = languageRuns(b, "en");
        CHECK(runs.size() == 3);
        CHECK(runs.size() == 3 && runs[0].language == "en" && runs[1].language == "ja" && runs[2].language == "en");
        CHECK(runs.size() == 3 && runs[1].start == 3 && runs[1].end == 6);
    }
    {   // build: one inline run per language run, the language on its style, annotations unchanged
        auto mode = makeProseMode();
        ec::Document doc("吾輩《わがはい》はcat［＃言語 de］Katze［＃言語終わり］である");
        PreviewSettings ps;
        ps.family = {"serif-ja"};
        auto b = mode->build(doc, BlockSpan{0, 1}, ps);
        CHECK(b.para.runs.size() == 4);   // 吾輩は / cat / Katze / である
        std::string langs;
        for (const auto& r : b.para.runs) langs += r.style.language + "|";
        CHECK(langs == "ja|en|de|ja|");
        CHECK(b.para.annotations.size() == 1 && b.para.annotations[0].end == 2);
        std::u16string all;
        for (const auto& r : b.para.runs) all += r.text;
        CHECK(all == b.text);
    }
    {   // vertical: “ ” in Japanese runs become 〝 〟; around English they stay; horizontal and off leave them
        auto mode = makeProseMode();
        ec::Document doc("彼は\u201C待て\u201Dと言い、\u201CIt\u2019s fine.\u201Dと続けた");
        PreviewSettings ps;
        ps.family = {"serif-ja"};
        ps.wm = typeset::WritingMode::VerticalRl;
        auto v = mode->build(doc, BlockSpan{0, 1}, ps);
        std::u16string all;
        for (const auto& r : v.para.runs) all += r.text;
        CHECK(u8(all) == "彼は\u301D待て\u301Fと言い、\u201CIt\u2019s fine.\u201Dと続けた");
        CHECK(all == v.text);
        ps.verticalQuotes = false;
        CHECK(u8(mode->build(doc, BlockSpan{0, 1}, ps).text) == "彼は\u201C待て\u201Dと言い、\u201CIt\u2019s fine.\u201Dと続けた");
        ps.verticalQuotes = true;
        ps.wm = typeset::WritingMode::HorizontalTb;
        CHECK(u8(mode->build(doc, BlockSpan{0, 1}, ps).text) == "彼は\u201C待て\u201Dと言い、\u201CIt\u2019s fine.\u201Dと続けた");
    }
    {   // vertical: tate-chu-yoko up to tcyDigits digits
        auto tcyCount = [](const PreviewBlock& b) {
            size_t n = 0;
            for (const auto& a : b.para.annotations) n += a.type == AnnotationType::TateChuYoko;
            return n;
        };
        PreviewBlock b2, b3, b0;
        parseProseLine("第123回、12月", true, b2, nullptr, 2);
        parseProseLine("第123回、12月", true, b3, nullptr, 3);
        parseProseLine("第123回、12月", true, b0, nullptr, 0);
        CHECK(tcyCount(b2) == 1);   // 12
        CHECK(tcyCount(b3) == 2);   // 123, 12
        CHECK(tcyCount(b0) == 0);
    }
    {   // vertical: capital abbreviations stand upright, not words or English phrases
        auto ups = [](const std::string& line, int maxLetters) {
            auto b = parse(line, true);
            std::string out;
            for (const auto& r : uprightAbbreviations(b, maxLetters)) out += u8(b.text.substr(r.first, r.second - r.first)) + "|";
            return out;
        };
        CHECK(ups("PDFとOSとA案", 4) == "PDF|OS|A|");
        CHECK(ups("PDFとOSとA案", 0) == "");
        CHECK(ups("UNICODEとPDFs、iOS、Wi-Fi", 4) == "");       // too long, part of a word
        CHECK(ups("He said I am fine. I", 4) == "");            // in an English phrase
        CHECK(ups("PDF 形式とISO 8601", 4) == "PDF|ISO|");
        // build: the abbreviation becomes its own upright run
        auto mode = makeProseMode();
        ec::Document doc("このPDFを開く");
        PreviewSettings ps;
        ps.family = {"serif-ja"};
        ps.wm = typeset::WritingMode::VerticalRl;
        ps.uprightCapitals = 4;
        auto v = mode->build(doc, BlockSpan{0, 1}, ps);
        std::string desc;
        for (const auto& r : v.para.runs)
            desc += u8(r.text) + (r.style.orientation == typeset::TextOrientation::Upright ? "^" : "") + "|";
        CHECK(desc == "この|PDF^|を開く|");
        ps.uprightCapitals = 0;
        CHECK(mode->build(doc, BlockSpan{0, 1}, ps).para.runs.size() == 3);   // この / PDF (en) / を開く
    }
    {   // Aozora Bunko notes: indents over several lines, headings, end alignment, page breaks
        auto mode = makeProseMode();
        ec::Document doc("［＃ここから２字下げ］\nあいう\n［＃ここで字下げ終わり］\nえお\n"
                         "第一章［＃「第一章」は大見出し］\n署名［＃地から２字上げ］\n［＃改ページ］\n太字［＃「太字」は太字］");
        PreviewSettings ps;
        ps.family = {"serif-ja"};
        ps.size = 10.0f;
        auto line = [&](size_t l) { return mode->build(doc, BlockSpan{l, 1}, ps); };
        CHECK(line(0).hidden);
        CHECK(line(1).para.style.firstLineIndent == 2.0f && !line(1).hidden);
        CHECK(line(3).para.style.firstLineIndent == 0.0f);
        CHECK(mode->contextKey(doc, 1) != 0 && mode->contextKey(doc, 3) == 0);
        const auto h = line(4);
        CHECK(h.headingLevel == 1 && u8(h.text) == "第一章");
        CHECK(!h.para.runs.empty() && h.para.runs[0].style.font.weight == 700 && h.para.runs[0].style.size > ps.size);
        const auto e = line(5);
        CHECK(e.para.style.align == typeset::Align::End && e.endIndent == 20.0f);
        CHECK(line(4).endIndent == 0.0f);
        const auto br = line(6);
        CHECK(br.hidden && br.breakBefore == typeset::block::BreakKind::Page);
        const auto bold = line(7);
        CHECK(u8(bold.text) == "太字" && !bold.para.runs.empty() && bold.para.runs[0].style.font.weight == 700);
        // an edit that opens a note changes the context of the lines below it
        ec::Document plain("あ\nい");
        CHECK(mode->contextKey(plain, 1) == 0);
        plain.replace(0, 0, "［＃ここから３字下げ］");
        CHECK(mode->contextKey(plain, 1) != 0);
    }
    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
