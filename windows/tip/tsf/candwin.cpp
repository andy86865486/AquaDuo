#include "candwin.h"
#include <dwmapi.h>
#include <wincodec.h>
#include <windowsx.h>
#include <algorithm>
#include <string>
#include <unordered_map>

namespace aqtsf {
namespace {
const wchar_t kClass[] = L"AquaDuoCandidateWindow", kCjk[] = L"Microsoft JhengHei UI";
// In DIPs, which Direct2D scales to the monitor.  The list is as big as the Mac's panel (nine candidates 260 high, there 257;
// 15 text; the user, 2026-12-25, after trying one of 356: too big), but its room is shared out among the rows, 28 each with 4
// around, so that the shapes behind two of them, a row less a gap of 2, never touch: the Mac's capsule is taller than its row.
constexpr float kEdge = 4, kEdgeH = kEdge, kRowPadV = 4, kRowGap = 2, kRowR = 5, kRowPadL = 6, kRowPadR = 10,
                kNumW = 14, kNumGap = 8, kNoteGap = 20, kMinW = 132, kNumSize = 11.5f, kNoteSize = 11;
// 英文補完's word: a small panel of its own, no number, the key that takes it after it
constexpr float kWordEdge = 5, kWordPadV = 3, kWordPadR = 4, kTabW = 22;
D2D1_COLOR_F hex(UINT32 v, float a = 1.f) { return D2D1::ColorF(((v >> 16) & 255) / 255.f, ((v >> 8) & 255) / 255.f, (v & 255) / 255.f, a); }
// The characters are black, or white on dark: what is read must never be hard to read (the user, 2026-12-25).  Color only
// goes behind them: light blue for the row Enter sends, light grey for the one the pointer is on.  Contrasts, light and
// dark: the candidates 18 and 14 to 1, on the blue row 14 and 8; numbers and 「記憶」 no less than 5.5 anywhere.
struct Scheme { D2D1_COLOR_F back, text, label, hilite, hilite_text, hilite_label, interim, pointed; COLORREF border; };
const Scheme kLight = {hex(0xFFFFFF), hex(0x141418), hex(0x5F5F6A), hex(0xD3E3FF), hex(0x141418), hex(0x515662), hex(0xB0B0B5), hex(0xF0F0F3), RGB(0xD8, 0xD8, 0xDC)};
const Scheme kDark = {hex(0x26262A), hex(0xF7F7FA), hex(0xB0B0BB), hex(0x2D4F88), hex(0xFFFFFF), hex(0xD5DCE7), hex(0x636366), hex(0x36363C), RGB(0x48, 0x48, 0x4A)};
D2D1_COLOR_F colorref(COLORREF c) { return D2D1::ColorF(GetRValue(c) / 255.f, GetGValue(c) / 255.f, GetBValue(c) / 255.f); }
D2D1_COLOR_F sys(int idx) { COLORREF c = GetSysColor(idx); return D2D1::ColorF(GetRValue(c) / 255.f, GetGValue(c) / 255.f, GetBValue(c) / 255.f); }
bool high_contrast() { HIGHCONTRASTW hc{sizeof hc}; return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON); }
template <class T> void release(T*& p) { if (p) { p->Release(); p = nullptr; } }
bool has_family(IDWriteFactory* dw, const wchar_t* name) {
    IDWriteFontCollection* fc = nullptr; UINT32 i = 0; BOOL exists = FALSE;
    if (SUCCEEDED(dw->GetSystemFontCollection(&fc))) { fc->FindFamilyName(name, &i, &exists); fc->Release(); }
    return exists != FALSE;
}
UINT monitor_dpi(HMONITOR mon) {
    UINT dx = 96, dy = 96;
    using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static auto get_dpi = (GetDpiForMonitorFn)GetProcAddress(LoadLibraryW(L"shcore.dll"), "GetDpiForMonitor");
    if (get_dpi) get_dpi(mon, 0, &dx, &dy);
    return dx;
}
}  // namespace

