// How the settings window looks: its colors and its drawing (Direct2D and DirectWrite, as the candidate window).  The
// colors are the icon's, dark blue-grey and a pale blue-green, light or dark; under high contrast Windows' own.
#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d2d1.h>
#include <string>
#include <vector>

namespace look {

struct Colors {
    COLORREF side, back;                 // the list of pages, the page
    COLORREF text, note, disabled;
    COLORREF line, edge;                 // between rows; around a switch that is off, a circle, a button
    COLORREF accent, on_accent;          // what is chosen or on
    COLORREF pick, pick_text;            // the page shown, in the list
    COLORREF well;                       // behind a row of choices, and the preview
    COLORREF behind;                     // the key behind, in a pair
};
Colors colors(bool dark);                // looks at Windows' high contrast each time

enum class Face { Body, BodyBold, Note, Title, Head, Choice, Key, Name };   // Name: AquaDuo, on 「關於」
enum class Align { Left, Centre };

struct Size { float w, h; };
Size measure(Face f, const std::wstring& text, float width = 10000);    // broken into lines at `width`, in DIPs

// One drawing into `dc`, in DIPs from the top left of `r`; everything in `r` is covered.  Drawn off screen and copied at
// the end, so nothing flickers; in software, so opening the window does not wake a laptop's second graphics card.
class Canvas {
public:
    Canvas(HDC dc, const RECT& r, UINT dpi, COLORREF back);
    ~Canvas();
    void fill(D2D1_RECT_F r, float radius, COLORREF c);
    void stroke(D2D1_RECT_F r, float radius, COLORREF c, float width = 1);     // inside r
    void line(float x0, float x1, float y, COLORREF c);                          // one physical pixel at least
    void text(Face f, const std::wstring& t, D2D1_RECT_F r, COLORREF c, Align a = Align::Left);   // from the top of r, broken into lines
    void middle(Face f, const std::wstring& t, D2D1_RECT_F r, COLORREF c, Align a = Align::Left); // one line, in the middle of r
    void picture(const std::vector<UINT32>& px, UINT w, UINT h, D2D1_POINT_2F at, float radius);   // physical pixels, corners rounded
private:
    ID2D1SolidColorBrush* brush(COLORREF c);
    ID2D1DCRenderTarget* rt_ = nullptr; ID2D1SolidColorBrush* b_ = nullptr; UINT dpi_;
};

inline D2D1_RECT_F box(float x, float y, float w, float h) { return D2D1::RectF(x, y, x + w, y + h); }

}  // namespace look
