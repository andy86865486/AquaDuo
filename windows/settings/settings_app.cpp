// AquaDuoSettings.exe: the settings window.  Opened from the taskbar's 中/英 indicator (right click, 「設定…」) or from
// Windows Settings' 「選項」 for the keyboard.  Nine pages by what one wants to do; a change is saved to
// HKCU\Software\AquaDuo (windows/tip/settings.h) and in use at once: the running text services are told to reread, and
// the engine is restarted when a setting it reads at start has changed.  「效能」 also shows where the engine runs the
// syllable model and why, and measures the machine (windows/docs/compute-device-spec.md).  「關於」 sets nothing: the
// version, where AquaDuo comes from, and its licences.
//
// Every switch, choice and button is one of Windows' own buttons, only drawn here (draw_control, look.h), so the keyboard
// and screen readers work as in any window.  What is not a control - titles, labels, notes - the window paints itself.
#include "build_info.h"
#include "compute.h"
#include "identity.h"
#include "look.h"
#include "memory_file.h"
#include "memory_window.h"
#include "settings.h"
#include "tsf/candwin.h"
#include "tsf/modemenu.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cwchar>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace aqtsf { HINSTANCE g_module = nullptr; }   // the candidate list's drawing, for 「外觀」's preview

namespace {
using aqtip::Settings;

// A choice's buttons are its id and the ones after it.
enum Id { kNav = 100, kStartMode = 200, kModeMemory = 210, kPunctStyle = 220, kEnglish = 230, kAccept = 240, kSize = 250, kTheme = 260, kCompute = 270, kWindowTheme = 280,
          kShiftLeft = 300, kShiftRight, kCaps, kSentence, kLexicon, kSpacePaging, kNumpadSelect, kEnEng, kAnAng, kRetroflex, kInitial, kBopomofo, kPunctCommit, kRememberPunct, kMixed, kShield,
          kApps = 400, kMemory, kClear, kClearEnglish, kMeasure, kLicenses, kProject, kAppsText = 500, kAppsAdd, kAppsDefault, kAppsOk, kAppsCancel };
constexpr UINT kMeasuredMessage = WM_APP + 1;   // wParam: the measurement's exit code
enum Timer { kRefreshTimer = 1, kEngineTimer };

enum class Kind { Heading, Switch, Choice, Button, Devices, Preview, App, Info, Footer };   // the last three only paint
// What a row needs to do anything: 整句直出 keeps its own punctuation, Space and digits, and has no 中英混打 in it (spec §6,
// §9.3); two rows are only for 英文模式也用.  Without it the row is grey, and its note, which is not, says why.
enum class Needs { Nothing, NotSentence, EnglishMode };
struct Row {
    Kind kind; int id = 0; const wchar_t* text = L""; const wchar_t* note = L""; Needs needs = Needs::Nothing;
    bool Settings::*field = nullptr;                                  // Switch
    const wchar_t* keys = nullptr;                                    // Switch: two symbols, drawn as keys that overlap while they count as one
    std::vector<const wchar_t*> options;                              // Choice, Devices
    int Settings::*value = nullptr;                                   // ... the index; none: 預設輸入模式, which is a bool
    const wchar_t* button = nullptr;                                  // Button
};
struct Page { const wchar_t* name; std::vector<Row> rows; };
Row heading(const wchar_t* t) { return {Kind::Heading, 0, t}; }
Row toggle(int id, bool Settings::*f, const wchar_t* t, const wchar_t* note = L"", Needs n = Needs::Nothing, const wchar_t* keys = nullptr) { return {Kind::Switch, id, t, note, n, f, keys}; }
Row choice(int id, int Settings::*v, const wchar_t* t, std::vector<const wchar_t*> o, const wchar_t* note = L"", Needs n = Needs::Nothing) { return {Kind::Choice, id, t, note, n, nullptr, nullptr, std::move(o), v}; }
Row button(int id, const wchar_t* t, const wchar_t* b, const wchar_t* note = L"", Needs n = Needs::Nothing) { return {Kind::Button, id, t, note, n, nullptr, nullptr, {}, nullptr, b}; }
Row info(const wchar_t* t, const wchar_t* note) { return {Kind::Info, 0, t, note}; }
Row footer(const wchar_t* t) { return {Kind::Footer, 0, t}; }
const std::vector<Page> kPages = {
    {L"中英切換", {choice(kStartMode, nullptr, L"剛開始打字時", {L"中文", L"英文"}),
                   // 中英模式記憶 (windows/docs/input-mode-memory.md): Microsoft Bopomofo's way first, as the default
                   choice(kModeMemory, &Settings::mode_memory, L"中英模式記憶", {L"各程式分開", L"所有程式共用"}),
                   toggle(kShiftLeft, &Settings::shift_left, L"單按左 Shift 切換"),
                   toggle(kShiftRight, &Settings::shift_right, L"單按右 Shift 切換"),
                   toggle(kCaps, &Settings::caps_english, L"CapsLock 亮著時打英文", L"關掉的話，CapsLock 不影響注音")}},
    {L"選字", {toggle(kSentence, &Settings::sentence_preedit, L"整句直出", L"直接顯示整句；用 ← → 移到某個字，按 ↓ 改選"),
               toggle(kLexicon, &Settings::lexicon_priority, L"常用詞優先", L"兩到四個字時，優先列出詞庫裡的詞"),
               toggle(kSpacePaging, &Settings::space_paging, L"空白鍵翻頁", L"打完聲調後，按空白鍵換頁", Needs::NotSentence),
               toggle(kNumpadSelect, &Settings::numpad_select, L"用數字小鍵盤選字", L"按 1～9 選字；關掉的話，數字會接在組字裡", Needs::NotSentence)}},
    {L"注音", {heading(L"唸起來分不清的音"),
               toggle(kEnEng, &Settings::fuzzy_en_eng, L"ㄣ、ㄥ 不分", L"打「因該」也會出現「應該」", Needs::Nothing, L"ㄣㄥ"),
               toggle(kAnAng, &Settings::fuzzy_an_ang, L"ㄢ、ㄤ 不分", L"", Needs::Nothing, L"ㄢㄤ"),
               toggle(kRetroflex, &Settings::fuzzy_retroflex, L"捲舌不分", L"ㄓㄗ、ㄔㄘ、ㄕㄙ", Needs::Nothing, L"ㄓㄗ"),
               heading(L"打出注音符號"),
               toggle(kInitial, &Settings::initial_symbol, L"聲母加空白鍵，直接打出符號", L"按ㄅ再按空白鍵，就是ㄅ"),
               toggle(kBopomofo, &Settings::bopomofo_candidate, L"候選字最後附上注音", L"打完後按 End 再按 Enter，即可打出注音")}},
    {L"標點符號", {choice(kPunctStyle, &Settings::punctuation_style, L"標點打法", {L"Mac", L"Windows（微軟注音）"}, L"", Needs::NotSentence),
                   toggle(kPunctCommit, &Settings::punctuation_commit, L"打標點時自動送出", L"只有，。？！；會送出，其他標點留在組字裡", Needs::NotSentence),
                   toggle(kRememberPunct, &Settings::remember_punctuation, L"記住上次選的標點", L"從清單選過後，下次按同一個鍵就直接打出", Needs::NotSentence)}},
    // 英文補完 (spec §9); its note follows the choice (english_note)
    {L"英文", {choice(kEnglish, &Settings::english_completion, L"補完英文單字", {L"關", L"只在中文句子裡", L"英文模式也用"}),
               choice(kAccept, &Settings::english_accept, L"英文模式接受建議的按鍵", {L"Tab", L"空白鍵", L"只用 →"}, L"按 → 一定能接受建議", Needs::EnglishMode),
               button(kApps, L"排除的程式", L"編輯…", L"在這些程式裡，英文模式不提示、不記錄", Needs::EnglishMode),
               toggle(kMixed, &Settings::mixed_typing, L"中英混打（實驗性）", L"中文模式直接打英文，拼對才會變成英文；↓ 改回中文", Needs::NotSentence)}},
    {L"外觀", {choice(kSize, &Settings::candidate_size, L"候選字大小", {L"小", L"中", L"大"}),
               choice(kTheme, &Settings::candidate_theme, L"候選字配色", {L"淺色", L"深色", L"跟隨 Windows"}),
               {Kind::Preview},                                       // of the two above it
               choice(kWindowTheme, &Settings::window_theme, L"設定視窗配色", {L"淺色", L"深色", L"跟隨 Windows"})}},
    {L"個人記憶", {button(kMemory, L"記住的選字", L"管理…", L"查看記住的字詞，刪除不需要的"),
                   button(kClear, L"清除全部記憶", L"清除…", L"清除所有記住的選字，無法復原"),
                   button(kClearEnglish, L"清除英文單字記憶", L"清除…", L"包括名字和 email，無法復原"),
                   toggle(kShield, &Settings::unlearned_shield, L"在不記住字的地方顯示盾牌", L"無痕視窗、Brave 的網頁裡，右下角的「中／英」會多一個盾牌")}},
    {L"效能", {{Kind::Devices, kCompute, L"運算方式", L"", Needs::Nothing, nullptr, nullptr, {L"自動（建議）", L"CPU", L"顯示卡（GPU）"}, &Settings::compute_device},
               button(kMeasure, L"", L"重新量測…")}},
    {L"關於", {{Kind::App},                                        // the icon, the version, who keeps it up
               info(L"AquaType 的非官方修改版", L"AquaType 原作：Dio Hsieh\nWindows 版原作：irisgameparadise（會意注音作者）"),
               button(kLicenses, L"授權聲明", L"查看…", L"模型僅供非商業使用，其他部分依各自的授權條款"),
               button(kProject, L"專案網頁與問題回報", L"前往…", L"以瀏覽器開啟 GitHub"),
               footer(L"AquaDuo 完全離線，不會傳送任何資料。")}},
};
// 「版本 0.1.0（2026-12-24，416c5fc）」, from build_info.h; a + after the commit: built with changes that are not in it
std::wstring version_text() {
    const std::wstring commit = AQUADUO_COMMIT;
    return std::wstring(L"版本 ") + AQUADUO_VERSION + L"（" + AQUADUO_BUILD_DATE + (commit.empty() ? std::wstring() : L"，" + commit) + L"）";
}
int get(const Row& r, const Settings& s) { return r.value ? s.*r.value : s.start_english ? 1 : 0; }
void set(const Row& r, Settings& s, int i) { if (r.value) s.*r.value = i; else s.start_english = i == 1; }

// ---- 運算方式: what each choice means (spec §3.1), and what the engine does now (§3)
// chosen: all of it, the good and the bad and whom it suits; the others in a line, to compare
const wchar_t* compute_description(int i, bool chosen) {
    switch (i) {
        case aqtip::kComputeCpu:
            return !chosen ? L"近幾年的電腦最快，不佔用顯示卡。舊電腦會延遲。"
                 : L"優點：在近幾年的電腦上，候選字出現得最快；不佔用顯示卡。\n"
                   L"缺點：舊電腦（大約 2015 年以前，或沒有 AVX2 的 CPU）會明顯延遲；打字時會短暫用到幾個 CPU 核心。\n"
                   L"適合：近幾年的桌機或筆電；或是想把顯示卡留給遊戲、繪圖或影片處理時。";
        case aqtip::kComputeGpu:
            return !chosen ? L"舊電腦打字也很順。筆電會比較耗電，玩遊戲時要共用顯示卡。"
                 : L"優點：舊電腦打字也很順；CPU 用量大約少一半。\n"
                   L"缺點：在新電腦上比 CPU 慢一點（每鍵約多 20～30 毫秒）；筆電每次打字都會喚醒獨立顯示卡，比較耗電；玩重度遊戲時要跟遊戲共用顯示卡。\n"
                   L"適合：CPU 較舊、但有獨立顯示卡的桌機（例如 i5-3570 加 RX\u00A06500\u00A0XT）。";
        default:
            return !chosen ? L"照這台電腦量到的速度決定。不確定就選這個。"
                 : L"照量測到的這台電腦速度決定。CPU 夠快就用 CPU，不佔用顯示卡；不夠快而且有顯示卡，就改用顯示卡。"
                   L"筆電用電池時不會喚醒獨立顯示卡。換了電腦零件，可以按「重新量測」。不確定的話選這個。";
    }
}
const wchar_t kComputeAlways[] = L"不論選哪個，沒在打字時都不佔資源；玩全螢幕遊戲時，會自動少用資源。";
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
        case R::AutoBattery: return L"用電池中，不喚醒顯示卡";
        case R::AutoGpuMissing: return L"找不到可用的顯示卡";
        default: return L"";
    }
}
std::wstring device_text(bool gpu, const std::wstring& name) { return gpu ? L"顯示卡" + (name.empty() ? std::wstring() : L"（" + name + L"）") : L"CPU"; }
std::wstring compute_status(int saved) {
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
std::wstring measure_hint(int saved) {
    const aqtip::ComputeMeasure m = aqtip::ComputeMeasure::load();
    if (!m.valid) return L"還沒量測過這台電腦。";
    if (m.hardware_changed()) return L"硬體有變更，建議重新量測。";
    if (saved == aqtip::kComputeAuto) return L"上次量測：" + m.date;     // its line has the numbers already
    return L"上次量測：" + m.date + L"（CPU 每鍵 " + ms_text(m.cpu_ms) + L"，" + (m.gpu_ms > 0 ? L"顯示卡 " + ms_text(m.gpu_ms) : std::wstring(L"無法使用顯示卡")) + L"）";
}

const wchar_t* english_note(const Settings& s) {
    if (s.english_completion == 2) return L"英文模式中，游標後面沒有字時才顯示；會記住常打的字";
    if (s.english_completion == 1 && s.sentence_preedit) return L"開啟「整句直出」時，只有「英文模式也用」有效";
    return L"打幾個字母就提示單字，按 Tab 或 → 接受；常打的字會記住";
}

HWND g_wnd = nullptr; HFONT g_font = nullptr; UINT g_dpi = 96;    // the font: for the windows of Windows' own controls (排除的程式)
Settings g_saved;                                // as shown, saved and in use
std::optional<std::vector<std::wstring>> g_skip; // 排除的程式, as its window left it (none: the default list)
int g_page = 0;
bool g_measuring = false;                        // 「重新量測」 is running: the window stays open until it is done
bool g_engine_due = false;                       // a setting the engine reads at start has changed: it is restarted in a moment, once for several changes
bool g_trial = false;                            // --bmp, --try: nothing outside this window is touched

std::wstring compute_status() { return compute_status(g_saved.compute_device); }
std::wstring measure_hint() { return measure_hint(g_saved.compute_device); }

int S(int v) { return MulDiv(v, (int)g_dpi, 96); }
int S(float v) { return (int)std::lround(v * g_dpi / 96); }

// ---- light or dark, as chosen, or as Windows' mode for apps (and back when it changes)
int g_force_theme = -1;                          // --bmp ... light|dark: drawn that way whatever is chosen or Windows is set to
bool g_dark = false; HBRUSH g_back = nullptr; look::Colors g_look;
COLORREF back_color() { return g_look.back; }
COLORREF text_color() { return g_look.text; }
COLORREF field_color() { return g_look.well == g_look.back ? g_look.back : g_dark ? g_look.well : g_look.back; }   // behind text to edit, and lists
void apply_theme() {
    g_dark = g_force_theme >= 0 ? g_force_theme == 1 : aqtip::dark_theme(g_saved.window_theme); g_look = look::colors(g_dark);
    HBRUSH old = g_back; g_back = CreateSolidBrush(g_look.back); if (old) DeleteObject(old);
    const BOOL dark = g_dark; DwmSetWindowAttribute(g_wnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    // the title bar in the color of the list under it (Windows 11; before, Windows' own)
    DwmSetWindowAttribute(g_wnd, 35 /* DWMWA_CAPTION_COLOR */, &g_look.side, sizeof(COLORREF)); DwmSetWindowAttribute(g_wnd, 36 /* DWMWA_TEXT_COLOR */, &g_look.text, sizeof(COLORREF));
    RedrawWindow(g_wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

std::wstring exe_dir() { wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH); std::wstring d = p; return d.substr(0, d.find_last_of(L'\\')); }

// ---- what the controls say, and back
Settings read_controls() {
    Settings s = g_saved;
    for (auto& p : kPages) for (auto& r : p.rows) {
        if (r.kind == Kind::Switch) s.*r.field = IsDlgButtonChecked(g_wnd, r.id) == BST_CHECKED;
        else for (size_t i = 0; i < r.options.size(); i++) if (IsDlgButtonChecked(g_wnd, r.id + (int)i) == BST_CHECKED) set(r, s, (int)i);
    }
    s.english_skip = g_skip;
    return s;
}
void write_controls(const Settings& s) {
    for (auto& p : kPages) for (auto& r : p.rows) {
        if (r.kind == Kind::Switch) CheckDlgButton(g_wnd, r.id, s.*r.field ? BST_CHECKED : BST_UNCHECKED);
        else for (size_t i = 0; i < r.options.size(); i++) CheckDlgButton(g_wnd, r.id + (int)i, get(r, s) == (int)i ? BST_CHECKED : BST_UNCHECKED);
    }
}
bool usable(const Row& r) {
    if (r.id == kMeasure) return !g_measuring;
    return r.needs == Needs::Nothing || (r.needs == Needs::NotSentence ? !g_saved.sentence_preedit : g_saved.english_completion == 2);
}
std::wstring row_text(const Row& r) { return r.id == kMeasure ? g_measuring ? L"量測中，請稍候…" : compute_status() : r.text; }
std::wstring row_note(const Row& r) {
    if (r.id == kMeasure) return g_measuring ? L"" : measure_hint();
    if (r.id == kEnglish) return english_note(g_saved);
    if (!usable(r)) return r.needs == Needs::NotSentence ? L"開著「整句直出」時用不到" : L"選「英文模式也用」時才有作用";
    return r.note;
}

// ---- layout, in DIPs scaled to the window's monitor.  On the left the pages, on the right the rows of the one shown.
constexpr float kW = 720, kH = 490, kSide = 160, kLeft = kSide + 30, kRight = kW - 30, kWide = kRight - kLeft, kTop = 16, kRowMin = 52, kRowPad = 8,
                kSwitchW = 42, kSwitchH = 24, kChoiceH = 34, kButtonTall = 34, kKeysW = 72, kPreviewH = 210, kCardPad = 12, kCardText = 45;
constexpr int kButtonW = 88, kButtonH = 28;      // in the windows of Windows' own controls
struct Placed { const Row* row; float y, h, control_x, control_w, note_y, note_w; };     // y, h: the row with the space around it
std::vector<Placed> g_placed;
std::wstring g_status, g_hint;                   // as painted: 「效能」's lines, which follow the engine

HWND item(int id) { return GetDlgItem(g_wnd, id); }
void place(int id, float x, float y, float w, float h) { const int l = S(x), t = S(y); SetWindowPos(item(id), nullptr, l, t, S(x + w) - l, S(y + h) - t, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS); }
float option_width(const wchar_t* t) { return look::measure(look::Face::Choice, t).w + 28; }
float card_height(const Row& r, int i) { return 2 * kCardPad + 21 + look::measure(look::Face::Note, compute_description(i, get(r, g_saved) == i), kWide - kCardText - 16).h; }
void layout() {
    g_placed.clear(); float y = kTop + 29 + 8;
    for (auto& r : kPages[g_page].rows) {
        Placed p{&r, y, kRowMin, kRight, 0, 0, 0}; const std::wstring note = row_note(r); const float line = 21;
        switch (r.kind) {
            case Kind::Heading: { const bool first = g_placed.empty(); p.y = y += first ? 2.f : 16.f; p.h = 22; break; }
            case Kind::Preview: p.y = y += 14; p.h = kPreviewH; break;
            case Kind::App: p.h = 94; break;                       // the icon and three lines beside it
            case Kind::Info: p.h = 33 + look::measure(look::Face::Note, note, kWide).h + 10; break;
            case Kind::Footer: p.y = y += 24; p.h = look::measure(look::Face::Note, r.text, kWide).h; break;
            case Kind::Devices: { p.h = 0;
                for (int i = 0; i < 3; i++) { const float h = card_height(r, i); place(r.id + i, kLeft, y + p.h, kWide, h); p.h += h + 8; }
                p.note_y = y + p.h + 2; p.h += 2 + look::measure(look::Face::Note, kComputeAlways, kWide).h + 6; break; }
            case Kind::Switch: p.note_w = kWide - kSwitchW - 16 - (r.keys ? kKeysW : 0); if (!note.empty()) p.h = std::max(kRowMin, 2 * kRowPad + line + look::measure(look::Face::Note, note, p.note_w).h);
                place(r.id, kLeft - 6, y, kWide + 12, p.h - 1); break;                                       // the whole row is the switch
            case Kind::Choice: case Kind::Button: {
                const float ch = r.kind == Kind::Choice ? kChoiceH : kButtonTall; float w = r.kind == Kind::Choice ? 6.f : look::measure(look::Face::Choice, r.button).w + 34;
                for (auto* o : r.options) w += option_width(o);
                p.control_w = w; p.control_x = kRight - w; p.note_w = kWide - w - 16; float cy;
                if (note.empty()) cy = y + (p.h - ch) / 2;
                else if (look::measure(look::Face::Note, note).w <= p.note_w) { p.h = std::max(kRowMin + 4, 2 * kRowPad + line + 18); cy = y + (p.h - ch) / 2; }
                else { p.note_w = kWide; cy = y + kRowPad; p.note_y = cy + ch + 3; p.h = p.note_y - y + look::measure(look::Face::Note, note, kWide).h + kRowPad + 2; }   // under both
                if (r.kind == Kind::Button) place(r.id, p.control_x, cy, w, ch);
                else { float x = p.control_x + 3; for (size_t i = 0; i < r.options.size(); i++) { const float ow = option_width(r.options[i]); place(r.id + (int)i, x, cy + 3, ow, ch - 6); x += ow; } }
                break; }
        }
        y += p.h; g_placed.push_back(p);
    }
}
void show_page() {
    layout(); g_status = compute_status(); g_hint = measure_hint();
    for (size_t i = 0; i < kPages.size(); i++) for (auto& r : kPages[i].rows) for (int k = 0; k < std::max(1, (int)r.options.size()); k++) if (HWND h = r.id ? item(r.id + k) : nullptr) {
        EnableWindow(h, usable(r)); const bool on = (int)i == g_page; if (((GetWindowLongW(h, GWL_STYLE) & WS_VISIBLE) != 0) != on) ShowWindow(h, on ? SW_SHOWNA : SW_HIDE); }
    RedrawWindow(g_wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}
void go_to(int page) {
    if (page == g_page) return;
    g_page = page; CheckRadioButton(g_wnd, kNav, kNav + (int)kPages.size() - 1, kNav + page); show_page();
}
// 「效能」's status follows the engine: asked again every 2 s, for one that is starting after a change or a measurement
void refresh_compute() { if (kPages[g_page].rows.back().id == kMeasure && (compute_status() != g_status || measure_hint() != g_hint)) show_page(); }

// ---- 「外觀」's preview: the candidate list itself, as the text service draws it
struct Preview { std::vector<UINT32> px; UINT w = 0, h = 0, dpi = 0; int size = -1; bool dark = false; } g_preview;
const Preview& preview() {
    const bool dark = g_saved.candidate_theme == 1 || (g_saved.candidate_theme == 2 && (g_force_theme >= 0 ? g_force_theme == 1 : aqtip::apps_dark_mode()));
    if (g_preview.dpi == g_dpi && g_preview.size == g_saved.candidate_size && g_preview.dark == dark) return g_preview;
    static const std::vector<aqtip::Candidate> list = [] { std::vector<aqtip::Candidate> v; for (const wchar_t* t : {L"今天天氣很好", L"今天天氣好好", L"今天天氣很冷", L"今天", L"金田"}) { aqtip::Candidate c; c.wtext = t; v.push_back(c); } v[1].memory = true; return v; }();
    static aqtsf::CandidateWindow w; aqtip::PanelView v; v.cands = &list; v.rows = {0, 1, 2, 3, 4}; v.highlighted = 0;
    g_preview.dpi = g_dpi; g_preview.size = g_saved.candidate_size; g_preview.dark = dark; w.set_text_size(g_saved.candidate_text_size());
    if (!w.picture(v, g_dpi, dark, &g_preview.px, &g_preview.w, &g_preview.h)) g_preview.px.clear();
    return g_preview;
}

// ---- 「關於」: the program's icon, `size` pixels square, on the page's color (Canvas::picture has no transparency)
const std::vector<UINT32>& app_icon(int size) {
    static std::vector<UINT32> px; static int had = 0; static COLORREF on = 0;
    if (had == size && on == g_look.back && !px.empty()) return px;
    px.clear(); had = size; on = g_look.back;
    BITMAPINFO bi{}; bi.bmiHeader = {sizeof bi.bmiHeader, size, -size, 1, 32, BI_RGB};
    void* bits = nullptr; HDC dc = CreateCompatibleDC(nullptr); HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); HICON icon = nullptr;
    if (bmp && SUCCEEDED(LoadIconWithScaleDown(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), size, size, &icon))) {
        HGDIOBJ old = SelectObject(dc, bmp); const RECT r{0, 0, size, size}; FillRect(dc, &r, g_back); DrawIconEx(dc, 0, 0, icon, size, size, 0, nullptr, DI_NORMAL); GdiFlush();
        px.assign((const UINT32*)bits, (const UINT32*)bits + (size_t)size * size); SelectObject(dc, old); DestroyIcon(icon);
    }
    if (bmp) DeleteObject(bmp); DeleteDC(dc);
    return px;
}

// ---- painting
using look::box; using look::Canvas; using look::Face;
void paint(HDC dc) {
    RECT rc; GetClientRect(g_wnd, &rc); Canvas c(dc, rc, g_dpi, g_look.back); const float H = rc.bottom * 96.f / g_dpi;
    c.fill(box(0, 0, kSide, H), 0, g_look.side); if (g_look.side == g_look.back) c.fill(box(kSide - 1, 0, 1, H), 0, g_look.line);   // high contrast
    c.text(Face::Note, L"改了馬上生效", box(24, H - 32, kSide - 30, 20), g_look.note);
    c.text(Face::Title, kPages[g_page].name, box(kLeft, kTop, kWide, 30), g_look.text);
    for (size_t i = 0; i < g_placed.size(); i++) {
        const Placed& p = g_placed[i]; const Row& r = *p.row; const bool on = usable(r) || r.id == kMeasure; const COLORREF text = on ? g_look.text : g_look.disabled;
        // a line under a row, but not under the last or above a heading or the footer
        if (r.kind != Kind::Heading && r.kind != Kind::Preview && r.kind != Kind::Devices && i + 1 < g_placed.size() && g_placed[i + 1].row->kind != Kind::Heading && g_placed[i + 1].row->kind != Kind::Footer) c.line(kLeft, kRight, p.y + p.h - 1, g_look.line);
        if (r.kind == Kind::Heading) c.text(Face::Head, r.text, box(kLeft, p.y, kWide, 20), g_look.note);
        else if (r.kind == Kind::App) {
            const int size = S(60); const std::vector<UINT32>& icon = app_icon(size);
            if (!icon.empty()) c.picture(icon, size, size, D2D1::Point2F(kLeft, p.y + 13), 0);
            const float x = kLeft + 74, w = kWide - 74;
            c.text(Face::Name, L"AquaDuo", box(x, p.y + 9, w, 27), g_look.text);
            c.text(Face::Note, version_text(), box(x, p.y + 39, w, 18), g_look.note);
            c.text(Face::Note, L"作者：andy86865486", box(x, p.y + 59, w, 18), g_look.note);
        } else if (r.kind == Kind::Info) {
            c.text(Face::Body, r.text, box(kLeft, p.y + 10, kWide, 21), text);
            c.text(Face::Note, r.note, box(kLeft, p.y + 33, kWide, p.h - 33), g_look.note);
        } else if (r.kind == Kind::Footer) c.text(Face::Note, r.text, box(kLeft, p.y, kWide, p.h), g_look.note);
        else if (r.kind == Kind::Devices) c.text(Face::Note, kComputeAlways, box(kLeft, p.note_y, kWide, 40), g_look.note);
        else if (r.kind == Kind::Preview) {
            c.fill(box(kLeft, p.y, kWide, p.h), 8, g_look.well); if (g_look.well == g_look.back) c.stroke(box(kLeft, p.y, kWide, p.h), 8, g_look.line);
            c.text(Face::Note, L"預覽", box(kLeft + 14, p.y + 9, 80, 20), g_look.note);
            const Preview& v = preview(); const float s = 96.f / g_dpi, w = v.w * s, h = v.h * s, x = kLeft + (kWide - w) / 2, y = p.y + (p.h - h) / 2;
            c.picture(v.px, v.w, v.h, D2D1::Point2F(x, y), 8); c.stroke(box(x, y, w, h), 8, v.dark ? RGB(0x48, 0x48, 0x4A) : RGB(0xD8, 0xD8, 0xDC));
        } else if (r.kind == Kind::Choice || r.kind == Kind::Button) {
            const std::wstring t = row_text(r), note = row_note(r); const float room = kWide - p.control_w - 16;
            if (note.empty()) c.middle(Face::Body, t, box(kLeft, p.y, room, p.h - 1), text);
            else if (p.note_y) { c.middle(Face::Body, t, box(kLeft, p.y + kRowPad, room, kChoiceH), text); c.text(Face::Note, note, box(kLeft, p.note_y, p.note_w, p.h), g_look.note); }
            else { const float top = p.y + (p.h - 1 - 21 - 18) / 2; c.text(Face::Body, t, box(kLeft, top, room, 21), text); c.text(Face::Note, note, box(kLeft, top + 21, p.note_w, 18), g_look.note); }
            if (r.kind == Kind::Choice) { const float y = p.note_y ? p.y + kRowPad : p.y + (p.h - kChoiceH) / 2;
                c.fill(box(p.control_x, y, p.control_w, kChoiceH), 7, g_look.well); if (g_look.well == g_look.back) c.stroke(box(p.control_x, y, p.control_w, kChoiceH), 7, g_look.line); }
        }
    }
}
struct Drawn { bool checked, disabled, hot, pressed, focus; };
void draw_switch(Canvas& c, const Row& r, float w, float h, Drawn d) {
    const std::wstring note = row_note(r); const COLORREF text = d.disabled ? g_look.disabled : g_look.text; float x = 6;
    if (r.keys) {                                                     // two keys, apart; one behind the other when they count as the same
        const std::wstring a(1, r.keys[0]), b(1, r.keys[1]); const float y = (h - 34) / 2;
        if (d.checked) { c.fill(box(x + 23, y, 31, 28), 6, g_look.behind); c.middle(Face::Key, b, box(x + 32, y, 21, 27), g_look.text, look::Align::Centre); if (g_look.behind == g_look.back) c.stroke(box(x + 23, y, 31, 28), 6, g_look.edge);
                         c.fill(box(x + 1, y + 4, 32, 32), 8, g_look.back); c.fill(box(x + 3, y + 6, 28, 28), 6, g_look.accent); c.middle(Face::Key, a, box(x + 3, y + 6, 28, 27), g_look.on_accent, look::Align::Centre); }
        else for (int i = 0; i < 2; i++) { const D2D1_RECT_F k = box(x + i * 31, y + 4, 26, 26); c.stroke(k, 6, g_look.edge == g_look.text ? g_look.edge : g_look.disabled); c.middle(Face::Key, i ? b : a, box(x + i * 31, y + 4, 26, 25), g_look.note, look::Align::Centre); }
        x += kKeysW;
    }
    const float room = w - 6 - kSwitchW - 16 - x;
    if (note.empty()) c.middle(Face::Body, r.text, box(x, 0, room, h), text);
    else { const float nh = look::measure(Face::Note, note, room).h, top = (h - 21 - nh) / 2; c.text(Face::Body, r.text, box(x, top, room, 21), text); c.text(Face::Note, note, box(x, top + 21, room, nh), g_look.note); }
    const float sx = w - 6 - kSwitchW, sy = std::floor((h - kSwitchH) / 2); const D2D1_RECT_F track = box(sx, sy, kSwitchW, kSwitchH);
    if (d.checked) { c.fill(track, kSwitchH / 2, d.disabled ? g_look.disabled : g_look.accent); c.fill(box(sx + 21, sy + 3, 18, 18), 9, d.disabled ? g_look.back : g_look.on_accent); }
    else { const COLORREF e = d.disabled ? g_look.disabled : g_look.edge; c.stroke(track, kSwitchH / 2, e, 1.5f); const float k = d.hot && !d.disabled ? 14.f : 12.f; c.fill(box(sx + 12 - k / 2, sy + 12 - k / 2, k, k), k / 2, e); }
    if (d.focus) c.stroke(box(sx - 4, sy - 4, kSwitchW + 8, kSwitchH + 8), kSwitchH / 2 + 4, g_look.text, 2);
}
void draw_card(Canvas& c, const Row& r, int i, float w, float h, Drawn d) {
    c.stroke(box(0, 0, w, h), 8, d.checked ? g_look.accent : d.hot ? g_look.edge : g_look.line, d.checked ? 1.5f : 1.f);
    const D2D1_RECT_F dot = box(15, kCardPad + 2, 18, 18);
    if (d.checked) { c.fill(dot, 9, g_look.accent); c.fill(box(21, kCardPad + 8, 6, 6), 3, g_look.on_accent); } else c.stroke(dot, 9, g_look.edge, 1.5f);
    c.text(Face::Body, r.options[i], box(kCardText, kCardPad, w - kCardText - 16, 21), g_look.text);
    c.text(Face::Note, compute_description(i, d.checked), box(kCardText, kCardPad + 21, w - kCardText - 16, h), g_look.note);
    if (d.focus) c.stroke(box(3, 3, w - 6, h - 6), 6, g_look.text, 2);
}
LRESULT draw_control(const NMCUSTOMDRAW* cd) {
    if (cd->dwDrawStage != CDDS_PREPAINT) return CDRF_DODEFAULT;
    const HWND h = cd->hdr.hwndFrom; const int id = GetDlgCtrlID(h); RECT rc; GetClientRect(h, &rc); const float W = rc.right * 96.f / g_dpi, H = rc.bottom * 96.f / g_dpi;
    const Drawn d{SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED, (cd->uItemState & CDIS_DISABLED) != 0, (cd->uItemState & CDIS_HOT) != 0, (cd->uItemState & CDIS_SELECTED) != 0,
                  (cd->uItemState & CDIS_FOCUS) != 0 && !(SendMessageW(h, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)};    // the keyboard's focus shows once the keyboard is used
    if (id >= kNav && id < kNav + (int)kPages.size()) {
        Canvas c(cd->hdc, rc, g_dpi, g_look.side);
        if (d.checked || d.hot) { c.fill(box(0, 0, W, H), 6, d.checked ? g_look.pick : g_look.line); }
        c.middle(d.checked ? Face::BodyBold : Face::Body, kPages[id - kNav].name, box(14, 0, W - 20, H), d.checked ? g_look.pick_text : d.hot && g_look.line == g_look.text ? g_look.back : g_look.text);
        if (d.focus) c.stroke(box(0, 0, W, H), 6, g_look.text, 2);
        return CDRF_SKIPDEFAULT;
    }
    for (auto& r : kPages[g_page].rows) {
        const int i = id - r.id; if (!r.id || i < 0 || i >= std::max(1, (int)r.options.size())) continue;
        if (r.kind == Kind::Switch) { Canvas c(cd->hdc, rc, g_dpi, g_look.back); draw_switch(c, r, W, H, d); }
        else if (r.kind == Kind::Devices) { Canvas c(cd->hdc, rc, g_dpi, g_look.back); draw_card(c, r, i, W, H, d); }
        else if (r.kind == Kind::Choice) { Canvas c(cd->hdc, rc, g_dpi, g_look.well);
            if (d.checked) c.fill(box(0, 0, W, H), 5, d.disabled ? g_look.disabled : g_look.accent); else if (d.hot) c.fill(box(0, 0, W, H), 5, g_look.well == g_look.back ? g_look.back : g_look.pick);
            c.middle(Face::Choice, r.options[i], box(0, 0, W, H - 1), d.checked ? d.disabled ? g_look.back : g_look.on_accent : d.disabled ? g_look.disabled : g_look.text, look::Align::Centre);
            if (d.focus) c.stroke(box(2, 2, W - 4, H - 4), 4, d.checked ? g_look.on_accent : g_look.text, 1.5f); }
        else { Canvas c(cd->hdc, rc, g_dpi, g_look.back);
            const bool high = g_look.well == g_look.back; if ((d.hot || d.pressed) && !d.disabled && !high) c.fill(box(0, 0, W, H), 6, d.pressed ? g_look.pick : g_look.well);
            c.stroke(box(0, 0, W, H), 6, d.disabled ? g_look.disabled : g_look.edge); c.middle(Face::Choice, r.button, box(0, 0, W, H - 1), d.disabled ? g_look.disabled : g_look.text, look::Align::Centre);
            if (d.focus) c.stroke(box(2, 2, W - 4, H - 4), 5, g_look.text, 2); }
        return CDRF_SKIPDEFAULT;
    }
    return CDRF_DODEFAULT;
}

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

void restart_engine() { if (!g_engine_due) return; g_engine_due = false; KillTimer(g_wnd, kEngineTimer); if (!g_trial) { stop_engine(); start_engine(); } }
// A control was used: saved, and every program told.  The engine waits a moment for the next change.
void changed() {
    const Settings s = read_controls(); if (s == g_saved) return;
    if (!s.save()) { write_controls(g_saved); g_skip = g_saved.english_skip; MessageBoxW(g_wnd, L"設定儲存失敗。", L"AquaDuo 設定", MB_ICONWARNING); return; }
    const bool engine = s.fuzzy_en_eng != g_saved.fuzzy_en_eng || s.fuzzy_an_ang != g_saved.fuzzy_an_ang || s.fuzzy_retroflex != g_saved.fuzzy_retroflex || s.lexicon_priority != g_saved.lexicon_priority
                     || s.compute_device != g_saved.compute_device;
    const bool theme = s.window_theme != g_saved.window_theme; g_saved = s; if (theme) apply_theme();
    if (!g_trial) SendNotifyMessageW(HWND_BROADCAST, RegisterWindowMessageW(aqtip::kSettingsChangedMessage), 0, 0);   // not waited for: a program that hangs would hold up the switch
    if (engine) { g_engine_due = true; SetTimer(g_wnd, kEngineTimer, 800, nullptr); }
    show_page();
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

void clear_memory() { clear_learned(L"personal_memory.v2.tsv", L"清除個人記憶", L"清除後，所有記住的字詞都會刪除，無法復原。\n確定要清除嗎？", L"個人記憶已清除。"); }
// 「管理個人記憶」: the rows it takes out of the file are gone for the engine once it has read the file again
void manage_memory() { open_memory_window({g_wnd, g_dark, back_color(), text_color(), field_color(), aqtip::memory_file_path(), [] { stop_engine(); start_engine(); }}); }
void clear_english() { clear_learned(L"english_words.tsv", L"清除英文單字", L"清除後，記住的英文單字（包含人名和 email）\n都會刪除，無法復原。\n確定要清除嗎？", L"學過的英文單字已清除。"); }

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
    g_measuring = true; show_page();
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
    g_measuring = false; show_page();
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

// ---- 「關於」's two buttons: the licences stage.ps1 puts beside the program, and the project's page.  Nothing else in
// AquaDuo goes online, and this only when asked: in the person's own browser.  An elevated settings window (opened in an
// elevated app) hands them to the Explorer that runs already, so that no browser starts as administrator from here.
void open_outside(const std::wstring& what, const wchar_t* title) {
    wchar_t windows[MAX_PATH]{}; GetWindowsDirectoryW(windows, MAX_PATH); const std::wstring explorer = std::wstring(windows) + L"\\explorer.exe", quoted = L"\"" + what + L"\"";
    const HINSTANCE r = aqtip::may_start_engine() ? ShellExecuteW(g_wnd, L"open", what.c_str(), nullptr, nullptr, SW_SHOWNORMAL) : ShellExecuteW(g_wnd, L"open", explorer.c_str(), quoted.c_str(), nullptr, SW_SHOWNORMAL);
    if ((INT_PTR)r <= 32) MessageBoxW(g_wnd, (L"無法開啟：\n" + what).c_str(), title, MB_ICONWARNING);
}
void open_licenses() {
    const std::wstring dir = exe_dir() + L"\\licenses";
    const DWORD a = GetFileAttributesW(dir.c_str());
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) { MessageBoxW(g_wnd, (L"找不到授權聲明的資料夾：\n" + dir).c_str(), L"授權聲明", MB_ICONWARNING); return; }
    open_outside(dir, L"授權聲明");
}
void open_project() { open_outside(L"https://github.com/andy86865486/AquaDuo", L"專案網頁與問題回報"); }

// ---- 「排除的程式」: the list, one file name on a line, with the programs that are open to add from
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
    const UINT none = (UINT)open.size() + 1; if (menu.empty()) menu.push_back({none, L"執行中的程式都在清單裡了"});
    RECT r; GetWindowRect(GetDlgItem(g_apps, kAppsAdd), &r);
    const UINT i = aqtsf::show_mode_menu(menu, POINT{r.left, r.bottom}, TPM_LEFTALIGN | TPM_TOPALIGN, g_dark);   // the taskbar indicator's menu, light or dark as this window
    SetForegroundWindow(g_apps); SetFocus(GetDlgItem(g_apps, kAppsAdd));
    if (i && i != none) { list.push_back(open[i - 1].first); SetDlgItemTextW(g_apps, kAppsText, app_text(list).c_str()); HWND e = GetDlgItem(g_apps, kAppsText); SendMessageW(e, EM_SETSEL, GetWindowTextLengthW(e), -1); SendMessageW(e, EM_SCROLLCARET, 0, 0); }
}
LRESULT CALLBACK apps_proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: SetBkMode((HDC)wp, TRANSPARENT); SetTextColor((HDC)wp, text_color()); return (LRESULT)g_back;
        case WM_CTLCOLOREDIT: { static HBRUSH field = nullptr; if (field) DeleteObject(field); field = CreateSolidBrush(field_color()); SetTextColor((HDC)wp, text_color()); SetBkColor((HDC)wp, field_color()); return (LRESULT)field; }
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
    g_apps = CreateWindowExW(more, L"AquaDuoSkipApps", L"排除的程式", style, off_screen ? -32000 : o.left + (o.right - o.left - W) / 2, off_screen ? -32000 : o.top + (o.bottom - o.top - H) / 2, W, H, g_wnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!g_apps) return;
    SetClassLongPtrW(g_apps, GCLP_HBRBACKGROUND, (LONG_PTR)g_back); const BOOL dark = g_dark; DwmSetWindowAttribute(g_apps, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    auto make = [&](const wchar_t* c, const wchar_t* text, DWORD st, int id, int x, int y, int cw, int ch) { HWND k = CreateWindowExW(0, c, text, WS_CHILD | WS_VISIBLE | st, S(x), S(y), S(cw), S(ch), g_apps, (HMENU)(INT_PTR)id, nullptr, nullptr);
        SendMessageW(k, WM_SETFONT, (WPARAM)g_font, FALSE); if (g_dark && id > 0) SetWindowTheme(k, L"DarkMode_Explorer", nullptr); return k; };
    make(L"STATIC", L"在這些程式裡，英文模式不提示、不記錄。\n一行一個程式的檔名，例如 notepad.exe。", SS_LEFT, -1, m, m, w - 2 * m, 40);
    HWND e = make(L"EDIT", app_text(g_skip ? *g_skip : Settings::skip_apps_default()).c_str(), ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL | WS_BORDER | WS_TABSTOP, kAppsText, m, m + 46, w - 2 * m, h - 46 - 2 * m - 2 * (kButtonH + 10));
    const int y1 = h - m - 2 * kButtonH - 10, y2 = h - m - kButtonH;
    make(L"BUTTON", L"加入執行中的程式…", BS_PUSHBUTTON | WS_TABSTOP, kAppsAdd, m, y1, 140, kButtonH); make(L"BUTTON", L"還原預設清單", BS_PUSHBUTTON | WS_TABSTOP, kAppsDefault, m + 148, y1, 120, kButtonH);
    make(L"BUTTON", L"確定", BS_DEFPUSHBUTTON | WS_TABSTOP, kAppsOk, w - m - 2 * kButtonW - 8, y2, kButtonW, kButtonH); make(L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, kAppsCancel, w - m - kButtonW, y2, kButtonW, kButtonH);
    if (off_screen) { ShowWindow(g_apps, SW_SHOWNOACTIVATE); return; }
    EnableWindow(g_wnd, FALSE); ShowWindow(g_apps, SW_SHOW); SetFocus(e); SendMessageW(e, EM_SETSEL, 0, 0);
    MSG msg; while (g_apps && GetMessageW(&msg, nullptr, 0, 0)) if (!IsDialogMessageW(g_apps, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
}

// ---- the window
void make_font() {
    if (g_font) DeleteObject(g_font);
    g_font = CreateFontW(-MulDiv(9, g_dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft JhengHei UI");
}
// Each starts a group of its own, so that the arrow keys stay among the buttons of one choice.  Its text is what a screen
// reader says: a choice's button names what it chooses for.
void create_controls(HWND w) {
    auto make = [&](const std::wstring& text, DWORD style, int id) { return CreateWindowExW(0, L"BUTTON", text.c_str(), WS_CHILD | style, 0, 0, 10, 10, w, (HMENU)(INT_PTR)id, nullptr, nullptr); };
    for (size_t i = 0; i < kPages.size(); i++) { make(kPages[i].name, WS_VISIBLE | BS_AUTORADIOBUTTON | (i ? 0 : WS_GROUP | WS_TABSTOP), kNav + (int)i); place(kNav + (int)i, 10, 8 + 40.f * i, kSide - 20, 38); }
    for (auto& p : kPages) for (auto& r : p.rows) {
        if (r.kind == Kind::Switch) make(r.text, BS_AUTOCHECKBOX | WS_GROUP | WS_TABSTOP, r.id);
        else if (r.kind == Kind::Button) make(std::wstring(r.text) + (*r.text ? L" " : L"") + r.button, BS_PUSHBUTTON | WS_GROUP | WS_TABSTOP, r.id);
        else for (size_t i = 0; i < r.options.size(); i++) make(std::wstring(r.text) + L" " + r.options[i], BS_AUTORADIOBUTTON | (i ? 0 : WS_GROUP), r.id + (int)i);
    }
}
void place_window(const RECT* suggested) {
    RECT r{0, 0, S(kW), S(kH)}; AdjustWindowRectExForDpi(&r, GetWindowLongW(g_wnd, GWL_STYLE), FALSE, GetWindowLongW(g_wnd, GWL_EXSTYLE), g_dpi);
    if (suggested) SetWindowPos(g_wnd, nullptr, suggested->left, suggested->top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
    else SetWindowPos(g_wnd, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
    for (size_t i = 0; i < kPages.size(); i++) place(kNav + (int)i, 10, 8 + 40.f * i, kSide - 20, 38);
}

LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_CREATE: g_wnd = w; g_dpi = GetDpiForWindow(w); make_font(); create_controls(w); apply_theme(); write_controls(g_saved); CheckDlgButton(w, kNav + g_page, BST_CHECKED);
            place_window(nullptr); show_page(); SetTimer(w, kRefreshTimer, 2000, nullptr); return 0;
        case WM_TIMER: if (wp == kRefreshTimer) refresh_compute(); else if (wp == kEngineTimer && !g_measuring) restart_engine(); return 0;   // the measurement has stopped the engine: after it
        case kMeasuredMessage: measured((DWORD)wp); return 0;
        case WM_DPICHANGED: g_dpi = HIWORD(wp); make_font(); place_window((RECT*)lp); show_page(); return 0;
        case WM_SETTINGCHANGE: if (g_force_theme < 0 && ((lp && lstrcmpW((LPCWSTR)lp, L"ImmersiveColorSet") == 0) || wp == SPI_SETHIGHCONTRAST)) apply_theme(); break;   // Windows' mode changed
        case WM_SYSCOLORCHANGE: apply_theme(); break;
        case WM_ACTIVATE: {                              // back from another window: the focus where it was
            static HWND focus = nullptr; if (LOWORD(wp) == WA_INACTIVE) focus = GetFocus(); else if (focus && IsChild(w, focus) && IsWindowVisible(focus) && IsWindowEnabled(focus)) { SetFocus(focus); return 0; } break; }
        case WM_ERASEBKGND: return 1;                    // WM_PAINT covers all of it
        case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(w, &ps); paint(dc); EndPaint(w, &ps); return 0; }
        case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: SetBkMode((HDC)wp, TRANSPARENT); return (LRESULT)g_back;
        case WM_NOTIFY: if (((NMHDR*)lp)->code == NM_CUSTOMDRAW) return draw_control((NMCUSTOMDRAW*)lp); break;
        case WM_COMMAND: {
            const int id = LOWORD(wp); if (id == IDCANCEL) { SendMessageW(w, WM_CLOSE, 0, 0); return 0; }
            if (HIWORD(wp) != BN_CLICKED || id < kNav) return 0;
            if (id < kNav + (int)kPages.size()) { go_to(id - kNav); return 0; }
            if (id < kApps) { changed(); return 0; }
            if (g_measuring || g_trial) { MessageBeep(MB_ICONWARNING); return 0; }
            switch (id) {
                case kApps: open_apps(); changed(); return 0;
                case kMemory: manage_memory(); return 0;
                case kClear: clear_memory(); return 0;
                case kClearEnglish: clear_english(); return 0;
                case kMeasure: measure(); return 0;
                case kLicenses: open_licenses(); return 0;
                case kProject: open_project(); return 0;
            }
            return 0; }
        case WM_CLOSE: if (g_measuring) { MessageBeep(MB_ICONWARNING); return 0; } restart_engine(); DestroyWindow(w); return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}
// Ctrl+Tab and Ctrl+Page Down, Ctrl+Shift+Tab and Ctrl+Page Up: the next page, the one before
bool page_key(const MSG& m) {
    if (m.message != WM_KEYDOWN || GetKeyState(VK_CONTROL) >= 0 || (m.wParam != VK_TAB && m.wParam != VK_NEXT && m.wParam != VK_PRIOR)) return false;
    const int n = (int)kPages.size(), step = m.wParam == VK_PRIOR || (m.wParam == VK_TAB && GetKeyState(VK_SHIFT) < 0) ? n - 1 : 1;
    go_to((g_page + step) % n); SetFocus(item(kNav + g_page)); return true;
}
void save_picture(HWND w, const wchar_t* path) {
    RECT r; GetWindowRect(w, &r); const int W = r.right - r.left, H = r.bottom - r.top;
    HDC sdc = GetDC(nullptr), dc = CreateCompatibleDC(sdc); HBITMAP bmp = CreateCompatibleBitmap(sdc, W, H); HGDIOBJ old = SelectObject(dc, bmp);
    PrintWindow(w, dc, PW_RENDERFULLCONTENT);
    BITMAPINFOHEADER bi{sizeof bi, W, -H, 1, 32, BI_RGB}; std::vector<BYTE> px((size_t)W * H * 4);
    GetDIBits(dc, bmp, 0, H, px.data(), (BITMAPINFO*)&bi, DIB_RGB_COLORS);
    BITMAPFILEHEADER fh{0x4D42, (DWORD)(sizeof fh + sizeof bi + px.size()), 0, 0, sizeof fh + sizeof bi};
    FILE* f = nullptr; if (_wfopen_s(&f, path, L"wb") == 0) { fwrite(&fh, sizeof fh, 1, f); fwrite(&bi, sizeof bi, 1, f); fwrite(px.data(), 1, px.size(), f); fclose(f); }
    SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc); ReleaseDC(nullptr, sdc);
}
}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    // To check the window without one on anyone's desktop, and without touching the settings in use or the engine (g_trial):
    // --bmp FILE light|dark [1-9 [sentence|off|on|focus|150]... | apps | memory [FILE]]: a picture of a page, drawn off screen; sentence:
    //   with 整句直出 on, off: with 英文補完 off, on: with ㄣㄥ and 顯示卡 chosen, focus: as the keyboard's focus shows, 150: on a screen at 150%; apps: 排除的程式; memory:
    //   管理個人記憶, of FILE instead of the user's own
    // --try KEY: the window off screen, for a test to work it with messages; its settings are under HKCU\KEY
    int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const wchar_t* bmp_path = argc >= 4 && lstrcmpW(argv[1], L"--bmp") == 0 ? argv[2] : nullptr; const bool trying = argc >= 3 && lstrcmpW(argv[1], L"--try") == 0;
    g_trial = bmp_path || trying; const wchar_t* what = bmp_path && argc >= 5 ? argv[4] : L"";
    if (bmp_path) g_force_theme = lstrcmpW(argv[3], L"dark") == 0 ? 1 : 0;
    if (trying) { HKEY k = nullptr; if (RegCreateKeyExW(HKEY_CURRENT_USER, argv[2], 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &k, nullptr) != ERROR_SUCCESS || RegOverridePredefKey(HKEY_CURRENT_USER, k) != ERROR_SUCCESS) return 2; }
    // one window: a second launch brings the first forward
    HANDLE once = g_trial ? nullptr : CreateMutexW(nullptr, TRUE, L"Local\\AquaDuoSettings");
    if (once && GetLastError() == ERROR_ALREADY_EXISTS) { if (HWND h = FindWindowW(L"AquaDuoSettings", nullptr)) { ShowWindow(h, SW_RESTORE); SetForegroundWindow(h); } return 0; }
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_STANDARD_CLASSES}; InitCommonControlsEx(&icc); aqtsf::g_module = inst;
    g_saved = Settings::load(); g_skip = g_saved.english_skip;
    if (bmp_path) { if (*what >= L'1' && *what < L'1' + (int)kPages.size()) g_page = *what - L'1';
        for (int i = 5; i < argc; i++) { if (lstrcmpW(argv[i], L"sentence") == 0) g_saved.sentence_preedit = true; if (lstrcmpW(argv[i], L"off") == 0) g_saved.english_completion = 0; if (lstrcmpW(argv[i], L"on") == 0) { g_saved.fuzzy_en_eng = true; g_saved.compute_device = aqtip::kComputeGpu; } } }
    WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = proc; wc.hInstance = inst; wc.lpszClassName = g_trial ? L"AquaDuoSettingsTrial" : L"AquaDuoSettings"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)); wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    RegisterClassExW(&wc);
    HWND w = CreateWindowExW(WS_EX_CONTROLPARENT | (g_trial ? WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE : 0), wc.lpszClassName, L"AquaDuo 設定", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
                             g_trial ? -32000 : CW_USEDEFAULT, g_trial ? -32000 : CW_USEDEFAULT, 400, 400, nullptr, nullptr, inst, nullptr);
    if (!w) return 1;
    if (bmp_path) {
        for (int i = 5; i < argc; i++) if (lstrcmpW(argv[i], L"150") == 0) { const RECT at{-32000, -32000, -31000, -31000}; SendMessageW(w, WM_DPICHANGED, MAKEWPARAM(144, 144), (LPARAM)&at); }
        for (int i = 5; i < argc; i++) if (lstrcmpW(argv[i], L"focus") == 0) for (auto& r : kPages[g_page].rows) if (r.id) { SendMessageW(w, WM_CHANGEUISTATE, MAKEWPARAM(UIS_CLEAR, UISF_HIDEFOCUS), 0); SetFocus(item(r.id + (r.options.empty() ? 0 : get(r, g_saved)))); break; }
        ShowWindow(w, SW_SHOWNOACTIVATE); UpdateWindow(w); HWND main = w;
        if (lstrcmpW(what, L"apps") == 0) { open_apps(true); w = g_apps; }
        if (lstrcmpW(what, L"memory") == 0) if (HWND h = open_memory_window({w, g_dark, back_color(), text_color(), field_color(), argc >= 6 ? argv[5] : aqtip::memory_file_path(), nullptr}, true)) w = h;
        MSG m; for (int i = 0; i < 20; i++) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(10); }
        save_picture(w, bmp_path); DestroyWindow(main); return 0;
    }
    if (trying) ShowWindow(w, SW_SHOWNOACTIVATE); else { ShowWindow(w, show); SetForegroundWindow(w); }
    SetFocus(item(kNav));
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) { if (page_key(msg)) continue; if (!IsDialogMessageW(w, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); } }
    if (once) CloseHandle(once);
    return 0;
}
