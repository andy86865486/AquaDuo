// AquaDuoSettings.exe: the settings window.  Opened from the taskbar's 中/英 indicator (right click, 「設定…」) or from
// Windows Settings' 「選項」 for the keyboard.  Saves to HKCU\Software\AquaDuo (windows/tip/settings.h), tells the
// running text services to reread, and restarts the engine when a setting it reads at start has changed.  「效能」 also
// shows where the engine runs the syllable model and why, and measures the machine (windows/docs/compute-device-spec.md).
#include "compute.h"
#include "identity.h"
#include "memory_file.h"
#include "memory_window.h"
#include "settings.h"
#include "tsf/modemenu.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cwchar>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {
using aqtip::Settings;

enum Id { kSentence = 99, kShiftLeft = 100, kCaps, kInitial, kBopomofo, kEnEng, kAnAng, kRetroflex, kLexicon, kSize, kClear, kOk, kCancel, kApply, kStartMode, kShiftRight, kTheme,
          kPunctStyle, kPunctCommit, kSpacePaging, kRememberPunct, kModeMemory, kCompute, kMeasure, kNumpadSelect, kEnglish, kClearEnglish, kAccept, kApps, kMixed, kMemory,
          kComputeDesc = 300, kComputeStatus, kMeasureHint, kEnglishNote, kAppsText, kAppsAdd, kAppsDefault, kAppsOk, kAppsCancel };
constexpr UINT kMeasuredMessage = WM_APP + 1;   // wParam: the measurement's exit code
// The controls 整句直出 does not use (spec §6: it keeps its own punctuation and Space, and its list is always picked
// from with the digits): greyed out while it is ticked, their labels with them (label_greyed).
const int kNotInSentence[] = {kPunctStyle, kPunctCommit, kSpacePaging, kRememberPunct, kNumpadSelect, kMixed};

struct Item { int id; const wchar_t* text; bool Settings::*field; };
// A drop-down list and its label; the list's index is the setting.
struct Choice { int id, label_id; const wchar_t* label; std::vector<const wchar_t*> options; int (*get)(const Settings&); void (*set)(Settings&, int); };
// note: a line under the choices.  column: 0 left, 1 right.  compute: 「效能」, with the description, the status and 「重新量測」 under its list.
struct Section { const wchar_t* title; std::vector<Choice> choices; std::vector<Item> items; int column = 0; bool compute = false; int note_id = 0; const wchar_t* note = nullptr; };
const std::vector<Section> kSections = {
    {L"輸入方式", {{kStartMode, 202, L"預設輸入模式", {L"中文", L"英文"},
                   [](const Settings& s) { return s.start_english ? 1 : 0; }, [](Settings& s, int i) { s.start_english = i == 1; }},
                  // 中英模式記憶 (windows/docs/input-mode-memory.md): Microsoft Bopomofo's way first, as the default
                  {kModeMemory, 205, L"中英模式記憶", {L"每個程式各自記住", L"全部程式共用"},
                   [](const Settings& s) { return s.mode_memory; }, [](Settings& s, int i) { s.mode_memory = i; }}},
                 {{kSentence, L"整句直出（直接顯示整句；← → 回到某個字，↓ 改選）", &Settings::sentence_preedit}}},
    {L"標點符號", {{kPunctStyle, 204, L"標點符號習慣", {L"Mac", L"Windows（微軟注音）"},
                    [](const Settings& s) { return s.punctuation_style; }, [](Settings& s, int i) { s.punctuation_style = i; }}},
                 {{kPunctCommit, L"打標點時自動送出（只有，。？！；送出，其他標點留在組字裡）", &Settings::punctuation_commit},
                  {kRememberPunct, L"記住上次選的標點（從清單選過的，下次按同一個鍵直接打出）", &Settings::remember_punctuation}}},
    {L"按鍵", {}, {{kShiftLeft, L"單按左 Shift 切換中／英", &Settings::shift_left},
                   {kShiftRight, L"單按右 Shift 切換中／英", &Settings::shift_right},
                   {kCaps, L"CapsLock 開著時打英文（不勾：CapsLock 不影響注音）", &Settings::caps_english},
                   {kSpacePaging, L"空白鍵翻頁（打完音調後按空白鍵換下一頁）", &Settings::space_paging},
                   {kNumpadSelect, L"用數字小鍵盤選字（按 1～9 選候選；不勾：數字接在組字裡）", &Settings::numpad_select}}},
    {L"注音", {}, {{kInitial, L"聲母加空白鍵直接打出注音符號（ㄅ 空白 → ㄅ）", &Settings::initial_symbol},
                   {kBopomofo, L"候選字最後附上注音本身（「注」）", &Settings::bopomofo_candidate}}},
    // 英文補完 (spec §9); under it what is only for 英文模式也補 (english_note, refresh_english), with 「不補的程式…」
    {L"英文", {{kEnglish, 207, L"英文補完", {L"關（預設）", L"只在中文組字裡", L"英文模式也補"},
               [](const Settings& s) { return s.english_completion; }, [](Settings& s, int i) { s.english_completion = i; }},
              {kAccept, 209, L"英文模式的接受鍵", {L"Tab（預設）", L"空白鍵", L"只用 →"},
               [](const Settings& s) { return s.english_accept; }, [](Settings& s, int i) { s.english_accept = i; }}},
              {{kMixed, L"中英混打（中文模式直接打英文，打完按空白鍵；↓ 改回中文）", &Settings::mixed_typing}}, 0, false, kEnglishNote, L""},
    {L"發音容錯與選字", {}, {{kEnEng, L"ㄣ／ㄥ 不分（因該 → 應該）", &Settings::fuzzy_en_eng},
                            {kAnAng, L"ㄢ／ㄤ 不分", &Settings::fuzzy_an_ang},
                            {kRetroflex, L"捲舌不分（ㄓㄗ、ㄔㄘ、ㄕㄙ）", &Settings::fuzzy_retroflex},
                            {kLexicon, L"常用詞優先", &Settings::lexicon_priority}}, 1},
    {L"外觀", {{kSize, 200, L"候選字大小", {L"小", L"中（預設）", L"大"},
               [](const Settings& s) { return s.candidate_size; }, [](Settings& s, int i) { s.candidate_size = i; }},
              {kTheme, 203, L"候選字配色", {L"淺色（預設）", L"深色", L"跟隨系統"},
               [](const Settings& s) { return s.candidate_theme; }, [](Settings& s, int i) { s.candidate_theme = i; }}}, {}, 1},
    {L"效能", {{kCompute, 206, L"運算方式", {L"自動（建議）", L"CPU", L"顯示卡（GPU）"},
               [](const Settings& s) { return s.compute_device; }, [](Settings& s, int i) { s.compute_device = i; }}}, {}, 1, true},
};