// The Mac panel's wrap width: a share of the screen that grows with the text, 1/3 + size/144 (about 44% at 15).
float CandidateWindow::text_max_width(const RECT& anchor, float text_size) {
    HMONITOR mon = MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST); MONITORINFO mi{sizeof mi}; GetMonitorInfoW(mon, &mi);
    const float screen = (mi.rcMonitor.right - mi.rcMonitor.left) * 96.f / monitor_dpi(mon);
    return std::max(8 * text_size, screen * std::min(1.f, 1.f / 3 + text_size / 144) - 2 * kEdgeH);
}
int CandidateWindow::columns(const RECT& anchor, float text_size) { return std::max(8, (int)(text_max_width(anchor, text_size) / text_size)); }

// Each character is looked up once among the installed fonts (the answer is kept); a candidate shows only if all of its
// characters have one.  Rare characters of the extension planes are the usual ones without.
bool CandidateWindow::drawable(const std::wstring& text) {
    static std::unordered_map<UINT32, bool> known; static IDWriteFontCollection* fonts = nullptr; static bool tried = false;
    if (!tried) { tried = true; IDWriteFactory* dw = nullptr;
        if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&dw))) { dw->GetSystemFontCollection(&fonts); dw->Release(); } }
    if (!fonts) return true;
    for (size_t i = 0; i < text.size(); i++) {
        UINT32 cp = text[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < text.size()) { cp = 0x10000 + ((cp - 0xD800) << 10) + (text[i + 1] - 0xDC00); i++; }
        if (cp < 0x2E80) continue;                                    // below the CJK blocks every font set has it
        auto it = known.find(cp);
        if (it == known.end()) {
            bool has = false;
            for (UINT32 f = 0, n = fonts->GetFontFamilyCount(); f < n && !has; f++) {
                IDWriteFontFamily* fam = nullptr; if (FAILED(fonts->GetFontFamily(f, &fam))) continue;
                IDWriteFont* font = nullptr; BOOL b = FALSE;
                if (SUCCEEDED(fam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font))) { font->HasCharacter(cp, &b); font->Release(); }
                fam->Release(); has = b != FALSE;
            }
            it = known.emplace(cp, has).first;
        }
        if (!it->second) return false;
    }
    return true;
}

CandidateWindow::~CandidateWindow() {
    release_rows();
    release(text_fmt_); release(num_fmt_); release(note_fmt_);
    release(rt_); release(dw_); release(d2d_);
    if (hwnd_ && !DestroyWindow(hwnd_)) SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);   // (another thread's: it must not call back here)
}
void CandidateWindow::set_text_size(float size) {
    if (size == text_size_) return;
    text_size_ = size; release_rows(); release(text_fmt_);                      // the other formats stay; this one is made again (text_format)
}
// The candidates' own: 微軟正黑體 in its regular weight, Windows' font for Traditional Chinese, on light and dark alike.  Its
// strokes are fitted to the pixels, those of 思源黑體 are not: at 15 and 100-175 % they stand apart worse there in every
// weight (臺 or 鬱 at 125 %: .64 of the full contrast here, .47 regular and .51 medium there; measured 2026-12-25).
bool CandidateWindow::text_format() {
    if (text_fmt_) return true;
    if (FAILED(dw_->CreateTextFormat(kCjk, nullptr, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, text_size_, L"zh-tw", &text_fmt_))) return false;
    text_fmt_->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, line_h(), line_h() * 0.8f); text_fmt_->SetWordWrapping(DWRITE_WORD_WRAPPING_CHARACTER);
    return true;
}
void CandidateWindow::release_rows() { for (auto& r : rows_) release(r.text); rows_.clear(); }

