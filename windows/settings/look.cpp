#include "look.h"
#include <dwrite.h>
#include <algorithm>
#include <cmath>
#include <map>

namespace look {
namespace {
constexpr COLORREF hex(UINT32 v) { return RGB((v >> 16) & 255, (v >> 8) & 255, v & 255); }
constexpr Colors kLight = {hex(0xEEF2F4), hex(0xFFFFFF), hex(0x1F2B36), hex(0x5F6E7A), hex(0xA0ABB3), hex(0xE4E9EC), hex(0x7C8A95), hex(0x43586D), hex(0xFFFFFF),
                           hex(0xD8E1E6), hex(0x1F2B36), hex(0xE9EEF1), hex(0xA9C3C7)};
constexpr Colors kDark = {hex(0x1B2127), hex(0x232A31), hex(0xE8EDF0), hex(0x9DABB5), hex(0x66727C), hex(0x323B44), hex(0x8896A1), hex(0x8FB2B8), hex(0x17202A),
                          hex(0x33404B), hex(0xE8EDF0), hex(0x1B2127), hex(0x4F6A72)};

struct Style { const wchar_t* family; float size, line; DWRITE_FONT_WEIGHT weight; };
Style style(Face f) {
    const wchar_t* ui = L"Microsoft JhengHei UI";
    switch (f) {
        case Face::BodyBold: return {ui, 15, 21, DWRITE_FONT_WEIGHT_BOLD};
        case Face::Note: return {ui, 12.5f, 18, DWRITE_FONT_WEIGHT_NORMAL};
        case Face::Title: return {ui, 21, 29, DWRITE_FONT_WEIGHT_BOLD};
        case Face::Head: return {ui, 13, 19, DWRITE_FONT_WEIGHT_BOLD};
        case Face::Choice: return {ui, 14, 20, DWRITE_FONT_WEIGHT_NORMAL};
        case Face::Key: return {ui, 14, 20, DWRITE_FONT_WEIGHT_BOLD};
        case Face::Name: return {ui, 19, 27, DWRITE_FONT_WEIGHT_BOLD};
        default: return {ui, 15, 21, DWRITE_FONT_WEIGHT_NORMAL};
    }
}
ID2D1Factory* d2d() { static ID2D1Factory* f = [] { ID2D1Factory* p = nullptr; D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &p); return p; }(); return f; }
IDWriteFactory* dwrite() {
    static IDWriteFactory* f = [] { IDWriteFactory* p = nullptr; DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&p); return p; }(); return f;
}
IDWriteTextFormat* format(Face f) {
    static std::map<Face, IDWriteTextFormat*> made; auto& out = made[f];
    if (!out && dwrite()) { const Style s = style(f);
        if (SUCCEEDED(dwrite()->CreateTextFormat(s.family, nullptr, s.weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, s.size, L"zh-tw", &out))) out->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, s.line, s.line * 0.78f); }
    return out;
}
IDWriteTextLayout* lay(Face f, const std::wstring& t, float width) {
    IDWriteTextLayout* l = nullptr; if (IDWriteTextFormat* fmt = format(f)) dwrite()->CreateTextLayout(t.c_str(), (UINT32)t.size(), fmt, std::max(width, 1.f), 10000, &l); return l;
}
D2D1_COLOR_F f4(COLORREF c) { return D2D1::ColorF(GetRValue(c) / 255.f, GetGValue(c) / 255.f, GetBValue(c) / 255.f); }
ID2D1DCRenderTarget* g_rt = nullptr;     // made once, bound to each drawing's DC
}  // namespace

Colors colors(bool dark) {
    HIGHCONTRASTW hc{sizeof hc};
    if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) || !(hc.dwFlags & HCF_HIGHCONTRASTON)) return dark ? kDark : kLight;
    const COLORREF w = GetSysColor(COLOR_WINDOW), t = GetSysColor(COLOR_WINDOWTEXT), h = GetSysColor(COLOR_HIGHLIGHT), ht = GetSysColor(COLOR_HIGHLIGHTTEXT);
    return {w, w, t, t, GetSysColor(COLOR_GRAYTEXT), t, t, h, ht, h, ht, w, w};
}

