// typing_test: 英文模式也補 through the real text service, AquaTypeTSF.dll, loaded without being registered, on a desktop of
// its own that nobody sees.  Keys go to the text service first and then to the app, as in an app; the apps are a rich edit
// control (a full document, as Notepad's) and one that answers as Chromium does (chromium/src ui/base/ime/win/
// tsf_text_store.cc, tsf_input_scope.cc and tsf_bridge.cc, read 2026-12-22): it calls itself a stand-in, tells of the caret's
// place only, not of committed text's, marks a password IS_PRIVATE as it does a field that is not to be learned from, and gives
// the page's address for a field in a web page.
//   typing_test <AquaTypeTSF.dll> <AquaTypeEngine.exe> <payload dir> <char_to_keys.json> <english_words.txt>
// The engine and its state folder are this run's own, and so are the settings (HKEY_CURRENT_USER is mapped to a key of its
// own while it runs): the person's are neither read nor changed.
#define NOMINMAX
#include <windows.h>
#include <ctffunc.h>
#include <msctf.h>
#include <textstor.h>
#include <richedit.h>
#include <olectl.h>
#include <inputscope.h>
#include <algorithm>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

static const CLSID CLSID_AquaType = {0x87fa8dda, 0x2ba4, 0x476c, {0x85, 0x10, 0x93, 0xdc, 0xd5, 0x53, 0xad, 0x2b}};
static ITfThreadMgr* g_tm; static ITfKeyEventSink* g_keys; static int g_failed = 0;

static std::string u8(const std::wstring& w) { std::string s(w.size() * 3 + 1, 0); s.resize(WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], (int)s.size(), nullptr, nullptr)); return s; }