bool CandidateWindow::ensure_resources() {
    if (d2d_) return true;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d_))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&dw_))) return false;
    const wchar_t* num = has_family(dw_, L"Segoe UI Variable Text") ? L"Segoe UI Variable Text" : L"Segoe UI";
    auto fmt = [&](const wchar_t* fam, float size, IDWriteTextFormat** out) { dw_->CreateTextFormat(fam, nullptr, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"zh-tw", out); };
    fmt(num, kNumSize, &num_fmt_); fmt(kCjk, kNoteSize, &note_fmt_);
    if (!num_fmt_ || !note_fmt_) return false;
    for (IDWriteTextFormat* f : {num_fmt_, note_fmt_}) { f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER); f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP); }
    num_fmt_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    return true;
}

bool CandidateWindow::ensure() {
    if (hwnd_) return true;
    if (!ensure_resources()) return false;
    WNDCLASSEXW wc{sizeof wc}; wc.style = CS_DROPSHADOW; wc.lpfnWndProc = proc; wc.hInstance = g_module;   // the soft shadow macOS gives the panel
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = kClass;
    RegisterClassExW(&wc);                                   // once per process; a second call fails harmlessly
    owner_ = owner_of ? owner_of() : nullptr;
    auto make = [this](HWND owner) { return CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass, L"", WS_POPUP, 0, 0, 1, 1, owner, nullptr, g_module, this); };
    hwnd_ = make(owner_); if (!hwnd_ && owner_) hwnd_ = make(nullptr);   // an owner that is refused: as without one
    if (!hwnd_) return false;
    const DWORD round = 2 /* DWMWCP_ROUND: Windows 11's 8 px, the nearest it offers to the Mac's 14 */;
    dwm_border_ = SUCCEEDED(DwmSetWindowAttribute(hwnd_, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof round));   // fails before Windows 11: square, own border
    return true;
}

void CandidateWindow::measure() {
    const auto& C = *view_.cands;
    // the text column: as wide as the widest candidate on this page, at most the Mac's share of the screen (then it wraps)
    release_rows(); text_w_ = 0; note_w_ = 0; if (!text_format()) return;
    const bool word = view_.suggestion; const float pad = word ? kWordPadV : kRowPadV, least = line_h() + 2 * pad;
    for (int idx : view_.rows) {
        Row r{idx, 0, 0, nullptr};
        dw_->CreateTextLayout(C[idx].wtext.c_str(), (UINT32)C[idx].wtext.size(), text_fmt_, text_max_w_, 1000, &r.text);
        if (r.text) { DWRITE_TEXT_METRICS m{}; r.text->GetMetrics(&m); text_w_ = std::max(text_w_, std::min(text_max_w_, m.widthIncludingTrailingWhitespace)); r.height = std::max(least, m.height + 2 * pad); }
        else r.height = least;
        if (C[idx].memory || C[idx].forgotten) note_w_ = std::max(note_w_, C[idx].forgotten ? 34.f : 23.f);   // 「記憶」, 「已刪除」 at 11
        if (view_.suggestion) { note_w_ = kTabW; IDWriteTextLayout* t = nullptr;   // the key's name: Tab, 空白鍵, →
            if (wcscmp(view_.key, L"Tab") != 0 && SUCCEEDED(dw_->CreateTextLayout(view_.key, (UINT32)wcslen(view_.key), note_fmt_, 200, 100, &t))) { DWRITE_TEXT_METRICS m{}; t->GetMetrics(&m); note_w_ = std::ceil(m.widthIncludingTrailingWhitespace); t->Release(); } }
        rows_.push_back(r);
    }
    for (auto& r : rows_) if (r.text) r.text->SetMaxWidth(std::max(text_w_, 1.f));
    float y = word ? kWordEdge : kEdge;
    for (size_t i = 0; i < rows_.size(); i++) { rows_[i].top = y; y += rows_[i].height; }
    height_ = y + (word ? kWordEdge : kEdge);
    if (word) width_ = kEdgeH + kRowPadL + text_w_ + kNoteGap + note_w_ + kWordPadR + kEdgeH;
    else width_ = std::max(kMinW, kEdgeH + kRowPadL + kNumW + kNumGap + text_w_ + (note_w_ > 0 ? kNoteGap + note_w_ : 0) + kRowPadR + kEdgeH);
}

