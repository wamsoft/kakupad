// What the app needs from a preview pane. Two kinds:
//   PreviewView    blocks built by the mode, laid out lazily (prose)
//   MdPreviewView  the whole document set by jtypeset's Markdown converter (Markdown)
#pragma once

#include <SDL3/SDL.h>

#include <cstddef>
#include <optional>

namespace kakupad {

class PreviewPane {
public:
    virtual ~PreviewPane() = default;
    virtual void setRect(const SDL_FRect& rect, float density) = 0;
    virtual bool contains(float x, float y) const = 0;
    /// Scroll so that document offset `offset` sits at `fraction` (0..1) of the pane.
    virtual void followOffset(size_t offset, float fraction) = 0;
    /// Scroll so that document line `line` starts the pane.
    virtual void followLine(size_t line) = 0;
    virtual void onWheel(float dx, float dy) = 0;
    /// Document offset under a window point (nullopt outside the text).
    virtual std::optional<size_t> hit(float x, float y) = 0;
    /// hit() maps to line starts only (the Markdown preview): a drag selects whole lines.
    virtual bool lineGranular() const { return false; }
    /// How far (pt) a point lies past the pane along the reading direction: < 0 before its start (above;
    /// right of a vertical pane), > 0 past its end, 0 inside. A drag out of the pane scrolls by this.
    virtual float overshoot(float x, float y) const {
        (void)x;
        const SDL_FRect r = rect();
        return y < r.y ? y - r.y : y >= r.y + r.h ? y - (r.y + r.h) : 0.0f;
    }
    virtual SDL_FRect rect() const = 0;
    virtual void draw() = 0;
    virtual bool dirty() const = 0;
    /// Work that waits for the text to settle (rebuilding the Markdown preview). True if something changed.
    virtual bool tick() { return false; }
    /// Still waiting for such work (the app keeps waking up).
    virtual bool pending() const { return false; }
};

}  // namespace kakupad
