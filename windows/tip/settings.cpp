#include "settings.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace aqtip {
namespace {
bool get(const wchar_t* name, DWORD* out) {
    DWORD v = 0, n = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, name, RRF_RT_REG_DWORD, nullptr, &v, &n) != ERROR_SUCCESS) return false;
    *out = v; return true;
}
// the lines of a REG_MULTI_SZ value; none when it is not there
std::optional<std::vector<std::wstring>> get_lines(const wchar_t* name) {
    DWORD n = 0; if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, name, RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &n) != ERROR_SUCCESS || n > (1 << 20)) return std::nullopt;
    std::wstring b(n / sizeof(wchar_t) + 2, L'\0'); n = (DWORD)(b.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, name, RRF_RT_REG_MULTI_SZ, nullptr, &b[0], &n) != ERROR_SUCCESS) return std::nullopt;
    std::vector<std::wstring> out; for (const wchar_t* p = b.c_str(); *p; p += wcslen(p) + 1) out.push_back(p);
    return out;
}
void get_bool(const wchar_t* name, bool* b) { DWORD v; if (get(name, &v)) *b = v != 0; }
}  // namespace

// Editors and terminals, where Tab indents or completes something else; Excel, where a word taken by mistake would change
// a cell unnoticed; and TeXworks.  By their programs' file names.
const std::vector<std::wstring>& Settings::skip_apps_default() {
    static const std::vector<std::wstring> list = {
        L"Code.exe", L"Code - Insiders.exe", L"VSCodium.exe", L"Cursor.exe", L"Windsurf.exe", L"Antigravity.exe", L"Antigravity IDE.exe", L"devenv.exe",
        L"idea64.exe", L"pycharm64.exe", L"webstorm64.exe", L"phpstorm64.exe", L"clion64.exe", L"rider64.exe", L"goland64.exe", L"rubymine64.exe", L"datagrip64.exe", L"dataspell64.exe", L"rustrover64.exe",
        L"studio64.exe", L"eclipse.exe", L"notepad++.exe", L"sublime_text.exe", L"texworks.exe",
        L"WindowsTerminal.exe", L"OpenConsole.exe", L"conhost.exe", L"cmd.exe", L"powershell.exe", L"pwsh.exe", L"powershell_ise.exe", L"mintty.exe", L"putty.exe", L"wezterm-gui.exe", L"alacritty.exe",
        L"EXCEL.EXE"};
    return list;
}
bool Settings::skips(const std::wstring& program) const {
    for (auto& s : skip_apps()) if (_wcsicmp(s.c_str(), program.c_str()) == 0) return true;
    return false;
}

Settings Settings::load() {
    Settings s;
    get_bool(L"SentencePreedit", &s.sentence_preedit); get_bool(L"StartEnglish", &s.start_english); get_bool(L"CapsLockEnglish", &s.caps_english);
    // the Shift keys: one value for each side; before there were two, one for both (kept, so a choice made then holds)
    bool both = true; get_bool(L"ShiftToggle", &both); s.shift_left = s.shift_right = both;
    get_bool(L"ShiftLeftToggle", &s.shift_left); get_bool(L"ShiftRightToggle", &s.shift_right);
    get_bool(L"InitialSymbol", &s.initial_symbol); get_bool(L"BopomofoCandidate", &s.bopomofo_candidate);
    get_bool(L"FuzzyEnEng", &s.fuzzy_en_eng); get_bool(L"FuzzyAnAng", &s.fuzzy_an_ang); get_bool(L"FuzzyRetroflex", &s.fuzzy_retroflex);
    get_bool(L"LexiconPriority", &s.lexicon_priority);
    DWORD v; if (get(L"ModeMemory", &v) && v <= 1) s.mode_memory = (int)v;
    if (get(L"CandidateSize", &v) && v <= 2) s.candidate_size = (int)v;
    if (get(L"CandidateTheme", &v) && v <= 2) s.candidate_theme = (int)v;
    if (get(L"WindowTheme", &v) && v <= 2) s.window_theme = (int)v;
    if (get(L"PunctuationStyle", &v) && v <= 1) s.punctuation_style = (int)v;
    get_bool(L"PunctuationCommit", &s.punctuation_commit); get_bool(L"SpacePaging", &s.space_paging); get_bool(L"RememberPunctuation", &s.remember_punctuation);
    get_bool(L"NumpadSelect", &s.numpad_select); get_bool(L"MixedTyping", &s.mixed_typing); get_bool(L"UnlearnedShield", &s.unlearned_shield);
    if (get(L"EnglishCompletion", &v) && v <= 2) s.english_completion = (int)v;
    if (get(L"EnglishAcceptKey", &v) && v <= 2) s.english_accept = (int)v;
    s.english_skip = get_lines(L"EnglishSkipApps");
    if (get(L"ComputeDevice", &v) && v <= 2) s.compute_device = (int)v;
    return s;
}