Size measure(Face f, const std::wstring& text, float width) {
    Size s{0, style(f).line}; IDWriteTextLayout* l = lay(f, text, width); if (!l) return s;
    DWRITE_TEXT_METRICS m{}; if (SUCCEEDED(l->GetMetrics(&m))) s = {std::ceil(m.widthIncludingTrailingWhitespace), m.height};
    l->Release(); return s;
}

Canvas::Canvas(HDC dc, const RECT& r, UINT dpi, COLORREF back) : dpi_(dpi) {
    const auto how = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    if (!g_rt && d2d()) d2d()->CreateDCRenderTarget(&how, &g_rt);
    if (!g_rt || FAILED(g_rt->BindDC(dc, &r))) return;
    rt_ = g_rt; rt_->SetDpi((float)dpi, (float)dpi); rt_->BeginDraw(); rt_->Clear(f4(back)); rt_->CreateSolidColorBrush(f4(back), &b_);
}
Canvas::~Canvas() {
    if (b_) b_->Release();
    if (rt_ && rt_->EndDraw() == D2DERR_RECREATE_TARGET) { g_rt->Release(); g_rt = nullptr; }
}
ID2D1SolidColorBrush* Canvas::brush(COLORREF c) { b_->SetColor(f4(c)); return b_; }
void Canvas::fill(D2D1_RECT_F r, float radius, COLORREF c) { if (b_) rt_->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush(c)); }
void Canvas::stroke(D2D1_RECT_F r, float radius, COLORREF c, float width) {
    if (!b_) return;
    const float px = 96.f / dpi_, w = std::max(px, std::round(width / px) * px), in = w / 2; const float rad = std::max(0.f, radius - in);
    rt_->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + in, r.top + in, r.right - in, r.bottom - in), rad, rad), brush(c), w);
}
void Canvas::line(float x0, float x1, float y, COLORREF c) {
    if (!b_) return;
    const float px = 96.f / dpi_, top = std::round(y / px) * px, h = std::max(1.f, std::floor(1 / px)) * px;
    rt_->FillRectangle(D2D1::RectF(x0, top, x1, top + h), brush(c));
}
void Canvas::text(Face f, const std::wstring& t, D2D1_RECT_F r, COLORREF c, Align a) {
    if (!b_) return;
    if (IDWriteTextLayout* l = lay(f, t, r.right - r.left)) {
        if (a == Align::Centre) l->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        rt_->DrawTextLayout(D2D1::Point2F(r.left, r.top), l, brush(c), D2D1_DRAW_TEXT_OPTIONS_CLIP); l->Release();
    }
}
void Canvas::middle(Face f, const std::wstring& t, D2D1_RECT_F r, COLORREF c, Align a) {
    const float h = style(f).line, y = r.top + (r.bottom - r.top - h) / 2; text(f, t, D2D1::RectF(r.left, y, r.right, y + h), c, a);
}
void Canvas::picture(const std::vector<UINT32>& px, UINT w, UINT h, D2D1_POINT_2F at, float radius) {
    if (!b_ || px.size() < (size_t)w * h || !w || !h) return;
    ID2D1Bitmap* bmp = nullptr; ID2D1BitmapBrush* br = nullptr;
    if (SUCCEEDED(rt_->CreateBitmap(D2D1::SizeU(w, h), px.data(), w * 4, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), (float)dpi_, (float)dpi_), &bmp))
        && SUCCEEDED(rt_->CreateBitmapBrush(bmp, &br))) {
        const float s = 96.f / dpi_; at = D2D1::Point2F(std::round(at.x / s) * s, std::round(at.y / s) * s); br->SetTransform(D2D1::Matrix3x2F::Translation(at.x, at.y));
        rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(at.x, at.y, at.x + w * s, at.y + h * s), radius, radius), br);
    }
    if (br) br->Release(); if (bmp) bmp->Release();
}

}  // namespace look