void CandidateWindow::layout() {
    HMONITOR mon = MonitorFromRect(&anchor_, MONITOR_DEFAULTTONEAREST);
    dpi_ = monitor_dpi(mon); high_contrast_ = high_contrast(); text_max_w_ = text_max_width(anchor_, text_size_);
    dark_ = theme_ == 1 || (theme_ == 2 && aqtip::apps_dark_mode());   // looked at each time it shows: Windows' mode can change meanwhile
    measure();
    // position: the candidates' left edge under the composition's start, below it (or above when there is no room); the
    // side is chosen when the composition starts and kept, so the panel does not jump while it grows
    const float s = dpi_ / 96.f; const int W = (int)std::ceil(width_ * s), H = (int)std::ceil(height_ * s);
    MONITORINFO mi{sizeof mi}; GetMonitorInfoW(mon, &mi); const RECT& wa = mi.rcWork;
    int x = anchor_.left - (int)std::lround((1 + kEdgeH + kRowPadL + (view_.suggestion ? 0 : kNumW + kNumGap)) * s);
    const int below = anchor_.bottom + (int)std::lround(4 * s), above = anchor_.top - (int)std::lround(4 * s) - H;
    if (side_ == 0) side_ = below + H <= wa.bottom ? 1 : -1;
    int top = side_ > 0 ? below : above;
    if (side_ > 0 && top + H > wa.bottom) top = above; else if (side_ < 0 && top < wa.top) top = below;
    x = std::max((int)wa.left, std::min(x, (int)wa.right - W)); top = std::max((int)wa.top, std::min(top, (int)wa.bottom - H));
    if (dwm_border_) { COLORREF bc = high_contrast_ ? GetSysColor(COLOR_WINDOWTEXT) : (dark_ ? kDark : kLight).border; DwmSetWindowAttribute(hwnd_, 34 /* DWMWA_BORDER_COLOR */, &bc, sizeof bc); }
    SetWindowPos(hwnd_, HWND_TOPMOST, x, top, W, H, SWP_NOACTIVATE | SWP_SHOWWINDOW | (owner_ ? SWP_NOOWNERZORDER : 0));
    if (!rt_ && !no_surface_) surface();
    else if (rt_) { rt_->SetDpi((float)dpi_, (float)dpi_); rt_->Resize(D2D1::SizeU(W, H)); }
}

// In the search box Direct2D has no surface to draw on (measured there 2026-12-25: none was left, and the list was an empty
// frame): refused here, or lost again at once in paint(), the list is drawn in memory from then on, for as long as this window lives.
bool CandidateWindow::surface() {
    RECT c{}; GetClientRect(hwnd_, &c);
    no_surface_ = FAILED(d2d_->CreateHwndRenderTarget(D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(), (float)dpi_, (float)dpi_),
                                                      D2D1::HwndRenderTargetProperties(hwnd_, D2D1::SizeU(c.right, c.bottom)), &rt_));
    return !no_surface_;
}

void CandidateWindow::show(const aqtip::PanelView& v, const RECT& anchor) {
    if (hwnd_ && owner_of) { const HWND o = owner_of(); if (o && o != owner_) DestroyWindow(hwnd_); }   // typed in another window now: made again for it (ensure)
    if (!visible() || anchor.left != anchor_.left || anchor.top != anchor_.top) side_ = 0;   // a new composition chooses its side again
    anchor_ = anchor; update(v);
}
void CandidateWindow::update(const aqtip::PanelView& v) {
    view_ = v;
    if (!view_.cands || view_.rows.empty()) { hide(); return; }
    if (!ensure()) return;
    layout(); pointed_ = under_pointer(); InvalidateRect(hwnd_, nullptr, FALSE);
}
void CandidateWindow::hide() { if (hwnd_) ShowWindow(hwnd_, SW_HIDE); side_ = 0; pointed_ = -1; }
int CandidateWindow::under_pointer() const {
    POINT p; if (!GetCursorPos(&p) || WindowFromPoint(p) != hwnd_ || !ScreenToClient(hwnd_, &p)) return -1;
    const float s = dpi_ / 96.f; return row_at(p.x / s, p.y / s);
}
void CandidateWindow::point_at(int row) { if (row != pointed_) { pointed_ = row; InvalidateRect(hwnd_, nullptr, FALSE); } }

