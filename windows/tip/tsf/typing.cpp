#include "typing.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include "field.h"
#include "session.h"

namespace aqtsf {
using aqtip::CaretText;
using aqtip::EnglishTyping;
namespace {
constexpr UINT_PTR kUnchanged = 0xA0A0, kPlace = 0xA0A1;
constexpr UINT kUnchangedMs = 150, kPlaceSoonMs = 60, kPlaceMs = 500;

bool blank(wchar_t c) { return c == L' ' || c == L'\t' || c == 0xA0 || c == 0x200B || c == 0xFEFF; }   // (editors in web pages keep invisible marks)
bool line_end(wchar_t c) { return c == L'\r' || c == L'\n' || c == 0x0B || c == 0x0C || c == 0x2028 || c == 0x2029; }

// The full document behind the stand-in one that Windows gives a control that knows nothing of text services (an edit
// box): GUID_COMPARTMENT_TRANSITORYEXTENSION_PARENT of its document manager.  Null for a field that is one itself.
ITfContext* full_document(ITfContext* ctx) {
    TF_STATUS st{}; if (FAILED(ctx->GetStatus(&st)) || !(st.dwStaticFlags & TF_SS_TRANSITORY)) return nullptr;
    ITfContext* out = nullptr; ITfDocumentMgr* dm = nullptr; ITfCompartmentMgr* cm = nullptr; ITfCompartment* c = nullptr;
    if (SUCCEEDED(ctx->GetDocumentMgr(&dm)) && dm && SUCCEEDED(dm->QueryInterface(IID_ITfCompartmentMgr, (void**)&cm))
        && SUCCEEDED(cm->GetCompartment(GUID_COMPARTMENT_TRANSITORYEXTENSION_PARENT, &c))) {
        VARIANT v; VariantInit(&v);
        if (c->GetValue(&v) == S_OK && v.vt == VT_UNKNOWN && v.punkVal) { ITfDocumentMgr* parent = nullptr;
            if (SUCCEEDED(v.punkVal->QueryInterface(IID_ITfDocumentMgr, (void**)&parent))) { parent->GetTop(&out); parent->Release(); } }
        VariantClear(&v);
    }
    if (c) c->Release(); if (cm) cm->Release(); if (dm) dm->Release();
    return out;
}
std::wstring focus_class() { wchar_t c[128] = L""; HWND f = GetFocus(); if (f) GetClassNameW(f, c, 128); return c; }
// Where letters already in the document can be replaced (iph -> iPhone): Chromium has code for exactly this (tsf_text_store.cc,
// "replacement scenarios during English typing"), rich edit controls (Notepad) and Word are full documents.  Elsewhere only
// words that go on from the letters as they are: a replacement an app does not do would leave iphiPhone.
bool replaces_letters() { const std::wstring c = focus_class(); return c.compare(0, 7, L"Chrome_") == 0 || _wcsnicmp(c.c_str(), L"RichEdit", 8) == 0 || c == L"_WwG"; }
ITfRange* selection(TfEditCookie ec, ITfContext* ctx) {
    TF_SELECTION sel{}; ULONG n = 0;
    return SUCCEEDED(ctx->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &n)) && n ? sel.range : nullptr;
}
void caret_after(TfEditCookie ec, ITfContext* ctx, ITfRange* range) {
    range->Collapse(ec, TF_ANCHOR_END); TF_SELECTION sel{}; sel.range = range; sel.style.ase = TF_AE_NONE; sel.style.fInterimChar = FALSE; ctx->SetSelection(ec, 1, &sel);
}
bool insert(TfEditCookie ec, ITfContext* ctx, const EnglishTyping::Insert& in) {
    ITfRange* r = nullptr; bool ok = false;
    if (!in.erase) {
        ITfInsertAtSelection* ins = nullptr; if (FAILED(ctx->QueryInterface(IID_ITfInsertAtSelection, (void**)&ins))) return false;
        ok = SUCCEEDED(ins->InsertTextAtSelection(ec, 0, in.text.c_str(), (LONG)in.text.size(), &r)); ins->Release();
    } else if ((r = selection(ec, ctx))) {
        LONG moved = 0; r->Collapse(ec, TF_ANCHOR_START);
        ok = SUCCEEDED(r->ShiftStart(ec, -(LONG)in.erase, &moved, nullptr)) && moved == -(LONG)in.erase && SUCCEEDED(r->SetText(ec, 0, in.text.c_str(), (LONG)in.text.size()));
    }
    if (ok && r) caret_after(ec, ctx, r);
    if (r) r->Release();
    return ok;
}
}  // namespace