// ---- 運算方式: what each choice means (spec §3.1), and what the engine does now (§3)
const wchar_t* compute_description(int i) {
    switch (i) {
        case aqtip::kComputeCpu:
            return L"優點：近幾年的電腦上候選字最快；不佔用顯示卡。\n"
                   L"缺點：舊電腦（大約 2015 年以前，或沒有 AVX2 的 CPU）會明顯延遲；打字時會短暫用到幾個 CPU 核心。\n"
                   L"適合：近幾年的桌機或筆電；或是顯示卡要全力給遊戲、繪圖、影片處理的時候。\n"
                   L"不論選哪個，沒在打字時都不佔資源；全螢幕遊戲在前景時，會自動降低負載。";
        case aqtip::kComputeGpu:
            return L"優點：幾乎不佔 CPU，舊電腦也打得順；同樣的運算比較省電。\n"
                   L"缺點：在新電腦上比 CPU 慢一點（每鍵約多 20～30 毫秒）；筆電每次打字都會叫醒獨立顯示卡，比較耗電；玩重度遊戲時要跟遊戲共用顯示卡。\n"
                   L"適合：CPU 較舊、但有獨立顯示卡的桌機（例如 i5-3570 加 RX\u00A06500\u00A0XT）。\n"
                   L"不論選哪個，沒在打字時都不佔資源；全螢幕遊戲在前景時，會自動降低負載。";
        default:
            return L"照量測到的這台電腦速度決定。CPU 夠快就用 CPU，候選字最快；不夠快而且有顯示卡，就改用顯示卡。"
                   L"筆電用電池時不會叫醒獨立顯示卡。換了電腦零件，可以按「重新量測」。不確定的話選這個。\n"
                   L"不論選哪個，沒在打字時都不佔資源；全螢幕遊戲在前景時，會自動降低負載。";
    }
}
std::wstring ms_text(int v) { return std::to_wstring(v) + L" 毫秒"; }
std::wstring reason_text(aqtip::ComputeReason r, const aqtip::ComputeMeasure& m) {
    using R = aqtip::ComputeReason;
    switch (r) {
        case R::AutoUnmeasured: return L"還沒量測";
        case R::AutoNoAvx2Gpu: return L"還沒量測；這台 CPU 沒有 AVX2";
        case R::AutoNoAvx2NoGpu: return L"還沒量測；CPU 沒有 AVX2，但找不到可用的顯示卡";
        case R::AutoCpuFast: return L"量到每鍵約 " + ms_text(m.cpu_ms);
        case R::AutoGpuFaster: return L"CPU 每鍵 " + ms_text(m.cpu_ms) + L"，顯示卡 " + ms_text(m.gpu_ms);
        case R::AutoCpuNoBetter: return m.gpu_ms > 0 ? L"CPU 每鍵 " + ms_text(m.cpu_ms) + L"，顯示卡 " + ms_text(m.gpu_ms) + L"，顯示卡沒有比較快"
                                                     : L"CPU 每鍵 " + ms_text(m.cpu_ms) + L"，找不到可用的顯示卡";
        case R::AutoBattery: return L"用電池中，不叫醒顯示卡";
        case R::AutoGpuMissing: return L"找不到可用的顯示卡";
        default: return L"";
    }
}
std::wstring device_text(bool gpu, const std::wstring& name) { return gpu ? L"顯示卡" + (name.empty() ? std::wstring() : L"（" + name + L"）") : L"CPU"; }
// selected: the list's choice; saved: the stored one (what the engine started with)
std::wstring compute_status(int selected, int saved) {
    if (selected != saved) return L"按「套用」後生效。";
    const aqtip::ComputeMeasure m = aqtip::ComputeMeasure::load(); const aqtip::ComputeState st = aqtip::ComputeState::load();
    if (st.valid && st.setting == saved) {                       // what the engine says it does
        if (st.reason == aqtip::ComputeReason::ManualGpuMissing) return L"找不到可用的顯示卡，目前用 CPU。";
        if (saved == aqtip::kComputeAuto) return L"目前：" + std::wstring(st.gpu ? L"顯示卡" : L"CPU") + L"（" + reason_text(st.reason, m) + L"）";
        return L"目前：" + device_text(st.gpu, st.gpu_name);
    }
    // the engine has not said yet (it is starting, or not running): what it will do, as far as can be told from here
    const aqtip::ComputeChoice c = aqtip::decide_compute(saved, m, aqtip::cpu_has_avx2(), aqtip::on_battery());
    if (saved == aqtip::kComputeAuto) return L"目前：" + std::wstring(c.gpu ? L"顯示卡" : L"CPU") + L"（" + reason_text(c.reason, m) + L"）";
    return L"目前：" + device_text(c.gpu, L"");
}
std::wstring measure_hint() {
    const aqtip::ComputeMeasure m = aqtip::ComputeMeasure::load();
    if (!m.valid) return L"還沒量測過這台電腦。";
    if (m.hardware_changed()) return L"硬體變了，建議重新量測。";
    return L"上次量測：" + m.date + L"（CPU 每鍵 " + ms_text(m.cpu_ms) + L"，" + (m.gpu_ms > 0 ? L"顯示卡 " + ms_text(m.gpu_ms) : std::wstring(L"顯示卡不能用")) + L"）";
}

const wchar_t* english_note(const Settings& s) {
    if (s.english_completion == 2) return L"英文模式中，游標後面沒有字時才顯示；→ 一定可以接受";
    if (s.english_completion == 1 && s.sentence_preedit) return L"整句直出的組字裡沒有英文，只有「英文模式也補」有作用";
    return L"打幾個字母就顯示猜的單字，按 Tab 或 → 接受；會記住常打的字";
}

HWND g_wnd = nullptr; HFONT g_font = nullptr, g_head = nullptr; UINT g_dpi = 96;
Settings g_saved;
std::optional<std::vector<std::wstring>> g_skip; // 不補的程式, as the window has it now (none: the default list)
std::vector<HWND> g_heads;
bool g_measuring = false;                        // 「重新量測」 is running: the window stays open until it is done

int S(int v) { return MulDiv(v, (int)g_dpi, 96); }

