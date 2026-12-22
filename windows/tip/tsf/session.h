// Edit sessions: how a text service reads or changes an app's document.
#pragma once
#include <functional>
#include "globals.h"

namespace aqtsf {

// The composer runs inside other people's apps: an exception (a malformed reply, an allocation failure) must end
// at the TSF boundary, never unwind into the app.
template <class F> void guard(F&& f) { try { f(); } catch (...) {} }

// an edit session that runs a function with the cookie it is given
class EditSession : public ITfEditSession {
public:
    explicit EditSession(std::function<void(TfEditCookie)> f) : f_(std::move(f)) {}
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_ITfEditSession) { *ppv = static_cast<ITfEditSession*>(this); AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
    STDMETHODIMP_(ULONG) Release() override { LONG r = InterlockedDecrement(&refs_); if (!r) delete this; return r; }
    STDMETHODIMP DoEditSession(TfEditCookie ec) override { guard([&] { f_(ec); }); return S_OK; }
private:
    std::function<void(TfEditCookie)> f_; LONG refs_ = 1;
};
// flags: TF_ES_READ or TF_ES_READWRITE, with TF_ES_SYNC or TF_ES_ASYNCDONTCARE.  S_OK when it has run, TF_S_ASYNC when it will.
inline HRESULT edit_session(ITfContext* ctx, TfClientId id, DWORD flags, std::function<void(TfEditCookie)> body) {
    if (!ctx) return E_FAIL;
    EditSession* s = new EditSession(std::move(body)); HRESULT did = E_FAIL;
    const HRESULT asked = ctx->RequestEditSession(id, s, flags, &did);
    s->Release(); return FAILED(asked) ? asked : did;
}

}  // namespace aqtsf
