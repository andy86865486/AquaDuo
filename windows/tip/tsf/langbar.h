// The input mode button (GUID_LBI_INPUTMODE): what Windows shows on the taskbar beside the clock for a third-party input
// method - 中 or 英, drawn for the taskbar's light or dark theme - and a click on it switches the mode.
#pragma once
#include <functional>
#include "globals.h"

namespace aqtsf {

class InputModeButton : public ITfLangBarItemButton, public ITfSource {
public:
    std::function<bool()> is_ascii;              // the current mode
    std::function<void()> on_click;              // switch it
    std::function<void(POINT)> on_menu;          // right click: the menu (switch, 設定…), at the click's screen point
    std::function<const wchar_t*()> shift_hint;  // the tooltip's key: "Shift", "左 Shift", "右 Shift", or null when no Shift switches
    std::function<bool()> in_password;           // 英 for as long as a password is typed in: nothing switches it
    std::function<bool()> unlearned;             // what is typed here is not learned, the app asks so: the tooltip says it
    std::function<bool()> shield;                // ... and the icon shows it
    InputModeButton();
    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;
    // ITfLangBarItem
    STDMETHODIMP GetInfo(TF_LANGBARITEMINFO* info) override;
    STDMETHODIMP GetStatus(DWORD* status) override { *status = 0; return S_OK; }
    STDMETHODIMP Show(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP GetTooltipString(BSTR* tip) override;
    // ITfLangBarItemButton
    STDMETHODIMP OnClick(TfLBIClick click, POINT, const RECT*) override;
    STDMETHODIMP InitMenu(ITfMenu*) override { return S_OK; }
    STDMETHODIMP OnMenuSelect(UINT) override { return S_OK; }
    STDMETHODIMP GetIcon(HICON* icon) override;
    STDMETHODIMP GetText(BSTR* text) override;
    // ITfSource
    STDMETHODIMP AdviseSink(REFIID riid, IUnknown* punk, DWORD* cookie) override;
    STDMETHODIMP UnadviseSink(DWORD cookie) override;
    void update();                               // the mode changed: redraw
private:
    ~InputModeButton();
    LONG refs_ = 1; ITfLangBarItemSink* sink_ = nullptr;
};

// The Windows mode (Settings > Personalization > Colors), which is the taskbar's theme, not the apps' one: the icon
// above and the indicator's menu (modemenu.h) follow it.
bool taskbar_dark();

// icon resources (AquaDuoTSF.rc); the mode's are drawn by packaging/build_mode_icons.py, each again with a shield 4 further on
enum : int { IDI_APP = 1, IDI_ZH_LIGHT = 2, IDI_EN_LIGHT = 3, IDI_ZH_DARK = 4, IDI_EN_DARK = 5, kUnlearnedIcons = 4 };

}  // namespace aqtsf