// ---- light or dark, as Windows' mode for apps (and back when it changes).  Dark: the title bar from DWM, the window
// and its text in dark colors, buttons and lists in Windows' own dark control styles (the ones Explorer's dark dialogs
// use; an older Windows without them keeps the light controls), the check boxes drawn here, since a themed check box
// ignores the text color it is given.
int g_force_theme = -1;                          // --bmp ... light|dark: drawn that way whatever Windows is set to
bool g_dark = false; HBRUSH g_back = nullptr;
constexpr COLORREF kDarkBack = RGB(0x20, 0x20, 0x20), kDarkText = RGB(0xFF, 0xFF, 0xFF), kDarkDisabled = RGB(0x78, 0x78, 0x78), kDarkList = RGB(0x2B, 0x2B, 0x2B);
COLORREF back_color() { return g_dark ? kDarkBack : GetSysColor(COLOR_WINDOW); }
COLORREF text_color() { return g_dark ? kDarkText : GetSysColor(COLOR_WINDOWTEXT); }
bool is_checkbox(HWND h) {
    wchar_t cls[16]; return GetClassNameW(h, cls, 16) && lstrcmpiW(cls, L"BUTTON") == 0 && (GetWindowLongW(h, GWL_STYLE) & BS_TYPEMASK) == BS_AUTOCHECKBOX;
}
void apply_theme() {
    g_dark = g_force_theme >= 0 ? g_force_theme == 1 : aqtip::apps_dark_mode();
    HBRUSH old = g_back; g_back = CreateSolidBrush(back_color());
    SetClassLongPtrW(g_wnd, GCLP_HBRBACKGROUND, (LONG_PTR)g_back);   // what the window and the buttons' corners are painted with
    if (old) DeleteObject(old);
    const BOOL dark = g_dark; DwmSetWindowAttribute(g_wnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    EnumChildWindows(g_wnd, [](HWND c, LPARAM) -> BOOL {
        wchar_t cls[16]; GetClassNameW(c, cls, 16);
        if (lstrcmpiW(cls, L"COMBOBOX") == 0) SetWindowTheme(c, g_dark ? L"DarkMode_CFD" : nullptr, nullptr);
        else if (lstrcmpiW(cls, L"BUTTON") == 0) SetWindowTheme(c, g_dark ? L"DarkMode_Explorer" : nullptr, nullptr);
        return TRUE; }, 0);
    RedrawWindow(g_wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}
// A check box in the dark: its box from the button's theme, its text in the dark text color.
LRESULT draw_checkbox(const NMCUSTOMDRAW* cd) {
    if (cd->dwDrawStage != CDDS_PREPAINT) return CDRF_DODEFAULT;
    HWND h = cd->hdr.hwndFrom; HDC dc = cd->hdc; const RECT r = cd->rc;
    FillRect(dc, &r, g_back);
    const bool checked = SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED, disabled = (cd->uItemState & CDIS_DISABLED) != 0,
               pressed = (cd->uItemState & CDIS_SELECTED) != 0, hot = (cd->uItemState & CDIS_HOT) != 0;
    const int state = checked ? (disabled ? CBS_CHECKEDDISABLED : pressed ? CBS_CHECKEDPRESSED : hot ? CBS_CHECKEDHOT : CBS_CHECKEDNORMAL)
                              : (disabled ? CBS_UNCHECKEDDISABLED : pressed ? CBS_UNCHECKEDPRESSED : hot ? CBS_UNCHECKEDHOT : CBS_UNCHECKEDNORMAL);
    SIZE box{S(13), S(13)}; HTHEME th = OpenThemeData(h, L"Button");
    if (th) GetThemePartSize(th, dc, BP_CHECKBOX, state, nullptr, TS_DRAW, &box);
    RECT br{r.left, r.top + (r.bottom - r.top - box.cy) / 2, r.left + box.cx, 0}; br.bottom = br.top + box.cy;
    if (th) { DrawThemeBackground(th, dc, BP_CHECKBOX, state, &br, nullptr); CloseThemeData(th); }
    else DrawFrameControl(dc, &br, DFC_BUTTON, DFCS_BUTTONCHECK | (checked ? DFCS_CHECKED : 0) | (disabled ? DFCS_INACTIVE : 0));
    wchar_t text[256] = L""; GetWindowTextW(h, text, 256);
    RECT tr = r; tr.left = br.right + S(4);
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, disabled ? kDarkDisabled : kDarkText);
    HGDIOBJ of = SelectObject(dc, (HFONT)SendMessageW(h, WM_GETFONT, 0, 0));
    DrawTextW(dc, text, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
    if ((cd->uItemState & CDIS_FOCUS) && !(SendMessageW(h, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {   // the keyboard's focus, as the box would show it
        RECT fr = tr; DrawTextW(dc, text, -1, &fr, DT_SINGLELINE | DT_LEFT | DT_NOPREFIX | DT_CALCRECT);
        const int hgt = fr.bottom - fr.top; fr.top = r.top + (r.bottom - r.top - hgt) / 2; fr.bottom = fr.top + hgt; InflateRect(&fr, S(1), 0);
        DrawFocusRect(dc, &fr);
    }
    SelectObject(dc, of);
    return CDRF_SKIPDEFAULT;
}

std::wstring exe_dir() { wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH); std::wstring d = p; return d.substr(0, d.find_last_of(L'\\')); }

Settings read_controls() {
    Settings s = g_saved;
    for (auto& sec : kSections) {
        for (auto& it : sec.items) s.*it.field = IsDlgButtonChecked(g_wnd, it.id) == BST_CHECKED;
        for (auto& c : sec.choices) { const LRESULT i = SendDlgItemMessageW(g_wnd, c.id, CB_GETCURSEL, 0, 0); if (i >= 0 && i < (LRESULT)c.options.size()) c.set(s, (int)i); }
    }
    s.english_skip = g_skip;
    return s;
}
void write_controls(const Settings& s) {
    for (auto& sec : kSections) {
        for (auto& it : sec.items) CheckDlgButton(g_wnd, it.id, s.*it.field ? BST_CHECKED : BST_UNCHECKED);
        for (auto& c : sec.choices) SendDlgItemMessageW(g_wnd, c.id, CB_SETCURSEL, c.get(s), 0);
    }
}
// ---- 效能's texts are broken into lines here.  A static control breaks Chinese text anywhere, before a closing bracket
// or a full stop too: 「）。」 stood alone on a line under 「…加 RX 6500 XT」.  Here a line is cut where it is full, then
// moved back so that it never starts with closing punctuation, never ends with an opening bracket, and a run of Latin
// letters and digits (CPU, i5-3570, 6500) stays whole.
bool no_line_start(wchar_t c) { return c && std::wcschr(L"，。、；：！？）」』》〉】〕…～,.;:!?)]}%", c); }
bool no_line_end(wchar_t c) { return c && std::wcschr(L"（「『《〈【〔([{", c); }
bool word_char(wchar_t c) { return c < 0x2000 && c != L' ' && c != L'\t'; }   // a no-break space (U+00A0) joins a name: RX 6500 XT
bool can_break(const std::wstring& p, size_t at) {        // between p[at - 1] and p[at]
    const wchar_t a = p[at - 1], b = p[at];
    return !no_line_start(b) && !no_line_end(a) && !(word_char(a) && word_char(b));
}
std::wstring wrap_text(const std::wstring& text, int px) {
    if (px <= 0) return text;
    HDC dc = GetDC(g_wnd); HGDIOBJ of = SelectObject(dc, g_font);
    std::wstring out;
    for (size_t start = 0;;) {
        const size_t nl = text.find(L'\n', start);
        const std::wstring p = text.substr(start, nl == std::wstring::npos ? std::wstring::npos : nl - start);
        for (size_t i = 0; i < p.size();) {
            int fit = 0; SIZE sz{};
            GetTextExtentExPointW(dc, p.c_str() + i, (int)(p.size() - i), px, &fit, nullptr, &sz);
            if ((size_t)fit >= p.size() - i) { out += p.substr(i); break; }
            const size_t full = i + std::max(fit, 1); size_t at = full;
            while (at > i + 1 && !can_break(p, at)) at--;
            if (!can_break(p, at)) at = full;                  // nowhere on this line: cut where it is full
            size_t end = at; while (end > i && p[end - 1] == L' ') end--;
            out += p.substr(i, end - i); out += L'\n';
            i = at; while (i < p.size() && p[i] == L' ') i++;
        }
        if (nl == std::wstring::npos) break;
        out += L'\n'; start = nl + 1;
    }
    SelectObject(dc, of); ReleaseDC(g_wnd, dc);
    return out;
}
// Set a static control's text, broken into lines for its width; unchanged text is not set again (no flicker).
void set_wrapped(int id, const std::wstring& t) {
    HWND c = GetDlgItem(g_wnd, id); RECT r{}; GetClientRect(c, &r);
    const std::wstring w = wrap_text(t, r.right - 1);
    wchar_t old[1024] = L""; GetWindowTextW(c, old, 1024); if (w != old) SetWindowTextW(c, w.c_str());
}
// 「效能」's description follows the list; its status follows the engine (asked again every 2 s, for an engine that is
// starting after 「套用」 or a measurement)
void refresh_compute() {
    const LRESULT i = SendDlgItemMessageW(g_wnd, kCompute, CB_GETCURSEL, 0, 0);
    const int sel = i >= 0 && i <= 2 ? (int)i : g_saved.compute_device;
    set_wrapped(kComputeDesc, compute_description(sel));
    if (g_measuring) return;
    set_wrapped(kComputeStatus, compute_status(sel, g_saved.compute_device));
    set_wrapped(kMeasureHint, measure_hint());
}
// A list's label, or the note under it, is grey when the list is.  The label itself is never disabled: Windows draws a
// disabled static control's text embossed, in the button colors (a white edge and a grey, no smoothing), whatever color
// WM_CTLCOLORSTATIC gives it, which in the dark is a smear.
bool label_greyed(HWND label) {
    const int id = GetDlgCtrlID(label);
    for (auto& sec : kSections) for (auto& c : sec.choices)
        if (c.label_id == id || (sec.note && sec.note_id == id)) return !IsWindowEnabled(GetDlgItem(g_wnd, c.id));
    return false;
}
void enable_control(int id, bool on) {
    HWND h = GetDlgItem(g_wnd, id); if ((IsWindowEnabled(h) != FALSE) == on) return;
    EnableWindow(h, on);
    for (auto& sec : kSections) for (auto& c : sec.choices) if (c.id == id) {
        InvalidateRect(GetDlgItem(g_wnd, c.label_id), nullptr, TRUE);
        if (sec.note) InvalidateRect(GetDlgItem(g_wnd, sec.note_id), nullptr, TRUE);
    }
}
void update_apply() { const Settings s = read_controls();
    const bool changed = !(s == g_saved);
    EnableWindow(GetDlgItem(g_wnd, kApply), changed);
    for (int id : kNotInSentence) enable_control(id, !s.sentence_preedit);
    for (int id : {(int)kAccept, (int)kApps}) enable_control(id, s.english_completion == 2);
    wchar_t note[128] = L""; GetDlgItemTextW(g_wnd, kEnglishNote, note, 128); if (wcscmp(note, english_note(s)) != 0) SetDlgItemTextW(g_wnd, kEnglishNote, english_note(s));
    refresh_compute(); }

// ---- the engine: stopped (only the one installed next to this program) and started again with its logon command
void stop_engine() {
    const std::wstring dir = exe_dir() + L"\\";
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W pe{sizeof pe};
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        if (_wcsicmp(pe.szExeFile, L"AquaDuoEngine.exe") != 0) continue;
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID); if (!h) continue;
        wchar_t path[MAX_PATH]; DWORD n = MAX_PATH;
        if (QueryFullProcessImageNameW(h, 0, path, &n) && _wcsnicmp(path, dir.c_str(), dir.size()) == 0) { TerminateProcess(h, 0); WaitForSingleObject(h, 3000); }
        CloseHandle(h);
    }
    CloseHandle(snap);
}
// Not from an elevated settings window (opened in an elevated app): the engine would be elevated too, for every app.  The
// next key in an ordinary app starts it.
void start_engine() {
    if (!aqtip::may_start_engine()) return;
    wchar_t cmd[4096]; DWORD n = sizeof cmd;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"AquaDuoEngine", RRF_RT_REG_SZ, nullptr, cmd, &n) != ERROR_SUCCESS) return;   // the text service starts it on the next key
    STARTUPINFOW si{sizeof si}; PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW | DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
}

