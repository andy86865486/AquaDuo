// 英文模式也補 in the app: EnglishTyping (english_typing.h) with the app's document and the panel.  There only while the
// setting asks for it, in a program that is not left alone; without it the text service does nothing of this.
//
// The document tells when it changed (ITfTextEditSink), a few milliseconds after a key at most; only then is it read, and
// only while a word is being typed.  What the apps answer, measured on 2026-12-22 with a build that only noted it: Notepad,
// Word and Chromium (Brave) tell and can be read; LINE (Qt, IMM32) does neither, so nothing is suggested there.
#pragma once
#include "globals.h"
#include "candwin.h"
#include "english_typing.h"

namespace aqtsf {

class TypingHost : public ITfTextEditSink {
public:
    TypingHost(TfClientId id, HWND timers, aqtip::EngineLink& engine, CandidateWindow& panel) : id_(id), wnd_(timers), typing_(engine), panel_(&panel) {}
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
    STDMETHODIMP_(ULONG) Release() override { LONG r = InterlockedDecrement(&refs_); if (!r) delete this; return r; }
    STDMETHODIMP OnEndEdit(ITfContext* ctx, TfEditCookie ec, ITfEditRecord*) override;

    void set_accept(int accept) { typing_.set_accept(accept); }
    // A key in 英 mode with nothing being composed; true: it is taken, the app does not get it.  test: only asked
    // (OnTestKeyDown).  An app that asks twice, or asks and then sends the key, counts once.
    bool key(ITfContext* ctx, const aqtip::Key& k, bool repeat, bool test);
    void answer(uint64_t seq, const std::wstring& word);
    void click() { take(aqtip::EnglishTyping::Take::Word, false); }
    void focus(ITfDocumentMgr* doc);                                 // another field (null: none known)
    void leave();                                                    // 中 mode, another app: what was being typed is over
    bool timer(UINT_PTR id);                                         // true: one of this
    bool showing() const { return showing_; }
    void stop();                                                     // before the last Release
    // the setting asks for it and this program is not one that is left alone
    static bool wanted(const aqtip::Settings& s);
private:
    void attach(ITfContext* ctx);
    void detach();
    ITfContext* document() const { return full_ ? full_ : ctx_; }     // the one to read
    aqtip::CaretText read(TfEditCookie ec, ITfContext* ctx);
    void read_again();                                               // asked for by us: the place, some time after showing
    bool find_place(TfEditCookie ec, ITfContext* ctx);
    void show();
    void hide();
    void pass(const aqtip::Key& k);
    bool take(aqtip::EnglishTyping::Take how, bool now);
    LONG refs_ = 1; TfClientId id_; HWND wnd_;
    aqtip::EnglishTyping typing_; CandidateWindow* panel_;           // panel_: the text service's, null once stopped
    ITfContext* ctx_ = nullptr; ITfContext* full_ = nullptr;         // the field's, and the full document behind a stand-in one
    DWORD ctx_cookie_ = TF_INVALID_COOKIE, full_cookie_ = TF_INVALID_COOKIE;
    RECT place_{}; bool have_place_ = false; size_t place_typed_ = 0; bool showing_ = false;
    DWORD last_time_ = 0; uint32_t last_vk_ = 0;
};

}  // namespace aqtsf