void CandidateWindow::paint(HDC dc) {
    if (!view_.cands) return;
    if (rt_ && draw(rt_)) return;
    if (rt_) { release(rt_); if (surface() && draw(rt_)) return; release(rt_); no_surface_ = true; }   // lost once, as when the graphics driver starts anew: made again
    RECT c{}; GetClientRect(hwnd_, &c); const int W = c.right, H = c.bottom;
    on_bitmap(W, H, dpi_, [&](HDC from, const UINT32*) { BitBlt(dc, 0, 0, W, H, from, 0, 0, SRCCOPY); });
}
// Drawn in memory by the processor, without a graphics device or a window.
bool CandidateWindow::on_bitmap(int W, int H, UINT dpi, const std::function<void(HDC, const UINT32*)>& use) {
    const RECT all{0, 0, W, H}; BITMAPINFO bi{}; bi.bmiHeader = {sizeof bi.bmiHeader, W, -H, 1, 32, BI_RGB}; void* bits = nullptr; bool ok = false;
    HDC dc = CreateCompatibleDC(nullptr); HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); HGDIOBJ old = SelectObject(dc, bmp); ID2D1DCRenderTarget* rt = nullptr;
    const auto how = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), (float)dpi, (float)dpi);
    if (bmp && SUCCEEDED(d2d_->CreateDCRenderTarget(&how, &rt)) && SUCCEEDED(rt->BindDC(dc, &all)) && draw(rt)) { GdiFlush(); use(dc, (const UINT32*)bits); ok = true; }
    release(rt); SelectObject(dc, old); if (bmp) DeleteObject(bmp); DeleteDC(dc);
    return ok;
}
bool CandidateWindow::draw(ID2D1RenderTarget* rt_) {
    const auto& C = *view_.cands;
    const Scheme& sc = dark_ ? kDark : kLight;
    D2D1_COLOR_F bg = sc.back, text = sc.text, label = sc.label, gone = sc.label, hi = sc.hilite, hi_text = sc.hilite_text, hi_label = sc.hilite_label;
    if (high_contrast_) { bg = sys(COLOR_WINDOW); text = label = sys(COLOR_WINDOWTEXT); gone = sys(COLOR_GRAYTEXT); hi = sys(COLOR_HIGHLIGHT); hi_text = hi_label = sys(COLOR_HIGHLIGHTTEXT); }
    rt_->BeginDraw(); rt_->Clear(bg);
    ID2D1SolidColorBrush* b = nullptr; rt_->CreateSolidColorBrush(text, &b); if (!b) { rt_->EndDraw(); return false; }
    auto color = [&](D2D1_COLOR_F c) { b->SetColor(c); return b; };
    if (!dwm_border_) rt_->DrawRectangle(D2D1::RectF(0.5f, 0.5f, width_ - 0.5f, height_ - 0.5f), color(colorref(sc.border)));   // before Windows 11
    const float left = kEdgeH, right = width_ - kEdgeH;
    const float pad = view_.suggestion ? kWordPadV : kRowPadV;
    for (const Row& r : rows_) {
        const auto& c = C[r.index]; const bool cur = r.index == view_.highlighted && !view_.interim;
        const auto shape = D2D1::RoundedRect(D2D1::RectF(left, r.top + kRowGap / 2, right, r.top + r.height - kRowGap / 2), kRowR, kRowR);
        if (cur) rt_->FillRoundedRectangle(shape, color(hi));
        else if (r.index == pointed_ && !view_.interim) { if (high_contrast_) rt_->DrawRoundedRectangle(shape, color(hi)); else rt_->FillRoundedRectangle(shape, color(sc.pointed)); }
        // an answer for fewer keys than typed is shown greyed and cannot be picked
        const D2D1_COLOR_F tc = view_.interim ? sc.interim : cur ? hi_text : c.forgotten ? gone : text, nc = view_.interim ? sc.interim : cur ? hi_label : label;
        const float line_top = r.top + pad, num_l = left + kRowPadL, text_l = view_.suggestion ? num_l : num_l + kNumW + kNumGap;
        const std::wstring num = std::to_wstring(r.index + 1);
        if (view_.suggestion) rt_->DrawText(view_.key, (UINT32)wcslen(view_.key), note_fmt_, D2D1::RectF(right - kWordPadR - note_w_, line_top, right - kWordPadR, line_top + line_h()), color(nc));
        else rt_->DrawText(num.c_str(), (UINT32)num.size(), num_fmt_, D2D1::RectF(num_l, line_top, num_l + kNumW, line_top + line_h()), color(nc));
        if (r.text) rt_->DrawTextLayout(D2D1::Point2F(text_l, line_top), r.text, color(tc));
        if (const wchar_t* note = c.forgotten ? L"已刪除" : c.memory ? L"記憶" : nullptr) rt_->DrawText(note, (UINT32)wcslen(note), note_fmt_, D2D1::RectF(right - kRowPadR - note_w_, line_top, right - kRowPadR, line_top + line_h()), color(nc));
    }
    b->Release();
    return SUCCEEDED(rt_->EndDraw());
}