bool apply() {
    const Settings s = read_controls();
    if (!s.save()) { MessageBoxW(g_wnd, L"設定沒有存成功。", L"AquaDuo 設定", MB_ICONWARNING); return false; }
    const bool engine = s.fuzzy_en_eng != g_saved.fuzzy_en_eng || s.fuzzy_an_ang != g_saved.fuzzy_an_ang || s.fuzzy_retroflex != g_saved.fuzzy_retroflex || s.lexicon_priority != g_saved.lexicon_priority
                     || s.compute_device != g_saved.compute_device;
    g_saved = s;
    DWORD_PTR r; SendMessageTimeoutW(HWND_BROADCAST, RegisterWindowMessageW(aqtip::kSettingsChangedMessage), 0, 0, SMTO_ABORTIFHUNG, 500, &r);
    if (engine) { stop_engine(); start_engine(); }
    update_apply(); return true;
}

// file: in the state folder; asked first, then deleted with the engine stopped
void clear_learned(const wchar_t* name, const wchar_t* title, const wchar_t* question, const wchar_t* done) {
    if (MessageBoxW(g_wnd, question, title, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
    PWSTR home = nullptr; if (FAILED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &home))) return;
    const std::wstring file = std::wstring(home) + L"\\.aquaduo\\" + name; CoTaskMemFree(home);
    stop_engine();                                               // it keeps the memory in memory and would write it back
    const bool ok = DeleteFileW(file.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND;
    start_engine();
    MessageBoxW(g_wnd, ok ? done : L"清除失敗：檔案正在使用中，請稍後再試。", title, ok ? MB_ICONINFORMATION : MB_ICONWARNING);
}

void clear_memory() { clear_learned(L"personal_memory.v2.tsv", L"清除個人記憶", L"清除後，AquaDuo 會忘記所有記住的選字，無法復原。\n確定要清除嗎？", L"個人記憶已清除。"); }
// 「管理個人記憶」: the rows it takes out of the file are gone for the engine once it has read the file again
void manage_memory() { open_memory_window({g_wnd, g_dark, back_color(), text_color(), g_dark ? kDarkList : GetSysColor(COLOR_WINDOW), aqtip::memory_file_path(), [] { stop_engine(); start_engine(); }}); }
void clear_english() { clear_learned(L"english_words.tsv", L"清除英文單字", L"清除後，AquaDuo 會忘記學過的所有英文單字，\n包括名字和 email，無法復原。\n確定要清除嗎？", L"學過的英文單字已清除。"); }

// ---- 「重新量測」 (spec §4.2): asks first, then stops the engine, runs AquaDuoEngine --command measure (it writes
// HKCU\Software\AquaDuo\ComputeMeasure), starts the engine again, which reads it, and shows what it found
std::wstring engine_log() {
    PWSTR la = nullptr; if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &la))) return {};
    std::wstring dir = std::wstring(la) + L"\\AquaDuo"; CoTaskMemFree(la); CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\engine.log";
}
void measure() {
    if (MessageBoxW(g_wnd, L"量測約需一分鐘。\n\n請先關掉遊戲、影片和其他正在跑的程式，量的時候不要操作電腦，不然結果會不準。\n"
                           L"量測時 AquaDuo 會暫停，量完自動恢復。\n\n要開始量測嗎？", L"重新量測", MB_OKCANCEL | MB_ICONINFORMATION) != IDOK) return;
    g_measuring = true; EnableWindow(GetDlgItem(g_wnd, kMeasure), FALSE);
    SetDlgItemTextW(g_wnd, kComputeStatus, L"量測中，請稍候…"); SetDlgItemTextW(g_wnd, kMeasureHint, L"");
    std::thread([] {
        stop_engine();                                           // it would share the machine with the measurement
        const std::wstring dir = exe_dir(), log = engine_log();
        std::wstring cmd = L"\"" + dir + L"\\AquaDuoEngine.exe\" --command measure --decoder-dir \"" + dir + L"\\data\\decoder\"";
        if (!log.empty()) cmd += L" --log \"" + log + L"\"";
        STARTUPINFOW si{sizeof si}; PROCESS_INFORMATION pi{}; DWORD code = 99;
        if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            if (WaitForSingleObject(pi.hProcess, 10 * 60 * 1000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 98);
            GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        }
        start_engine();
        PostMessageW(g_wnd, kMeasuredMessage, code, 0);
    }).detach();
}
void measured(DWORD code) {
    g_measuring = false; EnableWindow(GetDlgItem(g_wnd, kMeasure), TRUE); refresh_compute();
    const aqtip::ComputeMeasure m = aqtip::ComputeMeasure::load();
    if (code != 0 || !m.valid) {
        MessageBoxW(g_wnd, (L"量測沒有完成（代碼 " + std::to_wstring(code) + L"）。\n詳細的記錄在 " + engine_log() + L"。").c_str(), L"重新量測", MB_ICONWARNING);
        return;
    }
    const aqtip::ComputeChoice c = aqtip::decide_compute(aqtip::kComputeAuto, m, true, false);
    std::wstring t = L"量測完成。\n\n這台電腦建議用：" + std::wstring(c.gpu ? L"顯示卡" : L"CPU") + L"（CPU 每鍵 " + ms_text(m.cpu_ms) + L"，"
                   + (m.gpu_ms > 0 ? L"顯示卡 " + ms_text(m.gpu_ms) : std::wstring(L"找不到可用的顯示卡")) + L"）";
    if (g_saved.compute_device != aqtip::kComputeAuto) t += L"\n\n目前選的是「" + std::wstring(g_saved.compute_device == aqtip::kComputeGpu ? L"顯示卡（GPU）" : L"CPU") + L"」；要照量測結果，請改選「自動（建議）」。";
    MessageBoxW(g_wnd, t.c_str(), L"重新量測", MB_ICONINFORMATION);
}

