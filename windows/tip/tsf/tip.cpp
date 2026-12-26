#include "tip.h"
#include "../identity.h"
#include "field.h"
#include "modemenu.h"
#include "session.h"
#include "typing.h"
#include <cstdarg>
#include <cstdio>
#include <appmodel.h>
#include <olectl.h>
#include <map>
#include <mutex>
#include <string>

namespace aqtsf {
namespace {
constexpr UINT WM_ENGINE = WM_APP + 1;
const wchar_t kMsgClass[] = L"AquaDuoMessageWindow";

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {}; int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0'); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr); return s;
}

// An app whose engine would be of no use to the others: an AppContainer one (its pipe would be in the container's own
// namespace, where no other app finds it).
bool in_app_container() {
    HANDLE tok = nullptr; if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return true;
    DWORD ac = 0, n = 0; const bool ok = GetTokenInformation(tok, TokenIsAppContainer, &ac, sizeof ac, &n) != 0; CloseHandle(tok);
    return !ok || ac != 0;
}

// An app of Windows' newer kind, whose windows the shell looks after: the search box and store apps (AppContainer), the
// Start menu and Windows Settings (packaged, no container).  Explorer counts as immersive too, but the windows typed in
// there are ordinary ones, their list is not kept out of sight, and it is no package: it is left as it is.
bool immersive_app() {
    UINT32 n = 0; return in_app_container() || (IsImmersiveProcess(GetCurrentProcess()) && GetCurrentPackageFullName(&n, nullptr) == ERROR_INSUFFICIENT_BUFFER);
}

// AQ_PIPE and AQ_TRACE, for typing_test and for measuring, are in a build of their own (CMakeLists.txt: AquaDuoTSF_test).
// They are environment variables: in the DLL that is installed, whoever may set one of the person's would have had the keys
// typed in every program, one run as administrator too.  stage.ps1 looks that they are not in what it packs.
#ifdef AQ_TEST_SWITCHES
bool g_thread_keys = false;              // typing_test (AQ_PIPE) holds keys for its own thread only: windows_key_held
#else
constexpr bool g_thread_keys = false;
#endif

// 中/英 of this app, kept while another input method is in use: switched away and back, the app types as it did
// (Microsoft Bopomofo's way); only an app that starts anew gets 預設輸入模式.  Each app keeps its own: this is the
// DLL's memory in the app's process.  Written whenever the mode changes (keep_mode), read by ActivateEx: each thread
// of the app has its own text service, and one that comes on later (a new window) takes the mode the app last had.
// Lost if Windows unloads the DLL meanwhile: then 預設輸入模式 again.
//   bit 0: there is one; bit 1: 英 (the lasting mode, not Shift+letter's); bit 2: Windows had the input method off
//   (Ctrl+Space); bit 3: ... off while composing, the composition having gone on in English (english_while_off_)
std::atomic<int> g_app_mode{0};
enum : int { kModeKept = 1, kModeAscii = 2, kModeOff = 4, kModeEnglishWhileOff = 8 };

// 中英模式記憶「全部程式共用」 (windows/docs/input-mode-memory.md): every app's 中/英, as this app last heard it from the
// engine or chose it.  The engine keeps the real one (one process for every app, where HKCU would not do: a packaged app
// such as Notepad sees a private copy of it); this copy lets a text service that comes on in this app start in it
// without waiting for the engine's answer, which corrects it when it comes.
//   kUnheard: nothing yet in this app; -1: the engine has none (it started since); 0 中; 1 英
constexpr int kUnheard = -2;
std::atomic<int> g_shared_ascii{kUnheard};

// 記住上次選的標點, as the engine keeps it for every app: its last answer, and what was picked here since.  A key reads
// it as it is handled (it never waits for the engine); before the first answer, the values earlier builds kept in HKCU.
std::mutex g_punct_lock;
std::map<std::string, std::wstring> g_punct;
bool g_punct_heard = false;

// the composition's look: a thin solid underline in the app's own colours (design-spec.md §4)
class DisplayAttrInfo : public ITfDisplayAttributeInfo {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_ITfDisplayAttributeInfo) { *ppv = static_cast<ITfDisplayAttributeInfo*>(this); AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    explicit DisplayAttrInfo(bool target = false) : target_(target) { lock_module(); }
    ~DisplayAttrInfo() { unlock_module(); }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
    STDMETHODIMP_(ULONG) Release() override { LONG r = InterlockedDecrement(&refs_); if (!r) delete this; return r; }
    STDMETHODIMP GetGUID(GUID* g) override { *g = target_ ? GUID_DisplayAttributeTarget : GUID_DisplayAttributeInput; return S_OK; }
    STDMETHODIMP GetDescription(BSTR* d) override { *d = SysAllocString(target_ ? L"AquaDuo composition, the part in focus" : L"AquaDuo composition"); return *d ? S_OK : E_OUTOFMEMORY; }
    STDMETHODIMP GetAttributeInfo(TF_DISPLAYATTRIBUTE* a) override { *a = attr(); if (target_) { a->fBoldLine = TRUE; a->bAttr = TF_ATTR_TARGET_CONVERTED; } return S_OK; }
    STDMETHODIMP SetAttributeInfo(const TF_DISPLAYATTRIBUTE*) override { return E_NOTIMPL; }
    STDMETHODIMP Reset() override { return S_OK; }
    static TF_DISPLAYATTRIBUTE attr() { TF_DISPLAYATTRIBUTE a{}; a.crText.type = TF_CT_NONE; a.crBk.type = TF_CT_NONE; a.lsStyle = TF_LS_SOLID; a.crLine.type = TF_CT_NONE; a.bAttr = TF_ATTR_INPUT; return a; }
private:
    LONG refs_ = 1; bool target_ = false;
};
class EnumDisplayAttrInfo : public IEnumTfDisplayAttributeInfo {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_IEnumTfDisplayAttributeInfo) { *ppv = static_cast<IEnumTfDisplayAttributeInfo*>(this); AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    EnumDisplayAttrInfo() { lock_module(); }
    ~EnumDisplayAttrInfo() { unlock_module(); }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
    STDMETHODIMP_(ULONG) Release() override { LONG r = InterlockedDecrement(&refs_); if (!r) delete this; return r; }
    STDMETHODIMP Clone(IEnumTfDisplayAttributeInfo** e) override { auto* c = new EnumDisplayAttrInfo(); c->pos_ = pos_; *e = c; return S_OK; }
    STDMETHODIMP Next(ULONG n, ITfDisplayAttributeInfo** out, ULONG* fetched) override {
        ULONG got = 0; while (got < n && pos_ < 2) { out[got++] = new DisplayAttrInfo(pos_ == 1); pos_++; }
        if (fetched) *fetched = got; return got == n ? S_OK : S_FALSE;
    }
    STDMETHODIMP Reset() override { pos_ = 0; return S_OK; }
    STDMETHODIMP Skip(ULONG n) override { const ULONG left = 2 - pos_, k = n < left ? n : left; pos_ += k; return k == n ? S_OK : S_FALSE; }
private:
    LONG refs_ = 1; ULONG pos_ = 0;
};
}  // namespace