static const GUID kPropInputScope = {0x1713dd5a, 0x68e7, 0x4a5b, {0x9a, 0xf6, 0x59, 0x2a, 0x59, 0x5c, 0x77, 0x8d}};
class Scopes : public ITfInputScope {
public:
    explicit Scopes(std::vector<InputScope> s) : s_(std::move(s)) {}
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override { if (riid == IID_IUnknown || riid == IID_ITfInputScope) { *ppv = this; AddRef(); return S_OK; } *ppv = nullptr; return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    STDMETHODIMP_(ULONG) Release() override { const ULONG r = --refs_; if (!r) delete this; return r; }
    STDMETHODIMP GetInputScopes(InputScope** out, UINT* n) override { *out = (InputScope*)CoTaskMemAlloc(sizeof(InputScope) * s_.size()); std::copy(s_.begin(), s_.end(), *out); *n = (UINT)s_.size(); return S_OK; }
    STDMETHODIMP GetPhrase(BSTR**, UINT*) override { return E_NOTIMPL; }
    STDMETHODIMP GetRegularExpression(BSTR*) override { return E_NOTIMPL; }
    STDMETHODIMP GetSRGS(BSTR*) override { return E_NOTIMPL; }
    STDMETHODIMP GetXML(BSTR*) override { return E_NOTIMPL; }
private:
    std::vector<InputScope> s_; ULONG refs_ = 1;
};

// ---- an app that keeps its own text and answers as Chromium's text store does
class ChromiumLike : public ITextStoreACP {
public:
    std::wstring text; LONG start = 0, end = 0, composition_start = 0; HWND wnd; int refused = 0, places = 0;
    InputScope scope = IS_DEFAULT; std::wstring url = L"https://example.com/"; bool tells_url = true; LONG line = 200;   // line: where its text is on the screen
    explicit ChromiumLike(HWND w) : wnd(w) {}
    void type(wchar_t c) { const LONG at = start, old = end; text.replace(at, old - at, 1, c); start = end = at + 1; TS_TEXTCHANGE ch{at, old, at + 1}; if (sink_) { sink_->OnTextChange(0, &ch); sink_->OnSelectionChange(); } }   // the renderer took a key
    void backspace() { if (!start) return; const LONG at = start - 1; text.erase(at, 1); TS_TEXTCHANGE ch{at, start, at}; start = end = at; if (sink_) { sink_->OnTextChange(0, &ch); sink_->OnSelectionChange(); } }
    RECT caret() const { RECT r{100 + 10 * start, line, 101 + 10 * start, line + 20}; return r; }
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override { if (riid == IID_IUnknown || riid == IID_ITextStoreACP) { *ppv = static_cast<ITextStoreACP*>(this); return S_OK; } *ppv = nullptr; return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP AdviseSink(REFIID, IUnknown* p, DWORD) override { return p->QueryInterface(IID_ITextStoreACPSink, (void**)&sink_); }
    STDMETHODIMP UnadviseSink(IUnknown*) override { if (sink_) sink_->Release(); sink_ = nullptr; return S_OK; }
    STDMETHODIMP RequestLock(DWORD flags, HRESULT* did) override {
        if (lock_) { if (flags & TS_LF_SYNC) { *did = TS_E_SYNCHRONOUS; return S_OK; } later_ = flags; *did = TS_S_ASYNC; return S_OK; }
        lock_ = flags; *did = sink_->OnLockGranted(flags); while (later_) { lock_ = later_; later_ = 0; sink_->OnLockGranted(lock_); } lock_ = 0; composition_start = start; return S_OK; }
    STDMETHODIMP GetStatus(TS_STATUS* s) override { s->dwDynamicFlags = 0; s->dwStaticFlags = TS_SS_TRANSITORY | TS_SS_NOHIDDENTEXT; return S_OK; }
    STDMETHODIMP QueryInsert(LONG a, LONG b, ULONG, LONG* ra, LONG* rb) override { *ra = a; *rb = b; return S_OK; }
    STDMETHODIMP GetSelection(ULONG, ULONG, TS_SELECTION_ACP* s, ULONG* n) override { s->acpStart = start; s->acpEnd = end; s->style.ase = TS_AE_END; s->style.fInterimChar = FALSE; *n = 1; return S_OK; }
    STDMETHODIMP SetSelection(ULONG, const TS_SELECTION_ACP* s) override { start = s->acpStart; end = s->acpEnd; return S_OK; }
    STDMETHODIMP GetText(LONG a, LONG b, WCHAR* out, ULONG room, ULONG* got, TS_RUNINFO* runs, ULONG run_room, ULONG* run_got, LONG* next) override {
        if (b < 0) b = (LONG)text.size(); if (a > (LONG)text.size() || b > (LONG)text.size() || a > b) return TS_E_INVALIDPOS;
        const ULONG n = room ? std::min((ULONG)(b - a), room) : (ULONG)(b - a); if (room) std::copy(text.begin() + a, text.begin() + a + n, out); *got = room ? n : 0; if (run_room) { runs->uCount = n; runs->type = TS_RT_PLAIN; } *run_got = run_room ? 1 : 0; *next = a + (LONG)n; return S_OK; }
    STDMETHODIMP SetText(DWORD, LONG a, LONG b, const WCHAR* t, ULONG n, TS_TEXTCHANGE* ch) override { text.replace(a, b - a, t, n); start = a; end = a + (LONG)n; ch->acpStart = a; ch->acpOldEnd = b; ch->acpNewEnd = a + (LONG)n; return S_OK; }
    STDMETHODIMP GetFormattedText(LONG, LONG, IDataObject**) override { return E_NOTIMPL; }
    STDMETHODIMP GetEmbedded(LONG, REFGUID, REFIID, IUnknown**) override { return E_NOTIMPL; }
    STDMETHODIMP QueryInsertEmbedded(const GUID*, const FORMATETC*, BOOL* ok) override { *ok = FALSE; return S_OK; }
    STDMETHODIMP InsertEmbedded(DWORD, LONG, LONG, IDataObject*, TS_TEXTCHANGE*) override { return E_NOTIMPL; }
    STDMETHODIMP InsertTextAtSelection(DWORD flags, const WCHAR* t, ULONG n, LONG* a, LONG* b, TS_TEXTCHANGE* ch) override {
        if (flags & TS_IAS_QUERYONLY) { *a = start; *b = end; return S_OK; }
        const LONG at = start, old = end; text.replace(at, old - at, t, n); start = end = at + (LONG)n; if (a) *a = at; if (b) *b = end; ch->acpStart = at; ch->acpOldEnd = old; ch->acpNewEnd = end; return S_OK; }
    STDMETHODIMP InsertEmbeddedAtSelection(DWORD, IDataObject*, LONG*, LONG*, TS_TEXTCHANGE*) override { return E_NOTIMPL; }
    STDMETHODIMP RequestSupportedAttrs(DWORD, ULONG n, const TS_ATTRID* a) override { asked_.clear(); for (ULONG i = 0; i < n; i++) if (IsEqualGUID(a[i], kPropInputScope) || (tells_url && IsEqualGUID(a[i], GUID_PROP_URL))) asked_.push_back(a[i]); return S_OK; }
    STDMETHODIMP RequestAttrsAtPosition(LONG, ULONG, const TS_ATTRID*, DWORD) override { return S_OK; }
    STDMETHODIMP RequestAttrsTransitioningAtPosition(LONG, ULONG, const TS_ATTRID*, DWORD) override { return S_OK; }
    STDMETHODIMP FindNextAttrTransition(LONG, LONG, ULONG, const TS_ATTRID*, DWORD, LONG*, BOOL*, LONG*) override { return E_NOTIMPL; }
    STDMETHODIMP RetrieveRequestedAttrs(ULONG room, TS_ATTRVAL* v, ULONG* n) override { *n = std::min(room, (ULONG)asked_.size());
        for (ULONG i = 0; i < *n; i++) { v[i].idAttr = asked_[i]; v[i].dwOverlapId = 0; if (IsEqualGUID(asked_[i], kPropInputScope)) { v[i].varValue.vt = VT_UNKNOWN; v[i].varValue.punkVal = new Scopes({scope}); } else { v[i].varValue.vt = VT_BSTR; v[i].varValue.bstrVal = SysAllocStringLen(url.c_str(), (UINT)url.size()); } }
        return S_OK; }
    STDMETHODIMP GetEndACP(LONG* e) override { *e = (LONG)text.size(); return S_OK; }
    STDMETHODIMP GetActiveView(TsViewCookie* v) override { *v = 1; return S_OK; }
    STDMETHODIMP GetACPFromPoint(TsViewCookie, const POINT*, DWORD, LONG*) override { return E_NOTIMPL; }
    STDMETHODIMP GetTextExt(TsViewCookie, LONG a, LONG b, RECT* r, BOOL* clipped) override {   // (tsf_text_store.cc GetTextExt, with no composition)
        if (!(composition_start <= a && a <= b && b <= (LONG)text.size())) { refused++; return TS_E_INVALIDPOS; }
        *r = caret(); *clipped = FALSE; places++; return S_OK; }
    STDMETHODIMP GetScreenExt(TsViewCookie, RECT* r) override { SetRect(r, 0, 0, 800, 600); return S_OK; }
    STDMETHODIMP GetWnd(TsViewCookie, HWND* w) override { *w = wnd; return S_OK; }
private:
    ITextStoreACPSink* sink_ = nullptr; DWORD lock_ = 0, later_ = 0; std::vector<TS_ATTRID> asked_;
};

// ---- keys, and what the text service shows
static ITfContext* focused() { ITfDocumentMgr* d = nullptr; ITfContext* c = nullptr; if (g_tm->GetFocus(&d) == S_OK && d) { d->GetTop(&c); d->Release(); } return c; }
static std::function<void(WPARAM, bool)> g_app;                      // what the app does with a key it gets; null: the message goes to its window
static std::wstring g_got;                                           // the keys that are not letters that it got
static void pump(DWORD ms) {
    const ULONGLONG until = GetTickCount64() + ms; MSG m;
    do { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_KEYDOWN) { BOOL eaten = FALSE; ITfContext* c = focused();
                if (g_keys->OnTestKeyDown(c, m.wParam, m.lParam, &eaten) == S_OK && eaten) g_keys->OnKeyDown(c, m.wParam, m.lParam, &eaten);
                if (c) c->Release(); if (eaten) continue;
                if (m.wParam == VK_TAB) g_got += L'T'; if (m.wParam == VK_ESCAPE) g_got += L'E'; if (m.wParam == VK_RIGHT) g_got += L'R';
                if (g_app) { g_app(m.wParam, false); continue; } if (m.wParam == VK_TAB || m.wParam == VK_ESCAPE) continue; }
            TranslateMessage(&m); DispatchMessageW(&m); }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT); } while (GetTickCount64() < until);
}
static void press(HWND w, WORD vk, DWORD wait = 40) { PostMessageW(w, WM_KEYDOWN, vk, 1 | MapVirtualKeyW(vk, 0) << 16); pump(wait); }
static void type(HWND w, const char* s) { for (; *s; s++) press(w, *s == ' ' ? VK_SPACE : (WORD)(*s - 32), 25); }
static HWND panel(bool wanted = true) {                              // the candidate window, when it shows
    HWND found = nullptr;
    for (int i = 0; i < (wanted ? 60 : 8) && !found; i++) { pump(20);
        EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM l) -> BOOL { wchar_t c[64] = L""; GetClassNameW(h, c, 64); if (wcsstr(c, L"AquaType") && !wcsstr(c, L"Message") && IsWindowVisible(h)) *(HWND*)l = h; return TRUE; }, (LPARAM)&found); }
    return found;
}
static void result(const char* name, bool ok, const std::wstring& saw) { g_failed += !ok; std::printf("%s %-52s \"%s\"\n", ok ? "ok  " : "FAIL", name, u8(saw).c_str()); }