bool TypingHost::wanted(const aqtip::Settings& s) {
    static const std::wstring program = [] { wchar_t p[MAX_PATH] = L""; GetModuleFileNameW(nullptr, p, MAX_PATH); const wchar_t* n = wcsrchr(p, L'\\'); return std::wstring(n ? n + 1 : p); }();
    return s.english_completion == 2 && !s.skips(program);
}

STDMETHODIMP TypingHost::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_INVALIDARG;
    if (riid == IID_IUnknown || riid == IID_ITfTextEditSink) { *ppv = static_cast<ITfTextEditSink*>(this); AddRef(); return S_OK; }
    *ppv = nullptr; return E_NOINTERFACE;
}

void TypingHost::attach(ITfContext* ctx) {
    if (ctx == ctx_) return;
    leave(); detach(); if (!ctx) return;
    auto advise = [this](ITfContext* c, DWORD* cookie) { ITfSource* s = nullptr; if (SUCCEEDED(c->QueryInterface(IID_ITfSource, (void**)&s))) { s->AdviseSink(IID_ITfTextEditSink, static_cast<ITfTextEditSink*>(this), cookie); s->Release(); } };
    ctx_ = ctx; ctx_->AddRef(); full_ = full_document(ctx_);
    if (full_) advise(full_, &full_cookie_); else advise(ctx_, &ctx_cookie_);
}
void TypingHost::detach() {
    for (auto [c, cookie] : {std::pair<ITfContext**, DWORD*>{&ctx_, &ctx_cookie_}, {&full_, &full_cookie_}}) {
        if (*c && *cookie != TF_INVALID_COOKIE) { ITfSource* s = nullptr; if (SUCCEEDED((*c)->QueryInterface(IID_ITfSource, (void**)&s))) { s->UnadviseSink(*cookie); s->Release(); } }
        if (*c) (*c)->Release(); *c = nullptr; *cookie = TF_INVALID_COOKIE;
    }
}
void TypingHost::focus(ITfDocumentMgr* doc) {
    ITfContext* c = nullptr; if (doc) doc->GetTop(&c);
    leave(); attach(c); if (c) c->Release();
}
void TypingHost::leave() { typing_.leave(); hide(); have_place_ = false; place_typed_ = 0; }
void TypingHost::stop() { leave(); detach(); panel_ = nullptr; }