// What the composer asks of the text service, bound to the edit session in progress.  The text before the caret and
// the password-field test are read when a composition starts and kept: the composer may ask for them later, from a
// reply that arrives outside any edit session, and they do not change while the composition stays where it is.
struct TextService::HostImpl : aqtip::Host {
    TextService* ts; TfEditCookie ec = TF_INVALID_EDIT_COOKIE; ITfContext* ctx = nullptr;
    std::string context; bool secure = false, secret = false;
    void set_preedit(const std::wstring& t, int caret, int mark_from, int mark_len) override { if (ctx && ec != TF_INVALID_EDIT_COOKIE) ts->set_preedit(ec, ctx, t, caret, mark_from, mark_len); }
    // (what is committed is in the document now: the text before a composition that goes on after it, as a sentence's end
    // in its middle leaves it; the composer keeps the last 256 units)
    void commit(const std::wstring& t) override { if (ctx && ec != TF_INVALID_EDIT_COOKIE) ts->commit(ec, ctx, t); context += narrow(t); }
    void beep() override { MessageBeep(MB_OK); }
    std::string context_before_caret() override { return context; }
    bool secure_input() override { return secure; }
    bool secret_input() override { return secret; }
    bool drawable(const std::wstring& t) override { return CandidateWindow::drawable(t); }
    std::wstring punctuation_memory(const std::string& key) override {
        { std::lock_guard<std::mutex> g(g_punct_lock); auto it = g_punct.find(key); if (it != g_punct.end()) return it->second; if (g_punct_heard) return {}; }
        return aqtip::punctuation_memory(key);
    }
    // (the composer sends it to the engine as well)
    void remember_punctuation(const std::string& key, const std::wstring& sym) override { std::lock_guard<std::mutex> g(g_punct_lock); g_punct[key] = sym; }
    // the engine's answer: what it has wins; one picked here and not yet in its answer stays
    void shared_punctuation(const std::map<std::string, std::wstring>& by_key) override {
        std::lock_guard<std::mutex> g(g_punct_lock); for (auto& [k, v] : by_key) g_punct[k] = v; g_punct_heard = true;
    }
};

TextService::TextService() { lock_module(); }
TextService::~TextService() { unlock_module(); }

STDMETHODIMP TextService::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_INVALIDARG;
    if (riid == IID_IUnknown || riid == IID_ITfTextInputProcessor || riid == IID_ITfTextInputProcessorEx) *ppv = static_cast<ITfTextInputProcessorEx*>(this);
    else if (riid == IID_ITfThreadMgrEventSink) *ppv = static_cast<ITfThreadMgrEventSink*>(this);
    else if (riid == IID_ITfKeyEventSink) *ppv = static_cast<ITfKeyEventSink*>(this);
    else if (riid == IID_ITfCompositionSink) *ppv = static_cast<ITfCompositionSink*>(this);
    else if (riid == IID_ITfThreadFocusSink) *ppv = static_cast<ITfThreadFocusSink*>(this);
    else if (riid == IID_ITfDisplayAttributeProvider) *ppv = static_cast<ITfDisplayAttributeProvider*>(this);
    else if (riid == IID_ITfCompartmentEventSink) *ppv = static_cast<ITfCompartmentEventSink*>(this);
    else if (riid == IID_ITfFnConfigure || riid == IID_ITfFunction) *ppv = static_cast<ITfFnConfigure*>(this);
    else { *ppv = nullptr; return E_NOINTERFACE; }
    AddRef(); return S_OK;
}
STDMETHODIMP_(ULONG) TextService::AddRef() { return InterlockedIncrement(&refs_); }
STDMETHODIMP_(ULONG) TextService::Release() { LONG r = InterlockedDecrement(&refs_); if (!r) delete this; return r; }

// ---------------------------------------------------------------- activation
STDMETHODIMP TextService::ActivateEx(ITfThreadMgr* tm, TfClientId id, DWORD flags) {
    tm_ = tm; tm_->AddRef(); id_ = id; flags_ = flags;
    ITfSource* src = nullptr;
    if (SUCCEEDED(tm_->QueryInterface(IID_ITfSource, (void**)&src))) {
        src->AdviseSink(IID_ITfThreadMgrEventSink, static_cast<ITfThreadMgrEventSink*>(this), &tm_sink_);
        src->AdviseSink(IID_ITfThreadFocusSink, static_cast<ITfThreadFocusSink*>(this), &focus_sink_);
        src->Release();
    }
    ITfKeystrokeMgr* km = nullptr;
    if (SUCCEEDED(tm_->QueryInterface(IID_ITfKeystrokeMgr, (void**)&km))) {
        km->AdviseKeyEventSink(id_, static_cast<ITfKeyEventSink*>(this), TRUE);
        // Shift is watched in the key event sink itself, as Weasel does: a preserved Shift key (SampleIME's way) took
        // Shift away from the sink on Windows 11 and was itself never reported.
        km->Release(); }
    ITfCategoryMgr* cat = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr, (void**)&cat))) { cat->RegisterGUID(GUID_DisplayAttributeInput, &attr_atom_); cat->RegisterGUID(GUID_DisplayAttributeTarget, &target_atom_); cat->Release(); }
    // the keyboard starts open: this is a Chinese input method and nothing else turns it on.  Unless it was off (Ctrl+Space)
    // when this app last switched away from it: then off again, as it was left (g_app_mode).
    const int kept = g_app_mode.load();
    ITfCompartmentMgr* cm = nullptr;
    if (SUCCEEDED(tm_->QueryInterface(IID_ITfCompartmentMgr, (void**)&cm))) { ITfCompartment* c = nullptr;
        if (SUCCEEDED(cm->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &c))) { VARIANT v; VariantInit(&v); v.vt = VT_I4; v.lVal = (kept & kModeOff) ? 0 : 1; c->SetValue(id_, &v); c->Release(); }
        cm->Release(); }

    WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = msg_proc; wc.hInstance = g_module; wc.lpszClassName = kMsgClass; RegisterClassExW(&wc);
    // a hidden top-level window rather than a message-only one: the theme change is broadcast only to top-level windows
    msg_hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, kMsgClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, g_module, this);
    // On the sign-in, lock and UAC screens this runs as SYSTEM: it composes bopomofo only, with no engine to start or
    // reach, and nothing in its menu starts a program (show_menu, Show).
    if (secure_mode()) engine_ = std::make_unique<aqtip::PipeEngine>(std::wstring(), aqtip::EngineLaunch{});
#ifdef AQ_TEST_SWITCHES
    // AQ_PIPE=<name>: another engine than the person's, never started from here (typing_test.cpp)
    else if (wchar_t pipe[256]; const DWORD n = GetEnvironmentVariableW(L"AQ_PIPE", pipe, 256)) { if (n < 256) { engine_ = std::make_unique<aqtip::PipeEngine>(pipe, aqtip::EngineLaunch{}); g_thread_keys = true; } }