// ---- layout, in DIPs scaled to the window's monitor
void make_fonts() {
    if (g_font) DeleteObject(g_font); if (g_head) DeleteObject(g_head);
    g_font = CreateFontW(-MulDiv(9, g_dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft JhengHei UI");
    g_head = CreateFontW(-MulDiv(10, g_dpi, 72), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft JhengHei UI");
}
// Two columns of kColW: 輸入方式, 標點符號, 按鍵, 注音 and 英文 on the left; 發音容錯與選字, 外觀, 效能 and 個人記憶 on the right.
constexpr int kColW = 440, kW = 2 * kColW, kMargin = 20, kRow = 26, kHeadGap = 10, kButtonW = 88, kButtonH = 28;
// The description's height: the tallest of the three (broken into lines as set_wrapped does), so the window does not
// change size with the choice.
int compute_desc_height(int w) {
    HDC dc = GetDC(g_wnd); HGDIOBJ of = SelectObject(dc, g_font); int h = 0;
    for (int i = 0; i <= 2; i++) { const std::wstring t = wrap_text(compute_description(i), S(w) - 1); RECT r{0, 0, S(w), 0}; DrawTextW(dc, t.c_str(), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX); h = std::max(h, (int)r.bottom); }
    SelectObject(dc, of); ReleaseDC(g_wnd, dc);
    return MulDiv(h, 96, (int)g_dpi) + 4;
}
int layout() {
    int ys[2] = {kMargin, kMargin}; size_t h = 0;
    for (auto& sec : kSections) {
        const int x = sec.column * kColW; int& y = ys[sec.column];
        MoveWindow(g_heads[h++], S(x + kMargin), S(y), S(kColW - 2 * kMargin), S(22), FALSE); y += 26;
        for (auto& c : sec.choices) {
            MoveWindow(GetDlgItem(g_wnd, c.label_id), S(x + kMargin + 8), S(y + 3), S(120), S(22), FALSE);
            MoveWindow(GetDlgItem(g_wnd, c.id), S(x + kMargin + 132), S(y), S(160), S(200), FALSE); y += 30;
        }
        if (sec.note_id == kEnglishNote) MoveWindow(GetDlgItem(g_wnd, kApps), S(x + kMargin + 300), S(y - 32), S(kColW - 2 * kMargin - 300), S(kButtonH), FALSE);   // beside the last list
        if (sec.note) { MoveWindow(GetDlgItem(g_wnd, sec.note_id), S(x + kMargin + 8), S(y), S(kColW - 2 * kMargin - 8), S(22), FALSE); y += kRow; }
        for (auto& it : sec.items) { MoveWindow(GetDlgItem(g_wnd, it.id), S(x + kMargin + 8), S(y), S(kColW - 2 * kMargin - 8), S(22), FALSE); y += kRow; }
        if (sec.compute) {
            const int w = kColW - 2 * kMargin - 8, dh = compute_desc_height(w);
            MoveWindow(GetDlgItem(g_wnd, kComputeDesc), S(x + kMargin + 8), S(y), S(w), S(dh), FALSE); y += dh + 6;
            MoveWindow(GetDlgItem(g_wnd, kComputeStatus), S(x + kMargin + 8), S(y), S(w), S(36), FALSE); y += 40;
            MoveWindow(GetDlgItem(g_wnd, kMeasure), S(x + kMargin + 8), S(y), S(110), S(kButtonH), FALSE);
            MoveWindow(GetDlgItem(g_wnd, kMeasureHint), S(x + kMargin + 128), S(y), S(w - 120), S(36), FALSE); y += 40;
        }
        y += kHeadGap;
    }
    {   int& y = ys[1]; const int x = kColW;                    // 個人記憶, under 效能
        MoveWindow(g_heads[h++], S(x + kMargin), S(y), S(kColW - 2 * kMargin), S(22), FALSE); y += 28;
        MoveWindow(GetDlgItem(g_wnd, kMemory), S(x + kMargin + 8), S(y), S(140), S(kButtonH), FALSE);
        MoveWindow(GetDlgItem(g_wnd, 210), S(x + kMargin + 158), S(y + 5), S(kColW - kMargin - 158 - kMargin), S(22), FALSE); y += kButtonH + 8;
        MoveWindow(GetDlgItem(g_wnd, kClear), S(x + kMargin + 8), S(y), S(140), S(kButtonH), FALSE);
        MoveWindow(GetDlgItem(g_wnd, 201), S(x + kMargin + 158), S(y + 5), S(kColW - kMargin - 158 - kMargin), S(22), FALSE); y += kButtonH + 8;
        MoveWindow(GetDlgItem(g_wnd, kClearEnglish), S(x + kMargin + 8), S(y), S(140), S(kButtonH), FALSE);
        MoveWindow(GetDlgItem(g_wnd, 208), S(x + kMargin + 158), S(y + 5), S(kColW - kMargin - 158 - kMargin), S(22), FALSE); y += kButtonH + 14;
    }
    int y = std::max(ys[0], ys[1]) + 6;
    const int bx = kW - kMargin - 3 * kButtonW - 16;
    MoveWindow(GetDlgItem(g_wnd, kOk), S(bx), S(y), S(kButtonW), S(kButtonH), FALSE);
    MoveWindow(GetDlgItem(g_wnd, kCancel), S(bx + kButtonW + 8), S(y), S(kButtonW), S(kButtonH), FALSE);
    MoveWindow(GetDlgItem(g_wnd, kApply), S(bx + 2 * kButtonW + 16), S(y), S(kButtonW), S(kButtonH), FALSE);
    y += kButtonH + kMargin;
    EnumChildWindows(g_wnd, [](HWND c, LPARAM) -> BOOL { const bool head = std::find(g_heads.begin(), g_heads.end(), c) != g_heads.end();
        SendMessageW(c, WM_SETFONT, (WPARAM)(head ? g_head : g_font), FALSE); return TRUE; }, 0);
    InvalidateRect(g_wnd, nullptr, TRUE);
    return y;                                                    // the client height, in DIPs
}
void fit_window(int client_h, const RECT* suggested) {
    RECT r{0, 0, S(kW), S(client_h)}; AdjustWindowRectExForDpi(&r, GetWindowLongW(g_wnd, GWL_STYLE), FALSE, GetWindowLongW(g_wnd, GWL_EXSTYLE), g_dpi);
    if (suggested) SetWindowPos(g_wnd, nullptr, suggested->left, suggested->top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
    else SetWindowPos(g_wnd, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
}

void create_controls(HWND w) {
    auto make = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int id) { return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, w, (HMENU)(INT_PTR)id, nullptr, nullptr); };
    for (auto& sec : kSections) {
        g_heads.push_back(make(L"STATIC", sec.title, SS_LEFT, -1));
        for (auto& c : sec.choices) {
            make(L"STATIC", c.label, SS_LEFT, c.label_id);
            HWND cb = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, c.id);
            for (const wchar_t* t : c.options) SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)t);
        }
        if (sec.note_id == kEnglishNote) make(L"BUTTON", L"不補的程式…", BS_PUSHBUTTON | WS_TABSTOP, kApps);
        if (sec.note) make(L"STATIC", sec.note, SS_LEFT | SS_NOPREFIX, sec.note_id);
        for (auto& it : sec.items) make(L"BUTTON", it.text, BS_AUTOCHECKBOX | WS_TABSTOP, it.id);
        if (sec.compute) {
            make(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, kComputeDesc);
            make(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, kComputeStatus);
            make(L"BUTTON", L"重新量測…", BS_PUSHBUTTON | WS_TABSTOP, kMeasure);
            make(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, kMeasureHint);
        }
    }
    g_heads.push_back(make(L"STATIC", L"個人記憶", SS_LEFT, -1));
    make(L"BUTTON", L"管理個人記憶…", BS_PUSHBUTTON | WS_TABSTOP, kMemory);
    make(L"STATIC", L"看記住了哪些字，刪掉不要的", SS_LEFT, 210);
    make(L"BUTTON", L"清除個人記憶…", BS_PUSHBUTTON | WS_TABSTOP, kClear);
    make(L"STATIC", L"忘記輸入法記住的選字", SS_LEFT, 201);
    make(L"BUTTON", L"清除英文單字…", BS_PUSHBUTTON | WS_TABSTOP, kClearEnglish);
    make(L"STATIC", L"忘記英文補完學過的字", SS_LEFT, 208);
    make(L"BUTTON", L"確定", BS_DEFPUSHBUTTON | WS_TABSTOP, kOk);
    make(L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, kCancel);
    make(L"BUTTON", L"套用", BS_PUSHBUTTON | WS_TABSTOP, kApply);
}

