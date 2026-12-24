#include "memory_window.h"
#include "memory_file.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <algorithm>
#include <ctime>
#include <vector>

namespace {
using aqtip::MemoryRow;
enum { kSearch = 100, kList, kCount, kDelete, kOk, kCancel, kSearchLabel };
enum Column { kWord, kKeys, kTimes, kLast };
constexpr int kMargin = 16, kButtonW = 88, kButtonH = 28, kW = 580, kH = 480;

MemoryWindow g; HWND g_wnd = nullptr; HFONT g_font = nullptr; UINT g_dpi = 96; HBRUSH g_back = nullptr, g_field = nullptr;
std::vector<MemoryRow> g_rows, g_gone;           // what is left, in the file's order; what 「確定」 takes out of the file
std::vector<int> g_shown;                        // the list: indices into g_rows, searched and sorted
Column g_sort = kLast; bool g_down = true; int64_t g_now = 0;

int S(int v) { return MulDiv(v, (int)g_dpi, 96); }
HWND item(int id) { return GetDlgItem(g_wnd, id); }

std::wstring lower(std::wstring s) { if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }
std::wstring search_text() {                     // as bopomofo is shown: no spaces, no first-tone mark
    wchar_t t[200]; GetDlgItemTextW(g_wnd, kSearch, t, 200); std::wstring s = lower(t);
    s.erase(std::remove_if(s.begin(), s.end(), [](wchar_t c) { return c == L' ' || c == L'　' || c == L'ˉ'; }), s.end()); return s;
}
void show_count() {
    std::wstring t = L"共 " + std::to_wstring(g_rows.size()) + L" 筆";
    if (g_shown.size() != g_rows.size()) t = L"找到 " + std::to_wstring(g_shown.size()) + L" 筆，" + t;
    if (!g_gone.empty()) t += L"；已刪除 " + std::to_wstring(g_gone.size()) + L" 筆，按「確定」後生效";
    SetDlgItemTextW(g_wnd, kCount, t.c_str());
    EnableWindow(item(kDelete), ListView_GetSelectedCount(item(kList)) > 0);
}
// Fills the list again.  at: the row to select and show, -1 for none.
void refill(int at = -1) {
    const std::wstring want = search_text(); g_shown.clear();
    for (int i = 0; i < (int)g_rows.size(); i++) if (want.empty() || lower(g_rows[i].word).find(want) != std::wstring::npos || lower(g_rows[i].keys).find(want) != std::wstring::npos) g_shown.push_back(i);
    auto order = [](int x, int y) { const MemoryRow &a = g_rows[x], &b = g_rows[y];
        switch (g_sort) {
            case kWord: return CompareStringEx(L"zh-TW", 0, a.word.c_str(), -1, b.word.c_str(), -1, nullptr, nullptr, 0) - CSTR_EQUAL;
            case kKeys: return CompareStringOrdinal(a.keys.c_str(), -1, b.keys.c_str(), -1, FALSE) - CSTR_EQUAL;
            case kTimes: return a.count < b.count ? -1 : a.count > b.count ? 1 : 0;
            default: return a.last < b.last ? -1 : a.last > b.last ? 1 : 0; } };
    // equal ones: the newest first
    std::stable_sort(g_shown.begin(), g_shown.end(), [&](int x, int y) { const int c = order(x, y); return c ? (g_down ? c > 0 : c < 0) : g_rows[x].last != g_rows[y].last ? g_rows[x].last > g_rows[y].last : x > y; });
    HWND l = item(kList); ListView_SetItemState(l, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_SetItemCountEx(l, (int)g_shown.size(), 0);
    if (at >= 0 && !g_shown.empty()) { at = std::min(at, (int)g_shown.size() - 1); ListView_SetItemState(l, at, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED); ListView_EnsureVisible(l, at, FALSE); }
    else if (!g_shown.empty()) ListView_EnsureVisible(l, 0, FALSE);
    for (int c = 0; c < 4; c++) { HDITEMW h{HDI_FORMAT}; SendMessageW(ListView_GetHeader(l), HDM_GETITEMW, c, (LPARAM)&h); h.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN); if (c == g_sort) h.fmt |= g_down ? HDF_SORTDOWN : HDF_SORTUP; SendMessageW(ListView_GetHeader(l), HDM_SETITEMW, c, (LPARAM)&h); }
    show_count();
}
void delete_selected() {
    HWND l = item(kList); std::vector<int> rows; int first = -1;
    for (int i = -1; (i = ListView_GetNextItem(l, i, LVNI_SELECTED)) >= 0;) { if (first < 0) first = i; rows.push_back(g_shown[i]); }
    if (rows.empty()) return;
    std::sort(rows.begin(), rows.end());
    for (size_t k = rows.size(); k-- > 0;) { g_gone.push_back(std::move(g_rows[rows[k]])); g_rows.erase(g_rows.begin() + rows[k]); }
    refill(first); SetFocus(l);
}
void accept() {
    if (!g_gone.empty()) {
        if (!aqtip::remove_from_memory_file(g.file, g_gone)) { MessageBoxW(g_wnd, L"無法儲存刪除結果：檔案正在使用中，請稍後再試。\n個人記憶沒有改變。", L"管理個人記憶", MB_ICONWARNING); return; }
        if (g.written) g.written();
    }
    DestroyWindow(g_wnd);
}

void layout() {
    RECT r; GetClientRect(g_wnd, &r); const int w = MulDiv(r.right, 96, (int)g_dpi), h = MulDiv(r.bottom, 96, (int)g_dpi);
    auto put = [](int id, int x, int y, int cw, int ch) { MoveWindow(item(id), S(x), S(y), S(cw), S(ch), TRUE); };
    put(kSearchLabel, kMargin, kMargin + 4, 40, 22); put(kSearch, kMargin + 44, kMargin, std::min(280, w - 2 * kMargin - 44), 26);
    const int top = kMargin + 36, bottom = h - kMargin - kButtonH;
    put(kList, kMargin, top, w - 2 * kMargin, bottom - 12 - top);
    const int bx = w - kMargin - 3 * kButtonW - 16;
    put(kDelete, bx, bottom, kButtonW, kButtonH); put(kOk, bx + kButtonW + 8, bottom, kButtonW, kButtonH); put(kCancel, bx + 2 * kButtonW + 16, bottom, kButtonW, kButtonH);
    put(kCount, kMargin, bottom - 2, bx - kMargin - 8, 36);
    // the columns: the word and the keys share what the other two leave
    HWND l = item(kList); const int times = S(56), last = S(110), rest = S(w - 2 * kMargin) - times - last - GetSystemMetricsForDpi(SM_CXVSCROLL, g_dpi) - S(4);
    ListView_SetColumnWidth(l, kWord, rest * 45 / 100); ListView_SetColumnWidth(l, kKeys, rest - rest * 45 / 100); ListView_SetColumnWidth(l, kTimes, times); ListView_SetColumnWidth(l, kLast, last);
}
void set_font() {
    HFONT old = g_font; g_font = CreateFontW(-MulDiv(9, g_dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft JhengHei UI");
    EnumChildWindows(g_wnd, [](HWND c, LPARAM) -> BOOL { SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE); return TRUE; }, 0);
    if (old) DeleteObject(old);
}
// The column titles in the dark: the header asks its parent, the list, for their color
LRESULT CALLBACK list_proc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (m == WM_NOTIFY && g.dark && ((NMHDR*)lp)->code == NM_CUSTOMDRAW) { auto* cd = (NMCUSTOMDRAW*)lp;
        if (cd->dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
        if (cd->dwDrawStage == CDDS_ITEMPREPAINT) { SetTextColor(cd->hdc, g.text); return CDRF_DODEFAULT; } }
    return DefSubclassProc(h, m, wp, lp);
}
void create(HWND w) {
    g_wnd = w; g_dpi = GetDpiForWindow(w);
    auto make = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int id, DWORD ex = 0) { return CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, w, (HMENU)(INT_PTR)id, nullptr, nullptr); };
    make(L"STATIC", L"搜尋", SS_LEFT, kSearchLabel);
    HWND e = make(L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, kSearch); SendMessageW(e, EM_SETCUEBANNER, TRUE, (LPARAM)L"字詞或注音"); SendMessageW(e, EM_SETLIMITTEXT, 100, 0);
    HWND l = make(WC_LISTVIEWW, L"", LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP, kList);
    ListView_SetExtendedListViewStyle(l, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    int i = 0; for (const wchar_t* t : {L"字詞", L"按鍵", L"次數", L"上次使用"}) { LVCOLUMNW c{LVCF_TEXT | LVCF_WIDTH | LVCF_FMT}; c.pszText = (LPWSTR)t; c.cx = 80; c.fmt = i == kTimes ? LVCFMT_RIGHT : LVCFMT_LEFT; SendMessageW(l, LVM_INSERTCOLUMNW, i++, (LPARAM)&c); }   // (the macro is the ANSI one here)
    make(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, kCount);
    make(L"BUTTON", L"刪除", BS_PUSHBUTTON | WS_TABSTOP, kDelete); make(L"BUTTON", L"確定", BS_PUSHBUTTON | WS_TABSTOP, kOk); make(L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, kCancel);
    if (g.dark) {
        for (int id : {(int)kList, (int)kDelete, (int)kOk, (int)kCancel}) SetWindowTheme(item(id), L"DarkMode_Explorer", nullptr);
        SetWindowTheme(e, L"DarkMode_CFD", nullptr); SetWindowTheme(ListView_GetHeader(l), L"DarkMode_ItemsView", nullptr); SetWindowSubclass(l, list_proc, 1, 0);
        const BOOL on = TRUE; DwmSetWindowAttribute(w, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &on, sizeof on);
    } else SetWindowTheme(l, L"Explorer", nullptr);
    ListView_SetBkColor(l, g.field); ListView_SetTextBkColor(l, g.field); ListView_SetTextColor(l, g.text);
    set_font(); layout(); refill();
}

LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_CREATE: create(w); return 0;
        case WM_SIZE: if (g_wnd) layout(); return 0;
        case WM_GETMINMAXINFO: ((MINMAXINFO*)lp)->ptMinTrackSize = POINT{S(480), S(300)}; return 0;
        case WM_DPICHANGED: { g_dpi = HIWORD(wp); const RECT* r = (RECT*)lp; set_font(); SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); layout(); return 0; }
        case WM_ERASEBKGND: { RECT r; GetClientRect(w, &r); FillRect((HDC)wp, &r, g_back); return 1; }
        case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: SetBkColor((HDC)wp, g.back); SetTextColor((HDC)wp, g.text); return (LRESULT)g_back;
        case WM_CTLCOLOREDIT: SetBkColor((HDC)wp, g.field); SetTextColor((HDC)wp, g.text); return (LRESULT)g_field;
        case WM_NOTIFY: { auto* n = (NMHDR*)lp; if (n->idFrom != kList) break;
            if (n->code == LVN_GETDISPINFOW) { LVITEMW& i = ((NMLVDISPINFOW*)lp)->item; if (!(i.mask & LVIF_TEXT) || i.iItem < 0 || i.iItem >= (int)g_shown.size()) return 0;
                const MemoryRow& r = g_rows[g_shown[i.iItem]]; std::wstring t = r.word;
                if (i.iSubItem == kKeys) t = r.keys; else if (i.iSubItem == kLast) t = aqtip::memory_time_text(r.last, g_now);
                else if (i.iSubItem == kTimes) { wchar_t b[32]; swprintf_s(b, L"%g", r.count); t = b; }       // 1, 2.5: a pick of another word for the same keys takes half off
                lstrcpynW(i.pszText, t.c_str(), i.cchTextMax); return 0; }
            if (n->code == LVN_COLUMNCLICK) { const Column c = (Column)((NMLISTVIEW*)lp)->iSubItem; if (c == g_sort) g_down = !g_down; else { g_sort = c; g_down = c == kTimes || c == kLast; } refill(); return 0; }
            if (n->code == LVN_ITEMCHANGED || n->code == LVN_ODSTATECHANGED) { EnableWindow(item(kDelete), ListView_GetSelectedCount(n->hwndFrom) > 0); return 0; }
            if (n->code == LVN_KEYDOWN) { const WORD k = ((NMLVKEYDOWN*)lp)->wVKey; if (k == VK_DELETE) delete_selected(); else if (k == 'A' && GetKeyState(VK_CONTROL) < 0) ListView_SetItemState(n->hwndFrom, -1, LVIS_SELECTED, LVIS_SELECTED); return 0; }
            break; }
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case kSearch: if (HIWORD(wp) == EN_CHANGE) refill(); return 0;
                case kDelete: delete_selected(); return 0;
                case kOk: accept(); return 0;
                case IDCANCEL: if (GetFocus() == item(kSearch) && GetWindowTextLengthW(item(kSearch)) > 0) { SetDlgItemTextW(w, kSearch, L""); return 0; }   // Esc: first the search, then the window
                    DestroyWindow(w); return 0;
                case kCancel: DestroyWindow(w); return 0;
            }
            return 0;                                      // Enter (IDOK) closes nothing: in the search field it would write the deletions
        case WM_CLOSE: DestroyWindow(w); return 0;
        case WM_DESTROY: EnableWindow(g.owner, TRUE); SetActiveWindow(g.owner); g_wnd = nullptr; g_rows.clear(); g_gone.clear(); g_shown.clear(); return 0;
        case WM_NCDESTROY: if (g_font) DeleteObject(g_font); DeleteObject(g_back); DeleteObject(g_field); g_font = nullptr; g_back = g_field = nullptr; break;
    }
    return DefWindowProcW(w, m, wp, lp);
}
}  // namespace