// ---- keys
void TypingHost::pass(const aqtip::Key& k) {
    if (k.time && k.time == last_time_ && k.vk == last_vk_) return;
    last_time_ = k.time; last_vk_ = k.vk;
    typing_.passed(k);
    if (typing_.word().empty()) hide(); else SetTimer(wnd_, kUnchanged, kUnchangedMs, nullptr);
}
bool TypingHost::key(ITfContext* ctx, const aqtip::Key& k, bool repeat, bool test) {
    if (!panel_ || !ctx || aqtip::Composer::for_windows(k)) return false;   // (PrtSc: what is suggested stays, to be in the picture)
    attach(ctx);
    const EnglishTyping::Take how = typing_.takes(k, repeat);
    if (how == EnglishTyping::Take::None) { pass(k); return false; }
    if (test) return true;
    if (how == EnglishTyping::Take::Close) { typing_.close(); hide(); return true; }
    if (take(how, true)) return true;
    pass(k); return false;                                           // the document is not as it was: the key is the app's
}
// now: within a key, where an app lets its document be changed at once.  A click on the panel is outside any.
bool TypingHost::take(EnglishTyping::Take how, bool now) {
    if (!ctx_) return false;
    auto did = std::make_shared<bool>(false); const DWORD when = now ? TF_ES_SYNC : TF_ES_ASYNCDONTCARE;
    if (full_) {                                                     // read in one document, typed into the other
        std::optional<EnglishTyping::Insert> in;
        edit_session(full_, id_, TF_ES_READ | TF_ES_SYNC, [&](TfEditCookie ec) { in = typing_.take(how, read(ec, full_)); });
        if (in && !in->erase) edit_session(ctx_, id_, TF_ES_READWRITE | when, [this, did, in = *in](TfEditCookie ec) { if (ctx_) *did = insert(ec, ctx_, in); });
    } else {
        AddRef(); ITfContext* c = ctx_; c->AddRef();
        std::shared_ptr<void> held(nullptr, [this, c](void*) { c->Release(); Release(); });
        edit_session(c, id_, TF_ES_READWRITE | when, [this, did, how, c, held](TfEditCookie ec) { if (!panel_ || c != ctx_) return; if (const auto in = typing_.take(how, read(ec, c))) *did = insert(ec, c, *in); });
    }
    hide(); return *did;
}

// ---- the document
CaretText TypingHost::read(TfEditCookie ec, ITfContext* ctx) {
    CaretText t; ITfRange* sel = selection(ec, ctx); if (!sel) return t;
    // not read at all: a password, an address bar and the browser's other own fields, numbers.  Read but not learned: a field
    // whose app wants nothing kept of it (a private window; in Brave every web page: field.h)
    const Field field = field_at_caret(ec, ctx); if (field.secret || field.own_use || browser_field(ec, ctx)) { sel->Release(); return t; }
    t.keep = !field.unlearned;
    BOOL empty = TRUE; sel->IsEmpty(ec, &empty); t.selected = !empty;
    wchar_t buf[EnglishTyping::max_before + 1]; const LONG most = (LONG)EnglishTyping::max_before; LONG moved = 0; ULONG got = 0; ITfRange* r = nullptr;
    if (SUCCEEDED(sel->Clone(&r))) {
        r->Collapse(ec, TF_ANCHOR_START);
        if (SUCCEEDED(r->ShiftStart(ec, -most, &moved, nullptr))) {
            if (!moved) t.readable = true;                           // the document begins here
            else if (SUCCEEDED(r->GetText(ec, 0, buf, (ULONG)most, &got)) && got == (ULONG)-moved) { t.readable = true; t.before.assign(buf, got); }
        }
        r->Release(); r = nullptr;
    }
    if (t.readable && SUCCEEDED(sel->Clone(&r))) {
        r->Collapse(ec, TF_ANCHOR_END); got = 0;
        if (SUCCEEDED(r->ShiftEnd(ec, most, &moved, nullptr)) && (moved <= 0 || SUCCEEDED(r->GetText(ec, 0, buf, (ULONG)most, &got)))) {
            t.line_empty = true; for (ULONG i = 0; i < got && !line_end(buf[i]); i++) if (!blank(buf[i])) t.line_empty = false; }
        r->Release();
    }
    sel->Release(); return t;
}
// Where the word being typed is on the screen.  Chromium tells of the caret only, outside a composition (GetTextExt of
// committed text is TS_E_INVALIDPOS), and moves it a frame after the letter: there the panel stays where the word's
// first letters put it instead of following each letter.
bool TypingHost::find_place(TfEditCookie ec, ITfContext* ctx) {
    ITfContextView* view = nullptr; ITfRange *caret = nullptr, *word = nullptr; RECT rc{}; bool whole = false, ok = false; const size_t typed = typing_.typed();
    if (SUCCEEDED(ctx->GetActiveView(&view)) && view && (caret = selection(ec, ctx))) {
        BOOL clipped = FALSE; LONG moved = 0; caret->Collapse(ec, TF_ANCHOR_START);
        if (typed && SUCCEEDED(caret->Clone(&word)) && SUCCEEDED(word->ShiftStart(ec, -(LONG)typed, &moved, nullptr)) && moved == -(LONG)typed)
            whole = view->GetTextExt(ec, word, &rc, &clipped) == S_OK && rc.bottom > rc.top;
        ok = whole || (view->GetTextExt(ec, caret, &rc, &clipped) == S_OK && rc.bottom > rc.top);
    }
    if (word) word->Release(); if (caret) caret->Release(); if (view) view->Release();
    if (!ok) {                                                       // no layout from the app: the system caret
        GUITHREADINFO gi{sizeof gi};
        if (GetGUIThreadInfo(GetCurrentThreadId(), &gi) && gi.hwndCaret && gi.rcCaret.bottom > gi.rcCaret.top) { rc = gi.rcCaret; MapWindowPoints(gi.hwndCaret, nullptr, (POINT*)&rc, 2); ok = true; }
    }
    if (!ok) return have_place_ = false;
    if (!whole && have_place_ && typed > place_typed_ && std::abs(rc.top - place_.top) < (rc.bottom - rc.top) / 2 && rc.left > place_.left) rc.left = place_.left;
    place_ = rc; place_typed_ = typed; return have_place_ = true;
}
STDMETHODIMP TypingHost::OnEndEdit(ITfContext* ctx, TfEditCookie ec, ITfEditRecord*) {
    if (!panel_ || ctx != document() || !typing_.wants_text()) return S_OK;
    guard([&] {
        typing_.set_can_replace(!full_ && replaces_letters());
        if (typing_.changed(read(ec, ctx))) find_place(ec, ctx);
        if (typing_.word().empty()) hide();
        if (!typing_.waiting_for_text()) KillTimer(wnd_, kUnchanged);
    });
    return S_OK;
}