bool CandidateWindow::picture(const aqtip::PanelView& v, UINT dpi, bool dark, std::vector<UINT32>* px, UINT* w, UINT* h) {
    view_ = v; if (!view_.cands || view_.rows.empty() || !ensure_resources()) return false;
    dpi_ = dpi; high_contrast_ = high_contrast(); dwm_border_ = true; dark_ = dark; text_max_w_ = 400; measure();
    const float s = dpi / 96.f; const int W = (int)std::ceil(width_ * s), H = (int)std::ceil(height_ * s);
    return on_bitmap(W, H, dpi, [&](HDC, const UINT32* bits) { px->assign(bits, bits + (size_t)W * H); *w = (UINT)W; *h = (UINT)H; });
}

bool CandidateWindow::render_png(const aqtip::PanelView& v, const wchar_t* path, UINT dpi, bool dark, int hover) {
    view_ = v; pointed_ = hover; if (!view_.cands || view_.rows.empty() || !ensure_resources()) return false;
    dpi_ = dpi; high_contrast_ = false; dwm_border_ = false; dark_ = dark;
    RECT screen{0, 0, 1920, 1080}; text_max_w_ = text_max_width(screen, text_size_); measure();
    const float s = dpi / 96.f; const UINT W = (UINT)std::ceil(width_ * s), H = (UINT)std::ceil(height_ * s);
    IWICImagingFactory* wic = nullptr; IWICBitmap* bmp = nullptr; ID2D1RenderTarget* rt = nullptr; bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) && SUCCEEDED(wic->CreateBitmap(W, H, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp))
        && SUCCEEDED(d2d_->CreateWicBitmapRenderTarget(bmp, D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), (float)dpi, (float)dpi), &rt))) {
        draw(rt);
        IWICStream* st = nullptr; IWICBitmapEncoder* enc = nullptr; IWICBitmapFrameEncode* fr = nullptr;
        if (SUCCEEDED(wic->CreateStream(&st)) && SUCCEEDED(st->InitializeFromFilename(path, GENERIC_WRITE)) && SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc))
            && SUCCEEDED(enc->Initialize(st, WICBitmapEncoderNoCache)) && SUCCEEDED(enc->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr))) {
            ok = SUCCEEDED(fr->WriteSource(bmp, nullptr)) && SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit());
        }
        release(fr); release(enc); release(st);
    }
    release(rt); release(bmp); release(wic);
    return ok;
}

