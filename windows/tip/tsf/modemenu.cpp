#include "modemenu.h"
#include <dwmapi.h>
#include <algorithm>

namespace aqtsf {
namespace {

// Windows 11's menu colors
struct Scheme { COLORREF bg, hover, text, separator, border; };
constexpr Scheme kLight = {RGB(0xF9, 0xF9, 0xF9), RGB(0xEA, 0xEA, 0xEA), RGB(0x1A, 0x1A, 0x1A), RGB(0xE0, 0xE0, 0xE0), RGB(0xD5, 0xD5, 0xD5)};
constexpr Scheme kDark = {RGB(0x2C, 0x2C, 0x2C), RGB(0x3D, 0x3D, 0x3D), RGB(0xFF, 0xFF, 0xFF), RGB(0x48, 0x48, 0x48), RGB(0x48, 0x48, 0x48)};

struct State {
    const std::vector<MenuEntry>* entries = nullptr; const Scheme* scheme = nullptr;
    UINT dpi = 96; HFONT font = nullptr; HBRUSH bg = nullptr; bool border_set = false, idle_styled = false;
    int S(int v) const { return MulDiv(v, (int)dpi, 96); }
};

constexpr wchar_t kOwnerClass[] = L"AquaTypeModeMenu";
constexpr int kTextInset = 32;                       // DIPs from an item's left edge to its text: the native menu's check-mark gutter

// A menu with a background of its own is drawn in the classic style: flat, square, a light frame.  The menu window
// gets Windows 11's rounded corners and a border in the scheme from DWM instead.  It is found by its class among this
// thread's windows: the DC the items are drawn into is an off-screen one while the menu fades in.
void style_menu_windows(const Scheme& c) {
    EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM p) -> BOOL {
        wchar_t cls[16]; if (!GetClassNameW(h, cls, 16) || lstrcmpW(cls, L"#32768") != 0) return TRUE;
        const DWORD corners = 3;                     // DWMWCP_ROUNDSMALL, as Windows 11's menus
        DwmSetWindowAttribute(h, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corners, sizeof corners);
        DwmSetWindowAttribute(h, 34 /* DWMWA_BORDER_COLOR */, &((const Scheme*)p)->border, sizeof(COLORREF));
        return TRUE;
    }, (LPARAM)&c);
}

// The menu's owner: a hidden window of this call's own, which draws the items (owner-drawn, so the host app's theme
// has no say in them).
LRESULT CALLBACK owner_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
    const State* st = (const State*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (m == WM_ENTERIDLE && w == MSGF_MENU && st && !st->idle_styled) {   // shown: once more, should showing it have reset them
        style_menu_windows(*st->scheme); const_cast<State*>(st)->idle_styled = true; return 0;
    }
    if (m == WM_MEASUREITEM && st) {
        auto* mi = (MEASUREITEMSTRUCT*)l;
        if (mi->CtlType != ODT_MENU || !mi->itemData || mi->itemData > st->entries->size()) return DefWindowProcW(h, m, w, l);
        const MenuEntry& e = (*st->entries)[mi->itemData - 1];
        // The native menu's measures (Windows 11): the text in from a gutter where a check mark would go, rows that fit
        // the menu font with a little air, a separator row of 9.
        if (!e.id) { mi->itemWidth = 0; mi->itemHeight = st->S(9); return TRUE; }
        HDC dc = GetDC(h); HGDIOBJ old = SelectObject(dc, st->font); SIZE sz{}; GetTextExtentPoint32W(dc, e.text, lstrlenW(e.text), &sz); SelectObject(dc, old); ReleaseDC(h, dc);
        mi->itemWidth = std::max<UINT>(sz.cx + st->S(kTextInset + 40), st->S(140));
        mi->itemHeight = std::max<UINT>(sz.cy + st->S(6), st->S(20));
        return TRUE;
    }
    if (m == WM_DRAWITEM && st) {
        auto* di = (DRAWITEMSTRUCT*)l;
        if (di->CtlType != ODT_MENU || !di->itemData || di->itemData > st->entries->size()) return DefWindowProcW(h, m, w, l);
        const MenuEntry& e = (*st->entries)[di->itemData - 1]; const Scheme& c = *st->scheme; HDC dc = di->hDC; const RECT r = di->rcItem;
        if (!st->border_set) { style_menu_windows(c); const_cast<State*>(st)->border_set = true; }   // before it is first shown
        FillRect(dc, &r, st->bg);
        if (!e.id) {                                 // a separator: a hairline across, a little in from the edges
            const int y = (r.top + r.bottom) / 2; RECT line{r.left + st->S(6), y, r.right - st->S(6), y + std::max(1, st->S(1))};
            HBRUSH b = CreateSolidBrush(c.separator); FillRect(dc, &line, b); DeleteObject(b);
            return TRUE;
        }
        if ((di->itemState & ODS_SELECTED) && !(di->itemState & (ODS_GRAYED | ODS_DISABLED))) {   // the pointer or the arrow keys on it
            HBRUSH b = CreateSolidBrush(c.hover); HPEN p = CreatePen(PS_SOLID, 1, c.hover);
            HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
            RoundRect(dc, r.left + st->S(4), r.top + st->S(2), r.right - st->S(4), r.bottom - st->S(2), st->S(8), st->S(8));
            SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(b); DeleteObject(p);
        }
        RECT tr = r; tr.left += st->S(kTextInset); tr.right -= st->S(12);
        SetBkMode(dc, TRANSPARENT); SetTextColor(dc, c.text); HGDIOBJ of = SelectObject(dc, st->font);
        DrawTextW(dc, e.text, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
        SelectObject(dc, of);
        return TRUE;
    }
    return DefWindowProcW(h, m, w, l);
}

HINSTANCE this_module() {                            // the DLL in the text service, the program in a preview
    HMODULE h = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&owner_proc, &h);
    return h;
}

}  // namespace

