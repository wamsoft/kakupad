// Scripted self test: pushes SDL events through the real event path (keys, text,
// IME composition, mouse) and records screenshots and numbers.
#include <chrono>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <fstream>
#include <filesystem>
#include <string>

#include "paths.hpp"
#include "app.hpp"
#include "ec/utf8.h"

namespace kakupad {
namespace {

FILE* g_log = nullptr;
float g_winPerPt = 1.0f;   // pushed mouse events are in window coordinates
void logf(const char* fmt, ...) {
    if (!g_log) return;
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(g_log, fmt, ap);
    va_end(ap);
    std::fflush(g_log);
}

void pushText(const char* t) {
    SDL_Event e{};
    e.type = SDL_EVENT_TEXT_INPUT;
    e.text.text = t;
    SDL_PushEvent(&e);
}
void pushEditing(const char* t, int start, int length) {
    SDL_Event e{};
    e.type = SDL_EVENT_TEXT_EDITING;
    e.edit.text = t;
    e.edit.start = start;
    e.edit.length = length;
    SDL_PushEvent(&e);
}
void pushKey(SDL_Keycode k, SDL_Keymod mod = SDL_KMOD_NONE) {
    SDL_Event e{};
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.key = k;
    e.key.mod = mod;
    e.key.down = true;
    SDL_PushEvent(&e);
}
void pushWheel(float x, float y, float dy) {
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_WHEEL;
    e.wheel.y = dy;
    e.wheel.mouse_x = x * g_winPerPt;
    e.wheel.mouse_y = y * g_winPerPt;
    SDL_PushEvent(&e);
}
void pushClick(float x, float y, int clicks = 1) {
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.x = x * g_winPerPt;
    e.button.y = y * g_winPerPt;
    e.button.clicks = (Uint8)clicks;
    e.button.down = true;
    SDL_PushEvent(&e);
    e.type = SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.down = false;
    SDL_PushEvent(&e);
}
void pushButton(float x, float y, bool down, SDL_Keymod mod = SDL_KMOD_NONE) {
    SDL_SetModState(mod);
    SDL_Event e{};
    e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.x = x * g_winPerPt;
    e.button.y = y * g_winPerPt;
    e.button.clicks = 1;
    e.button.down = down;
    SDL_PushEvent(&e);
}
void pushMotion(float x, float y) {
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.x = x * g_winPerPt;
    e.motion.y = y * g_winPerPt;
    SDL_PushEvent(&e);
}

const char* kSample =
    "// kakupad self test\n"
    "#include <stdio.h>\n"
    "\n"
    "int main(void) {\n"
    "\tconst char* msg = \"hello, 世界\";\n"
    "\tfor (int i = 0; i < 3; ++i) {\n"
    "\t\tprintf(\"%s %d\\n\", msg, i);  // main loop\n"
    "\t}\n"
    "\treturn 0;\n"
    "}\n"
    "\n"
    "日本語の文章も書ける。「括弧」や句読点、絵文字 \xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7 も。\n";

const char* kProse =
    "\u3000吾輩《わがはい》は猫である。名前はまだ無い。\n"
    "\u3000どこで生れたかとんと見当《けんとう》がつかぬ。何でも薄暗いじめじめした所でニャーニャー泣いていた事だけは記憶している。吾輩はここで始めて人間というものを見た。\n"
    "\n"
    "「えっ、それは｜本当《ほんとう》なの!?」と彼女は言った。\n"
    "\u3000約物の詰め：「『括弧』」、（丸括弧）……そして——終わり。\n"
    "\u300012月25日、2026年のcomputer typesetting（組版）は《《傍点》》付きで。\n"
    "\u3000記号のエスケープ：｜《これはルビではない》\n"
    "\u3000彼は\u201CIt\u2019s fine.\u201Dと言い、［＃言語 de］Straße［＃言語終わり］へ向かった。\n"
    "\u3000同梱のフォントに無い字はOSのフォントで：A\u2252B、\u2985注\u2986\n"
    "\u3000縦書きの引用符は\u201C待て\u201Dのように\u301D\u301Fで組む。\n";

}  // namespace

bool App::selftestStep(int step) {
    const std::string dir = opt_.selftestDir;
    if (!g_log) g_log = std::fopen((dir + "/results.txt").c_str(), "w");
    auto shot = [&](const char* name) {
        const bool ok = screenshot(dir + "/" + name);
        logf("%s %s\n", ok ? "saved" : "FAILED", name);
    };
    g_winPerPt = winPerPt_;
    auto& ed = view_->editor();
    const size_t rastered = lastRaster_;   // lines re-rasterised since the previous step
    lastRaster_ = 0;
    switch (step) {
        case 0:
            logf("scale: window %dx%d pt, %.2f px/pt, %.2f window units/pt, OS display scale %.2f\n", winW_, winH_, density_,
                 winPerPt_, SDL_GetWindowDisplayScale(win_));
            loadText(kSample);
            break;
        case 1:
            shot("01_start.png");
            ed.setCursor(ed.document().lineEnd(3));
            pushText(" // entry");
            break;
        case 2:
            logf("typed: line %zu = \"%s\"\n", (size_t)3, ed.document().lineText(3).c_str());
            pushKey(SDLK_F, SDL_KMOD_CTRL);
            pushText("main");
            break;
        case 3:
            shot("02_find.png");
            logf("find \"%s\": %zu hits, current %d\n", query_.c_str(), hits_.size(), current_);
            pushKey(SDLK_RETURN);   // next hit
            break;
        case 4:
            logf("after Enter: selection %zu..%zu\n", ed.primary().start(), ed.primary().end());
            pushKey(SDLK_H, SDL_KMOD_CTRL);   // replace mode, focus goes to the replacement field
            pushText("entry");
            break;
        case 5:
            shot("03_replace_box.png");
            pushKey(SDLK_RETURN, SDL_KMOD_CTRL);   // replace all
            break;
        case 6:
            shot("04_replaced.png");
            logf("after replace all: hits %zu, status \"%s\", undo depth %zu\n", hits_.size(), status_.c_str(), ed.undoDepth());
            pushKey(SDLK_ESCAPE);   // close find
            break;
        case 7: {
            // IME in the editor: click at the end of the Japanese line, then compose
            const size_t li = ed.document().lineCount() - 2;
            ed.setCursor(ed.document().lineEnd(li));
            pushEditing("にほんごにゅうりょく", 4, 6);
            break;
        }
        case 8:
            shot("05_ime_composing.png");
            logf("composing: rasterised %zu lines\n", rastered);
            logf("composition active %d, document unchanged by preedit: %d\n", ed.composition().active,
                 ed.document().text().find("にほんご") == std::string::npos);
            pushText("日本語入力");
            break;
        case 9:
            shot("06_ime_committed.png");
            break;
        case 10: {
            setMode(proseMode_.get());
            loadText(kProse);
            setPreview(true);
            const std::string t = ed.text();
            ed.setCursor(t.find("見当") + std::string("見当《けんとう》がつかぬ").size());
            logf("prose: %zu blocks\n", preview_->stats().blocks);
            break;
        }
        case 11: {
            shot("08_preview_horizontal.png");
            const auto st = preview_->stats();
            logf("preview first frame: laid out %zu, rasterised %zu\n", st.laidOut, st.rasterised);
            pushText("。");
            break;
        }
        case 12: {
            logf("typing in prose: line now \"%s\"\n", ed.document().lineText(1).substr(0, 60).c_str());
            pushKey(SDLK_Z, SDL_KMOD_CTRL);
            break;
        }
        case 13: {
            // click in the preview on the characters 猫 and 本 (inside a ruby base): the caret goes to that source position
            const std::string t = ed.text();
            int ok = 0, total = 0;
            for (const char* target : {"猫", "本当", "傍点", "括弧』"}) {
                const size_t off = t.find(target);
                auto box = preview_->caretBox(off);
                ++total;
                if (!box) { logf("  no caret box for %s\n", target); continue; }
                auto hitOff = preview_->hit(box->x + box->w / 2 + (preview_->vertical() ? 0.0f : 3.0f),
                                            box->y + box->h / 2 + (preview_->vertical() ? 3.0f : 0.0f));
                const bool good = hitOff && *hitOff == off;
                ok += good;
                logf("  %s click -> %s (%zu vs %zu)\n", target, good ? "ok" : "MISMATCH", hitOff ? *hitOff : (size_t)-1, off);
            }
            logf("preview hit round trip (horizontal): %d/%d\n", ok, total);
            // a real click through the event path
            const size_t off = t.find("猫");
            if (auto box = preview_->caretBox(off)) pushClick(box->x + box->w / 2 + 3.0f, box->y + box->h / 2);
            break;
        }
        case 14:
            logf("event click in preview: caret at %zu, expected %zu, editor line %zu\n", ed.primary().head,
                 ed.text().find("猫"), view_->caretLine() + 1);
            handleCommand(nlohmann::json{{"type", "vertical"}});
            break;
        case 15: {
            shot("09_preview_vertical.png");
            const std::string t = ed.text();
            int ok = 0, total = 0;
            for (const char* target : {"猫", "本当", "傍点", "括弧』", "12月"}) {
                const size_t off = t.find(target);
                auto box = preview_->caretBox(off);
                ++total;
                if (!box) { logf("  no caret box for %s\n", target); continue; }
                auto hitOff = preview_->hit(box->x + box->w / 2, box->y + box->h / 2 + 3.0f);
                const bool good = hitOff && *hitOff == off;
                ok += good;
                logf("  %s click -> %s (%zu vs %zu)\n", target, good ? "ok" : "MISMATCH", hitOff ? *hitOff : (size_t)-1, off);
            }
            logf("preview hit round trip (vertical): %d/%d\n", ok, total);
            // select a range in the editor: it shows in the preview too
            const size_t a = t.find("何でも");
            ed.setSelection(a, a + std::string("何でも薄暗いじめじめした所で").size());
            break;
        }
        case 16:
            shot("10_preview_vertical_selection.png");
            handleCommand(nlohmann::json{{"type", "vertical"}});
            break;
        case 17: {
            // wrapping (prose mode wraps by default): line 2 is a long paragraph
            logf("wrap: %d, line 2 rows %zu\n", view_->wrap(), view_->rowsOf(1));
            // every caret stop of the paragraph: draw the caret, hit its centre, get the same offset back
            const auto& d = ed.document();
            size_t ok = 0, total = 0;
            for (size_t o = d.lineStart(1); o <= d.lineEnd(1); o = ed.boundaries().nextGrapheme(d, o)) {
                auto c = view_->caretBox(o);
                ++total;
                if (c && view_->offsetAt(c->x + 0.5f, c->y + c->h / 2) == o) ++ok;
                if (o == d.lineEnd(1)) break;
            }
            logf("wrapped caret <-> hit round trip: %zu/%zu\n", ok, total);
            // Down from the paragraph start visits each row once, one row per press
            ed.setCursor(d.lineStart(1));
            wrapRows_.clear();
            break;
        }
        case 18: {
            auto c = view_->caretBox(ed.primary().head);
            wrapRows_.push_back(c ? c->y : -1.0f);
            if (ed.document().lineOf(ed.primary().head) == 1 && wrapRows_.size() < 20) {
                pushKey(SDLK_DOWN);
                repeatStep_ = true;
                return true;
            }
            std::string ys;
            bool even = true;
            for (size_t k = 1; k < wrapRows_.size(); ++k) {
                const float dy = wrapRows_[k] - wrapRows_[k - 1];
                ys += std::to_string((int)std::lround(dy)) + " ";
                even = even && std::fabs(dy - 22.5f) < 0.6f;
            }
            logf("Down through the paragraph: row steps %s-> %s\n", ys.c_str(), even ? "one row each" : "UNEVEN");
            // End on a wrapped row stays on that row; End again goes to the line end
            ed.setCursor(ed.document().lineStart(1));
            pushKey(SDLK_END);
            break;
        }
        case 19: {
            auto c0 = view_->caretBox(ed.document().lineStart(1));
            auto c1 = view_->caretBox(ed.primary().head);
            const size_t head = ed.primary().head;
            logf("End on the first row: head %zu (line end %zu), %s\n", head, ed.document().lineEnd(1),
                 c0 && c1 && std::fabs(c0->y - c1->y) < 1.0f && head < ed.document().lineEnd(1) ? "caret stays on that row" : "WRONG ROW");
            shot("11_wrap.png");
            handleCommand(nlohmann::json{{"type", "preview"}});   // close the preview for the rest
            break;
        }
        case 20: {
            // big document: how many lines get rasterised per frame?
            std::string big;
            for (int i = 0; i < 20000; ++i) big += "line " + std::to_string(i) + ": the quick brown fox jumps over the lazy dog\n";
            const auto t0 = std::chrono::steady_clock::now();
            loadText(big);
            needFrame_ = true;
            frame();
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            logf("20000-line document: load + first frame %.1f ms, rasterised %zu lines\n", ms, rastered + lastRaster_);
            logf("  preview open: %zu blocks, laid out so far %zu\n", preview_->stats().blocks, preview_->stats().laidOut);
            previewLaid_ = preview_->stats().laidOut;
            lastRaster_ = 0;
            pushKey(SDLK_DOWN);
            break;
        }
        case 21:
            logf("caret move: rasterised %zu lines\n", rastered);
            pushText("x");
            break;
        case 22:
            logf("typing one char: rasterised %zu lines; preview laid out %zu paragraphs\n", rastered, preview_->stats().laidOut - previewLaid_);
            pushWheel(400, 300, -3);
            break;
        case 23: {
            logf("wheel scroll by 9 lines: rasterised %zu lines\n", rastered);
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < 60; ++i) {
                view_->onWheel(0, -1);
                needFrame_ = true;
                frame();
            }
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            logf("60 frames of scrolling: %.1f ms per frame (vsync included)\n", ms / 60);
            pushKey(SDLK_END, SDL_KMOD_CTRL);
            break;
        }
        case 24:
            shot("07_big_document_end.png");
            logf("caret line %zu of %zu\n", view_->caretLine() + 1, ed.document().lineCount());
            pushKey(SDLK_COMMA, SDL_KMOD_CTRL);   // open the settings
            break;
        case 25: {
            logf("settings open: %d\n", settingsOpen_ ? 1 : 0);
            shot("12_settings_editor.png");
            handleCommand(nlohmann::json{{"type", "settingsTab"}, {"tab", "viewer"}});
            // change some values the way the dialog does
            auto set = [&](const char* key, nlohmann::json v) { handleCommand(nlohmann::json{{"type", "setting"}, {"key", key}, {"value", v}}); };
            set("editorFontSize", 3);
            set("tcyDigits", 9);   // clamps to 4
            set("uprightCapitals", 3);
            set("autoEnglish", false);
            set("editorLineHeight", 5);   // 1.5 -> 2.0
            set("tabWidth", -2);          // 4 -> 2
            set("insertSpaces", true);
            set("lineNumbers", false);
            set("highlightLine", false);
            set("wrapCode", true);
            break;
        }
        case 26:
            shot("13_settings_viewer_changed.png");
            handleCommand(nlohmann::json{{"type", "settingsTab"}, {"tab", "system"}});
            break;
        case 27:
            shot("14_settings_system.png");
            logf("language: setting \"%s\", in use \"%s\"\n", settings_.uiLanguage.c_str(), lang_.c_str());
            handleCommand(nlohmann::json{{"type", "setting"}, {"key", "uiLanguage"}, {"value", "en"}});
            break;
        case 28:
            logf("language after choosing English: \"%s\", status \"%s\"\n", lang_.c_str(), status_.c_str());
            shot("14_settings_system_en.png");
            handleCommand(nlohmann::json{{"type", "settingsTab"}, {"tab", "viewer"}});
            break;
        case 29:
            shot("14_settings_viewer_en.png");
            handleCommand(nlohmann::json{{"type", "settingsTab"}, {"tab", "editor"}});
            break;
        case 30:
            shot("14_settings_editor_en.png");
            pushKey(SDLK_ESCAPE);   // close
            break;
        case 31: {
            logf("settings closed by Esc: %d\n", settingsOpen_ ? 0 : 1);
            logf("editor font %.0f pt, preview tcy %d, upright %d, latin language \"%s\"\n", view_->fontSize(),
                 preview_->settings().tcyDigits, preview_->settings().uprightCapitals,
                 preview_->settings().latinLanguage.c_str());
            const auto& o = view_->options();
            logf("editor options: line height %.1f, tab %d, spaces %d, numbers %d, highlight %d, wrap %d, autoIndent %d\n",
                 o.lineHeight, o.tabWidth, o.insertSpaces ? 1 : 0, o.lineNumbers ? 1 : 0, o.highlightLine ? 1 : 0,
                 view_->wrap() ? 1 : 0, ed.options().autoIndent ? 1 : 0);
            Settings back;
            const bool read = back.load(settingsPath_);
            logf("settings file read back: %d (editorFontSize %.0f, lineHeight %.1f, tabWidth %d, tcyDigits %d, uprightCapitals %d, autoEnglish %d)\n",
                 read ? 1 : 0, back.editorFontSize, back.editorLineHeight, back.tabWidth, back.tcyDigits, back.uprightCapitals,
                 back.autoEnglish ? 1 : 0);
            shot("15_editor_options_en.png");
            pushKey(SDLK_TAB);   // spaces now, two of them
            break;
        }
        case 32: {
            const size_t line = view_->caretLine();
            const auto& d = ed.document();
            const std::string text = ed.text().substr(d.lineStart(line), d.lineEnd(line) - d.lineStart(line));
            logf("Tab with spaces, width 2: line is \"%s\" (%s)\n", text.c_str(), text == "  " ? "ok" : "WRONG");
            ed.undo();
            handleCommand(nlohmann::json{{"type", "setting"}, {"key", "reset"}});
            break;
        }
        case 33: {
            const bool same = settings_.toJson() == Settings{}.toJson();
            logf("reset to defaults: %d (editor font %.0f pt, line height %.1f, numbers %d, wrap %d)\n", same ? 1 : 0,
                 view_->fontSize(), view_->options().lineHeight, view_->options().lineNumbers ? 1 : 0, view_->wrap() ? 1 : 0);
            break;
        }
        // ---- Markdown mode -------------------------------------------------------------
        case 34: {
            const std::string md = dataDir() + "/../tests/markdown_sample.md";
            const bool opened = openFile(md);
            logf("markdown: opened %d, mode %s, edit view wraps %d\n", opened ? 1 : 0, mode_->id().c_str(), view_->wrap() ? 1 : 0);
            setPreview(true);
            break;
        }
        case 35: {
            static int waits = 0;
            if (mdPreview_->pending() && waits++ < 300) {
                SDL_Delay(10);
                repeatStep_ = true;
                return true;
            }
            const auto& st = mdPreview_->stats();
            logf("markdown preview: built %d, %zu blocks, convert %.1f ms, layout %.1f ms\n", mdPreview_->built() ? 1 : 0, st.blocks,
                 st.convertMs, st.layoutMs);
            for (const std::string& w : mdPreview_->warnings()) logf("  warning: %s\n", w.c_str());
            shot("16_markdown.png");
            // preview point -> document line: every point of a block lands inside the block's source lines
            const float px = editorWidth() + 60.0f;
            int ok = 0, total = 0;
            for (float y = 40.0f + 2.0f; y < (float)winH_ - 26.0f; y += 6.0f) {
                const auto [b, e] = mdPreview_->linesAt(y);
                if (b < 0) continue;
                ++total;
                if (auto off = mdPreview_->hit(px, y)) {
                    const int line = (int)ed.document().lineOf(*off);
                    if (line >= b && line < e) ++ok;
                }
            }
            logf("markdown preview point -> line inside the block: %d/%d\n", ok, total);
            // a real click on the table
            const std::string text = ed.text();
            const size_t at = text.find("| みかん");
            const int tableLine = (int)ed.document().lineOf(at);
            float cy = -1;
            for (float y = 40.0f + 2.0f; y < (float)winH_ - 26.0f && cy < 0; y += 2.0f) {
                const auto [b, e] = mdPreview_->linesAt(y);
                if (b <= tableLine && tableLine < e) cy = y + 6.0f;
            }
            logf("table row line %d, at preview y %.0f\n", tableLine + 1, cy);
            if (cy > 0) pushClick(px, cy);
            break;
        }
        case 36: {
            const size_t line = view_->caretLine();
            const auto [b, e] = mdPreview_->linesAt(mouseY_);
            logf("click in the Markdown preview: caret line %zu, block lines %d..%d (%s)\n", line + 1, b + 1, e,
                 (int)line >= b && (int)line < e ? "ok" : "WRONG");
            // edit: add a sentence to the first paragraph; the preview follows once the text settles
            const std::string text = ed.text();
            const size_t at = text.find("のルビ。");
            ed.setCursor(at + std::string("のルビ。").size());
            pushText("追記した文。");
            previewLaid_ = mdPreview_->stats().builds;
            break;
        }
        case 37: {
            static int waits = 0;
            if (mdPreview_->stats().builds == previewLaid_ && waits++ < 300) {
                SDL_Delay(10);
                repeatStep_ = true;
                return true;
            }
            logf("after typing: rebuilt %d (waited %d ms), convert %.1f ms, layout %.1f ms\n",
                 mdPreview_->stats().builds > previewLaid_ ? 1 : 0, waits * 10, mdPreview_->stats().convertMs,
                 mdPreview_->stats().layoutMs);
            shot("17_markdown_edited.png");
            // move the caret to the maths line: the preview follows it
            ed.setCursor(ed.text().find("数式 $E"));
            break;
        }
        case 38: {
            for (const std::string& w : mdPreview_->warnings()) logf("  warning: %s\n", w.c_str());
            shot("18_markdown_math.png");
            break;
        }
        // ---- drag selection in the preview ---------------------------------------------
        case 39: {   // Markdown: from the list to the quote (whole lines)
            ed.setCursor(0);
            mdPreview_->followLine(0);
            break;
        }
        case 40: {
            const float px = editorWidth() + 80.0f;
            auto yOf = [&](int line) {
                for (float y = 42.0f; y < (float)winH_ - 26.0f; y += 2.0f) {
                    const auto [b, e] = mdPreview_->linesAt(y);
                    if (b <= line && line < e) return y + 4.0f;
                }
                return -1.0f;
            };
            const int listLine = (int)ed.document().lineOf(ed.text().find("- りんご"));
            const int quoteLine = (int)ed.document().lineOf(ed.text().find("> 二行目"));
            dragFrom_ = yOf(listLine);
            dragTo_ = yOf(quoteLine);
            logf("md drag: list line %d at y %.0f, quote line %d at y %.0f\n", listLine + 1, dragFrom_, quoteLine + 1, dragTo_);
            pushButton(px, dragFrom_, true);
            pushMotion(px, dragFrom_ + 10.0f);
            pushMotion(px, dragTo_);
            pushButton(px, dragTo_, false);
            break;
        }
        case 41: {
            const auto& d = ed.document();
            const auto& sel = ed.primary();
            const size_t l0 = d.lineOf(sel.start()), l1 = d.lineOf(sel.end());
            const bool whole = sel.start() == d.lineStart(l0) && (sel.end() == d.lineStart(l1) || sel.end() == d.length());
            const int listLine = (int)d.lineOf(ed.text().find("- りんご"));
            const int quoteLine = (int)d.lineOf(ed.text().find("> 二行目"));
            const bool ok = whole && (int)l0 <= listLine + 3 && (int)l0 >= listLine - 3 && (int)l1 > quoteLine - 3 && (int)l1 <= quoteLine + 3;
            logf("md drag selection: lines %zu..%zu, whole lines %d (%s)\n", l0 + 1, l1, whole ? 1 : 0, ok ? "ok" : "WRONG");
            shot("19_markdown_drag.png");
            // a drag held below the pane scrolls it and extends the selection
            const float px = editorWidth() + 80.0f;
            dragHeadBefore_ = sel.end();
            pushButton(px, dragFrom_, true);
            pushMotion(px, dragFrom_ + 10.0f);
            pushMotion(px, (float)winH_ - 4.0f);
            dragFrames_ = 0;
            break;
        }
        case 42: {
            if (dragFrames_++ < 60) {
                SDL_Delay(10);
                repeatStep_ = true;
                return true;
            }
            const size_t end = ed.primary().end();
            logf("md drag past the bottom: selection end %zu -> %zu (%s)\n", dragHeadBefore_, end, end > dragHeadBefore_ ? "ok" : "WRONG");
            pushButton(editorWidth() + 80.0f, (float)winH_ - 4.0f, false);
            break;
        }
        case 43: {   // prose: character precision
            setMode(proseMode_.get());
            ed.setCursor(0);
            break;
        }
        case 44: {
            const std::string text = ed.text();
            const size_t a = text.find("本文の段落です"), b = text.find("のルビ");
            auto ba = preview_->caretBox(a), bb = preview_->caretBox(b);
            if (!ba || !bb) {
                logf("prose drag: caret boxes missing (%d %d) WRONG\n", ba ? 1 : 0, bb ? 1 : 0);
                break;
            }
            proseA_ = a;
            proseB_ = b;
            const float ax = ba->x + 3.0f, ay = ba->y + ba->h / 2, bx = bb->x + 3.0f, by = bb->y + bb->h / 2;
            pushButton(ax, ay, true);
            pushMotion(ax + 8.0f, ay);
            pushMotion(bx, by);
            pushButton(bx, by, false);
            break;
        }
        case 45: {
            const auto& sel = ed.primary();
            const bool ok = sel.start() == proseA_ && sel.end() == proseB_;
            logf("prose drag selection: %zu..%zu, want %zu..%zu (%s)\n", sel.start(), sel.end(), proseA_, proseB_, ok ? "ok" : "WRONG");
            shot("20_prose_drag.png");
            // a click without moving still only places the caret
            auto bb = preview_->caretBox(proseB_);
            if (bb) pushClick(bb->x + 3.0f, bb->y + bb->h / 2);
            break;
        }
        case 46: {
            logf("click without a drag: selection empty %d\n", ed.primary().empty() ? 1 : 0);
            setMode(markdownMode_.get());
            break;
        }
        // ---- page view and PDF ----------------------------------------------------------
        case 47: {
            openPdf(true);
            ed.setCursor(ed.text().find("## 表"));
            break;
        }
        case 48:
        case 51:
        case 55: {
            static int waits = 0;
            if (pageView_->pending() && waits++ < 1000) {
                SDL_Delay(10);
                repeatStep_ = true;
                return true;
            }
            waits = 0;
            logf("pages (%s): %zu pages, built in %.1f ms\n", mode_->id().c_str(), pageView_->pageCount(), pageView_->stats().buildMs);
            for (const std::string& w : pageView_->warnings()) logf("  warning: %s\n", w.c_str());
            forceSync_ = true;   // follow the caret on the fresh pages
            break;
        }
        case 49: {
            shot("21_pages_markdown.png");
            const std::string pdf = opt_.selftestDir + "/pages_markdown.pdf";
            const std::string err = pageView_->exportPdf(pdf);
            std::error_code ec;
            logf("pdf (markdown): %s, %zu bytes\n", err.empty() ? "ok" : err.c_str(), (size_t)std::filesystem::file_size(pdf, ec));
            // a click on the page lands in the block it shows
            const float px = 360.0f + (winW_ - 360.0f) * 0.5f;   // the PDF screen's page area
            int ok = 0, total = 0;
            for (float y = 60.0f; y < (float)winH_ - 40.0f; y += 23.0f)
                if (auto off = pageView_->hit(px, y)) {
                    ++total;
                    if (*off == ed.document().lineStart(ed.document().lineOf(*off))) ++ok;
                }
            logf("markdown page clicks landing on line starts: %d/%d\n", ok, total);
            pageView_->setFitWhole(false);   // the prose pages are shot at the page width
            break;
        }
        case 50: {
            setMode(proseMode_.get());
            ed.setCursor(ed.text().find("のルビ"));
            break;
        }
        case 52: {
            shot("22_pages_prose.png");
            // caret -> page -> click -> same offset, over a run of characters
            const std::string text = ed.text();
            const size_t from = text.find("本文の段落です"), to = text.find("English text");
            int ok = 0, total = 0;
            for (size_t off = from; off < to; ) {
                size_t len = 1;
                ec::utf8::decode(ed.document().text(off, 4), 0, len);
                if (auto box = pageView_->caretBox(off)) {
                    ++total;
                    const auto back = pageView_->hit(box->x + box->w / 2 + 1.0f, box->y + box->h / 2);
                    if (back && *back == off) ++ok;
                    else if (total - ok <= 3) logf("  prose page round trip: %zu -> %zd\n", off, back ? (ptrdiff_t)*back : (ptrdiff_t)-1);
                }
                off += len;
            }
            logf("prose page caret <-> click round trip: %d/%d\n", ok, total);
            const std::string pdf = opt_.selftestDir + "/pages_prose.pdf";
            const std::string err = pageView_->exportPdf(pdf);
            std::error_code ec;
            logf("pdf (prose): %s, %zu bytes\n", err.empty() ? "ok" : err.c_str(), (size_t)std::filesystem::file_size(pdf, ec));
            pageView_->setFitWhole(true);
            changeSetting("pageVertical", nlohmann::json(true));
            changeSetting("pageColumns", nlohmann::json(1));
            break;
        }
        case 53: break;   // let the rebuild start
        case 54: break;
        case 56: {
            shot("23_pages_prose_vertical_2col.png");
            const std::string pdf = opt_.selftestDir + "/pages_prose_vertical.pdf";
            const std::string err = pageView_->exportPdf(pdf);
            std::error_code ec;
            logf("pdf (prose, vertical, 2 columns): %s, %zu bytes, %zu pages\n", err.empty() ? "ok" : err.c_str(),
                 (size_t)std::filesystem::file_size(pdf, ec), pageView_->pageCount());
            if (auto box = pageView_->caretBox(ed.primary().head)) {
                const auto back = pageView_->hit(box->x + box->w / 2, box->y + box->h / 2 + 1.0f);
                logf("vertical page caret -> click: %s\n", back && *back == ed.primary().head ? "ok" : "WRONG");
            }
            changeSetting("pageVertical", nlohmann::json(false));
            changeSetting("pageColumns", nlohmann::json(-1));
            openPdf(false);
            setMode(markdownMode_.get());
            break;
        }
        // ---- code colouring (Lexilla) ----
        case 57: {
            const std::string src = dataDir() + "/../tests/code_sample.cpp";
            const bool opened = openFile(src);
            logf("code: opened %d, mode %s, language '%s'\n", opened, mode_->id().c_str(), view_->language().c_str());
            break;
        }
        case 58: {
            shot("24_code_colors.png");
            auto& d = ed.document();
            // line 5 ("   行をまたいでも") is inside the block comment: one span over the whole line
            auto inside = view_->documentColors(5);
            const bool whole = inside.size() == 1 && inside[0].from == 0 && inside[0].to == d.lineText(5).size();
            logf("block comment carried to the next lines: %s\n", whole ? "ok" : "WRONG");
            const typeset::Color commentColor = whole ? inside[0].color : typeset::Color{};
            // line 9 has a keyword and a number
            logf("line 9 spans: %zu\n", view_->documentColors(9).size());
            // open a comment at the top: the lines below turn into comment, and back after undo
            const auto before = view_->documentColors(9);
            ed.setSelection(d.lineStart(7), d.lineStart(7));   // after the comment's */: nothing closes it
            ed.insertText("/*");
            const auto during = view_->documentColors(9);
            const bool allComment = during.size() == 1 && during[0].color.r == commentColor.r &&
                                    during[0].color.g == commentColor.g && during[0].color.b == commentColor.b;
            ed.undo();
            const auto after = view_->documentColors(9);
            logf("typing /* recolours the lines below: %s, undo restores: %s (lexing %.2f ms)\n",
                 allComment ? "ok" : "WRONG", after.size() == before.size() ? "ok" : "WRONG", view_->lastHighlightMs());
            break;
        }
        case 59: {
            // a large file: 64 copies of the sample
            const std::string one = ed.text();
            std::string big;
            for (int i = 0; i < 64 * 20; ++i) big += one;
            loadText(std::move(big));
            view_->documentColors(0);
            logf("large file: %zu lines, %.0f KB, lexing %.1f ms\n", ed.document().lineCount(),
                 ed.document().length() / 1024.0, view_->lastHighlightMs());
            // typing in a large file: no lexing on the keystroke, the other lines keep their colours,
            // and the lexing comes once typing pauses
            const auto keep = view_->documentColors(40000);
            const auto t0 = SDL_GetTicks();
            ed.setSelection(0, 0);
            ed.insertText("x");
            view_->draw();
            const bool deferred = !view_->highlightDueForTest() && view_->linesColoured(40000) == keep.size();
            while (SDL_GetTicks() - t0 < 260) SDL_Delay(10);
            const bool due = view_->dirty();
            view_->draw();
            logf("large file, one keystroke: lexing deferred %s, done after the pause %s (%.1f ms)\n",
                 deferred ? "ok" : "WRONG", due && !view_->highlightDueForTest() ? "ok" : "WRONG", view_->lastHighlightMs());
            break;
        }
        case 60: {
            changeSetting("codeColors", nlohmann::json(false));
            logf("colouring off: language '%s'\n", view_->language().c_str());
            changeSetting("codeColors", nlohmann::json(true));
            logf("colouring on: language '%s'\n", view_->language().c_str());
            // the language list, opened from the status bar
            const std::string src = dataDir() + "/../tests/code_sample.cpp";
            openFile(src);
            handleCommand(nlohmann::json{{"type", "langPicker"}, {"open", true}});
            break;
        }
        case 61: {
            shot("25_language_picker.png");
            logf("language picker open: %d, typing blocked: %d\n", langPickerOpen_ ? 1 : 0,
                 inEditor(200.0f, 200.0f) ? 0 : 1);
            handleCommand(nlohmann::json{{"type", "language"}, {"value", "python"}});
            logf("chose python: language '%s', picker closed %d\n", view_->language().c_str(), langPickerOpen_ ? 0 : 1);
            handleCommand(nlohmann::json{{"type", "language"}, {"value", "none"}});
            logf("chose plain: language '%s'\n", view_->language().c_str());
            handleCommand(nlohmann::json{{"type", "language"}, {"value", "auto"}});
            logf("chose auto: language '%s'\n", view_->language().c_str());
            // from prose mode, a language switches to code mode
            setMode(proseMode_.get());
            handleCommand(nlohmann::json{{"type", "language"}, {"value", "rust"}});
            logf("from prose, chose rust: mode %s, language '%s'\n", mode_->id().c_str(), view_->language().c_str());
            // opening a file goes back to its own language
            openFile(dataDir() + "/../tests/code_sample.cpp");
            logf("reopened: choice %s, language '%s'\n", langChoice_.c_str(), view_->language().c_str());
            // help, in Japanese
            changeSetting("uiLanguage", nlohmann::json("ja"));
            SDL_KeyboardEvent f1{};
            f1.key = SDLK_F1;
            handleKey(f1);
            logf("help: open %d, typing blocked %d\n", helpOpen_ ? 1 : 0, inEditor(200.0f, 300.0f) ? 0 : 1);
            dragFrames_ = 0;
            break;
        }
        case 62:
        case 64:
            if (helpView_->pending() && dragFrames_++ < 300) {   // the manual is being set
                SDL_Delay(10);
                repeatStep_ = true;
                return true;
            }
            dragFrames_ = 0;
            logf("help (%s): %zu blocks, built in %.1f ms, warnings %zu\n", helpLang_.c_str(), helpView_->stats().blocks,
                 helpView_->stats().convertMs + helpView_->stats().layoutMs, helpView_->warnings().size());
            for (const auto& w : helpView_->warnings()) logf("  warning: %s\n", w.c_str());
            shot(step == 62 ? "26_help_ja.png" : "28_help_en.png");
            if (step == 62) helpView_->onWheel(0.0f, -16.0f);   // on to the shortcut tables
            break;
        case 63:
            shot("27_help_ja_scrolled.png");
            changeSetting("uiLanguage", nlohmann::json("en"));   // the help follows the UI language
            break;
        case 65: {
            SDL_KeyboardEvent esc{};
            esc.key = SDLK_ESCAPE;
            handleKey(esc);
            logf("help closed by Esc: %d\n", helpOpen_ ? 0 : 1);
            changeSetting("uiLanguage", nlohmann::json("auto"));
            break;
        }
        case 66: {
            // files: saving goes through a temporary file; a failed save keeps the document unsaved
            namespace fs = std::filesystem;
            const std::string file = dir + "/save_test.txt";
            loadText("abc\n");
            encoding_ = typeset::text::TextEncoding::Utf8Bom;
            ed.insertText("x");
            const bool saved = saveFile(file);
            std::ifstream in(fs::u8path(file), std::ios::binary);
            std::stringstream got;
            got << in.rdbuf();
            in.close();
            std::error_code fe;
            const bool tmpLeft = fs::exists(fs::u8path(file + ".kakupad-tmp"), fe);
            logf("save: %s\n", saved && got.str() == "\xEF\xBB\xBFxabc\n" && !tmpLeft && !ed.isModified() ? "ok" : "WRONG");
            ed.insertText("y");
            const bool toFolder = saveFile(dir);   // a folder: must fail and leave the document modified
            logf("save to a folder fails: %s\n", !toFolder && ed.isModified() ? "ok" : "WRONG");
            const std::string before = path_;
            const bool openedFolder = openFile(dir);
            logf("open a folder refused: %s\n", !openedFolder && path_ == before ? "ok" : "WRONG");
            // Shift_JIS: read, edited and written back in Shift_JIS; a character it lacks refuses the save
            {
                const std::string sjisFile = dir + "/sjis_test.txt";
                {
                    std::ofstream out(fs::u8path(sjisFile), std::ios::binary);
                    out << "\x93\xFA\x96\x7B\x8C\xEA\r\n";   // 日本語 CR LF
                }
                const bool opened = openFile(sjisFile);
                const bool asSjis = encoding_ == typeset::text::TextEncoding::ShiftJis;
                const bool text = ed.text().rfind("日本語", 0) == 0;
                ed.setSelection(0, 0);
                ed.insertText("新");
                const bool savedSjis = saveFile(sjisFile);
                std::ifstream sin(fs::u8path(sjisFile), std::ios::binary);
                std::stringstream sgot;
                sgot << sin.rdbuf();
                sin.close();
                logf("shift_jis open / save: %s\n",
                     opened && asSjis && text && savedSjis && sgot.str() == "\x90\x56\x93\xFA\x96\x7B\x8C\xEA\r\n" ? "ok" : "WRONG");
                ed.insertText("\xF0\x9F\x98\x80");   // 😀: not in Shift_JIS
                const bool savedEmoji = saveFile(sjisFile);
                logf("shift_jis unmappable refused: %s\n", !savedEmoji && ed.isModified() ? "ok" : "WRONG");
                ed.undo();
                ed.markSaved();
            }
            encoding_ = typeset::text::TextEncoding::Utf8;
            // regex replace of one hit sees the text around it (lookahead)
            loadText("foobar foobaz\n");
            query_ = "(foo)(?=bar)";
            replacement_ = "<$1>";
            regex_ = true;
            caseSensitive_ = true;
            wholeWord_ = false;
            openFind(true);
            runSearch();
            if (!hits_.empty()) ed.setSelection(hits_[0].start, hits_[0].end);
            replaceOne();
            logf("regex replace with lookahead: \"%s\" (%s)\n", ed.text().c_str(), ed.text() == "<foo>bar foobaz\n" ? "ok" : "WRONG");
            closeFind();
            regex_ = false;
            query_.clear();
            replacement_.clear();
            // settings: out-of-range or wrongly typed numbers keep the default
            const std::string sfile = dir + "/bad_settings.json";
            {
                std::ofstream so(fs::u8path(sfile), std::ios::binary);
                so << "{\"tabWidth\": 1e300, \"editorFontSize\": \"big\", \"wheelLines\": 7}";
            }
            Settings bad;
            bad.load(sfile);
            logf("bad numbers in settings ignored: tabWidth %d, wheelLines %d (%s)\n", bad.tabWidth, bad.wheelLines, bad.tabWidth == Settings{}.tabWidth && bad.wheelLines == 7 ? "ok" : "WRONG");
            break;
        }
        case 67: {
            // a Shift_JIS text with Aozora Bunko notes: prose mode, notes over lines, page break on the pages
            openFile(dataDir() + "/../tests/aozora_sample_sjis.txt");
            logf("aozora sample: %s, %s\n", typeset::text::encodingName(encoding_), mode_ == proseMode_.get() ? "prose" : "WRONG mode");
            pageView_->setFitWhole(true);
            openPdf(true);
            break;
        }
        case 68: {
            static int waits = 0;
            if (pageView_->pending() && waits++ < 1000) {
                SDL_Delay(10);
                repeatStep_ = true;
                return true;
            }
            waits = 0;
            shot("29_pages_aozora.png");
            // ［＃改ページ］ starts the second chapter on page 2
            logf("aozora pages: %zu (%s)\n", pageView_->pageCount(), pageView_->pageCount() == 2 ? "ok" : "WRONG");
            for (const std::string& w : pageView_->warnings()) logf("  warning: %s\n", w.c_str());
            openPdf(false);
            break;
        }
        case 69: {
            // the encoding list: reopen in another encoding, save in another one
            namespace fs = std::filesystem;
            const std::string title = "試しの物語";
            reopenInEncoding("utf-8");   // Shift_JIS bytes read as UTF-8: replacement characters
            const bool asUtf8 = encoding_ == typeset::text::TextEncoding::Utf8 && ed.text().find("\xEF\xBF\xBD") != std::string::npos;
            reopenInEncoding("auto");
            const bool back = encoding_ == typeset::text::TextEncoding::ShiftJis && ed.text().find(title) != std::string::npos;
            logf("reopen in an encoding: %s\n", asUtf8 && back ? "ok" : "WRONG");
            const std::string copy = dir + "/aozora_copy.txt";
            std::error_code fe;
            fs::copy_file(fs::u8path(path_), fs::u8path(copy), fs::copy_options::overwrite_existing, fe);
            openFile(copy);
            saveInEncoding("utf-8");
            std::ifstream in(fs::u8path(copy), std::ios::binary);
            std::stringstream got;
            got << in.rdbuf();
            in.close();
            const std::string bytes = got.str();
            logf("save in an encoding: %s\n", encoding_ == typeset::text::TextEncoding::Utf8 && typeset::text::isValidUtf8(bytes) &&
                                                      bytes.rfind(title, 0) == 0 && !ed.isModified() ? "ok" : "WRONG");
            encPickerOpen_ = true;
            break;
        }
        case 70: {
            shot("30_encoding_picker.png");
            break;
        }
        // Pressing outside a list or the settings box closes it, and does not reach the button behind it.
        // The press and the release go in separate steps: in one frame the UI would see neither.
        case 71: pushButton(200.0f, 200.0f, true); break;   // over the text
        case 72: pushButton(200.0f, 200.0f, false); break;
        case 73:
            logf("encoding list closed by pressing outside: %s\n", !encPickerOpen_ ? "ok" : "WRONG");
            encPickerOpen_ = false;
            langPickerOpen_ = true;
            break;
        case 74: pushButton((float)winW_ - 30.0f, 20.0f, true); break;   // the Settings button is there
        case 75: pushButton((float)winW_ - 30.0f, 20.0f, false); break;
        case 76:
            logf("language list closed by pressing outside: %s, the button behind it not pressed: %s\n", !langPickerOpen_ ? "ok" : "WRONG",
                 !settingsOpen_ ? "ok" : "WRONG");
            langPickerOpen_ = false;
            openSettings(true);
            break;
        case 77: pushButton(5.0f, (float)winH_ * 0.5f, true); break;
        case 78: pushButton(5.0f, (float)winH_ * 0.5f, false); break;
        case 79:
            logf("settings closed by pressing outside: %s\n", !settingsOpen_ ? "ok" : "WRONG");
            openSettings(false);
            break;
        default:
            if (g_log) std::fclose(g_log);
            g_log = nullptr;
            return false;
    }
    return true;
}

}  // namespace kakupad