#endif
    if (!engine_) engine_ = std::make_unique<aqtip::PipeEngine>(aqtip::engine_pipe_name(), aqtip::default_launch(g_module));
    engine_->set_notify(msg_hwnd_, WM_ENGINE);
    // The engine takes seconds to start; the moment between choosing the input method and typing is where that wait
    // belongs (the Mac input method's warmUp in activateServer), not the first key.  Usually it is already running,
    // started at logon, and this only looks for its pipe.  Not from an AppContainer app, which may not start one: its
    // first key looks for the one that is running.
    sharing_allowed_ = !secure_mode() && !in_app_container();
    if (sharing_allowed_) engine_->prestart();
    host_ = std::make_unique<HostImpl>(); host_->ts = this; host_->secure = host_->secret = secure_mode();
    composer_ = std::make_unique<aqtip::Composer>(*host_, *engine_);
    settings_msg_ = RegisterWindowMessageW(aqtip::kSettingsChangedMessage);
    if (settings_msg_) ChangeWindowMessageFilterEx(msg_hwnd_, settings_msg_, MSGFLT_ALLOW, nullptr);   // the settings app may run at a higher integrity than this app
    reload_settings();
    // 預設輸入模式: the mode to start in, the first time the input method comes on in this app.  Switched away and back,
    // the app has the mode it was left in (g_app_mode).  A change in the settings window leaves the mode of apps already
    // typing alone.
    // 全部程式共用: every app's mode, as this app last heard it (the engine's answer to the question below corrects it);
    // nothing heard yet in this app, as above until the answer comes.  Off (Ctrl+Space) stays this app's own.
    if (kept & kModeKept) { composer_->set_ascii((kept & kModeAscii) != 0); english_while_off_ = (kept & kModeEnglishWhileOff) != 0; }
    else composer_->set_ascii(composer_->settings().start_english);
    if (const int shared = g_shared_ascii.load(); mode_shared() && shared >= 0 && !english_while_off_) composer_->set_ascii(shared == 1);
    last_kept_ascii_ = composer_->ascii_global() ? 1 : 0;           // the mode it starts in is no choice made here
    panel_.on_select = [this](int i) { on_select(i); };
    panel_.on_page = [this](bool d) { on_page(d); };
    panel_.on_forget = [this](int i) { if (composer_ && !typing_shows()) guard([&] { composer_->toggle_memory(i); }); };   // the row changes when the answer comes (on_engine)
    // in an immersive app the panel is owned by the window typed in (candwin.h).  typing_test, on an engine of its own (AQ_PIPE),
    // is taken for one when it says so with TSF's flag
    if (immersive_app() || (g_thread_keys && (flags_ & TF_TMF_IMMERSIVEMODE))) panel_.owner_of = [this] { return typed_in(); };
    else panel_.owner_of = nullptr;
#ifdef AQ_TEST_SWITCHES
    // AQ_TRACE=<file>: each paint of the candidate window appends "painted <QueryPerformanceCounter> <keys>", for measuring
    // stop-typing-to-candidates in a real app (the host notes its keystrokes on the same clock)
    if (wchar_t p[MAX_PATH]; GetEnvironmentVariableW(L"AQ_TRACE", p, MAX_PATH)) {
        trace_path_ = p;
        panel_.on_painted = [this] { if (!composer_) return; LARGE_INTEGER t; QueryPerformanceCounter(&t);
            if (FILE* f = _wfopen(trace_path_.c_str(), L"ab")) { std::fprintf(f, "painted %lld %s\n", t.QuadPart, composer_->panel_raw().c_str()); std::fclose(f); } };
    }
#endif
    // the conversion mode (中/英), and Windows' own on/off: its Ctrl+Space hotkey for Chinese (Traditional) input methods
    for (auto [g, cookie] : {std::pair<const GUID*, DWORD*>{&GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION, &mode_sink_}, {&GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &openclose_sink_}})
        if (ITfCompartment* c = compartment(*g)) { ITfSource* s = nullptr;
            if (SUCCEEDED(c->QueryInterface(IID_ITfSource, (void**)&s))) { s->AdviseSink(IID_ITfCompartmentEventSink, static_cast<ITfCompartmentEventSink*>(this), cookie); s->Release(); }
            c->Release(); }
    mode_button_ = new InputModeButton();
    mode_button_->is_ascii = [this] { return composer_ && (password_ || composer_->ascii_mode() || !keyboard_open()); };   // off types English too
    mode_button_->in_password = [this] { return password_; };
    mode_button_->unlearned = [this] { return unlearned_; };
    mode_button_->shield = [this] { return unlearned_ && composer_ && composer_->settings().unlearned_shield; };
    mode_button_->on_click = [this] { toggle_mode(); };
    mode_button_->on_menu = [this](POINT p) { show_menu(p); };
    mode_button_->shift_hint = [this]() -> const wchar_t* { if (!composer_) return nullptr; const aqtip::Settings& s = composer_->settings();
        return s.shift_left && s.shift_right ? L"Shift" : s.shift_left ? L"左 Shift" : s.shift_right ? L"右 Shift" : nullptr; };
    ITfLangBarItemMgr* lbm = nullptr;
    if (SUCCEEDED(tm_->QueryInterface(IID_ITfLangBarItemMgr, (void**)&lbm))) { lbm->AddItem(mode_button_); lbm->Release(); }
    if (ITfDocumentMgr* d = nullptr; tm_->GetFocus(&d) == S_OK && d) { ITfContext* c = nullptr; d->GetTop(&c); look_at(c, false); if (c) c->Release(); d->Release(); }   // switched to while a password is typed in
    sync_input_mode();
    composer_->ask_shared_state();
    return S_OK;
}

void TextService::reload_settings() {
    const aqtip::Settings s = aqtip::Settings::load();
    // the engine is asked only for what the settings use (an app that never types otherwise costs it nothing)
    if (composer_) { composer_->set_settings(s); composer_->set_sharing(sharing_allowed_ && (s.mode_memory == 1 || s.remember_punctuation)); }
    if (mode_button_) mode_button_->update();                        // the shield, shown or not
    panel_.set_text_size(s.candidate_text_size()); panel_.set_theme(s.candidate_theme);
    // 英文模式也補 (typing.h): there while the setting asks for it, in this program; not on the secure desktop
    const bool typing = sharing_allowed_ && engine_ && TypingHost::wanted(s);
    if (typing && !typing_) { typing_ = new TypingHost(id_, msg_hwnd_, *engine_, panel_); ITfDocumentMgr* d = nullptr; if (tm_ && tm_->GetFocus(&d) == S_OK && d) { typing_->focus(d); d->Release(); } }
    if (!typing) drop_typing();
    if (typing_) typing_->set_accept(s.english_accept);
}
bool TextService::typing_shows() const { return typing_ && typing_->showing(); }
void TextService::drop_typing() { if (typing_) { typing_->stop(); typing_->Release(); typing_ = nullptr; } }
// A key the composer leaves to the app: in 英 mode, with nothing being composed, it may take or close the word suggested.
bool TextService::typing_key(ITfContext* ctx, const aqtip::Key& k, LPARAM l, bool test) {
    if (!typing_) return false;
    if (!composer_->ascii_mode() || composer_->composing()) { typing_->leave(); return false; }
    return typing_->key(ctx, k, (l & (1 << 30)) != 0, test);
}

// as a Shift tap: going to English commits what is being composed first
void TextService::toggle_mode() {
    if (!composer_ || password_) return;
    if (!keyboard_open()) { open_keyboard(); return; }
    if (composer_->composing() && comp_ctx_) { ITfContext* c = comp_ctx_; c->AddRef();
        run(c, [this, c](TfEditCookie ec) { host_->ec = ec; host_->ctx = c; composer_->shift_tapped(); after_edit(ec, c); sync_input_mode(); host_->ec = TF_INVALID_EDIT_COOKIE; host_->ctx = nullptr; }, false);
        c->Release(); }
    else { guard([&] { composer_->set_ascii(!composer_->ascii_mode()); }); sync_input_mode(); }
}