// ---- 「不補的程式」: the list, one file name on a line, with the programs that are open to add from
HWND g_apps = nullptr;
std::vector<std::wstring> app_lines(const std::wstring& t) {
    std::vector<std::wstring> out;
    for (size_t at = 0; at <= t.size();) {
        size_t e = t.find(L'\n', at); if (e == std::wstring::npos) e = t.size(); std::wstring l = t.substr(at, e - at); at = e + 1;
        while (!l.empty() && wcschr(L" \t\r\"", l.back())) l.pop_back(); l.erase(0, l.find_first_not_of(L" \t\""));
        if (const size_t p = l.find_last_of(L"\\/"); p != std::wstring::npos) l.erase(0, p + 1);      // a whole path: its file
        if (l.empty()) continue; if (l.find(L'.') == std::wstring::npos) l += L".exe";
        if (std::none_of(out.begin(), out.end(), [&](const std::wstring& o) { return _wcsicmp(o.c_str(), l.c_str()) == 0; })) out.push_back(l);
    }
    return out;
}
std::wstring app_text(const std::vector<std::wstring>& list) { std::wstring t; for (auto& l : list) t += l + L"\r\n"; return t; }
std::vector<std::wstring> apps_shown() { HWND e = GetDlgItem(g_apps, kAppsText); std::wstring t(GetWindowTextLengthW(e) + 1, L'\0'); t.resize(GetWindowTextW(e, &t[0], (int)t.size())); return app_lines(t); }
bool same_apps(std::vector<std::wstring> a, std::vector<std::wstring> b) {
    auto less = [](const std::wstring& x, const std::wstring& y) { return _wcsicmp(x.c_str(), y.c_str()) < 0; };
    std::sort(a.begin(), a.end(), less); std::sort(b.begin(), b.end(), less);
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const std::wstring& x, const std::wstring& y) { return _wcsicmp(x.c_str(), y.c_str()) == 0; });
}
// the programs with a window, by file name, and that window's title
std::vector<std::pair<std::wstring, std::wstring>> open_programs() {
    std::vector<std::pair<std::wstring, std::wstring>> out;
    EnumWindows([](HWND h, LPARAM l) -> BOOL {
        auto& v = *(std::vector<std::pair<std::wstring, std::wstring>>*)l; wchar_t title[80] = L"", path[MAX_PATH]; DWORD pid = 0, n = MAX_PATH; BOOL cloaked = FALSE;
        if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER) || (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) || !GetWindowTextW(h, title, 80)) return TRUE;
        if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked) return TRUE;
        GetWindowThreadProcessId(h, &pid); HANDLE p = pid == GetCurrentProcessId() ? nullptr : OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!p) return TRUE;
        if (QueryFullProcessImageNameW(p, 0, path, &n)) { const std::wstring f = wcsrchr(path, L'\\') + 1;
            if (_wcsicmp(f.c_str(), L"ApplicationFrameHost.exe") != 0 && std::none_of(v.begin(), v.end(), [&](auto& o) { return _wcsicmp(o.first.c_str(), f.c_str()) == 0; })) { std::wstring t = title; if (t.size() > 30) t = t.substr(0, 29) + L"…"; v.push_back({f, t}); } }
        CloseHandle(p); return TRUE; }, (LPARAM)&out);
    return out;
}
void add_program() {
    const auto open = open_programs(); std::vector<std::wstring> list = apps_shown(), text(open.size()); std::vector<aqtsf::MenuEntry> menu;
    for (size_t i = 0; i < open.size(); i++) if (std::none_of(list.begin(), list.end(), [&](auto& o) { return _wcsicmp(o.c_str(), open[i].first.c_str()) == 0; })) {
        text[i] = open[i].first + L"（" + open[i].second + L"）"; menu.push_back({(UINT)i + 1, text[i].c_str()}); }
    const UINT none = (UINT)open.size() + 1; if (menu.empty()) menu.push_back({none, L"開著的程式都已經在清單裡"});
    RECT r; GetWindowRect(GetDlgItem(g_apps, kAppsAdd), &r);
    const UINT i = aqtsf::show_mode_menu(menu, POINT{r.left, r.bottom}, TPM_LEFTALIGN | TPM_TOPALIGN, g_dark);   // the taskbar indicator's menu, light or dark as this window
    SetForegroundWindow(g_apps); SetFocus(GetDlgItem(g_apps, kAppsAdd));
    if (i && i != none) { list.push_back(open[i - 1].first); SetDlgItemTextW(g_apps, kAppsText, app_text(list).c_str()); HWND e = GetDlgItem(g_apps, kAppsText); SendMessageW(e, EM_SETSEL, GetWindowTextLengthW(e), -1); SendMessageW(e, EM_SCROLLCARET, 0, 0); }
}
LRESULT CALLBACK apps_proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: SetBkMode((HDC)wp, TRANSPARENT); SetTextColor((HDC)wp, text_color()); return (LRESULT)g_back;
        case WM_CTLCOLOREDIT: if (g_dark) { static HBRUSH list = CreateSolidBrush(kDarkList); SetTextColor((HDC)wp, kDarkText); SetBkColor((HDC)wp, kDarkList); return (LRESULT)list; } break;
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case kAppsAdd: add_program(); return 0;
                case kAppsDefault: SetDlgItemTextW(w, kAppsText, app_text(Settings::skip_apps_default()).c_str()); return 0;
                case kAppsOk: { const auto list = apps_shown(); if (same_apps(list, Settings::skip_apps_default())) g_skip.reset(); else g_skip = list; DestroyWindow(w); return 0; }
                case kAppsCancel: case IDCANCEL: DestroyWindow(w); return 0;
            }
            break;
        case WM_CLOSE: DestroyWindow(w); return 0;
        case WM_DESTROY: EnableWindow(g_wnd, TRUE); SetActiveWindow(g_wnd); g_apps = nullptr; return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}