struct Setup { std::wstring dll, pipe, state; };
static void setting(const wchar_t* name, DWORD v) { RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\AquaType", name, REG_DWORD, &v, sizeof v); }

static DWORD WINAPI run(void* arg) {
    const Setup& s = *(Setup*)arg;
    HDESK desk = CreateDesktopW((L"aq-typing-test-" + std::to_wstring(GetCurrentProcessId())).c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::printf("no desktop (%lu)\n", GetLastError()); g_failed++; return 1; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); LoadLibraryW(L"msftedit.dll"); SetEnvironmentVariableW(L"AQ_PIPE", s.pipe.c_str());
    ITfThreadMgrEx* ex = nullptr; TfClientId id = 0; IClassFactory* f = nullptr; ITfTextInputProcessorEx* tip = nullptr;
    HMODULE m = LoadLibraryW(s.dll.c_str()); auto get = m ? (HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**))GetProcAddress(m, "DllGetClassObject") : nullptr;
    if (FAILED(CoCreateInstance(CLSID_TF_ThreadMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfThreadMgrEx, (void**)&ex)) || FAILED(ex->ActivateEx(&id, TF_TMAE_NOACTIVATETIP)) || FAILED(ex->QueryInterface(IID_ITfThreadMgr, (void**)&g_tm))
        || !get || FAILED(get(CLSID_AquaType, IID_IClassFactory, (void**)&f)) || FAILED(f->CreateInstance(nullptr, IID_ITfTextInputProcessorEx, (void**)&tip))) { std::printf("no text service\n"); g_failed++; return 1; }
    HWND top = CreateWindowExW(0, L"#32770", L"t", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 700, 400, nullptr, nullptr, nullptr, nullptr);
    HWND rich = CreateWindowExW(0, MSFTEDIT_CLASS, L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE, 0, 0, 600, 100, top, nullptr, nullptr, nullptr);
    SendMessageW(rich, EM_SETEDITSTYLE, SES_USECTF, SES_USECTF);
    auto shown = [&] { wchar_t b[512]; GetWindowTextW(rich, b, 512); return std::wstring(b); };
    auto clear = [&] { SetWindowTextW(rich, L""); g_got.clear(); pump(30); };
    auto with = [&](DWORD completion, DWORD accept) { if (g_keys) { g_keys->Release(); g_keys = nullptr; tip->Deactivate(); } setting(L"StartEnglish", 1); setting(L"EnglishCompletion", completion); setting(L"EnglishAcceptKey", accept);
        tip->ActivateEx(g_tm, id, 0); tip->QueryInterface(IID_ITfKeyEventSink, (void**)&g_keys); SetFocus(rich); pump(200); type(rich, "ab "); clear(); };
    SetActiveWindow(top); SetFocus(rich); pump(100);

    with(0, 0); type(rich, "infor"); { const bool none = !panel(false); press(rich, VK_TAB); result("off: nothing shows, Tab is the app's", none && g_got == L"T" && shown() == L"infor", shown()); }
    clear(); with(1, 0); type(rich, "infor"); { const bool none = !panel(false); press(rich, VK_TAB); result("only in Chinese: the same", none && g_got == L"T" && shown() == L"infor", shown()); }
    clear(); with(2, 0); type(rich, "i need infor");
    { HWND p = panel(); RECT r{}, w{}; if (p) GetWindowRect(p, &r); POINT c{}; GetCaretPos(&c); ClientToScreen(rich, &c); GetWindowRect(rich, &w); press(rich, VK_TAB); result("rich edit: shown under the word, Tab takes it", p && r.top >= c.y && r.left < c.x && r.left >= w.left && g_got.empty() && shown() == L"i need information" && !panel(false), shown());
      press(rich, VK_TAB); result("... then Tab is the app's", g_got == L"T", g_got); }
    type(rich, " ipho"); { HWND p = panel(); press(rich, VK_RIGHT); result("rich edit: → takes it, the letters replaced", p && g_got == L"T" && shown() == L"i need information iPhone", shown()); }
    clear(); type(rich, "infor"); { HWND p = panel(); press(rich, VK_ESCAPE); const bool gone = !panel(false); press(rich, VK_ESCAPE); result("Esc closes it, the next is the app's", p && gone && g_got == L"E" && shown() == L"infor", g_got); }
    clear(); type(rich, "infor"); { HWND p = panel(); SendMessageW(rich, EM_UNDO, 0, 0); SetWindowTextW(rich, L"x"); result("the text is gone: so is the panel", p && !panel(false), shown()); }
    clear(); with(2, 1); type(rich, "infor"); { HWND p = panel(); pump(320); press(rich, VK_SPACE); type(rich, "xy"); result("Space takes it, with a space after it", p && shown() == L"information xy", shown()); }
    clear(); type(rich, "populat"); press(rich, VK_SPACE); result("Space at once is a space", shown() == L"populat ", shown());
    clear(); { HWND pw = CreateWindowExW(0, MSFTEDIT_CLASS, L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE, 0, 200, 500, 60, top, nullptr, nullptr, nullptr); SendMessageW(pw, EM_SETEDITSTYLE, SES_USECTF, SES_USECTF); SetWindowLongW(pw, GWL_STYLE, GetWindowLongW(pw, GWL_STYLE) | ES_PASSWORD);
      SetFocus(pw); pump(200); type(pw, "infor"); result("a password box: nothing", !panel(false), L""); SetFocus(rich); pump(100); DestroyWindow(pw); }

    // the sign-in, lock and UAC screens, where it runs as SYSTEM: bopomofo only, no engine reached (it would have
    // candidates to show), and no settings window
    { auto chinese = [](LONG v) { ITfCompartmentMgr* cm = nullptr; ITfCompartment* c = nullptr; g_tm->QueryInterface(IID_ITfCompartmentMgr, (void**)&cm); cm->GetCompartment(GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION, &c); VARIANT x; VariantInit(&x); x.vt = VT_I4; x.lVal = v; c->SetValue(1, &x); c->Release(); cm->Release(); pump(30); };
      auto on = [&](DWORD flags) { g_keys->Release(); g_keys = nullptr; tip->Deactivate(); tip->ActivateEx(g_tm, id, flags); tip->QueryInterface(IID_ITfKeyEventSink, (void**)&g_keys); SetFocus(rich); pump(200); clear(); chinese(TF_CONVERSIONMODE_NATIVE); type(rich, "ji"); };
      on(0); const bool usual = panel() != nullptr && shown() == L"ㄨㄛ"; press(rich, VK_ESCAPE); chinese(0);
      on(TF_TMAE_SECUREMODE); const bool none = !panel(false), typed = shown() == L"ㄨㄛ"; ITfFnConfigure* settings = nullptr; const HRESULT got = tip->QueryInterface(IID_ITfFnConfigure, (void**)&settings), opened = settings ? settings->Show(nullptr, 0, GUID_NULL) : E_FAIL; if (settings) settings->Release();
      press(rich, VK_ESCAPE); chinese(0); result("the sign-in screen: no engine, no settings", usual && none && typed && SUCCEEDED(got) && opened == E_ACCESSDENIED, std::to_wstring(usual) + std::to_wstring(none) + std::to_wstring(typed) + L" " + std::to_wstring(opened) + L" " + shown()); clear(); }

    // a program that is left alone, told while it runs (the settings window's message), and back
    { static const wchar_t list[] = L"other.exe\0TYPING_TEST.exe\0"; auto told = [] { EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM) -> BOOL { wchar_t c[64] = L""; GetClassNameW(h, c, 64); if (wcsstr(c, L"AquaTypeMessage")) SendMessageW(h, RegisterWindowMessageW(L"AquaTypeSettingsChanged"), 0, 0); return TRUE; }, 0); };
      with(2, 0); RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\AquaType", L"EnglishSkipApps", REG_MULTI_SZ, list, sizeof list); told(); type(rich, "infor"); const bool none = !panel(false); press(rich, VK_TAB); const bool tab = g_got == L"T";
      RegDeleteKeyValueW(HKEY_CURRENT_USER, L"Software\\AquaType", L"EnglishSkipApps"); told(); type(rich, " infor"); result("a program on the list: nothing, until it is taken off", none && tab && panel(), shown()); clear(); }

    // Chromium: the store takes the keys itself
    for (const wchar_t* name : {L"Chrome_WidgetWin_1", L"Chrome_RenderWidgetHostHWND"}) { WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = name; RegisterClassW(&wc); }
    HWND web = CreateWindowExW(0, L"Chrome_WidgetWin_1", L"", WS_POPUP | WS_VISIBLE, 0, 0, 700, 500, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr), page = CreateWindowExW(0, L"Chrome_RenderWidgetHostHWND", L"", WS_CHILD | WS_VISIBLE, 0, 80, 700, 420, web, nullptr, GetModuleHandleW(nullptr), nullptr);
    ChromiumLike store(web); ITfDocumentMgr* dm = nullptr; ITfContext* ctx = nullptr; TfEditCookie ec = 0;
    g_tm->CreateDocumentMgr(&dm); dm->CreateContext(id, 0, static_cast<ITextStoreACP*>(&store), &ctx, &ec); dm->Push(ctx); SetFocus(web); g_tm->SetFocus(dm); pump(100);
    g_app = [&](WPARAM vk, bool) { if (vk >= 'A' && vk <= 'Z') store.type((wchar_t)(vk + 32)); else if (vk == VK_SPACE) store.type(L' '); else if (vk == VK_BACK) store.backspace(); };
    with(2, 0); SetActiveWindow(web); SetFocus(web); g_tm->SetFocus(dm); pump(100); store.text.clear(); store.start = store.end = 0;
    type(web, "see infor");
    { HWND p = panel(); RECT r{}; if (p) GetWindowRect(p, &r); const RECT c = store.caret(); std::printf("     refused for committed text %d times, the caret's place given %d times; panel at %ld,%ld, caret at %ld,%ld\n", store.refused, store.places, r.left, r.top, c.left, c.bottom);
      type(web, "m"); type(web, "a"); HWND q = panel(); RECT r2{}; if (q) GetWindowRect(q, &r2); press(web, VK_TAB);
      result("as Chromium: shown by the caret, Tab takes it", p && q && store.refused > 0 && r.top >= c.bottom && r.top < c.bottom + 30 && r.left <= c.left && r.left > c.left - 80 && g_got.empty() && store.text == L"see information", store.text);
      result("... and stays put while the word grows", r2.left == r.left && r2.top == r.top, std::to_wstring(r2.left - r.left)); }
    type(web, " inforx"); press(web, VK_BACK); type(web, "m"); type(web, "a"); { HWND p = panel(); press(web, VK_RIGHT); result("as Chromium: after a Backspace", p && store.text == L"see information information", store.text); }
    type(web, " ipho"); { HWND p = panel(); press(web, VK_TAB); result("as Chromium: letters replaced", p && store.text == L"see information information iPhone", store.text); }
    // which fields: a word nobody has, typed twice and once more by its first letters, and then the beginning of a common one.  Shown: x
    // learned words, o the common one
    auto field = [&](const char* name, InputScope scope, const wchar_t* url, LONG line, const std::string& word, bool shows, bool learns) {
        auto fresh = [&] { ITfDocumentMgr* none = nullptr; g_tm->SetFocus(none); pump(30); store.text.clear(); store.start = store.end = store.composition_start = 0; g_tm->SetFocus(dm); pump(30); };
        store.scope = scope; store.tells_url = url != nullptr; store.url = url ? url : L""; store.line = line; fresh();
        type(web, (word + " " + word + " ").c_str()); type(web, "infor"); const bool common = panel(shows) != nullptr; pump(80);
        std::string kept; if (FILE* f = _wfopen((s.state + L"\\english_words.tsv").c_str(), L"rb")) { char b[4096]; kept.assign(b, std::fread(b, 1, sizeof b, f)); std::fclose(f); }
        const bool learned = kept.find(word + "\t") != std::string::npos; press(web, VK_ESCAPE);
        result(name, common == shows && learned == learns, std::wstring(common ? L"shown" : L"nothing") + (learned ? L", learned" : L", not learned")); };
    const wchar_t* site = L"https://example.com/";
    auto mark = [&](LONG v) { ITfCompartmentMgr* cm = nullptr; ctx->QueryInterface(IID_ITfCompartmentMgr, (void**)&cm); for (const GUID* g : {&GUID_COMPARTMENT_KEYBOARD_DISABLED, &GUID_COMPARTMENT_EMPTYCONTEXT}) { ITfCompartment* c = nullptr; cm->GetCompartment(*g, &c); VARIANT x; VariantInit(&x); x.vt = VT_I4; x.lVal = v; c->SetValue(id, &x); c->Release(); } cm->Release(); };
    field("a page, Chrome: shown and learned", IS_DEFAULT, site, 200, "vorblax", true, true);
    field("a page, Brave or a private window: shown only", IS_PRIVATE, site, 200, "vorbley", true, false);
    mark(1); field("a page's password: nothing", IS_PRIVATE, site, 200, "vorblip", false, false); mark(0);
    field("a field marked IS_PASSWORD: nothing", IS_PASSWORD, site, 200, "vorblom", false, false);
    field("a page's search box: shown and learned", IS_SEARCH, site, 200, "vorblun", true, true);
    field("the address bar (IS_SEARCH, no page): nothing", IS_SEARCH, L"", 40, "vorblab", false, false);
    field("... in a private window: nothing", IS_PRIVATE, L"", 40, "vorblec", false, false);
    field("find in page, over the page: nothing", IS_DEFAULT, L"", 200, "vorblid", false, false);
    field("no address told: the caret in the page", IS_SEARCH, nullptr, 200, "vorblof", true, true);
    field("no address told: the caret above the page", IS_SEARCH, nullptr, 40, "vorblug", false, false);
    DestroyWindow(page); field("no address told, no page window (Electron)", IS_DEFAULT, nullptr, 40, "vorblah", true, true);
    g_app = nullptr; g_keys->Release(); tip->Deactivate(); tip->Release(); f->Release(); ctx->Release(); dm->Pop(TF_POPF_ALL); dm->Release(); ex->Deactivate(); DestroyWindow(top);
    return 0;
}

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0); SetConsoleOutputCP(CP_UTF8);
    if (argc < 6) { std::printf("usage: typing_test <AquaTypeTSF.dll> <AquaTypeEngine.exe> <payload dir> <char_to_keys.json> <english_words.txt>\n"); return 2; }
    const std::wstring n = std::to_wstring(GetCurrentProcessId()), P = argv[3]; wchar_t tmp[MAX_PATH], dll[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); GetFullPathNameW(argv[1], MAX_PATH, dll, nullptr);
    const std::wstring state = std::wstring(tmp) + L"aq-typing-test-" + n; Setup s{dll, L"\\\\.\\pipe\\AquaTypeEngine-typing-test-" + n, state}; CreateDirectoryW(state.c_str(), nullptr);
    std::wstring cmd = L"\"" + std::wstring(argv[2]) + L"\" --command serve-pipe --pipe " + s.pipe + L" --state-dir \"" + state + L"\" --decoder-dir \"" + P + L"\\decoder\" --char-to-keys \"" + argv[4] + L"\" --fallback-aqds \"" + P
        + L"\\dict_store\\dictionary_fallback.v1.aqds\" --fallback-manifest \"" + P + L"\\dict_store\\dictionary_fallback.v1.aqds.manifest.json\" --english-words \"" + argv[5] + L"\"";
    STARTUPINFOW si{sizeof si}; PROCESS_INFORMATION pi{}; if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) { std::printf("cannot start the engine\n"); return 1; }
    HANDLE h; while ((h = CreateFileW(s.pipe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr)) == INVALID_HANDLE_VALUE) { if (WaitForSingleObject(pi.hProcess, 100) == WAIT_OBJECT_0) { std::printf("the engine ended\n"); return 1; } } CloseHandle(h);
    const std::wstring key = L"Software\\AquaTypeTypingTest-" + n; HKEY mine = nullptr; RegCreateKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, nullptr, &mine, nullptr); RegOverridePredefKey(HKEY_CURRENT_USER, mine);
    HANDLE t = CreateThread(nullptr, 0, run, &s, 0, nullptr); if (WaitForSingleObject(t, 90000) != WAIT_OBJECT_0) { std::printf("FAIL it did not end\n"); g_failed++; }
    RegOverridePredefKey(HKEY_CURRENT_USER, nullptr); RegCloseKey(mine); RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str());
    TerminateProcess(pi.hProcess, 0); WaitForSingleObject(pi.hProcess, 5000); std::printf("%s\n", g_failed ? "FAILED" : "all passed"); std::fflush(stdout); TerminateProcess(GetCurrentProcess(), g_failed ? 1 : 0);
    return 0;
}