HWND open_memory_window(const MemoryWindow& how, bool off_screen) {
    if (g_wnd) return g_wnd;
    g = how; g_now = _time64(nullptr); g_sort = kLast; g_down = true; g_gone.clear();
    if (g.file.empty() || !aqtip::read_memory_file(g.file, &g_rows)) { if (!off_screen) MessageBoxW(g.owner, L"個人記憶讀不出來：檔案正在使用中，請稍後再試。", L"管理個人記憶", MB_ICONWARNING); return nullptr; }
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_LISTVIEW_CLASSES}; InitCommonControlsEx(&icc);
    static const ATOM cls = [] { WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"AquaDuoMemory"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); return RegisterClassExW(&wc); }(); (void)cls;
    g_back = CreateSolidBrush(g.back); g_field = CreateSolidBrush(g.field);
    g_dpi = GetDpiForWindow(g.owner); const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_CLIPCHILDREN, more = WS_EX_CONTROLPARENT | WS_EX_DLGMODALFRAME;
    RECT r{0, 0, S(kW), S(kH)}, o; AdjustWindowRectExForDpi(&r, style, FALSE, more, g_dpi); GetWindowRect(g.owner, &o); const int w = r.right - r.left, h = r.bottom - r.top;
    HWND wnd = CreateWindowExW(more, L"AquaDuoMemory", L"管理個人記憶", style, off_screen ? -32000 : o.left + (o.right - o.left - w) / 2, off_screen ? -32000 : o.top + (o.bottom - o.top - h) / 2, w, h, g.owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!wnd) return nullptr;
    if (off_screen) { ShowWindow(wnd, SW_SHOWNOACTIVATE); return wnd; }
    EnableWindow(g.owner, FALSE); ShowWindow(wnd, SW_SHOW); SetFocus(item(kSearch));
    MSG msg; while (g_wnd && GetMessageW(&msg, nullptr, 0, 0)) if (!IsDialogMessageW(wnd, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return nullptr;
}