// Where the indicator's menu goes: beside the taskbar, never over it.  The menu is a window of the app being typed in
// (the indicator calls in here), and the taskbar is drawn above other processes' windows whenever it stays foreground,
// so a menu bottom-aligned at the click, which is inside the taskbar, lost its lower half (「設定…」 behind the taskbar).
// Not on a taskbar (the floating language bar): at the click, as before.
static UINT place_menu(POINT* at) {
    HWND bar = GetAncestor(WindowFromPoint(*at), GA_ROOT); wchar_t cls[32] = L"";
    if (!bar || !GetClassNameW(bar, cls, 32) || (wcscmp(cls, L"Shell_TrayWnd") != 0 && wcscmp(cls, L"Shell_SecondaryTrayWnd") != 0)) return TPM_LEFTALIGN | TPM_BOTTOMALIGN;
    RECT r; MONITORINFO mi{sizeof mi};
    if (!GetWindowRect(bar, &r) || !GetMonitorInfoW(MonitorFromWindow(bar, MONITOR_DEFAULTTONEAREST), &mi)) return TPM_LEFTALIGN | TPM_BOTTOMALIGN;
    const RECT& m = mi.rcMonitor;
    if (r.right - r.left >= r.bottom - r.top) {                                   // along the bottom (Windows 11's only place) or the top
        if (r.top + r.bottom >= m.top + m.bottom) { at->y = r.top; return TPM_LEFTALIGN | TPM_BOTTOMALIGN; }
        at->y = r.bottom; return TPM_LEFTALIGN | TPM_TOPALIGN;
    }
    if (r.left + r.right >= m.left + m.right) { at->x = r.left; return TPM_RIGHTALIGN | TPM_BOTTOMALIGN; }   // on the right (Windows 10)
    at->x = r.right; return TPM_LEFTALIGN | TPM_BOTTOMALIGN;                       // on the left
}

void TextService::show_menu(POINT at) {
    if (!msg_hwnd_ || !composer_) return;
    enum : UINT { kToggle = 1, kSettings = 2 };
    std::vector<MenuEntry> entries;
    if (!password_) entries.push_back({kToggle, (composer_->ascii_mode() || !keyboard_open()) ? L"切換到中文" : L"切換到英文"});
    if (!secure_mode()) { if (!entries.empty()) entries.push_back({0, nullptr}); entries.push_back({kSettings, L"設定…"}); }
    if (entries.empty()) return;
    const UINT align = place_menu(&at);
    const UINT cmd = show_mode_menu(entries, at, align, taskbar_dark());   // in the Windows mode's colors, whatever app this is
    if (cmd == kToggle) toggle_mode();
    else if (cmd == kSettings && !secure_mode()) open_settings_app();
}

void open_settings_app() {
    wchar_t path[MAX_PATH]; if (!GetModuleFileNameW(g_module, path, MAX_PATH)) return;
    std::wstring dir = path; dir = dir.substr(0, dir.find_last_of(L'\\'));
    std::wstring exe = dir + L"\\AquaDuoSettings.exe";
    if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) exe = dir.substr(0, dir.find_last_of(L'\\')) + L"\\AquaDuoSettings.exe";   // the 32-bit copy sits in x86
    std::wstring cmd = L"\"" + exe + L"\"";
    STARTUPINFOW si{sizeof si}; PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_BREAKAWAY_FROM_JOB, nullptr, nullptr, &si, &pi)
        || CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
}

STDMETHODIMP TextService::GetDisplayName(BSTR* name) { if (!name) return E_INVALIDARG; *name = SysAllocString(L"AquaDuo 設定"); return *name ? S_OK : E_OUTOFMEMORY; }
STDMETHODIMP TextService::Show(HWND, LANGID, REFGUID) { if (secure_mode()) return E_ACCESSDENIED; open_settings_app(); return S_OK; }

// The input mode compartment is what Windows shows as 中/英 on the taskbar, and clicking that indicator changes it.
ITfCompartment* TextService::compartment(REFGUID g) {
    ITfCompartmentMgr* cm = nullptr; ITfCompartment* c = nullptr;
    if (tm_ && SUCCEEDED(tm_->QueryInterface(IID_ITfCompartmentMgr, (void**)&cm))) { cm->GetCompartment(g, &c); cm->Release(); }
    return c;
}
void TextService::open_keyboard() {
    if (ITfCompartment* c = compartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE)) {
        VARIANT v; VariantInit(&v); v.vt = VT_I4; v.lVal = TRUE; setting_mode_ = true; c->SetValue(id_, &v); setting_mode_ = false; c->Release(); }
    english_while_off_ = false; guard([&] { composer_->set_ascii(false); }); sync_input_mode();
}
void TextService::sync_input_mode() {
    if (!composer_) return;
    ITfCompartment* c = mode_compartment(); if (!c) return;
    VARIANT v; VariantInit(&v); v.vt = VT_I4; v.lVal = password_ || composer_->ascii_mode() ? TF_CONVERSIONMODE_ALPHANUMERIC : TF_CONVERSIONMODE_NATIVE;
    setting_mode_ = true; c->SetValue(id_, &v); setting_mode_ = false; c->Release();
    if (mode_button_) mode_button_->update();
    if (typing_ && !composer_->ascii_mode()) typing_->leave();
    keep_mode();
}
void TextService::keep_mode() {
    if (!composer_) return;
    g_app_mode = kModeKept | (composer_->ascii_global() ? kModeAscii : 0) | (!keyboard_open() ? kModeOff : 0) | (english_while_off_ ? kModeEnglishWhileOff : 0);
    // 全部程式共用: a lasting 中/英 chosen here (Shift, the indicator, Ctrl+Space while composing) goes to every app.  Not
    // Shift+letter's (ascii_global leaves it out), and not Windows' off (Ctrl+Space), which stays this app's own as it is
    // in Microsoft Bopomofo; nor the English a composition goes on in while it is off (english_while_off_).
    // (Followed in either setting, so that one switched to 全部程式共用 starts from the mode this app really has.)
    if (!keyboard_open() || english_while_off_) return;
    const int a = composer_->ascii_global() ? 1 : 0;
    const bool changed = a != last_kept_ascii_; last_kept_ascii_ = a;
    if (changed && mode_shared() && g_shared_ascii.exchange(a) != a) composer_->share_ascii(a == 1);
}
// The engine's 中/英 for every app (asked on activation, focus, and when it comes up).  It has none (it started since):
// this app's becomes everyone's.  Not while composing (the person is typing here, in the mode they see) or while
// Windows has the input method off.
void TextService::on_shared_ascii(int ascii) {
    if (!mode_shared()) return;
    if (ascii < 0) { const int mine = english_while_off_ && last_kept_ascii_ >= 0 ? last_kept_ascii_ : (composer_->ascii_global() ? 1 : 0); g_shared_ascii = mine; composer_->share_ascii(mine == 1); return; }
    g_shared_ascii = ascii;
    if (composer_->composing() || !keyboard_open() || english_while_off_ || (ascii == 1) == composer_->ascii_global()) return;
    composer_->set_ascii(ascii == 1); last_kept_ascii_ = ascii; sync_input_mode();
}
STDMETHODIMP TextService::OnChange(REFGUID g) {
    if (g == GUID_COMPARTMENT_KEYBOARD_OPENCLOSE && !setting_mode_ && composer_) {      // Windows turned the input method off or on
        if (!keyboard_open() && comp_ && comp_ctx_ && composer_->composing() && !composer_->sentence_mode()) {
            // Ctrl+Space (Windows' on/off key for Chinese input methods) while composing: 中/英 switches and the composition
            // stays, as Microsoft Bopomofo does (spec §1).  Windows has the input method off now (英); the keys still come
            // here while the composition lasts, as English that joins it.  (Turning it on again from inside this
            // notification does not hold.)
            if (!composer_->ascii_mode()) { guard([&] { composer_->set_ascii(true); }); english_while_off_ = true; }
            if (mode_button_) mode_button_->update(); keep_mode(); return S_OK;
        }
        if (keyboard_open() && english_while_off_) guard([&] { composer_->set_ascii(false); });   // on again (Ctrl+Space back): Chinese
        english_while_off_ = false;
        if (!keyboard_open() && comp_ && comp_ctx_) { ITfContext* c = comp_ctx_; c->AddRef();   // off: what was being composed goes in first
            run(c, [this, c](TfEditCookie ec) { host_->ec = ec; host_->ctx = c; composer_->focus_lost(); if (comp_) end_composition(ec); host_->ec = TF_INVALID_EDIT_COOKIE; host_->ctx = nullptr; }, false);
            c->Release(); }
        panel_.hide(); if (mode_button_) mode_button_->update(); keep_mode(); return S_OK;
    }
    if (g != GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION || setting_mode_ || !composer_ || password_) return S_OK;   // (a password: 英 stays; the next field sets it again)
    ITfCompartment* c = mode_compartment(); if (!c) return S_OK;
    VARIANT v; VariantInit(&v);
    if (c->GetValue(&v) == S_OK && v.vt == VT_I4) { const bool ascii = (v.lVal & TF_CONVERSIONMODE_NATIVE) == 0; if (ascii != composer_->ascii_mode()) guard([&] { composer_->set_ascii(ascii); }); if (mode_button_) mode_button_->update(); keep_mode(); }
    c->Release(); return S_OK;
}

