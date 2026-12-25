// The candidate window: one column, light or dark (or Windows' mode for apps) as the settings choose, black or white
// characters, smaller grey numbers (digits are bopomofo keys, so they never select), the highlighted candidate on light
// blue, the 「記憶」 note; no group lines, no page footer.  The pointer only shows where it is, on light grey: the blue
// row is the one Enter sends, and only the keys move it (as in Microsoft Bopomofo).  A click picks, the wheel turns pages.
// Candidates wrap at the Mac's share of the screen.  A topmost popup
// that never takes focus, placed so the candidates line up with the composition, above it when there is no room below.
// Drawn with Direct2D and DirectWrite.
#pragma once
#include "globals.h"            // first: NOMINMAX before any Windows header
#include <cmath>
#include <functional>
#include <vector>
#include <d2d1.h>
#include <dwrite.h>
#include "composer.h"

namespace aqtsf {

class CandidateWindow {
public:
    std::function<void(int)> on_select;          // a row was clicked: its index in the candidate list
    std::function<void(bool)> on_page;           // the wheel: true = down
    std::function<void(int)> on_forget;          // a row was right-clicked: its index
    std::function<void()> on_painted;            // a paint finished (the text service's AQ_TRACE timing)
    // The window that is typed in (null: not known).  Set in immersive apps only (the search box, the Start menu, store
    // apps): there the shell kept a window without an owner out of sight (cloaked, measured in the search box 2026-12-25), and
    // Microsoft asks an input method for an owned one, and to tell of it (EVENT_OBJECT_IME_*) so that a flyout does not
    // close under it.  Not set, in every other app: no owner, nothing told.
    std::function<HWND()> owner_of;
    ~CandidateWindow();
    void show(const aqtip::PanelView& view, const RECT& anchor);   // anchor: the composition's screen rectangle
    void update(const aqtip::PanelView& view);                     // new content, same anchor
    void hide();
    bool visible() const { return hwnd_ && IsWindowVisible(hwnd_); }
    // The candidates' text size in DIPs (15 by default, the Mac's; the settings offer 13 / 15 / 18).  Lines are 4/3 of it.
    void set_text_size(float size);
    float text_size() const { return text_size_; }
    // Light or dark: Settings::candidate_theme (0 light, 1 dark, 2 Windows' mode for apps, looked at each time it shows).
    void set_theme(int theme) { theme_ = theme; }
    // How wide candidates may be before they wrap, and how many full-width characters that is (the composer pages by
    // it), for a composition at `anchor`.
    static float text_max_width(const RECT& anchor, float text_size);
    static int columns(const RECT& anchor, float text_size);
    // Whether some installed font has every character of `text` (what DirectWrite's fallback could draw).
    static bool drawable(const std::wstring& text);
    // Draws the window into a PNG instead of on screen (for checking the look without a window on the desktop).
    // Or into pixels (the settings window's preview): 32-bit, the top row first, no border.
    bool picture(const aqtip::PanelView& view, UINT dpi, bool dark, std::vector<UINT32>* px, UINT* w, UINT* h);
    bool render_png(const aqtip::PanelView& view, const wchar_t* path, UINT dpi, bool dark, int hover = -1);
private:
    struct Row { int index; float top, height; IDWriteTextLayout* text = nullptr; };
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    bool ensure();
    bool ensure_resources();
    bool text_format();                          // the candidates' font, at their size
    void measure();                              // rows, size (DIPs)
    void layout();                               // measure, then place the window
    bool surface();                              // Direct2D's on this window, made; false: there is none
    void paint(HDC dc);
    bool on_bitmap(int W, int H, UINT dpi, const std::function<void(HDC, const UINT32*)>& use);   // draws in memory; use: what was drawn, 32-bit, the top row first
    bool draw(ID2D1RenderTarget* rt);            // false: it was not drawn (the surface is lost)
    void release_rows();
    int under_pointer() const;                   // the row under the pointer, -1 for none
    void point_at(int row);
    int row_at(float x, float y) const;
    float line_h() const { return std::round(text_size_ * 4 / 3); }

    HWND hwnd_ = nullptr; aqtip::PanelView view_; RECT anchor_{};   // hwnd_: null again once the window is gone (an owned one goes with its owner)
    HWND owner_ = nullptr;                       // what owner_of said when the window was made
    ID2D1Factory* d2d_ = nullptr; IDWriteFactory* dw_ = nullptr; ID2D1HwndRenderTarget* rt_ = nullptr;
    IDWriteTextFormat *text_fmt_ = nullptr, *num_fmt_ = nullptr, *note_fmt_ = nullptr;
    std::vector<Row> rows_;
    float width_ = 0, height_ = 0, text_w_ = 0, note_w_ = 0, text_max_w_ = 360;
    float text_size_ = 15;
    UINT dpi_ = 96; bool high_contrast_ = false, dwm_border_ = false, dark_ = false; int theme_ = 0;
    bool no_surface_ = false;                    // Direct2D gets no surface on this window: drawn in memory and copied
    int pointed_ = -1;                           // the row on light grey: the one under the pointer
    int right_down_ = -1;                        // the row the right button went down on
    int side_ = 0, wheel_ = 0;                   // side: 1 below the composition, -1 above, 0 not chosen yet
};

}  // namespace aqtsf
