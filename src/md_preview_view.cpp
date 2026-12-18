#include "paths.hpp"
#include "md_preview_view.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>

namespace kakupad {

using namespace typeset;

namespace {

constexpr Uint64 kSettleMs = 300;      // rebuild once the text has been still this long
constexpr float kMaxTexPx = 8000.0f;   // taller blocks are rasterised as visible slices
constexpr float kSide = 20.0f, kTop = 16.0f, kBottom = 40.0f;   // margins of the continuous page (pt)

double msSince(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

void fill(SDL_Renderer* r, float x, float y, float w, float h, float dn, Uint8 cr, Uint8 cg, Uint8 cb, Uint8 ca) {
    SDL_SetRenderDrawColor(r, cr, cg, cb, ca);
    const SDL_FRect f{x * dn, y * dn, w * dn, h * dn};
    SDL_RenderFillRect(r, &f);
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
    m.set("lazy", md::Value::makeBool(true));   // declared: opened on first use, not read up front
    return m;
}

}  // namespace

MdPreviewView::MdPreviewView(SDL_Renderer* renderer, ec::Editor& editor, std::string fontDir)
    : ren_(renderer), ed_(editor), fontDir_(std::move(fontDir)) {}

MdPreviewView::~MdPreviewView() { dropTextures(); }

void MdPreviewView::setBaseDir(std::string dir) {
    if (dir.empty()) dir = ".";
    if (dir == baseDir_) return;
    baseDir_ = std::move(dir);
    force_ = recreate_ = true;
}

void MdPreviewView::setFontSize(float size) {
    size = std::clamp(size, 8.0f, 48.0f);
    if (size == fontSize_) return;
    fontSize_ = size;
    force_ = recreate_ = true;
}

void MdPreviewView::reset() {
    force_ = true;
    scroll_ = 0.0;
}

void MdPreviewView::setActive(bool active) {
    if (active == active_) return;
    active_ = active;
    if (active) dirty_ = true;
}

bool MdPreviewView::pending() const {
    return active_ && (force_ || layoutDirty_ || ed_.document().version() != builtVersion_);
}

bool MdPreviewView::tick() {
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
    if (layoutDirty_ && conv_ && convOk_) {
        layout();
        return true;
    }
    return false;
}

void MdPreviewView::build() {
    builtVersion_ = ed_.document().version();
    force_ = false;
    const auto t0 = std::chrono::steady_clock::now();
    // fonts: the bundled ones (the converter's own defaults look in its working folder and the OS)
    md::Value overrides = md::Value::makeMap();
    md::Value fonts = md::Value::makeList();
    fonts.list.push_back(fontEntry(fontDir_ + "/NotoSerifJP-Regular.otf", "serif"));
    fonts.list.push_back(fontEntry(fontDir_ + "/NotoSansJP-Regular.otf", "sans"));
    fonts.list.push_back(fontEntry(fontDir_ + "/NotoSerifJP-Bold.otf", "serif-bold", "serif", 700));
    fonts.list.push_back(fontEntry(fontDir_ + "/NotoColorEmoji.ttf", "emoji"));
    overrides.set("fonts", fonts);
    if (!mathResDir().empty()) {   // a package keeps MicroTeX's resources in data/microtex_res
        md::Value math = md::Value::makeMap();
        math.set("res_dir", md::Value::makeString(mathResDir()));
        overrides.set("math", math);
    }
    overrides.set("size", md::Value::makeNumber(fontSize_));
    overrides.set("links", md::Value::makeString("none"));           // no footnotes for URLs on screen
    overrides.set("link_color", md::Value::makeString("#1d4ed8"));
    try {
        if (recreate_ || !conv_)
            conv_ = std::make_unique<md::Converter>(md::Options{}, baseDir_, overrides, md::Safety::untrusted());
        recreate_ = false;
        convOk_ = false;
        conv_->convert(ed_.text());   // converts again in place: fonts opened by the last build are kept
        convOk_ = true;
        warnings_ = conv_->warnings();
        ranges_ = conv_->sourceRanges();
    } catch (const std::exception& e) {
        warnings_ = {std::string("error: ") + e.what()};
        return;   // keep showing the last good layout (doc_)
    }
    stats_.convertMs = msSince(t0);
    ++stats_.builds;
    layout();
}

void MdPreviewView::layout() {
    layoutDirty_ = false;
    if (!conv_ || !convOk_ || rect_.w <= 0) return;
    page::PageMaster master = conv_->pageSequence().master;
    // the preview is one continuous horizontal page at the pane's width (like mdyomu's scroll view)
    master.writingMode = WritingMode::HorizontalTb;
    master.columns = 1;
    master.size.w = std::max(160.0f, rect_.w);
    master.margin.inner = master.margin.outer = kSide;
    master.margin.top = kTop;
    master.margin.bottom = kBottom;
    const auto t0 = std::chrono::steady_clock::now();
    doc_ = conv_->layoutContinuous(master);
    stats_.layoutMs = msSince(t0);
    ++stats_.layouts;
    stats_.blocks = doc_.blocks.size();
    dropTextures();
    tex_.resize(doc_.blocks.size());
    clampScroll();
    dirty_ = true;
}

void MdPreviewView::dropTextures() {
    for (Tex& t : tex_)
        if (t.tex) SDL_DestroyTexture(t.tex);
    tex_.clear();
}

void MdPreviewView::setRect(const SDL_FRect& rect, float density) {
    if (rect.w != rect_.w) layoutDirty_ = true;
    if (density != density_) {
        for (Tex& t : tex_)
            if (t.tex) {
                SDL_DestroyTexture(t.tex);
                t.tex = nullptr;
            }
    }
    rect_ = rect;
    density_ = density;
    clampScroll();
    dirty_ = true;
}

bool MdPreviewView::contains(float x, float y) const {
    return x >= rect_.x && x < rect_.x + rect_.w && y >= rect_.y && y < rect_.y + rect_.h;
}

double MdPreviewView::maxScroll() const { return std::max(0.0, doc_.height - rect_.h * 0.5); }

void MdPreviewView::clampScroll() { scroll_ = std::clamp(scroll_, 0.0, maxScroll()); }

md::SourceRange MdPreviewView::rangeOf(size_t block) const {
    const page::BlockResult& b = doc_.blocks[block];
    if (b.kind != page::BlockResult::Kind::Block || b.blockIndex >= ranges_.size()) return {};
    return ranges_[b.blockIndex];
}

// Document y of line `line`: inside the block whose source range holds it (linear inside the block),
// else the top of the first block after it.
double MdPreviewView::posOfLine(size_t line) const {
    const int l = (int)line;
    for (size_t i = 0; i < doc_.blocks.size(); ++i) {
        const md::SourceRange r = rangeOf(i);
        if (!r.valid()) continue;
        const page::BlockResult& b = doc_.blocks[i];
        if (l < r.begin) return b.top;
        if (l < r.end) return b.top + b.height * (double)(l - r.begin) / (double)std::max(1, r.end - r.begin);
    }
    return doc_.height;
}

void MdPreviewView::followOffset(size_t offset, float fraction) {
    caretLine_ = ed_.document().lineOf(std::min(offset, ed_.document().length()));
    scroll_ = posOfLine(caretLine_) - rect_.h * fraction;
    clampScroll();
    dirty_ = true;
}

void MdPreviewView::followLine(size_t line) {
    scroll_ = posOfLine(line) - kTop;
    clampScroll();
    dirty_ = true;
}

void MdPreviewView::onWheel(float, float dy) {
    scroll_ -= dy * fontSize_ * 1.75f * 3.0f;
    clampScroll();
    dirty_ = true;
}

std::pair<int, int> MdPreviewView::linesAt(float y) const {
    const double docY = scroll_ + (y - rect_.y);
    for (size_t i = 0; i < doc_.blocks.size(); ++i) {
        const page::BlockResult& b = doc_.blocks[i];
        if (docY < b.top || docY >= b.top + b.height) continue;
        const md::SourceRange r = rangeOf(i);
        if (r.valid()) return {r.begin, r.end};
    }
    return {-1, -1};
}

std::optional<size_t> MdPreviewView::hit(float x, float y) {
    if (!contains(x, y) || doc_.blocks.empty()) return std::nullopt;
    const double docY = scroll_ + (y - rect_.y);
    const auto& d = ed_.document();
    // the block under the point, or the nearest one with a source range before it
    int line = -1;
    for (size_t i = 0; i < doc_.blocks.size(); ++i) {
        const page::BlockResult& b = doc_.blocks[i];
        const md::SourceRange r = rangeOf(i);
        if (b.top > docY) break;
        if (!r.valid()) continue;
        if (docY < b.top + b.height) {
            const double f = (docY - b.top) / std::max(1.0f, b.height);
            line = r.begin + std::min(r.end - r.begin - 1, (int)std::floor(f * (r.end - r.begin)));
            break;
        }
        line = std::max(r.begin, r.end - 1);   // past this block: its last line
    }
    if (line < 0) return std::nullopt;
    return d.lineStart(std::min((size_t)line, d.lineCount() - 1));
}

void MdPreviewView::rasterise(size_t i, float a, float b) {
    const page::BlockResult& blk = doc_.blocks[i];
    const float dn = density_;
    const int w = std::max(1, (int)std::ceil(rect_.w * dn));
    const int h = std::max(1, (int)std::ceil((b - a) * dn));
    std::vector<uint32_t> px((size_t)w * (size_t)h, 0u);
    Matrix toDevice = Matrix::scaling(dn, dn);
    toDevice.dy = -a * dn;
    raster_.render(blk.dl, px.data(), w, h, w, toDevice);
    Tex& t = tex_[i];
    if (t.tex) {
        float tw = 0, th = 0;
        SDL_GetTextureSize(t.tex, &tw, &th);
        if ((int)tw != w || (int)th != h) {
            SDL_DestroyTexture(t.tex);
            t.tex = nullptr;
        }
    }
    if (!t.tex) {
        t.tex = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
        SDL_SetTextureBlendMode(t.tex, SDL_BLENDMODE_BLEND);
    }
    SDL_UpdateTexture(t.tex, nullptr, px.data(), w * 4);
    t.a = a;
    t.b = b;
    ++stats_.rasterised;
}

void MdPreviewView::draw() {
    const float dn = density_;
    const SDL_Rect clip{(int)(rect_.x * dn), (int)(rect_.y * dn), (int)std::ceil(rect_.w * dn), (int)std::ceil(rect_.h * dn)};
    SDL_SetRenderClipRect(ren_, &clip);
    SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_BLEND);
    fill(ren_, rect_.x, rect_.y, rect_.w, rect_.h, dn, 255, 255, 255, 255);
    fill(ren_, rect_.x, rect_.y, 1.0f, rect_.h, dn, 210, 214, 220, 255);   // divider
    // selection: the lines it covers, as bands (the source map is per line)
    const auto& d = ed_.document();
    for (const auto& s : ed_.selections()) {
        if (s.empty() || doc_.blocks.empty()) continue;
        const size_t l0 = d.lineOf(s.start());
        size_t l1 = d.lineOf(s.end());
        if (s.end() > d.lineStart(l1) || l1 == l0) ++l1;   // a selection ending at a line start leaves that line out
        const double t = posOfLine(l0) - scroll_, b = posOfLine(l1) - scroll_;
        if (b <= 0 || t >= rect_.h) continue;
        fill(ren_, rect_.x + 12.0f, rect_.y + (float)t, rect_.w - 16.0f, (float)(b - t), dn, 120, 170, 245, 70);
    }
    const double y0 = scroll_, y1 = scroll_ + rect_.h;
    for (size_t i = 0; i < doc_.blocks.size() && i < tex_.size(); ++i) {
        const page::BlockResult& b = doc_.blocks[i];
        if (b.top + b.height <= y0 || b.top >= y1 || b.dl.items.empty()) continue;
        const float a = (float)std::max(0.0, y0 - b.top), e = (float)std::min((double)b.height, y1 - b.top);
        Tex& t = tex_[i];
        if (!t.tex || a < t.a || e > t.b) {
            if (b.height * dn <= kMaxTexPx) rasterise(i, 0.0f, b.height);
            else {
                const float extra = std::max(0.0f, (kMaxTexPx / dn - (e - a)) * 0.5f);
                rasterise(i, std::max(0.0f, a - extra), std::min(b.height, e + extra));
            }
        }
        const SDL_FRect dst{rect_.x * dn, (float)std::round((rect_.y + (b.top + t.a - scroll_)) * dn),
                            std::ceil(rect_.w * dn), std::round((t.b - t.a) * dn)};
        SDL_RenderTexture(ren_, t.tex, nullptr, &dst);
    }
    // caret marker: a bar in the left margin at the caret's line
    if (showCaret_ && !doc_.blocks.empty()) {
        const double cy = posOfLine(caretLine_) - scroll_;
        if (cy >= -fontSize_ && cy < rect_.h)
            fill(ren_, rect_.x + 6.0f, rect_.y + (float)cy, 3.0f, fontSize_ * 1.4f, dn, 56, 132, 220, 200);
    }
    SDL_SetRenderClipRect(ren_, nullptr);
    dirty_ = false;
}

}  // namespace kakupad