STDMETHODIMP TextService::Deactivate() {
    if (comp_ && comp_ctx_) { ITfContext* c = comp_ctx_; c->AddRef(); run(c, [this, c](TfEditCookie ec) { host_->ec = ec; host_->ctx = c; composer_->focus_lost(); if (comp_) end_composition(ec); host_->ec = TF_INVALID_EDIT_COOKIE; host_->ctx = nullptr; }); c->Release(); }
    keep_mode();                                                     // 中/英 as the app leaves it, for when it switches back
    drop_typing(); panel_.hide();
    if (mode_button_) { ITfLangBarItemMgr* lbm = nullptr; if (tm_ && SUCCEEDED(tm_->QueryInterface(IID_ITfLangBarItemMgr, (void**)&lbm))) { lbm->RemoveItem(mode_button_); lbm->Release(); }
        mode_button_->Release(); mode_button_ = nullptr; }
    for (auto [g, cookie] : {std::pair<const GUID*, DWORD*>{&GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION, &mode_sink_}, {&GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &openclose_sink_}})
        if (*cookie != TF_INVALID_COOKIE) { if (ITfCompartment* c = compartment(*g)) { ITfSource* s = nullptr; if (SUCCEEDED(c->QueryInterface(IID_ITfSource, (void**)&s))) { s->UnadviseSink(*cookie); s->Release(); } c->Release(); } *cookie = TF_INVALID_COOKIE; }
    ITfSource* src = nullptr;
    if (tm_ && SUCCEEDED(tm_->QueryInterface(IID_ITfSource, (void**)&src))) {
        if (tm_sink_ != TF_INVALID_COOKIE) src->UnadviseSink(tm_sink_); if (focus_sink_ != TF_INVALID_COOKIE) src->UnadviseSink(focus_sink_); src->Release();
    }
    tm_sink_ = focus_sink_ = TF_INVALID_COOKIE;
    ITfKeystrokeMgr* km = nullptr;
    if (tm_ && SUCCEEDED(tm_->QueryInterface(IID_ITfKeystrokeMgr, (void**)&km))) { km->UnadviseKeyEventSink(id_); km->Release(); }
    composer_.reset(); host_.reset(); engine_.reset(); password_ = unlearned_ = false; ++looks_;
    if (msg_hwnd_) { DestroyWindow(msg_hwnd_); msg_hwnd_ = nullptr; }
    if (comp_) { comp_->Release(); comp_ = nullptr; } if (comp_ctx_) { comp_ctx_->Release(); comp_ctx_ = nullptr; }
    if (tm_) { tm_->Release(); tm_ = nullptr; } id_ = TF_CLIENTID_NULL;
    return S_OK;
}

// ---------------------------------------------------------------- keys
// Held for this thread and, as far as Windows says, in fact: of a Windows key let go on the lock screen (Win+L) an app may not be told
static bool windows_key_held() {
    auto held = [](int vk) { return GetKeyState(vk) < 0 && (g_thread_keys || GetAsyncKeyState(vk) < 0); };
    return held(VK_LWIN) || held(VK_RWIN);
}
aqtip::Key TextService::make_key(WPARAM w) const {
    aqtip::Key k; k.vk = (uint32_t)w; k.win = windows_key_held(); k.shift = GetKeyState(VK_SHIFT) < 0; k.ctrl = GetKeyState(VK_CONTROL) < 0; k.alt = GetKeyState(VK_MENU) < 0; k.caps = (GetKeyState(VK_CAPITAL) & 1) != 0;
    k.time = (uint32_t)GetMessageTime();                                 // when it was pressed, not when it reached us
    return k;
}
bool TextService::keyboard_open() {
    bool open = true; ITfCompartmentMgr* cm = nullptr;
    if (tm_ && SUCCEEDED(tm_->QueryInterface(IID_ITfCompartmentMgr, (void**)&cm))) { ITfCompartment* c = nullptr;
        if (SUCCEEDED(cm->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &c))) { VARIANT v; VariantInit(&v); if (c->GetValue(&v) == S_OK && v.vt == VT_I4) open = v.lVal != 0; c->Release(); }
        cm->Release(); }
    return open;
}
HRESULT TextService::run(ITfContext* ctx, const std::function<void(TfEditCookie)>& body, bool sync, DWORD access) {
    if (!ctx) return E_FAIL;
    AddRef(); const std::shared_ptr<TextService> alive(this, [](TextService* t) { t->Release(); });   // an asynchronous one may run when all others have let go
    EditSession* s = new EditSession([alive, body](TfEditCookie ec) { body(ec); }); HRESULT hr = E_FAIL;
    ctx->RequestEditSession(id_, s, access | (sync ? TF_ES_SYNC : TF_ES_ASYNCDONTCARE), &hr);
    s->Release(); return hr;
}