void open_apps(bool off_screen = false) {
    if (g_apps) return;
    static const ATOM cls = [] { WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = apps_proc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"AquaDuoSkipApps"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); return RegisterClassExW(&wc); }(); (void)cls;
    const int w = 400, h = 420, m = 16; RECT r{0, 0, S(w), S(h)}, o; const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU, more = WS_EX_CONTROLPARENT | WS_EX_DLGMODALFRAME;
    AdjustWindowRectExForDpi(&r, style, FALSE, more, g_dpi); GetWindowRect(g_wnd, &o); const int W = r.right - r.left, H = r.bottom - r.top;
    g_apps = CreateWindowExW(more, L"AquaDuoSkipApps", L"不補的程式", style, off_screen ? -32000 : o.left + (o.right - o.left - W) / 2, off_screen ? -32000 : o.top + (o.bottom - o.top - H) / 2, W, H, g_wnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!g_apps) return;
    SetClassLongPtrW(g_apps, GCLP_HBRBACKGROUND, (LONG_PTR)g_back); const BOOL dark = g_dark; DwmSetWindowAttribute(g_apps, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    auto make = [&](const wchar_t* c, const wchar_t* text, DWORD st, int id, int x, int y, int cw, int ch) { HWND k = CreateWindowExW(0, c, text, WS_CHILD | WS_VISIBLE | st, S(x), S(y), S(cw), S(ch), g_apps, (HMENU)(INT_PTR)id, nullptr, nullptr);
        SendMessageW(k, WM_SETFONT, (WPARAM)g_font, FALSE); if (g_dark && id > 0) SetWindowTheme(k, L"DarkMode_Explorer", nullptr); return k; };
    make(L"STATIC", L"在這些程式裡，英文模式不補也不學。\n一行一個程式的檔名，例如 notepad.exe。", SS_LEFT, -1, m, m, w - 2 * m, 40);
    HWND e = make(L"EDIT", app_text(g_skip ? *g_skip : Settings::skip_apps_default()).c_str(), ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL | WS_BORDER | WS_TABSTOP, kAppsText, m, m + 46, w - 2 * m, h - 46 - 2 * m - 2 * (kButtonH + 10));
    const int y1 = h - m - 2 * kButtonH - 10, y2 = h - m - kButtonH;
    make(L"BUTTON", L"加入開著的程式…", BS_PUSHBUTTON | WS_TABSTOP, kAppsAdd, m, y1, 140, kButtonH); make(L"BUTTON", L"還原預設清單", BS_PUSHBUTTON | WS_TABSTOP, kAppsDefault, m + 148, y1, 120, kButtonH);
    make(L"BUTTON", L"確定", BS_DEFPUSHBUTTON | WS_TABSTOP, kAppsOk, w - m - 2 * kButtonW - 8, y2, kButtonW, kButtonH); make(L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, kAppsCancel, w - m - kButtonW, y2, kButtonW, kButtonH);
    if (off_screen) { ShowWindow(g_apps, SW_SHOWNOACTIVATE); return; }
    EnableWindow(g_wnd, FALSE); ShowWindow(g_apps, SW_SHOW); SetFocus(e); SendMessageW(e, EM_SETSEL, 0, 0);
    MSG msg; while (g_apps && GetMessageW(&msg, nullptr, 0, 0)) if (!IsDialogMessageW(g_apps, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    update_apply();
}

LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_CREATE: g_wnd = w; g_dpi = GetDpiForWindow(w); make_fonts(); create_controls(w); apply_theme(); write_controls(g_saved); fit_window(layout(), nullptr); update_apply();
            SetTimer(w, 1, 2000, nullptr); return 0;
        case WM_TIMER: if (wp == 1) refresh_compute(); return 0;
        case kMeasuredMessage: measured((DWORD)wp); return 0;
        case WM_DPICHANGED: g_dpi = HIWORD(wp); make_fonts(); fit_window(layout(), (RECT*)lp); refresh_compute(); return 0;
        case WM_SETTINGCHANGE: if (lp && lstrcmpW((LPCWSTR)lp, L"ImmersiveColorSet") == 0 && g_force_theme < 0) apply_theme(); break;   // Windows' mode changed
        case WM_CTLCOLORSTATIC: { HDC dc = (HDC)wp; SetBkMode(dc, TRANSPARENT);   // a label whose list is greyed out (整句直出 ticked) in the disabled color
            SetTextColor(dc, !label_greyed((HWND)lp) ? text_color() : g_dark ? kDarkDisabled : GetSysColor(COLOR_GRAYTEXT)); return (LRESULT)g_back; }
        case WM_CTLCOLORBTN: return (LRESULT)g_back;
        case WM_CTLCOLORLISTBOX: if (g_dark) {           // a list's drop-down
            static HBRUSH list = CreateSolidBrush(kDarkList); HDC dc = (HDC)wp; SetTextColor(dc, kDarkText); SetBkColor(dc, kDarkList); return (LRESULT)list; }
            break;
        case WM_NOTIFY: if (g_dark && ((NMHDR*)lp)->code == NM_CUSTOMDRAW && is_checkbox(((NMHDR*)lp)->hwndFrom)) return draw_checkbox((NMCUSTOMDRAW*)lp);
            break;
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case kOk: if (g_measuring) { MessageBeep(MB_ICONWARNING); return 0; } if (apply()) DestroyWindow(w); return 0;
                case kCancel: if (g_measuring) { MessageBeep(MB_ICONWARNING); return 0; } DestroyWindow(w); return 0;
                case kApply: if (g_measuring) { MessageBeep(MB_ICONWARNING); return 0; } apply(); return 0;
                case kMemory: if (g_measuring) { MessageBeep(MB_ICONWARNING); return 0; } manage_memory(); return 0;
                case kClear: if (g_measuring) { MessageBeep(MB_ICONWARNING); return 0; } clear_memory(); return 0;
                case kClearEnglish: if (g_measuring) { MessageBeep(MB_ICONWARNING); return 0; } clear_english(); return 0;
                case kMeasure: if (!g_measuring) measure(); return 0;
                case kApps: open_apps(); return 0;
                default: if (HIWORD(wp) == BN_CLICKED || HIWORD(wp) == CBN_SELCHANGE) update_apply(); return 0;   // a box ticked or a list changed
            }
        case WM_CLOSE: if (g_measuring) { MessageBeep(MB_ICONWARNING); return 0; } DestroyWindow(w); return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}
}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    // --bmp FILE [light|dark [sentence|typing|apps|memory [FILE]]]: draw the window into a bitmap, shown off screen without taking focus (checking
    // the layout without a window on anyone's desktop), as Windows is set or in the mode given; sentence: with 整句直出
    // ticked (nothing is saved), which greys what it does not use; typing: with 英文模式也補 chosen; apps: 不補的程式;
    // memory: 管理個人記憶, of FILE instead of the user's own
    int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const wchar_t* bmp_path = argc >= 3 && lstrcmpW(argv[1], L"--bmp") == 0 ? argv[2] : nullptr;
    if (bmp_path && argc >= 4) g_force_theme = lstrcmpW(argv[3], L"dark") == 0 ? 1 : lstrcmpW(argv[3], L"light") == 0 ? 0 : -1;
    // one window: a second launch brings the first forward
    HANDLE once = bmp_path ? nullptr : CreateMutexW(nullptr, TRUE, L"Local\\AquaDuoSettings");
    if (once && GetLastError() == ERROR_ALREADY_EXISTS) { if (HWND h = FindWindowW(L"AquaDuoSettings", nullptr)) { ShowWindow(h, SW_RESTORE); SetForegroundWindow(h); } return 0; }
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_STANDARD_CLASSES}; InitCommonControlsEx(&icc);
    g_saved = Settings::load(); g_skip = g_saved.english_skip;
    WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = proc; wc.hInstance = inst; wc.lpszClassName = L"AquaDuoSettings";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)); wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    RegisterClassExW(&wc);
    HWND w = CreateWindowExW(WS_EX_CONTROLPARENT | (bmp_path ? WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE : 0), wc.lpszClassName, L"AquaDuo 設定", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                             bmp_path ? -32000 : CW_USEDEFAULT, bmp_path ? -32000 : CW_USEDEFAULT, 400, 400, nullptr, nullptr, inst, nullptr);
    if (!w) return 1;
    if (bmp_path) {
        if (argc >= 5 && lstrcmpW(argv[4], L"sentence") == 0) { CheckDlgButton(w, kSentence, BST_CHECKED); update_apply(); }
        if (argc >= 5 && lstrcmpW(argv[4], L"typing") == 0) { SendDlgItemMessageW(w, kEnglish, CB_SETCURSEL, 2, 0); update_apply(); }
        ShowWindow(w, SW_SHOWNOACTIVATE); UpdateWindow(w); HWND main = w;
        if (argc >= 5 && lstrcmpW(argv[4], L"apps") == 0) { open_apps(true); w = g_apps; }
        if (argc >= 5 && lstrcmpW(argv[4], L"memory") == 0) if (HWND h = open_memory_window({w, g_dark, back_color(), text_color(), g_dark ? kDarkList : GetSysColor(COLOR_WINDOW), argc >= 6 ? argv[5] : aqtip::memory_file_path(), nullptr}, true)) w = h;
        MSG m; for (int i = 0; i < 20; i++) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(10); }
        RECT r; GetWindowRect(w, &r); const int W = r.right - r.left, H = r.bottom - r.top;
        HDC sdc = GetDC(nullptr), dc = CreateCompatibleDC(sdc); HBITMAP bmp = CreateCompatibleBitmap(sdc, W, H); HGDIOBJ old = SelectObject(dc, bmp);
        PrintWindow(w, dc, PW_RENDERFULLCONTENT);
        BITMAPINFOHEADER bi{sizeof bi, W, -H, 1, 32, BI_RGB}; std::vector<BYTE> px((size_t)W * H * 4);
        GetDIBits(dc, bmp, 0, H, px.data(), (BITMAPINFO*)&bi, DIB_RGB_COLORS);
        BITMAPFILEHEADER fh{0x4D42, (DWORD)(sizeof fh + sizeof bi + px.size()), 0, 0, sizeof fh + sizeof bi};
        if (FILE* f = _wfopen(bmp_path, L"wb")) { fwrite(&fh, sizeof fh, 1, f); fwrite(&bi, sizeof bi, 1, f); fwrite(px.data(), 1, px.size(), f); fclose(f); }
        SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc); ReleaseDC(nullptr, sdc); DestroyWindow(main); return 0;
    }
    ShowWindow(w, show); SetForegroundWindow(w);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) { if (!IsDialogMessageW(w, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); } }
    if (once) CloseHandle(once);
    return 0;
}