UINT show_mode_menu(const std::vector<MenuEntry>& entries, POINT at, UINT align, bool dark) {
    HIGHCONTRASTW hc{sizeof hc};
    const bool high_contrast = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON);
    const HINSTANCE inst = this_module();
    // Registered for this call and unregistered after it: the text service's DLL can be unloaded from an app and
    // loaded again elsewhere in memory, and a class left behind would point at the old address.
    WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = owner_proc; wc.hInstance = inst; wc.lpszClassName = kOwnerClass;
    const bool registered = RegisterClassExW(&wc) != 0;
    State st; st.entries = &entries; st.scheme = dark ? &kDark : &kLight;
    // Hidden, where the menu opens: its DPI is that monitor's in a per-monitor aware app and the app's own in others,
    // which is the scale the app's coordinates and its menu are in.
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, kOwnerClass, L"", WS_POPUP, at.x, at.y, 1, 1, nullptr, nullptr, inst, &st);
    if (!owner) { if (registered) UnregisterClassW(kOwnerClass, inst); return 0; }
    st.dpi = GetDpiForWindow(owner); if (!st.dpi) st.dpi = 96;
    NONCLIENTMETRICSW ncm{sizeof ncm};
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0, st.dpi)) st.font = CreateFontIndirectW(&ncm.lfMenuFont);
    if (!st.font) st.font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    st.bg = CreateSolidBrush(st.scheme->bg);

    HMENU menu = CreatePopupMenu();
    for (size_t i = 0; menu && i < entries.size(); i++) {
        const MenuEntry& e = entries[i];
        if (high_contrast) { AppendMenuW(menu, e.id ? MF_STRING : MF_SEPARATOR, e.id, e.text); continue; }
        // Owner-drawn, with the text kept on the item as well: screen readers read it from there.
        MENUITEMINFOW mi{sizeof mi};
        mi.fMask = MIIM_FTYPE | MIIM_ID | MIIM_DATA | (e.id ? MIIM_STRING : 0);
        mi.fType = MFT_OWNERDRAW | (e.id ? 0 : MFT_SEPARATOR);
        mi.wID = e.id; mi.dwItemData = i + 1; mi.dwTypeData = const_cast<wchar_t*>(e.text);
        InsertMenuItemW(menu, (UINT)i, TRUE, &mi);
    }
    UINT cmd = 0;
    if (menu) {
        if (!high_contrast) { MENUINFO info{sizeof info}; info.fMask = MIM_BACKGROUND; info.hbrBack = st.bg; SetMenuInfo(menu, &info); }   // the margins around the items
        SetForegroundWindow(owner);                  // so the menu closes when the person clicks elsewhere
        cmd = (UINT)TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | align, at.x, at.y, owner, nullptr);
        PostMessageW(owner, WM_NULL, 0, 0);          // the menu loop's last word, so the next right click opens it again (KB135788)
        DestroyMenu(menu);
    }
    DestroyWindow(owner);
    if (registered) UnregisterClassW(kOwnerClass, inst);
    if (st.font && st.font != GetStockObject(DEFAULT_GUI_FONT)) DeleteObject(st.font);
    DeleteObject(st.bg);
    return cmd;
}

}  // namespace aqtsf