// Asked when a field gets the focus.  The app may answer later, or not at all: then it is no password.  A field may also change what
// it is without losing the focus: one that was a password is asked again at each key, any other as a composition begins (OnKeyDown).
void TextService::look_at(ITfContext* ctx, bool now) {
    const unsigned look = ++looks_; const auto told = std::make_shared<bool>(false);
    run(ctx, [this, ctx, look, told](TfEditCookie ec) { if (look != looks_ || !composer_) return; *told = true; show_field(field_at_caret(ec, ctx)); }, now, TF_ES_READ);
    if (!*told) show_field(Field{});
}
void TextService::show_field(const Field& f) {
    const bool unlearned = f.unlearned && !f.password;
    if (f.password == password_ && unlearned == unlearned_) return;
    if (f.password != password_ && typing_) typing_->leave();
    password_ = f.password; unlearned_ = unlearned;
    sync_input_mode();
}
bool TextService::left_to_app(ITfContext* ctx) {
    if (composer_->composing()) return false;
    if (password_) look_at(ctx, true);
    return password_ || (ctx && input_off(ctx));
}

// Which Shift a key event is: its scan code says (left 0x2A, right 0x36; the key event sink reports VK_SHIFT for both).
// Software that sends Shift without a scan code: the key state, and failing that, either.
static aqtip::ShiftSide shift_side_of(WPARAM w, LPARAM l) {
    if (w == VK_LSHIFT) return aqtip::ShiftSide::Left;
    if (w == VK_RSHIFT) return aqtip::ShiftSide::Right;
    switch (MapVirtualKeyW((UINT)(l >> 16) & 0xFF, MAPVK_VSC_TO_VK_EX)) {
        case VK_LSHIFT: return aqtip::ShiftSide::Left;
        case VK_RSHIFT: return aqtip::ShiftSide::Right;
    }
    const bool left = GetKeyState(VK_LSHIFT) < 0, right = GetKeyState(VK_RSHIFT) < 0;
    return left == right ? aqtip::ShiftSide::Either : left ? aqtip::ShiftSide::Left : aqtip::ShiftSide::Right;
}

STDMETHODIMP TextService::OnTestKeyDown(ITfContext* ctx, WPARAM w, LPARAM l, BOOL* eaten) {
    *eaten = FALSE; away_ = false;                                        // (keys come to the app in front)
    if (w == VK_SHIFT || w == VK_LSHIFT || w == VK_RSHIFT) { shift_down(shift_side_of(w, l)); return S_OK; }
    if (GetKeyState(VK_SHIFT) < 0) other_key_with_shift_ = true;          // Shift+something: not a Shift tap
    if (!composer_ || (!keyboard_open() && !composer_->composing())) return S_OK;   // off: the composition still takes its keys
    guard([&] { composer_->pump(); const aqtip::Key k = make_key(w); if (left_to_app(ctx)) return; *eaten = composer_->wants(k) || typing_key(ctx, k, l, true) ? TRUE : FALSE; });
    return S_OK;
}
STDMETHODIMP TextService::OnKeyDown(ITfContext* ctx, WPARAM w, LPARAM l, BOOL* eaten) {
    *eaten = FALSE; away_ = false;
    if (w == VK_SHIFT || w == VK_LSHIFT || w == VK_RSHIFT) { shift_down(shift_side_of(w, l)); return S_OK; }   // apps that skip OnTestKeyDown
    if (GetKeyState(VK_SHIFT) < 0) other_key_with_shift_ = true;
    if (!composer_ || (!keyboard_open() && !composer_->composing())) return S_OK;
    const aqtip::Key k = make_key(w);
    bool wants = false, app = false; guard([&] { app = left_to_app(ctx); wants = composer_->wants(k); });
    if (app) return S_OK;
    if (!wants) { guard([&] { *eaten = typing_key(ctx, k, l, false) ? TRUE : FALSE; }); return S_OK; }
    aqtip::Result r = aqtip::Result::Pass;
    run(ctx, [&](TfEditCookie ec) {
        host_->ec = ec; host_->ctx = ctx;
        if (!composer_->composing()) {                               // a password field's text is not read at all
            const Field f = field_at_caret(ec, ctx); show_field(f); if (f.password) { host_->ec = TF_INVALID_EDIT_COOKIE; host_->ctx = nullptr; return; }   // the key is the app's
            host_->secure = secure_mode() || f.unlearned; host_->secret = secure_mode() || f.secret;
            host_->context = host_->secret ? std::string() : context_before_caret(ec, ctx); }
        r = composer_->key(k);
        after_edit(ec, ctx); sync_input_mode();
        host_->ec = TF_INVALID_EDIT_COOKIE; host_->ctx = nullptr;
    });
    *eaten = r == aqtip::Result::Eaten ? TRUE : FALSE;
    return S_OK;
}
// Shift down then up with nothing in between, within half a second: a tap, which switches 中/英 (going to English commits
// the composition first, as on the Mac) when the settings let that Shift do it.  Shift used with another key - a
// capital, a symbol, Shift+click, the other Shift - is not; nor with a Windows key held (Win+Shift+S: Windows takes the S).
// Apps differ in which of the test / real key calls they make, so both report here and a tap is taken once.
void TextService::shift_down(aqtip::ShiftSide side) {
    if (shift_held_) {                                        // auto-repeat; or the other Shift as well, which is not a tap
        if (side != shift_side_ && side != aqtip::ShiftSide::Either && shift_side_ != aqtip::ShiftSide::Either) other_key_with_shift_ = true;
        return; }
    shift_held_ = true; shift_down_at_ = GetTickCount64(); other_key_with_shift_ = windows_key_held(); shift_side_ = side;
}
bool TextService::shift_up(ITfContext* ctx) {
    if (!shift_held_) return false;
    shift_held_ = false;
    const ULONGLONG held = GetTickCount64() - shift_down_at_;
    const bool tap = composer_ && composer_->settings().shift_toggles(shift_side_) && !other_key_with_shift_ && held < 500 && GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_MENU) >= 0 && GetKeyState(VK_LBUTTON) >= 0 && !windows_key_held();
    if (!tap || !composer_ || password_) return false;
    if (!keyboard_open()) { open_keyboard(); return true; }
    ITfContext* c = ctx ? ctx : comp_ctx_;
    if (c) { c->AddRef();
        run(c, [this, c](TfEditCookie ec) { host_->ec = ec; host_->ctx = c; composer_->shift_tapped(); after_edit(ec, c); sync_input_mode(); host_->ec = TF_INVALID_EDIT_COOKIE; host_->ctx = nullptr; }, false);
        c->Release(); }
    else { guard([&] { composer_->shift_tapped(); }); sync_input_mode(); }
    return true;
}
STDMETHODIMP TextService::OnTestKeyUp(ITfContext* ctx, WPARAM w, LPARAM, BOOL* eaten) {
    *eaten = FALSE;
    if (w == VK_SHIFT || w == VK_LSHIFT || w == VK_RSHIFT) shift_up(ctx);
    return S_OK;
}
STDMETHODIMP TextService::OnPreservedKey(ITfContext*, REFGUID, BOOL* eaten) { *eaten = FALSE; return S_OK; }STDMETHODIMP TextService::OnKeyUp(ITfContext* ctx, WPARAM w, LPARAM, BOOL* eaten) {
    *eaten = FALSE;
    if (w == VK_SHIFT || w == VK_LSHIFT || w == VK_RSHIFT) shift_up(ctx);   // apps that skip OnTestKeyUp
    return S_OK;
}