bool Settings::save() const {
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kSettingsKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return false;
    bool ok = true;
    auto put = [&](const wchar_t* name, DWORD v) { ok = RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&v, sizeof v) == ERROR_SUCCESS && ok; };
    put(L"SentencePreedit", sentence_preedit); put(L"StartEnglish", start_english); put(L"ModeMemory", (DWORD)mode_memory); put(L"CapsLockEnglish", caps_english);
    put(L"ShiftLeftToggle", shift_left); put(L"ShiftRightToggle", shift_right);
    put(L"ShiftToggle", shift_left || shift_right);   // for an older build reading the same key: it has one switch for both
    put(L"InitialSymbol", initial_symbol); put(L"BopomofoCandidate", bopomofo_candidate);
    put(L"FuzzyEnEng", fuzzy_en_eng); put(L"FuzzyAnAng", fuzzy_an_ang); put(L"FuzzyRetroflex", fuzzy_retroflex);
    put(L"LexiconPriority", lexicon_priority); put(L"CandidateSize", (DWORD)candidate_size); put(L"CandidateTheme", (DWORD)candidate_theme); put(L"WindowTheme", (DWORD)window_theme);
    put(L"PunctuationStyle", (DWORD)punctuation_style); put(L"PunctuationCommit", punctuation_commit); put(L"SpacePaging", space_paging);
    put(L"RememberPunctuation", remember_punctuation); put(L"ComputeDevice", (DWORD)compute_device); put(L"NumpadSelect", numpad_select); put(L"MixedTyping", mixed_typing); put(L"UnlearnedShield", unlearned_shield);
    put(L"EnglishCompletion", (DWORD)english_completion); put(L"EnglishAcceptKey", (DWORD)english_accept);
    if (english_skip) {
        std::wstring b; for (auto& s : *english_skip) if (!s.empty()) { b += s; b += L'\0'; } if (b.empty()) b += L'\0'; b += L'\0';
        ok = RegSetValueExW(k, L"EnglishSkipApps", 0, REG_MULTI_SZ, (const BYTE*)b.data(), (DWORD)(b.size() * sizeof(wchar_t))) == ERROR_SUCCESS && ok;
    } else { const LSTATUS e = RegDeleteValueW(k, L"EnglishSkipApps"); ok = (e == ERROR_SUCCESS || e == ERROR_FILE_NOT_FOUND) && ok; }
    RegCloseKey(k); return ok;
}

static const wchar_t kPunctMemoryKey[] = L"Software\\AquaDuo\\PunctuationMemory";
static std::wstring wide_ascii(const std::string& s) { return std::wstring(s.begin(), s.end()); }
std::wstring punctuation_memory(const std::string& key) {
    wchar_t buf[16]; DWORD n = sizeof buf;
    if (RegGetValueW(HKEY_CURRENT_USER, kPunctMemoryKey, wide_ascii(key).c_str(), RRF_RT_REG_SZ, nullptr, buf, &n) != ERROR_SUCCESS) return {};
    return buf;
}
static bool high_contrast() { HIGHCONTRASTW hc{sizeof hc}; return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON); }
bool dark_theme(int theme) { return theme == 2 ? apps_dark_mode() : theme == 1 && !high_contrast(); }
bool apps_dark_mode() {
    if (high_contrast()) return false;
    DWORD v = 1, n = sizeof v;
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &n) == ERROR_SUCCESS && v == 0;
}

std::string Settings::fuzzy_pairs() const {
    std::string p;
    auto add = [&](const char* pairs) { if (!p.empty()) p += ' '; p += pairs; };
    if (fuzzy_en_eng) add("p/");                  // ㄣ ㄥ
    if (fuzzy_an_ang) add("0;");                  // ㄢ ㄤ
    if (fuzzy_retroflex) add("5y th gn");         // ㄓㄗ ㄔㄘ ㄕㄙ
    return p.empty() ? "0" : p;                   // "0": none
}

}  // namespace aqtip