int CandidateWindow::row_at(float x, float y) const {
    if (x < kEdgeH || x > width_ - kEdgeH) return -1;
    for (const Row& r : rows_) if (y >= r.top && y < r.top + r.height) return r.index;
    return -1;
}

LRESULT CALLBACK CandidateWindow::proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
    auto* self = (CandidateWindow*)GetWindowLongPtrW(h, GWLP_USERDATA);
    const float s = self ? self->dpi_ / 96.f : 1.f;
    switch (m) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_WINDOWPOSCHANGED: if (self && self->owner_of) {              // shown, hidden (also with its owner), moved
            const UINT f = ((const WINDOWPOS*)l)->flags; const bool still = (f & SWP_NOMOVE) && (f & SWP_NOSIZE);
            const DWORD e = f & SWP_SHOWWINDOW ? EVENT_OBJECT_IME_SHOW : f & SWP_HIDEWINDOW ? EVENT_OBJECT_IME_HIDE : !still && IsWindowVisible(h) ? EVENT_OBJECT_IME_CHANGE : 0;
            if (e) NotifyWinEvent(e, h, OBJID_CLIENT, CHILDID_SELF); }
            break;
        case WM_DESTROY: if (self && self->hwnd_ == h) {                     // by us, or with its owner: what was this window's goes too
            release(self->rt_); self->hwnd_ = self->owner_ = nullptr; self->side_ = self->wheel_ = 0; self->right_down_ = self->pointed_ = -1; self->no_surface_ = false; }
            return 0;
        case WM_NCDESTROY: SetWindowLongPtrW(h, GWLP_USERDATA, 0); break;
        case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); if (self) self->paint(ps.hdc); EndPaint(h, &ps); if (self && self->on_painted) self->on_painted(); return 0; }
        // Windows sends this too when the list comes up, or moves, under a pointer that nobody touched: it only shows the row
        case WM_MOUSEMOVE: if (self) {
            self->point_at(self->row_at(GET_X_LPARAM(l) / s, GET_Y_LPARAM(l) / s));
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); }
            return 0;
        case WM_MOUSELEAVE: if (self) self->point_at(-1);
            return 0;
        case WM_MOUSEWHEEL: if (self && !self->view_.interim && self->on_page) {   // a notch turns a page
            self->wheel_ += GET_WHEEL_DELTA_WPARAM(w);
            while (self->wheel_ <= -WHEEL_DELTA) { self->wheel_ += WHEEL_DELTA; self->on_page(true); }
            while (self->wheel_ >= WHEEL_DELTA) { self->wheel_ -= WHEEL_DELTA; self->on_page(false); } }
            return 0;
        case WM_LBUTTONUP: if (self && !self->view_.interim) {
            const int i = self->row_at(GET_X_LPARAM(l) / s, GET_Y_LPARAM(l) / s); if (i >= 0 && self->on_select) self->on_select(i); }
            return 0;
        // 「忘記」: pressed and let go on the same row.  Never passed on, so no context menu comes of it.
        case WM_RBUTTONDOWN: if (self) self->right_down_ = self->view_.interim ? -1 : self->row_at(GET_X_LPARAM(l) / s, GET_Y_LPARAM(l) / s);
            return 0;
        case WM_RBUTTONUP: if (self) { const int down = self->right_down_, i = self->row_at(GET_X_LPARAM(l) / s, GET_Y_LPARAM(l) / s); self->right_down_ = -1;
            if (i >= 0 && i == down && !self->view_.interim && self->on_forget) self->on_forget(i); }
            return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

}  // namespace aqtsf