// ---------------------------------------------------------------- the composition
void TextService::start_composition(TfEditCookie ec, ITfContext* ctx) {
    ITfInsertAtSelection* ins = nullptr; ITfRange* range = nullptr; ITfContextComposition* cc = nullptr;
    if (FAILED(ctx->QueryInterface(IID_ITfInsertAtSelection, (void**)&ins))) return;
    if (SUCCEEDED(ins->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, nullptr, 0, &range)) && SUCCEEDED(ctx->QueryInterface(IID_ITfContextComposition, (void**)&cc))) {
        if (SUCCEEDED(cc->StartComposition(ec, range, static_cast<ITfCompositionSink*>(this), &comp_)) && comp_) { comp_ctx_ = ctx; comp_ctx_->AddRef(); }
        cc->Release();
    }
    if (range) range->Release(); ins->Release();
}
void TextService::end_composition(TfEditCookie ec) {
    if (!comp_) return;
    comp_->EndComposition(ec); comp_->Release(); comp_ = nullptr;
    if (comp_ctx_) { comp_ctx_->Release(); comp_ctx_ = nullptr; }
}
static void caret_to_end(TfEditCookie ec, ITfContext* ctx, ITfRange* range, int at = -1) {   // at: UTF-16 units from the start; -1 the end
    ITfRange* r = nullptr; if (FAILED(range->Clone(&r))) return;
    if (at < 0) r->Collapse(ec, TF_ANCHOR_END);
    else { LONG moved = 0; r->Collapse(ec, TF_ANCHOR_START); r->ShiftEnd(ec, at, &moved, nullptr); r->Collapse(ec, TF_ANCHOR_END); } TF_SELECTION sel{}; sel.range = r; sel.style.ase = TF_AE_NONE; sel.style.fInterimChar = FALSE;
    ctx->SetSelection(ec, 1, &sel); r->Release();
}
void TextService::apply_attribute(TfEditCookie ec, ITfContext* ctx, ITfRange* range, TfGuidAtom atom) {
    if (atom == TF_INVALID_GUIDATOM) return;
    ITfProperty* prop = nullptr; if (FAILED(ctx->GetProperty(GUID_PROP_ATTRIBUTE, &prop))) return;
    VARIANT v; VariantInit(&v); v.vt = VT_I4; v.lVal = (LONG)atom; prop->SetValue(ec, range, &v); prop->Release();
}
void TextService::set_preedit(TfEditCookie ec, ITfContext* ctx, const std::wstring& text, int caret, int mark_from, int mark_len) {
    if (text.empty()) {
        if (comp_) { ITfRange* r = nullptr; if (SUCCEEDED(comp_->GetRange(&r))) { r->SetText(ec, 0, L"", 0); r->Release(); } end_composition(ec); }
        return;
    }
    if (!comp_) start_composition(ec, ctx);
    if (!comp_) return;
    ITfRange* r = nullptr; if (FAILED(comp_->GetRange(&r))) return;
    r->SetText(ec, 0, text.c_str(), (LONG)text.size()); apply_attribute(ec, ctx, r, attr_atom_);
    if (mark_len > 0 && mark_from >= 0 && mark_from + mark_len <= (int)text.size()) {   // the part in focus: a bold underline
        ITfRange* m = nullptr; LONG moved = 0;
        if (SUCCEEDED(r->Clone(&m))) { m->Collapse(ec, TF_ANCHOR_START); m->ShiftEnd(ec, mark_from + mark_len, &moved, nullptr); m->ShiftStart(ec, mark_from, &moved, nullptr); apply_attribute(ec, ctx, m, target_atom_); m->Release(); }
    }
    caret_to_end(ec, ctx, r, caret); r->Release();
}
void TextService::commit(TfEditCookie ec, ITfContext* ctx, const std::wstring& text) {
    if (comp_) {
        ITfRange* r = nullptr;
        if (SUCCEEDED(comp_->GetRange(&r))) {
            r->SetText(ec, 0, text.c_str(), (LONG)text.size());
            ITfProperty* prop = nullptr; if (SUCCEEDED(ctx->GetProperty(GUID_PROP_ATTRIBUTE, &prop))) { prop->Clear(ec, r); prop->Release(); }
            caret_to_end(ec, ctx, r); r->Release();
        }
        end_composition(ec); return;
    }
    ITfInsertAtSelection* ins = nullptr; if (FAILED(ctx->QueryInterface(IID_ITfInsertAtSelection, (void**)&ins))) return;
    ITfRange* r = nullptr; if (SUCCEEDED(ins->InsertTextAtSelection(ec, 0, text.c_str(), (LONG)text.size(), &r)) && r) { caret_to_end(ec, ctx, r); r->Release(); }
    ins->Release();
}
STDMETHODIMP TextService::OnCompositionTerminated(TfEditCookie ec, ITfComposition* comp) {
    // The app ended the composition (a click elsewhere, a save): what is there is the bopomofo echo.  Write the
    // composer's answer over it, then let the composition go.
    if (comp_ && comp == comp_ && composer_ && composer_->composing()) {
        ITfContext* c = comp_ctx_; host_->ec = ec; host_->ctx = c;
        guard([&] { composer_->focus_lost(); });
        host_->ec = TF_INVALID_EDIT_COOKIE; host_->ctx = nullptr;
    }
    if (comp_ && comp == comp_) { comp_->Release(); comp_ = nullptr; if (comp_ctx_) { comp_ctx_->Release(); comp_ctx_ = nullptr; } }
    panel_.hide();
    return S_OK;
}

