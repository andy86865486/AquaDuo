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
void get_bool(const wchar_t* name, bool* b) { DWORD v; if (get(name, &v)) *b = v != 0; }
}  // namespace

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
    if (get(L"PunctuationStyle", &v) && v <= 1) s.punctuation_style = (int)v;
    get_bool(L"PunctuationCommit", &s.punctuation_commit); get_bool(L"SpacePaging", &s.space_paging); get_bool(L"RememberPunctuation", &s.remember_punctuation);
    get_bool(L"NumpadSelect", &s.numpad_select);
    if (get(L"EnglishCompletion", &v) && v <= 2) s.english_completion = (int)v;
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
    put(L"LexiconPriority", lexicon_priority); put(L"CandidateSize", (DWORD)candidate_size); put(L"CandidateTheme", (DWORD)candidate_theme);
    put(L"PunctuationStyle", (DWORD)punctuation_style); put(L"PunctuationCommit", punctuation_commit); put(L"SpacePaging", space_paging);
    put(L"RememberPunctuation", remember_punctuation); put(L"ComputeDevice", (DWORD)compute_device); put(L"NumpadSelect", numpad_select);
    put(L"EnglishCompletion", (DWORD)english_completion);
    RegCloseKey(k); return ok;
}

static const wchar_t kPunctMemoryKey[] = L"Software\\AquaType\\PunctuationMemory";
static std::wstring wide_ascii(const std::string& s) { return std::wstring(s.begin(), s.end()); }
std::wstring punctuation_memory(const std::string& key) {
    wchar_t buf[16]; DWORD n = sizeof buf;
    if (RegGetValueW(HKEY_CURRENT_USER, kPunctMemoryKey, wide_ascii(key).c_str(), RRF_RT_REG_SZ, nullptr, buf, &n) != ERROR_SUCCESS) return {};
    return buf;
}
bool apps_dark_mode() {
    HIGHCONTRASTW hc{sizeof hc};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON)) return false;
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
