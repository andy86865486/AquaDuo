#include "field.h"
#include <algorithm>
#include <string>
#include <inputscope.h>

namespace aqtsf {
namespace {
// GUID_PROP_INPUTSCOPE and GUID_PROP_URL (msctf.h declares them; no import library defines the first)
constexpr GUID kPropInputScope = {0x1713dd5a, 0x68e7, 0x4a5b, {0x9a, 0xf6, 0x59, 0x2a, 0x59, 0x5c, 0x77, 0x8d}};

std::wstring focus_class() { wchar_t c[128] = L""; HWND f = GetFocus(); if (f) GetClassNameW(f, c, 128); return c; }
// an edit box with the password style, whatever it tells text services
bool password_box() {
    std::wstring c = focus_class(); std::transform(c.begin(), c.end(), c.begin(), towlower);
    return c.find(L"edit") != std::wstring::npos && (GetWindowLongW(GetFocus(), GWL_STYLE) & ES_PASSWORD);
}
// A property the app itself answers for (or, failing that, the document's), at the caret.  Empty when there is none.
VARIANT property(TfEditCookie ec, ITfContext* ctx, REFGUID g) {
    VARIANT v; VariantInit(&v); ITfReadOnlyProperty* prop = nullptr;
    if (FAILED(ctx->GetAppProperty(g, &prop)) && FAILED(ctx->GetProperty(g, (ITfProperty**)&prop))) return v;
    TF_SELECTION sel{}; ULONG n = 0;
    if (prop && SUCCEEDED(ctx->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &n)) && n && sel.range) { if (FAILED(prop->GetValue(ec, sel.range, &v))) VariantClear(&v); sel.range->Release(); }
    if (prop) prop->Release();
    return v;
}
// A flag kept with the context: 1 set, 0 not, -1 it cannot be told
int flag(ITfContext* ctx, REFGUID g) {
    ITfCompartmentMgr* cm = nullptr; ITfCompartment* c = nullptr; int out = -1;
    if (SUCCEEDED(ctx->QueryInterface(IID_ITfCompartmentMgr, (void**)&cm))) {
        if (SUCCEEDED(cm->GetCompartment(g, &c))) { VARIANT v; VariantInit(&v); const HRESULT hr = c->GetValue(&v); if (SUCCEEDED(hr)) out = v.vt == VT_I4 && v.lVal != 0; VariantClear(&v); c->Release(); }
        cm->Release(); }
    return out;
}
}  // namespace

bool input_off(ITfContext* ctx) { return flag(ctx, GUID_COMPARTMENT_KEYBOARD_DISABLED) == 1 || flag(ctx, GUID_COMPARTMENT_EMPTYCONTEXT) == 1; }

Field field_at_caret(TfEditCookie ec, ITfContext* ctx) {
    Field f; bool marked_private = false; f.password = password_box();
    VARIANT v = property(ec, ctx, kPropInputScope); ITfInputScope* is = nullptr;
    if (v.vt == VT_UNKNOWN && v.punkVal && SUCCEEDED(v.punkVal->QueryInterface(IID_ITfInputScope, (void**)&is))) {
        InputScope* scopes = nullptr; UINT count = 0;
        if (SUCCEEDED(is->GetInputScopes(&scopes, &count))) {
            for (UINT i = 0; i < count; i++) switch (scopes[i]) {
                case IS_PASSWORD: f.password = f.unlearned = true; break;
                case IS_PRIVATE: marked_private = f.unlearned = true; break;
                case IS_URL: case IS_DIGITS: case IS_NUMBER: case IS_TELEPHONE_FULLTELEPHONENUMBER: f.own_use = true; break;
                default: break; }
            CoTaskMemFree(scopes); }
        is->Release();
    }
    VariantClear(&v);
    const int off = flag(ctx, GUID_COMPARTMENT_KEYBOARD_DISABLED), empty = flag(ctx, GUID_COMPARTMENT_EMPTYCONTEXT);
    if (marked_private && (off == 1 || empty == 1)) f.password = true;
    f.secret = f.password || off == 1 || empty == 1 || (marked_private && (off < 0 || empty < 0));   // private, and it cannot be told why: as a password
    return f;
}

// Chromium answers for a field with the address of the page it is in (GUID_PROP_URL); its own fields have none.  Only
// whether there is one is looked at.  The address bar cannot be told by its input scope: while an input method for
// Chinese, Japanese or Korean is in use it says IS_SEARCH (omnibox_view_views.cc GetPreferredTextInputType), as a page's
// search box does.  A version that does not answer: by where the caret is, inside the window's page (a child window of its
// own, as large as the page) or outside; without such a child - an app made with Chromium may have none - it is a page.
bool browser_field(TfEditCookie ec, ITfContext* ctx) {
    if (focus_class().compare(0, 7, L"Chrome_") != 0) return false;
    VARIANT v = property(ec, ctx, GUID_PROP_URL);
    if (v.vt == VT_BSTR) { const bool none = SysStringLen(v.bstrVal) == 0; VariantClear(&v); return none; }
    VariantClear(&v);
    struct Look { POINT caret; bool any = false, inside = false; } look{};
    TF_SELECTION sel{}; ULONG n = 0; ITfContextView* view = nullptr; RECT rc{}; bool placed = false;
    if (SUCCEEDED(ctx->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &n)) && n && sel.range) {
        BOOL clipped = FALSE; sel.range->Collapse(ec, TF_ANCHOR_START);
        if (SUCCEEDED(ctx->GetActiveView(&view)) && view) { placed = view->GetTextExt(ec, sel.range, &rc, &clipped) == S_OK && rc.bottom > rc.top; view->Release(); }
        sel.range->Release(); }
    look.caret = POINT{rc.left, (rc.top + rc.bottom) / 2};
    EnumChildWindows(GetAncestor(GetFocus(), GA_ROOT), [](HWND h, LPARAM l) -> BOOL { auto& k = *(Look*)l; wchar_t c[64] = L""; GetClassNameW(h, c, 64); RECT r;
        if (wcscmp(c, L"Chrome_RenderWidgetHostHWND") == 0 && IsWindowVisible(h) && GetWindowRect(h, &r)) { k.any = true; InflateRect(&r, 1, 1); if (PtInRect(&r, k.caret)) k.inside = true; }
        return TRUE; }, (LPARAM)&look);
    return look.any && (!placed || !look.inside);
}

}  // namespace aqtsf