// ---------------------------------------------------------------- reading the document
std::string TextService::context_before_caret(TfEditCookie ec, ITfContext* ctx) {
    TF_SELECTION sel{}; ULONG n = 0;
    if (FAILED(ctx->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &n)) || n == 0 || !sel.range) return "";
    std::string out; ITfRange* r = nullptr;
    if (SUCCEEDED(sel.range->Clone(&r))) {
        r->Collapse(ec, TF_ANCHOR_START); LONG moved = 0;
        if (SUCCEEDED(r->ShiftStart(ec, -256, &moved, nullptr)) && moved < 0) {
            wchar_t buf[257]; ULONG got = 0;
            if (SUCCEEDED(r->GetText(ec, 0, buf, 256, &got)) && got == (ULONG)(-moved)) out = narrow(std::wstring(buf, got));   // a short or adjusted read is no context
        }
        r->Release();
    }
    sel.range->Release();
    return out;
}
// ---------------------------------------------------------------- the panel
void TextService::after_edit(TfEditCookie ec, ITfContext* ctx) {
    if (!composer_ || !composer_->panel_place_wanted()) { panel_.hide(); return; }
    ITfContextView* view = nullptr; ITfRange* r = nullptr; bool placed = false;
    if (comp_ && SUCCEEDED(comp_->GetRange(&r)) && SUCCEEDED(ctx->GetActiveView(&view))) {
        RECT rc{}; BOOL clipped = FALSE; int off = 0, len = 0;
        if (composer_->target_span(&off, &len)) {                   // 整句直出: the list belongs to one character; line up with it
            ITfRange* t = nullptr; LONG moved = 0;
            if (SUCCEEDED(r->Clone(&t))) { t->Collapse(ec, TF_ANCHOR_START); t->ShiftEnd(ec, off + len, &moved, nullptr); t->ShiftStart(ec, off, &moved, nullptr); r->Release(); r = t; }
        }
        if (view->GetTextExt(ec, r, &rc, &clipped) == S_OK && (rc.right > rc.left || rc.bottom > rc.top)) { anchor_ = rc; placed = true; }
    }
    if (view) view->Release(); if (r) r->Release();
    if (!placed && !have_anchor_) {                                  // no layout from the app: the system caret
        GUITHREADINFO gi{sizeof gi};
        if (GetGUIThreadInfo(GetCurrentThreadId(), &gi) && gi.hwndCaret) { POINT p{gi.rcCaret.left, gi.rcCaret.bottom}; ClientToScreen(gi.hwndCaret, &p); anchor_ = RECT{p.x, p.y - (gi.rcCaret.bottom - gi.rcCaret.top), p.x + 1, p.y}; placed = true; }
    }
    have_anchor_ = have_anchor_ || placed;
    if (!composer_->panel_visible() || away_) { panel_.hide(); return; }   // 英文補完's answer finds the place ready (on_engine)
    composer_->set_line_chars(CandidateWindow::columns(anchor_, panel_.text_size()));   // before the page is chosen
    panel_.show(composer_->panel(), anchor_);
}
// As Microsoft asks of an input method (「Owned window」 in its IME requirements): the view's window, or the one with the focus.
HWND TextService::typed_in() {
    ITfContext* c = comp_ctx_; ITfDocumentMgr* d = nullptr; ITfContextView* view = nullptr; HWND h = nullptr;
    if (c) c->AddRef(); else if (tm_ && tm_->GetFocus(&d) == S_OK && d) { d->GetTop(&c); d->Release(); }   // (英文模式也補 composes nothing)
    if (c && SUCCEEDED(c->GetActiveView(&view)) && view) { if (FAILED(view->GetWnd(&h)) || !IsWindow(h)) h = nullptr; view->Release(); }
    if (c) c->Release();
    return h ? h : GetFocus();
}
void TextService::on_engine() {
    if (!composer_) return;
    bool changed = false; guard([&] { changed = composer_->pump(); });
    if (const auto a = composer_->take_shared_ascii()) guard([&] { on_shared_ascii(*a); });
    if (const auto a = composer_->take_typed(); a && typing_) guard([&] { typing_->answer(a->first, a->second); });
    if (changed && ((composer_->sentence_mode() && composer_->composing()) || composer_->preedit_stale()) && comp_ctx_) {   // the sentence itself changed (中英混打: letters for bopomofo): rewrite the composition
        ITfContext* c = comp_ctx_; c->AddRef();
        run(c, [this, c](TfEditCookie ec) { host_->ec = ec; host_->ctx = c; composer_->refresh_preedit(); after_edit(ec, c); host_->ec = TF_INVALID_EDIT_COOKIE; host_->ctx = nullptr; }, false);
        c->Release(); return;
    }
    guard([&] { if (!composer_->panel_visible()) { if (!typing_shows()) panel_.hide(); } else if (!away_) panel_.show(composer_->panel(), anchor_); });
}
void TextService::show_again() {
    ITfContext* c = comp_ctx_; if (!c || !composer_ || !composer_->composing()) return; c->AddRef();
    run(c, [this, c](TfEditCookie ec) { after_edit(ec, c); }, false); c->Release();
}
void TextService::on_select(int index) {
    if (typing_shows()) { guard([&] { typing_->click(); }); return; }
    if (!comp_ctx_ || !composer_) return;
    ITfContext* c = comp_ctx_; c->AddRef();
    run(c, [this, c, index](TfEditCookie ec) { host_->ec = ec; host_->ctx = c; composer_->select(index); after_edit(ec, c); host_->ec = TF_INVALID_EDIT_COOKIE; host_->ctx = nullptr; }, false);
    c->Release();
}
void TextService::on_page(bool down) { if (composer_ && !typing_shows()) guard([&] { composer_->page(down); panel_.update(composer_->panel()); }); }

LRESULT CALLBACK TextService::msg_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
    if (m == WM_TIMER) { if (auto* self = (TextService*)GetWindowLongPtrW(h, GWLP_USERDATA); self && self->typing_) { bool mine = false; guard([&] { mine = self->typing_->timer(w); }); if (mine) return 0; } }
    if (m == WM_ENGINE) { if (auto* self = (TextService*)GetWindowLongPtrW(h, GWLP_USERDATA)) self->on_engine(); return 0; }
    if (auto* self = (TextService*)GetWindowLongPtrW(h, GWLP_USERDATA); self && self->settings_msg_ && m == self->settings_msg_) { self->reload_settings(); return 0; }
    if (m == WM_SETTINGCHANGE && l && lstrcmpW((LPCWSTR)l, L"ImmersiveColorSet") == 0) {   // light/dark changed: the taskbar icon follows
        if (auto* self = (TextService*)GetWindowLongPtrW(h, GWLP_USERDATA)) if (self->mode_button_) self->mode_button_->update(); }
    return DefWindowProcW(h, m, w, l);
}

// ---------------------------------------------------------------- focus
STDMETHODIMP TextService::OnSetFocus(ITfDocumentMgr* focus, ITfDocumentMgr*) {
    // The field it is being typed in, again: it goes on.
    if (ITfDocumentMgr* mine = nullptr; focus && comp_ctx_ && composer_ && composer_->composing() && comp_ctx_->GetDocumentMgr(&mine) == S_OK && mine) { mine->Release(); if (mine == focus) { show_again(); return S_OK; } }
    // Another field: what was being composed in the last one is committed there.
    if (comp_ && comp_ctx_ && composer_ && composer_->composing()) {
        ITfContext* c = comp_ctx_; c->AddRef();
        run(c, [this, c](TfEditCookie ec) { host_->ec = ec; host_->ctx = c; composer_->focus_lost(); if (comp_) end_composition(ec); host_->ec = TF_INVALID_EDIT_COOKIE; host_->ctx = nullptr; }, false);
        c->Release();
    }
    if (composer_) { ITfContext* c = nullptr; if (focus) focus->GetTop(&c); composer_->reset_session_mode(); look_at(c, false); if (c) c->Release(); sync_input_mode(); composer_->ask_shared_state(); }   // another app may have changed 中/英 meanwhile
    if (typing_) guard([&] { typing_->focus(focus); });
    panel_.hide(); have_anchor_ = false;
    return S_OK;
}
// Back to this app (its window activated): the shared state may have changed in another app meanwhile.  Unless the app ended it,
// what was being typed is still there, and its panel shows again.
STDMETHODIMP TextService::OnSetThreadFocus() { away_ = false; if (composer_) composer_->ask_shared_state(); show_again(); return S_OK; }
// (a Shift let go in another app - Win+Shift+S opens one - is not told here: it is over)
STDMETHODIMP TextService::OnKillThreadFocus() { away_ = true; shift_held_ = false; if (typing_) guard([&] { typing_->leave(); }); panel_.hide(); return S_OK; }

// ---------------------------------------------------------------- display attributes
STDMETHODIMP TextService::EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo** e) { if (!e) return E_INVALIDARG; *e = new EnumDisplayAttrInfo(); return S_OK; }
STDMETHODIMP TextService::GetDisplayAttributeInfo(REFGUID g, ITfDisplayAttributeInfo** info) {
    if (!info) return E_INVALIDARG; *info = nullptr;
    if (g != GUID_DisplayAttributeInput && g != GUID_DisplayAttributeTarget) return E_INVALIDARG;
    *info = new DisplayAttrInfo(g == GUID_DisplayAttributeTarget); return S_OK;
}

}  // namespace aqtsf