// ---- the panel
void TypingHost::answer(uint64_t seq, const std::wstring& word) {
    if (!panel_ || !typing_.answer(seq, word)) return;
    if (typing_.word().empty()) hide(); else if (have_place_) show(); else read_again();
}
void TypingHost::show() {
    panel_->show(typing_.panel(), place_); typing_.shown(GetTickCount());
    SetTimer(wnd_, kPlace, showing_ ? kPlaceMs : kPlaceSoonMs, nullptr); showing_ = true;
}
void TypingHost::hide() {
    KillTimer(wnd_, kUnchanged); KillTimer(wnd_, kPlace);
    if (showing_ && panel_) panel_->hide();
    showing_ = false;
}
// The place once more, soon after showing (Chromium's caret has caught up by then) and while it stays (the page scrolls, the
// window moves); the panel moves only if it was really elsewhere.  Also the first place, for an app that had none yet.
void TypingHost::read_again() {
    if (!document()) return;
    AddRef(); ITfContext* c = document(); c->AddRef(); std::shared_ptr<void> held(nullptr, [this, c](void*) { c->Release(); Release(); });
    edit_session(c, id_, TF_ES_READ | TF_ES_ASYNCDONTCARE, [this, c, held](TfEditCookie ec) {
        if (!panel_ || c != document() || typing_.word().empty() || typing_.waiting_for_text()) return;
        typing_.changed(read(ec, c)); if (typing_.word().empty()) { hide(); return; }
        const RECT was = place_; const bool had = have_place_ && showing_; const size_t typed = place_typed_;
        if (!find_place(ec, c)) { hide(); return; }
        const int far_off = 2 * (place_.bottom - place_.top);
        if (had && std::abs(place_.top - was.top) <= 2 && std::abs(place_.left - was.left) <= far_off) { place_ = was; place_typed_ = typed; return; }
        show();
    });
}
bool TypingHost::timer(UINT_PTR id) {
    if (id != kUnchanged && id != kPlace) return false;
    if (id == kUnchanged) { KillTimer(wnd_, id); typing_.nothing_changed(); if (typing_.word().empty()) hide(); }
    else if (!showing_) KillTimer(wnd_, id);
    else { SetTimer(wnd_, kPlace, kPlaceMs, nullptr); read_again(); }
    return true;
}

}  // namespace aqtsf
