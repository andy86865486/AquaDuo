#include "composer.h"
#include "english_typing.h"
#include <algorithm>
#include <utility>
#include <cstdio>
#include <map>
#include <set>
#include <nlohmann/json.hpp>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>

namespace aqtip {
using json = nlohmann::json;
#ifdef AQTIP_TRACE                             // what is typed, to stderr: for a build of one's own, never in one that is installed
#define TR(...) do { std::fprintf(stderr, __VA_ARGS__); std::fflush(stderr); } while (0)
#else
#define TR(...) do { } while (0)
#endif

namespace {
const char* kRawKeys = "1qaz2wsxedcrfv5tgbyhnujm8ik,9ol.0p;/- 6347";
bool is_tone(char c) { return c == ' ' || c == '6' || c == '3' || c == '4' || c == '7'; }
constexpr size_t kKeyCap = 190, kMaxSentenceChars = 120;
constexpr int kMaxCandidates = 63, kPanelLines = 9;

std::wstring widen(const std::string& s) {
    if (s.empty()) return {}; int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0'); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w;
}
std::string narrow(const std::wstring& w) {
    if (w.empty()) return {}; int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0'); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr); return s;
}
std::vector<char32_t> code_points(const std::wstring& w) {
    std::vector<char32_t> o; for (size_t i = 0; i < w.size(); i++) { char32_t c = w[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < w.size()) { c = 0x10000 + ((c - 0xD800) << 10) + (w[i + 1] - 0xDC00); i++; } o.push_back(c); }
    return o;
}
bool is_han(char32_t v) {
    return (v >= 0x3400 && v <= 0x4DBF) || (v >= 0x4E00 && v <= 0x9FFF) || (v >= 0xF900 && v <= 0xFAFF) || (v >= 0x20000 && v <= 0x2A6DF)
        || (v >= 0x2A700 && v <= 0x2EBEF) || (v >= 0x2F800 && v <= 0x2FA1F) || (v >= 0x30000 && v <= 0x323AF);
}
std::wstring from_cp(char32_t v) {
    std::wstring w; if (v >= 0x10000) { v -= 0x10000; w += (wchar_t)(0xD800 + (v >> 10)); w += (wchar_t)(0xDC00 + (v & 0x3FF)); } else w += (wchar_t)v; return w;
}
std::wstring pieces_text(const std::vector<std::pair<std::string, std::string>>& pieces) { std::wstring t; for (auto& [pt, pk] : pieces) t += widen(pt); return t; }
bool all_han(const std::wstring& t) { auto c = code_points(t); return !c.empty() && std::all_of(c.begin(), c.end(), is_han); }
bool any_han(const std::wstring& t) { auto c = code_points(t); return std::any_of(c.begin(), c.end(), is_han); }
std::string base64(const std::string& b) {
    static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; std::string o; size_t i = 0;
    for (; i + 3 <= b.size(); i += 3) { uint32_t v = ((uint8_t)b[i] << 16) | ((uint8_t)b[i + 1] << 8) | (uint8_t)b[i + 2]; o += T[v >> 18]; o += T[(v >> 12) & 63]; o += T[(v >> 6) & 63]; o += T[v & 63]; }
    if (b.size() - i == 1) { uint32_t v = (uint8_t)b[i] << 16; o += T[v >> 18]; o += T[(v >> 12) & 63]; o += "=="; }
    else if (b.size() - i == 2) { uint32_t v = ((uint8_t)b[i] << 16) | ((uint8_t)b[i + 1] << 8); o += T[v >> 18]; o += T[(v >> 12) & 63]; o += T[(v >> 6) & 63]; o += '='; }
    return o;
}
// SHA-256 (FIPS 180-4), small and self-contained: the text service is loaded into every app and keeps its imports few
std::string sha256_hex(const std::string& msg) {
    static const uint32_t K[64] = {0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::string m = msg; const uint64_t bits = (uint64_t)msg.size() * 8; m += (char)0x80; while (m.size() % 64 != 56) m += (char)0; for (int i = 7; i >= 0; i--) m += (char)((bits >> (i * 8)) & 0xFF);
    auto rotr = [](uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    for (size_t off = 0; off < m.size(); off += 64) {
        uint32_t w[64]; for (int i = 0; i < 16; i++) w[i] = ((uint8_t)m[off + 4 * i] << 24) | ((uint8_t)m[off + 4 * i + 1] << 16) | ((uint8_t)m[off + 4 * i + 2] << 8) | (uint8_t)m[off + 4 * i + 3];
        for (int i = 16; i < 64; i++) { uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10); w[i] = w[i - 16] + s0 + w[i - 7] + s1; }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; i++) { uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25), ch = (e & f) ^ (~e & g), t1 = hh + S1 + ch + K[i] + w[i];
            uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22), mj = (a & b) ^ (a & c) ^ (b & c), t2 = S0 + mj; hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2; }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    static const char* X = "0123456789abcdef"; std::string o; for (uint32_t v : h) for (int i = 28; i >= 0; i -= 4) o += X[(v >> i) & 15]; return o;
}
std::string new_uuid() {
    GUID g; CoCreateGuid(&g); char b[40];
    sprintf_s(b, "%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
    return b;
}
int64_t unix_now() { FILETIME ft; GetSystemTimeAsFileTime(&ft); return (int64_t)((((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 10000000ULL - 11644473600ULL); }
}  // namespace

bool Composer::is_raw_key(char c) { return c && std::strchr(kRawKeys, c) != nullptr; }

char Composer::key_char(uint32_t vk) {
    if (vk >= '0' && vk <= '9') return (char)vk;
    if (vk >= 'A' && vk <= 'Z') return (char)(vk - 'A' + 'a');
    switch (vk) {
        case VK_SPACE: return ' '; case VK_OEM_1: return ';'; case VK_OEM_PLUS: return '='; case VK_OEM_COMMA: return ',';
        case VK_OEM_MINUS: return '-'; case VK_OEM_PERIOD: return '.'; case VK_OEM_2: return '/'; case VK_OEM_3: return '`';
        case VK_OEM_4: return '['; case VK_OEM_5: return '\\'; case VK_OEM_6: return ']'; case VK_OEM_7: return '\'';
        default: return 0;
    }
}
char Composer::numpad_char(uint32_t vk) {
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return (char)('0' + (vk - VK_NUMPAD0));
    switch (vk) { case VK_MULTIPLY: return '*'; case VK_ADD: return '+'; case VK_SUBTRACT: return '-'; case VK_DECIMAL: return '.'; case VK_DIVIDE: return '/'; default: return 0; }
}
int Composer::numpad_digit(uint32_t vk) { return vk >= VK_NUMPAD1 && vk <= VK_NUMPAD9 ? (int)(vk - VK_NUMPAD0) : 0; }
static char shifted(char c) {
    static const std::map<char, char> m = {{'1','!'},{'2','@'},{'3','#'},{'4','$'},{'5','%'},{'6','^'},{'7','&'},{'8','*'},{'9','('},{'0',')'},{'-','_'},{'=','+'},
        {'[','{'},{']','}'},{'\\','|'},{';',':'},{'\'','"'},{',','<'},{'.','>'},{'/','?'},{'`','~'}};
    auto it = m.find(c); return it == m.end() ? (char)std::toupper((unsigned char)c) : it->second;
}

std::wstring Composer::echo(const std::string& raw) {
    static const std::map<char, wchar_t> sym = {
        {'1',L'ㄅ'},{'q',L'ㄆ'},{'a',L'ㄇ'},{'z',L'ㄈ'},{'2',L'ㄉ'},{'w',L'ㄊ'},{'s',L'ㄋ'},{'x',L'ㄌ'},{'e',L'ㄍ'},{'d',L'ㄎ'},{'c',L'ㄏ'},
        {'r',L'ㄐ'},{'f',L'ㄑ'},{'v',L'ㄒ'},{'5',L'ㄓ'},{'t',L'ㄔ'},{'g',L'ㄕ'},{'b',L'ㄖ'},{'y',L'ㄗ'},{'h',L'ㄘ'},{'n',L'ㄙ'},
        {'u',L'ㄧ'},{'j',L'ㄨ'},{'m',L'ㄩ'},{'8',L'ㄚ'},{'i',L'ㄛ'},{'k',L'ㄜ'},{',',L'ㄝ'},{'9',L'ㄞ'},{'o',L'ㄟ'},{'l',L'ㄠ'},{'.',L'ㄡ'},
        {'0',L'ㄢ'},{'p',L'ㄣ'},{';',L'ㄤ'},{'/',L'ㄥ'},{'-',L'ㄦ'},{' ',L'ˉ'},{'6',L'ˊ'},{'3',L'ˇ'},{'4',L'ˋ'},{'7',L'˙'}};
    std::wstring o;
    for (char c : raw) { auto it = sym.find(c); if (it != sym.end()) o += it->second; if (is_tone(c)) o += L' '; }
    while (!o.empty() && o.back() == L' ') o.pop_back();
    return o;
}
std::wstring Composer::bopomofo_text(const std::string& raw) {
    std::wstring o = echo(raw);
    o.erase(std::remove_if(o.begin(), o.end(), [](wchar_t c) { return c == L' ' || c == L'ˉ'; }), o.end());
    return o;
}

Composer::Composer(Host& host, EngineLink& engine) : host_(host), engine_(engine), client_id_(new_uuid()) { pick_client_id_ = client_id_ + "-pick"; }

void Composer::begin_seq() { seq_++; }

// ---------------------------------------------------------------- keys
// Ctrl itself, pressed before the key it goes with: nothing yet.  (Taken as a shortcut, it committed the composition
// before Microsoft Bopomofo's Ctrl+/ or Ctrl+` could leave it alone.)
static bool is_ctrl_itself(uint32_t vk) { return vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL; }
bool Composer::for_windows(const Key& k) { return k.win || k.vk == VK_SNAPSHOT || k.vk == VK_LWIN || k.vk == VK_RWIN; }

bool Composer::wants(const Key& k) const {
    const bool comp = composing(); const char c = key_char(k.vk);
    if (is_ctrl_itself(k.vk) || for_windows(k)) return false;
    if (k.ctrl || k.alt)                                                  // commit (or edit) the composition before the chord reaches the app
        return comp || (k.ctrl && !k.alt && !ascii_mode() && windows_punctuation() && windows_ctrl_symbol(k));   // ... or type Microsoft Bopomofo's punctuation
    if (comp && !sentence_mode()) return true;                            // English typed while composing joins the composition (spec §4)
    if (ascii_mode()) return false;
    if (comp) return true;                                                // while composing every key is ours to route
    if (k.vk == VK_RETURN && !k.shift && pressed_while_waiting(k)) return true;
    if (k.caps && settings_.caps_english) return false;
    if (!c || c == ' ') return false;                                    // a space with nothing composed is a space
    if (k.shift && k.vk >= 'A' && k.vk <= 'Z') return false;
    if (windows_punctuation()) return !k.shift && is_raw_key(c);         // the plain [ ] \ ' = ` and Shift+symbols are half width: the app types them itself
    if (k.shift) return true;                                             // shifted punctuation
    return is_raw_key(c) || c == '`' || c == '=' || c == '[' || c == ']' || c == '\\' || c == '\'';
}

Result Composer::key(const Key& k) {
    const Result r = key_inner(k); ask_mixed(); update_suggestion(); return r;
}
Result Composer::key_inner(const Key& k) {
    pump();
    if (!composing()) sentence_latched_ = settings_.sentence_preedit;
    const bool comp = composing(); const char c = key_char(k.vk);
    if (is_ctrl_itself(k.vk) || for_windows(k)) return Result::Pass;
    if (!sentence_mode()) return clause_key(k);
    // 整句直出 from here on (spec §6: as it was)
    if (k.ctrl || k.alt) {
        if (k.ctrl && !k.alt && !ascii_mode() && windows_punctuation()) {     // Microsoft Bopomofo's Ctrl keys (spec §2)
            if (const wchar_t* sym = windows_ctrl_symbol(k)) return type_punctuation(sym);
            if (comp && windows_ctrl_swallowed(k)) return Result::Eaten;       // nothing happens, the composition stays
        }
        if (!comp) return Result::Pass;
        if (k.alt && !k.ctrl && k.vk == VK_BACK) { clear_composition(); return Result::Eaten; }
        if (k.ctrl && !k.alt && (k.vk == VK_BACK || k.vk == 'H')) { backspace(); return Result::Eaten; }
        commit_whole(/*remember=*/false); return Result::Pass;                 // a shortcut ends the composition; what it committed is not learned
    }
    if (ascii_mode()) return Result::Pass;
    // An Enter pressed while the last Enter waited for its answer: that one committed the composition, this one is a
    // repeat, not a new line (in a chat it would send the message).  AquaType drops it the same way.
    if (!comp && k.vk == VK_RETURN && !k.shift && pressed_while_waiting(k)) { waited_to_ = 0; return Result::Eaten; }
    // CapsLock on = English, as AquaType and Microsoft Bopomofo do; a setting can make it ignored instead.
    if (k.caps && settings_.caps_english && c && c != ' ') { if (comp) commit_whole(); return Result::Pass; }

    if (comp && sentence_mode()) { bool handled = false; const Result r = sentence_key(k, c, &handled); if (handled) return r; }
    if (comp) switch (k.vk) {
        case VK_BACK: backspace(); return Result::Eaten;
        case VK_DELETE: return Result::Eaten;
        case VK_ESCAPE: clear_composition(); return Result::Eaten;
        case VK_TAB: if (!k.shift && !cands_.empty() && panel_raw_ == raw_) { const int g = cands_[highlighted_].group; int i = highlighted_ + 1;
                         while (i < (int)cands_.size() && cands_[i].group == g) i++; move(i < (int)cands_.size() ? i : 0); }
                     return Result::Eaten;
        case VK_DOWN: if (panel_raw_ == raw_) move(highlighted_ + 1); return Result::Eaten;
        case VK_UP: if (panel_raw_ == raw_) move(highlighted_ - 1); return Result::Eaten;
        case VK_RIGHT: case VK_NEXT: page(true); return Result::Eaten;
        case VK_LEFT: case VK_PRIOR: page(false); return Result::Eaten;
        case VK_HOME: if (panel_raw_ == raw_) move(0); return Result::Eaten;
        case VK_END: if (panel_raw_ == raw_) move((int)cands_.size() - 1); return Result::Eaten;
        case VK_RETURN:
            if (k.shift) { commit_whole(); return Result::Pass; }
            if (waiting_for_current()) wait_for_answer(commit_wait_ms(raw_.size()));
            if (sentence_mode() || !(panel_raw_ == raw_ && !cands_.empty()) || !commit_highlighted()) commit_whole();
            return Result::Eaten;
        default: break;
    }
    if (k.shift && k.vk >= 'A' && k.vk <= 'Z') {                         // a capital, typed as it is; the mode stays Chinese (as Microsoft Bopomofo)
        if (comp) commit_whole(); return Result::Pass;
    }
    if (c && !k.shift && is_raw_key(c)) {
        if (c == ' ' && !comp) return Result::Pass;
        // An initial that is no syllable on its own (ㄅ…ㄒ), then Space: the symbol itself, for writing bopomofo
        if (c == ' ' && settings_.initial_symbol && raw_.size() == 1 && std::strchr("1qaz2wsxedcrfv", raw_[0])) { commit_bopomofo(); return Result::Eaten; }
        if (c == ' ' && is_tone(raw_.back())) {
            // The syllable already has its tone.  AquaType swallows the Space (an extra syllable would turn 注意 into 注意阿,
            // and confirming would commit a first sentence that is often not the one meant); 整句直出 confirms, as
            // Microsoft Bopomofo does.  空白鍵翻頁: the next page, as in Microsoft Bopomofo's list.
            if (!sentence_mode()) { if (settings_.space_paging) page(true); return Result::Eaten; }
            if (waiting_for_current()) wait_for_answer(commit_wait_ms(raw_.size()));
            commit_whole();
            return Result::Eaten;
        }
        if (raw_.size() >= kKeyCap && !is_tone(c)) { host_.beep(); return Result::Eaten; }
        begin_seq(); caret_ = -1; set_raw(raw_ + c); return Result::Eaten;   // typed keys go at the end
    }
    if (c) return punctuation(k, c);
    if (comp) { commit_whole(); return Result::Pass; }                    // F-keys, the numeric keypad, ...: the composition goes first
    return Result::Pass;
}

const wchar_t* Composer::windows_ctrl_symbol(const Key& k) {
    switch (key_char(k.vk)) {
        case '\'': return k.shift ? nullptr : L"、";
        case ',': return k.shift ? nullptr : L"，";
        case '.': return k.shift ? nullptr : L"。";
        case ';': return k.shift ? L"：" : L"；";
        case '[': return k.shift ? L"｛" : L"【";
        case ']': return k.shift ? L"｝" : L"】";
        case '/': return k.shift ? L"？" : nullptr;
        case '1': return k.shift ? L"！" : nullptr;
        default: return nullptr;
    }
}
bool Composer::windows_ctrl_swallowed(const Key& k) {
    const char c = key_char(k.vk);
    if (!k.shift) return c == '`' || c == '/';
    return c == '`' || c == '=' || c == '\\' || c == '\'' || c == ',' || c == '.' || (c >= '2' && c <= '8') || c == '0';
}

// The key a punctuation mark was typed with, as 記住上次選的標點 keeps it: the habit (each has its own keys), Ctrl, Shift, the key
static std::string punct_key_id(bool windows, const Key& k, char c) {
    std::string id = windows ? "w:" : "m:"; if (k.ctrl) id += 'C'; if (k.shift) id += 'S'; id += c; return id;
}
Result Composer::punctuation(const Key& k, char c) {
    const char p = k.shift ? shifted(c) : c; std::wstring sym;
    if (windows_punctuation()) {                                          // half width, the key's own character (spec §2)
        if (p < 0x21 || p > 0x7E) { if (!sentence_mode() && composing()) return Result::Eaten; if (composing()) commit_whole(); return Result::Pass; }   // Shift+Space: the composition stays
        if (!composing()) return Result::Pass;
        return type_punctuation(std::wstring(1, (wchar_t)p), punct_key_id(true, k, c));
    }
    std::string id = punct_key_id(false, k, c);
    switch (p) {
        case '`': sym = L"·"; break; case '=': sym = L"＝"; break; case '[': sym = L"「"; break; case ']': sym = L"」"; break; case '\\': sym = L"、"; break;
        case '{': sym = L"『"; break; case '}': sym = L"』"; break; case '<': sym = L"，"; break; case '>': sym = L"。"; break;
        case '\'': sym = single_quote_open_ ? L"’" : L"‘"; single_quote_open_ = !single_quote_open_; id.clear(); break;   // the quotes alternate: not remembered
        case '"': sym = double_quote_open_ ? L"”" : L"“"; double_quote_open_ = !double_quote_open_; id.clear(); break;
        default: if (p >= 0x21 && p <= 0x7E) sym = std::wstring(1, (wchar_t)(p + 0xFEE0)); break;      // full width
    }
    return type_punctuation(sym, id);
}
// 整句直出: the composition goes first, then the symbol (as on the Mac).  Otherwise (spec §4): 打標點時自動送出 sends the
// composition with a sentence's end; every other mark joins the composition after the part in focus.
Result Composer::type_punctuation(const std::wstring& typed, const std::string& key) {
    if (sentence_mode()) {
        if (composing()) commit_whole();
        if (typed.empty()) return Result::Pass;
        host_.commit(typed); return Result::Eaten;
    }
    if (typed.empty()) return composing() ? Result::Eaten : Result::Pass;   // Shift+Space and the like: nothing, the composition stays
    std::wstring sym = typed;
    if (settings_.remember_punctuation && !key.empty()) { const std::wstring m = host_.punctuation_memory(key); if (!m.empty() && host_.drawable(m)) sym = m; }
    const bool ends = settings_.punctuation_commit && sentence_end(sym);
    if (!composing() && ends) { host_.commit(sym); return Result::Eaten; }
    if (!ends && composing() && total_chars() >= kMaxChars) { host_.beep(); return Result::Eaten; }   // (a sentence's end sends, so it still goes)
    Seg p = new_seg(Seg::Punct); p.text = p.typed = sym; p.deflt = typed; p.key = key;
    insert_part(std::move(p));
    if (ends) commit_parts(focus_, true);                                 // up to the mark; the parts after the focus stay
    return Result::Eaten;
}

bool Composer::sentence_end(const std::wstring& s) {
    return s == L"，" || s == L"。" || s == L"？" || s == L"！" || s == L"；" || s == L"‧" || s == L"," || s == L"." || s == L"?" || s == L"!" || s == L";";
}

// The kinds of punctuation, from Microsoft's help for New Phonetic (spec §4.1, 「Enter punctuations」); a pair of brackets
// is two kinds, the opening and the closing.
static const wchar_t* const kPunctKinds[] = {
    L"‧ 。 ﹒ ． ·", L"﹐ ﹑ ， 、", L"﹕ ： ︰", L"； ﹔", L"？ ﹖", L"！ ﹗", L"‘ ′ ‵ ’", L"“ 〃 〝 〞 ”",
    L"﹙ （ ︵", L"﹚ ） ︶", L"﹛ ｛ ︷", L"﹜ ｝ ︸",
    L"『 【 〔 ︹ ︻ ﹁ ﹃ ﹝ 「", L"』 】 〕 ︺ ︼ ﹂ ﹄ ﹞ 」",
    L"《 ︽ ︿ ﹤ ＜ 〈", L"》 ︾ ﹀ ﹥ ＞ 〉",
    L"﹌ ～ ﹋", L"＄ ￠ ￡ ￥ ﹩ €", L"％ ﹪", L"＃ ﹟", L"＆ ﹠", L"※ ╳ ﹡ ＊ ×", L"⊙ ㊣ ﹫ ＠ ⊕", L"◎ ● ○",
    L"≠ ≡ ≦ ≧ ﹦ ＝ ≒", L"﹢ ＋ ±", L"↗ ↙ ∕", L"↘ ﹨ ＼ ↖", L"↓ ∣ ∥ ︱ ︳ ︴ ｜ ↑",
    L"ˍ ‐ ‑ ‥ … ← → ╴ ﹉ ﹊ ﹍ ﹎ ﹏ ﹣ － ＿ ￣ ¯",
};
static bool vertical_form(const std::wstring& s) { return s.size() == 1 && std::wcschr(L"︵︶︷︸︹︺︻︼︽︾︿﹀﹁﹂﹃﹄︰︱︳︴", s[0]) != nullptr; }
static std::vector<std::wstring> punct_kind(const std::wstring& sym) {
    for (const wchar_t* kind : kPunctKinds) {
        std::vector<std::wstring> all; std::wstring cur;
        for (const wchar_t* p = kind;; p++) { if (*p == L' ' || !*p) { if (!cur.empty()) all.push_back(cur); cur.clear(); if (!*p) break; } else cur += *p; }
        if (std::find(all.begin(), all.end(), sym) != all.end()) return all;
    }
    return {};
}
std::vector<std::wstring> Composer::punctuation_choices(const std::wstring& typed, const std::wstring& deflt) {
    std::vector<std::wstring> out;
    auto add = [&](const std::wstring& s) { if (!s.empty() && std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s); };
    add(typed); add(deflt);
    std::vector<std::wstring> kind = punct_kind(typed);
    if (kind.empty()) kind = punct_kind(deflt);
    if (kind.empty() && typed.size() == 1 && typed[0] >= 0x21 && typed[0] <= 0x7E) kind = punct_kind(std::wstring(1, (wchar_t)(typed[0] + 0xFEE0)));   // half width: the full width one's kind
    if (kind.empty() && typed.size() == 1 && typed[0] >= 0x21 && typed[0] <= 0x7E) add(std::wstring(1, (wchar_t)(typed[0] + 0xFEE0)));
    for (const auto& s : kind) if (!vertical_form(s)) add(s);
    for (const auto& s : kind) if (vertical_form(s)) add(s);
    return out;
}

// The keys of the last syllable of `raw` (which has no trailing Space): read from the start as initial, medial, final
// and tone, each at most once, as AquaType does - so a syllable typed without its tone before it is not taken along.
static size_t last_syllable_keys(const std::string& raw) {
    auto in = [](const char* set, char c) { return c && std::strchr(set, c) != nullptr; };
    size_t i = 0, start = 0;
    while (i < raw.size()) {
        start = i;
        if (is_tone(raw[i])) { i++; continue; }
        bool any = false;
        if (in("1qaz2wsxedcrfv5tgbyhn", raw[i])) { i++; any = true; }
        if (i < raw.size() && in("ujm", raw[i])) { i++; any = true; }
        if (i < raw.size() && in("8ik,9ol.0p;/-", raw[i])) { i++; any = true; }
        if (!any) i++;
        else if (i < raw.size() && is_tone(raw[i])) i++;
    }
    return raw.size() - start;
}

void Composer::backspace() {
    std::string r = raw_;
    if (!r.empty() && is_tone(r.back())) {                                // a whole syllable: its tone, its keys and a tone-1 Space
        while (!r.empty() && r.back() == ' ') r.pop_back();
        if (!r.empty()) r.erase(r.size() - std::max<size_t>(1, last_syllable_keys(r)));
    } else if (!r.empty()) r.pop_back();
    if (r.empty() || echo(r).empty()) { clear_composition(); return; }
    locks_.erase(locks_.lower_bound((int)segments(r).size()), locks_.end());
    begin_seq(); set_raw(r, /*preserve_panel=*/true);
}

void Composer::clear_composition() {
    reset_all();
    host_.set_preedit(L"");
}

void Composer::set_raw(const std::string& raw, bool preserve_panel) {
    raw_ = raw;
    if (raw_.empty()) { clear_composition(); return; }
    refresh_preedit();
    // The old panel stays up until the new answer arrives: after a Backspace as an interim answer for more keys; for a
    // longer input it is simply the last answer.  Neither can be committed (panel_raw_ != raw_).
    (void)preserve_panel;
    request(raw_);
}

// ---------------------------------------------------------------- the engine
void Composer::request(const std::string& raw) {
    if (in_flight_ && GetTickCount64() - in_flight_at_ > reply_timeout_ms(in_flight_raw_.size())) { in_flight_ = false; engine_unavailable_ = true; }   // a reply that never came
    // Keys typed while an answer is out go at once: the engine stops decoding the older keys of this client (the decoder
    // halts at its next step) and answers only the newest, so the answer when typing stops does not wait behind a stale one.
    send_request(raw);
}

void Composer::send_request(const std::string& raw) {
    if (context_seq_ != seq_) { context_ = clause_context(); context_seq_ = seq_; }   // captured once per generation, then frozen
    json j = {{"schema", "aquatype-ui-fallback-request/v1"}, {"client_id", client_id_}, {"client_generation", seq_}, {"raw_keys", raw}, {"raw_identity", base64(raw)},
              {"committed_context_utf8", context_}, {"context_identity", sha256_hex(context_)}, {"max_candidates", kMaxCandidates}};
    TR("[send] seq %llu raw %s\n", seq_, raw.c_str());
    question_ = j.dump() + "\n";
    if (!engine_.send(question_)) { TR("[send] failed\n"); engine_unavailable_ = true; return; }
    in_flight_ = true; in_flight_raw_ = raw; in_flight_seq_ = seq_; in_flight_at_ = GetTickCount64();
}

// ---------------------------------------------------------------- state every app shares (engine.cpp SharedState)
static const char kSharedSchema[] = "aquatype-ui-shared-state/v1";
static const char kForgetSchema[] = "aquatype-ui-personal-forget/v1";           // 「忘記」 (windows/engine/engine.cpp, contract::Forget)
static const char kEnglishSchema[] = "aquatype-ui-english/v1";                // 英文補完 (windows/engine/english.h)
void Composer::ask_shared_state() {
    if (!sharing_) return;
    const json j = {{"schema", kSharedSchema}, {"op", "get"}, {"client_id", client_id_}};
    if (engine_.send(j.dump() + "\n")) asking_ascii_ = true;
}
void Composer::share_ascii(bool ascii) {
    asking_ascii_ = false; shared_ascii_.reset();                      // an answer to a question asked before this choice is older than it
    if (!sharing_) return;
    engine_.send(json({{"schema", kSharedSchema}, {"op", "set"}, {"client_id", client_id_}, {"ascii", ascii}}).dump() + "\n");
}
void Composer::share_punctuation(const std::string& key, const std::wstring& sym) {
    if (!sharing_ || key.empty() || sym.empty()) return;
    engine_.send(json({{"schema", kSharedSchema}, {"op", "set"}, {"client_id", client_id_}, {"punctuation", {{key, narrow(sym)}}}}).dump() + "\n");
}

// The composition may be halfway through a change while it waits for an answer (leave_focus), so nothing may leave from here.
void Composer::handle_line(const std::string& line) {
    try { take_line(line); } catch (const std::exception&) { TR("[reply] not understood\n"); in_flight_ = false; engine_unavailable_ = true; }
}
void Composer::take_line(const std::string& line) {
    const json j = json::parse(line);
    if (!j.is_object() || !j.contains("schema") || !j["schema"].is_string()) return;
    const std::string schema = j["schema"];
    if (j.value("client_id", std::string()) == pick_client_id_) { handle_pick_line(line); return; }
    if (schema == kEnglishSchema && j.value("client_id", std::string()) == EnglishTyping::client) {
        if (j.value("op", std::string()) == "word") typed_answer_ = {j.value("seq", (uint64_t)0), widen(j.value("word", std::string()))};
        return;
    }
    if (j.value("client_id", std::string()) != client_id_) return;
    if (schema == kSharedSchema) {
        if (j.value("op", std::string()) != "state") return;
        if (j.contains("punctuation") && j["punctuation"].is_object()) {
            std::map<std::string, std::wstring> by_key;
            for (auto& [k, v] : j["punctuation"].items()) if (v.is_string()) by_key[k] = widen(v.get<std::string>());
            host_.shared_punctuation(by_key);
        }
        if (asking_ascii_ && j.contains("ascii")) shared_ascii_ = j["ascii"].is_boolean() ? (j["ascii"].get<bool>() ? 1 : 0) : -1;
        asking_ascii_ = false;
        return;
    }
    if (schema == kEnglishSchema && j.value("op", std::string()) == "mixed") {   // 中英混打: true of these letters whenever it comes
        const std::string kind = j.value("kind", std::string());
        mixed_[j.value("typed", std::string())] = {widen(j.value("word", std::string())), kind == "word" ? MixedAnswer::Word : kind == "offer" ? MixedAnswer::Offer : kind == "begins" ? MixedAnswer::Begins : kind == "split" ? MixedAnswer::Split : MixedAnswer::None, j.value("length", (size_t)0), j.value("free", false)};
        mixed_news_ = true; return;
    }
    if (schema == kEnglishSchema) {                                       // 英文補完: for the word as it is now, or it is too late
        if (j.value("op", std::string()) != "word" || j.value("seq", (uint64_t)0) != ask_seq_ || asked_.empty()) return;
        const std::wstring w = widen(j.value("word", std::string()));
        if (suggesting() && suggestion_[0].wtext == w) return;
        drop_suggestion(); suggestion_shown_ = false;
        if (w.size() > asked_.size()) { Candidate c; c.wtext = w; c.text = narrow(w); c.provenance = {"ENGLISH"}; suggestion_.push_back(std::move(c)); panel_version_++; }
        return;
    }
    if (schema == kForgetSchema) { memory_changed(j.value("event_id", std::string()), j.value("op", std::string()) == "forget", j.value("done", false)); return; }
    if (schema == "aquatype-ui-failure/v1") {
        if (!j.contains("event_id")) { in_flight_ = false; engine_unavailable_ = true; }
        return;
    }
    if (schema != "aquatype-ui-fallback-response/v1") return;                   // commit acks are not waited for
    const uint64_t gen = j.value("client_generation", (uint64_t)0); const std::string rraw = j.value("raw_keys", std::string());
    TR("[reply] gen %llu raw %s (current seq %llu raw %s)\n", gen, rraw.c_str(), seq_, raw_.c_str());
    if (in_flight_ && gen == in_flight_seq_ && rraw == in_flight_raw_) in_flight_ = false;
    engine_unavailable_ = false;
    const std::string path = j.value("visible_path", std::string());
    const bool decoder = path == "DECODER_V1";
    if (!decoder && path != "DETERMINISTIC_RIME_AQDS_PERSONAL_V1") return;
    const bool current = rraw == raw_ && gen == seq_ && published_seq_ != seq_;
    const bool interim = !current && !rraw.empty() && rraw.size() < raw_.size() && raw_.compare(0, rraw.size(), rraw) == 0 && panel_raw_ != raw_
                         && gen >= clause_floor_ && j.value("context_identity", std::string()) == sha256_hex(context_);
    if (current || interim) {
        std::vector<Candidate> cs; std::set<std::string> seen;
        static const std::set<std::string> all = {"G_DECODER_MEMORY", "G_DECODER_MODEL", "G_NATIVE_AQDS", "G_CHAR_TABLE"}, fallback = {"G_NATIVE_AQDS", "G_CHAR_TABLE"};
        for (auto& r : j.value("candidates", json::array())) {
            Candidate c; c.text = r.value("text_utf8", std::string()); c.wtext = widen(c.text);
            if (c.text.empty() || !all_han(c.wtext) || !host_.drawable(c.wtext)) continue;
            bool ok = true; for (auto& p : r.value("provenance", json::array())) { std::string s = p.get<std::string>(); if (!(decoder ? all : fallback).count(s)) ok = false; c.provenance.push_back(s); }
            if (!ok || c.provenance.empty()) continue;
            if (r.contains("consumed_keys") && r["consumed_keys"].is_number_integer()) { const int64_t n = r["consumed_keys"].get<int64_t>(); if (n < 1 || n > (int64_t)rraw.size()) continue; c.consumed = (int)n; }
            if (!seen.insert(c.text + "#" + (c.consumed ? std::to_string(*c.consumed) : "all")).second) continue;
            c.group = c.provenance[0] == "G_NATIVE_AQDS" ? 1 : c.provenance[0] == "G_CHAR_TABLE" ? 2 : 0;
            c.memory = std::find(c.provenance.begin(), c.provenance.end(), "G_DECODER_MEMORY") != c.provenance.end();
            cs.push_back(std::move(c)); if (cs.size() >= 512) break;
        }
        if (settings_.bopomofo_candidate) {                               // last, its own group: the bopomofo as typed
            Candidate b; b.wtext = bopomofo_text(rraw); b.text = narrow(b.wtext); b.provenance = {"BOPOMOFO"}; b.group = 3;
            if (!b.wtext.empty()) cs.push_back(std::move(b));
        }
        if (mixed() && !rraw.empty()) {
            if (is_tone(rraw.back())) { whole_raw_ = rraw; whole_ctx_ = context_; whole_cands_ = cs; }
            if (rraw.back() == ' ') {                                     // letters and Space: the English they spell, second in the list
                const Run r = run_of(rraw.substr(0, rraw.size() - 1)); const MixedAnswer* a = mixed_answer(r);
                const bool word = a && (a->kind == MixedAnswer::Offer || a->kind == MixedAnswer::Word);
                if (r.letters() && (word || r.typed().size() >= 4)) {   // (four letters are no syllable: they are offered even when no list has them)
                    Candidate e; e.wtext = word ? a->word : widen(r.typed()); e.text = narrow(e.wtext); e.provenance = {"ENGLISH"}; e.english = true;
                    cs.insert(cs.begin() + std::min<size_t>(1, cs.size()), std::move(e));
                }
            }
        }
        if (!cs.empty()) {
            cands_ = std::move(cs); panel_raw_ = rraw; highlighted_ = 0; if (current) published_seq_ = seq_; panel_version_++;
            if (current && !rehighlight_.empty()) {                       // a clause back in focus: its earlier pick highlighted again
                for (int i = 0; i < (int)cands_.size(); i++) if (!cands_[i].consumed && cands_[i].wtext == rehighlight_) { highlighted_ = i; break; }
                rehighlight_.clear();
            }
        }
    }
    // the next request: the newest keys typed while this one was out, or the current keys again when a commit renumbered them
    if (!in_flight_ && !raw_.empty()) {
        if (queued_raw_) { std::string q = *queued_raw_; queued_raw_.reset(); if (q == raw_) send_request(q); else if (published_seq_ != seq_) send_request(raw_); }
        else if (published_seq_ != seq_) send_request(raw_);
    }
}

bool Composer::pump() {
    // The engine was starting when these keys were typed (they show as bopomofo): ask now that it is there, rather than
    // leaving the candidates to the next key.
    const bool up = engine_.came_up();
    if (up && !raw_.empty() && engine_unavailable_ && !in_flight_) { TR("[engine] up, asking for %s\n", raw_.c_str()); engine_unavailable_ = false; send_request(raw_); }
    if (up) ask_shared_state();                                         // it was not there when the input method came on
    const size_t before = cands_.size(); const std::string praw = panel_raw_; const uint64_t pub = published_seq_, pv = panel_version_; std::string line; bool any = false;
    while (engine_.next_line(&line, 0)) { handle_line(line); any = true; }
    if (mixed_news_) { mixed_news_ = false; if (preedit_stale()) panel_version_++; update_suggestion(); }
    return any && (cands_.size() != before || panel_raw_ != praw || published_seq_ != pub || panel_version_ != pv);
}

bool Composer::waiting_for_current() const { return !raw_.empty() && !(panel_raw_ == raw_ && published_seq_ == seq_) && !engine_unavailable_ && waited_seq_ != seq_; }

void Composer::wait_for_answer(uint32_t ms) {
    TR("[wait] seq %llu raw %s in_flight %d queued %d for %u ms\n", seq_, raw_.c_str(), (int)in_flight_, (int)queued_raw_.has_value(), ms);
    waited_seq_ = seq_; waited_from_ = GetTickCount();
    if (!in_flight_ && !queued_raw_) send_request(raw_);
    const uint64_t deadline = GetTickCount64() + ms; std::string line; bool again = false;
    while (!(panel_raw_ == raw_ && published_seq_ == seq_) && !engine_unavailable_) {
        const uint64_t now = GetTickCount64(); if (now >= deadline) { engine_unavailable_ = true; in_flight_ = false; break; }
        if (engine_.next_line(&line, (uint32_t)(deadline - now))) { handle_line(line); continue; }
        // The connection ended before the answer: asked once more if an engine is there, and not waited for if none is.
        if (engine_.lost() && (std::exchange(again, true) || !engine_.send(question_))) { engine_unavailable_ = true; in_flight_ = false; }
    }
    waited_to_ = GetTickCount();
}

// ---------------------------------------------------------------- commits
// Enter or a click on the clause in focus: a candidate for its first keys only is fixed in the clause and the rest goes on
// being typed (it was committed to the document before there were separators to keep); one for all of them, everything goes.
bool Composer::commit_highlighted() {
    if (cands_.empty() || panel_raw_ != raw_ || highlighted_ < 0 || highlighted_ >= (int)cands_.size()) return false;
    const Candidate& c = cands_[highlighted_];
    if (c.english) { const std::wstring t = c.wtext + L" "; to_english(run_of(raw_.substr(0, raw_.size() - 1)), t); return true; }
    if (c.consumed && *c.consumed > 0 && *c.consumed < (int)raw_.size()) { fix_piece(); return true; }
    commit_all(true); return true;
}

void Composer::commit_whole(bool remember) {
    if (!composing()) return;
    if (!sentence_mode()) { settle_letters(); commit_all(remember); return; }               // each clause as picked, the separators between
    if (waiting_for_current()) wait_for_answer(commit_wait_ms(raw_.size()));
    const std::wstring t = sentence(); commit_text(t, raw_, remember && all_han(t));   // what is shown, picks included; bopomofo in it is not learned
}
// the bopomofo itself, which is never remembered
void Composer::commit_bopomofo() {
    const std::wstring e = bopomofo_text(raw_); reset_all();
    host_.commit(e);
}

void Composer::commit_text(const std::wstring& text, const std::string& keys, bool remember) {
    host_.commit(text);
    const std::string t = narrow(text);
    if (remember && !host_.secure_input()) {
        record(keys, t);
        if (!pieces_.empty()) {                                           // a sentence committed in pieces is also remembered whole
            std::string all_text, all_keys; for (auto& [pt, pk] : pieces_) { all_text += pt; all_keys += pk; } all_text += t; all_keys += keys;
            const size_t n = code_points(widen(all_text)).size();
            if (pieces_.size() + 1 >= 2 && n >= 2 && n <= kMaxSentenceChars && all_text.size() <= 256 && !all_keys.empty() && all_keys.size() <= 256) record(all_keys, all_text);
        }
    }
    reset_all();
}

void Composer::record(const std::string& keys, const std::string& text) {
    if (keys.empty() || text.empty() || !any_han(widen(text))) return;
    json j = {{"schema", "aquatype-ui-personal-commit/v1"}, {"client_id", client_id_}, {"event_id", new_uuid()}, {"client_generation", std::max<uint64_t>(1, seq_)},
              {"raw_keys", keys}, {"raw_identity", base64(keys)}, {"selected_text", text}, {"timestamp_unix_seconds", unix_now()}, {"count_delta", 1}};
    engine_.send(j.dump() + "\n");                                        // fire and forget: the ack is not waited for
}

// Only in the list the engine's candidates are in: 整句直出's own list and a punctuation's have no 「記憶」.
void Composer::toggle_memory(int index) {
    if (sentence_mode() || on_punct() || suggesting() || panel_raw_ != raw_ || index < 0 || index >= (int)cands_.size()) return;
    Candidate& c = cands_[index]; const bool restore = c.forgotten;
    if (c.forget_pending || !(c.memory || c.forgotten)) return;
    if (!restore) c.forget_id = new_uuid();
    json j = {{"schema", kForgetSchema}, {"op", restore ? "restore" : "forget"}, {"client_id", client_id_}, {"event_id", c.forget_id}};
    if (!restore) { j["raw_keys"] = panel_raw_; j["raw_identity"] = base64(panel_raw_); j["selected_text"] = c.text; }
    c.forget_pending = engine_.send(j.dump() + "\n");
}
void Composer::memory_changed(const std::string& id, bool forget, bool done) {
    if (id.empty()) return;
    auto set = [&](Candidate& c) { c.forget_pending = false; if (done) { c.memory = !forget; c.forgotten = forget; } };
    auto in = [&](std::vector<Candidate>& list) { for (int i = 0; i < (int)list.size(); i++) if (list[i].forget_id == id) { set(list[i]); return i; } return -1; };
    for (Seg& s : segs_) in(s.cands);                                      // the focus moved to another clause meanwhile
    const int i = in(cands_); if (i < 0) return;
    if (whole_raw_ == panel_raw_) for (Candidate& c : whole_cands_) if (c.text == cands_[i].text && c.consumed == cands_[i].consumed) { c = cands_[i]; break; }
    if (!done) return;
    // Enter must not send, and so remember again, what was just forgotten: the highlight goes to the first other row of
    // the page (so the list stays where it is), and back when it is undone.
    if (!forget) highlighted_ = i;
    else if (highlighted_ == i) for (int r : panel().rows) if (!cands_[r].forgotten && !cands_[r].english && cands_[r].group != 3) { highlighted_ = r; break; }
    panel_version_++;
}

// ---------------------------------------------------------------- the panel
std::vector<std::vector<int>> Composer::pages_of(const std::vector<Candidate>& list) const {
    std::vector<std::vector<int>> out; std::vector<int> cur; int lines = 0;
    for (int i = 0; i < (int)list.size(); i++) {
        const int need = std::max(1, (int)((code_points(list[i].wtext).size() + line_chars_ - 1) / line_chars_));
        if (!cur.empty() && lines + need > kPanelLines) { out.push_back(cur); cur.clear(); lines = 0; }
        cur.push_back(i); lines += need;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
int Composer::page_of(int index) const { auto ps = pages(); for (int p = 0; p < (int)ps.size(); p++) for (int i : ps[p]) if (i == index) return p; return 0; }
int Composer::page_row(int n) const {
    const PanelView v = panel();
    if (!v.cands || v.interim || n < 1 || n > (int)v.rows.size()) return -1;
    return v.rows[n - 1];
}
void Composer::move(int to) {
    if (sentence_mode()) { if (!pick_.empty()) { pick_hi_ = std::max(0, std::min((int)pick_.size() - 1, to)); panel_version_++; } return; }
    if (on_punct()) { replace_punct(to); return; }
    if (cands_.empty()) return; highlighted_ = std::max(0, std::min((int)cands_.size() - 1, to)); rehighlight_.clear(); }
void Composer::page(bool down) {
    if (sentence_mode()) {
        if (!choosing_ || pick_.empty()) return;
        auto ps = pages(); const int p = page_of(pick_hi_);
        if (down) { if (p + 1 < (int)ps.size()) pick_hi_ = ps[p + 1][0]; } else pick_hi_ = p > 0 ? ps[p - 1][0] : ps[0][0];
        panel_version_++; return;
    }
    if (on_punct()) {                                                     // the mark becomes the first of that page
        if (punct_cands_.empty()) return;
        auto ps = pages(); const int p = page_of(punct_hi_);
        if (down) { if (p + 1 < (int)ps.size()) replace_punct(ps[p + 1][0]); } else if (p > 0) replace_punct(ps[p - 1][0]);
        return;
    }
    rehighlight_.clear();
    if (cands_.empty() || panel_raw_ != raw_) return;
    auto ps = pages(); int p = page_of(highlighted_);
    if (down) { if (p + 1 < (int)ps.size()) highlighted_ = ps[p + 1][0]; }
    else if (p > 0) highlighted_ = ps[p - 1][0];                          // on the first page it stays where it is, as AquaType
}
PanelView Composer::panel() const {
    PanelView v;
    if (sentence_mode()) {
        if (!choosing_ || pick_.empty()) return v;
        v.cands = &pick_; v.highlighted = pick_hi_; auto ps = pages(); v.rows = ps[std::min((int)ps.size() - 1, page_of(pick_hi_))]; return v;
    }
    if (on_punct()) {
        if (punct_cands_.empty()) return v;
        v.cands = &punct_cands_; v.highlighted = punct_hi_; auto ps = pages(); v.rows = ps[std::min((int)ps.size() - 1, page_of(punct_hi_))]; return v;
    }
    if (suggesting()) { v.cands = &suggestion_; v.rows = {0}; v.suggestion = true; suggestion_shown_ = true; return v; }
    v.cands = &cands_; v.highlighted = highlighted_; v.interim = panel_raw_ != raw_;
    if (!cands_.empty()) { auto ps = pages(); v.rows = ps[std::min((int)ps.size() - 1, page_of(highlighted_))]; }
    return v;
}
void Composer::select(int index) {
    if (sentence_mode()) { pick(index); return; }
    if (on_punct()) { replace_punct(index); return; }                     // a click on a mark puts it in place; the composition stays
    if (suggesting()) { if (index == 0) take_suggestion(); return; }
    if (panel_raw_ != raw_ || index < 0 || index >= (int)cands_.size()) return; highlighted_ = index; commit_highlighted(); }

// ---------------------------------------------------------------- 整句直出
// The composition shows the sentence the engine ranks first, with the characters picked by hand kept in place; keys the
// engine has not answered yet show as bopomofo after it.  ← → move the caret over the characters, ↓ opens the
// candidates for the one at the caret: the characters the other sentences put there, then what the engine offers for
// that syllable alone (asked separately, with the sentence before it as context), then its bopomofo.  A pick holds its
// place while more keys are typed; the whole is committed with Enter, as Microsoft Bopomofo does.
std::vector<std::string> Composer::segments(const std::string& raw) {
    std::vector<std::string> s; std::string cur;
    for (char c : raw) { cur += c; if (is_tone(c)) { s.push_back(cur); cur.clear(); } }
    if (!cur.empty()) s.push_back(cur);
    return s;
}
const Candidate* Composer::best_whole() const {
    const Candidate* first = nullptr;
    for (const auto& c : cands_) {
        if (c.consumed || c.group == 3) continue;
        if (!first) first = &c;
        const auto cp = code_points(c.wtext); bool ok = true;
        for (const auto& [i, t] : locks_) { const auto lc = code_points(t); if (lc.size() == 1 && (i >= (int)cp.size() || cp[i] != lc[0])) { ok = false; break; } }
        if (ok) return &c;
    }
    return first;
}
static bool answered_prefix(const std::string& panel_raw, const std::string& raw) { return !panel_raw.empty() && panel_raw.size() <= raw.size() && raw.compare(0, panel_raw.size(), panel_raw) == 0; }
std::vector<std::wstring> Composer::slots() const {
    std::vector<std::wstring> out; size_t done = 0;
    if (answered_prefix(panel_raw_, raw_)) if (const Candidate* b = best_whole()) { for (char32_t v : code_points(b->wtext)) out.push_back(from_cp(v)); done = panel_raw_.size(); }
    for (const auto& [i, t] : locks_) if (i < (int)out.size()) out[i] = t;
    for (wchar_t ch : bopomofo_text(raw_.substr(done))) out.push_back(std::wstring(1, ch));
    return out;
}
int Composer::chinese_slots() const {
    if (!answered_prefix(panel_raw_, raw_)) return 0;
    const Candidate* b = best_whole(); return b ? (int)code_points(b->wtext).size() : 0;
}
std::wstring Composer::sentence() const { std::wstring t; for (auto& s : slots()) t += s; return t; }
int Composer::target() const { const int n = (int)slots().size(); if (n == 0) return 0; return std::min(caret_ < 0 ? n : caret_, n - 1); }
bool Composer::target_span(int* offset, int* length) const {
    if (!composing()) return false;
    if (!sentence_mode()) {                                               // the clause or punctuation in focus
        if (focus_ < 0 || focus_ >= (int)segs_.size()) return false;
        if (!asked_.empty() && at_english_end()) {                        // the word being typed, before its suggestion comes too
            int o = 0; for (int i = 0; i < focus_ - 1; i++) o += (int)segs_[i].text.size();
            const size_t at = word_start(segs_[focus_ - 1].text);
            *offset = o + (int)at; *length = (int)(segs_[focus_ - 1].text.size() - at); return true;
        }
        if (letters_shown()) {                                            // 中英混打: the letters
            const Run r = run_of(raw_); int o = 0; for (int i = 0; i < focus_; i++) o += (int)segs_[i].text.size();
            *offset = o + (int)(clause_text().size() - r.keys.size() - r.stem.size()); *length = (int)(r.keys.size() + r.stem.size()); return true;
        }
        int o = 0; for (int i = 0; i < focus_; i++) o += (int)segs_[i].text.size();
        const int n = segs_[focus_].kind == Seg::Clause ? (int)clause_text().size() : (int)segs_[focus_].text.size();
        if (n <= 0) return false;
        *offset = o; *length = n; return true;
    }
    const auto s = slots(); if (s.empty()) return false;
    const int k = std::min(choosing_ ? pick_k_ : target(), (int)s.size() - 1);
    int o = 0; for (int i = 0; i < k; i++) o += (int)s[i].size();
    *offset = o; *length = (int)s[k].size(); return true;
}
void Composer::refresh_preedit() {
    if (!composing()) return;
    if (on_clause()) drawn_ = clause_text(); else drawn_.clear();
    if (!sentence_mode()) {                                               // the clause in focus as bopomofo, every other part as it reads
        std::wstring t; int caret = -1, mark = -1, mark_len = 0;
        for (int i = 0; i < (int)segs_.size(); i++) {
            const int start = (int)t.size();
            if (i != focus_) { t += segs_[i].text; continue; }
            if (segs_[i].kind == Seg::Clause) { t += clause_text(); if (i + 1 < (int)segs_.size()) caret = (int)t.size(); }
            else { t += segs_[i].text; caret = start; mark = start; mark_len = (int)segs_[i].text.size(); }   // a mark in focus: the caret before it, the mark shown as chosen
        }
        if (segs_.empty()) t = echo(raw_);
        host_.set_preedit(t, caret, mark, mark_len); return;
    }
    const auto s = slots(); std::wstring t; int caret = -1;
    for (int i = 0; i < (int)s.size(); i++) { if (i == caret_) caret = (int)t.size(); t += s[i]; }
    host_.set_preedit(t, caret);
}
void Composer::open_pick() {
    const auto s = slots(); if (s.empty()) return;
    const int k = target(), n = chinese_slots();
    pick_.clear(); pick_hi_ = 0; pick_k_ = k; choosing_ = true; panel_version_++;
    std::set<std::wstring> seen;
    auto add = [&](const std::wstring& t, int group) { if (t.empty() || !seen.insert(t).second) return; Candidate c; c.wtext = t; c.text = narrow(t); c.group = group; c.provenance = {"PICK"}; pick_.push_back(std::move(c)); };
    add(s[k], 2);
    if (k < n) for (const auto& c : cands_) { if (c.consumed || c.group == 3) continue; const auto cp = code_points(c.wtext); if ((int)cp.size() == n) add(from_cp(cp[k]), 2); }
    pick_engine_from_ = (int)pick_.size(); pick_bopomofo_.clear();
    const auto segs = segments(panel_raw_);
    if (k < n && (int)segs.size() == n) {                                 // one syllable per character: the syllable can be asked about alone
        if (settings_.bopomofo_candidate) pick_bopomofo_ = bopomofo_text(segs[k]);
        std::wstring before = widen(context_); for (int i = 0; i < k; i++) before += s[i];
        if (before.size() > 256) before.erase(0, before.size() - 256);
        if (!before.empty() && before[0] >= 0xDC00 && before[0] <= 0xDFFF) before.erase(0, 1);
        const std::string ctx = narrow(before);
        json j = {{"schema", "aquatype-ui-fallback-request/v1"}, {"client_id", pick_client_id_}, {"client_generation", ++pick_gen_}, {"raw_keys", segs[k]}, {"raw_identity", base64(segs[k])},
                  {"committed_context_utf8", ctx}, {"context_identity", sha256_hex(ctx)}, {"max_candidates", kMaxCandidates}};
        engine_.send(j.dump() + "\n");
    }
    if (!pick_bopomofo_.empty()) add(pick_bopomofo_, 3);
}
void Composer::handle_pick_line(const std::string& line) {
    json j; try { j = json::parse(line); } catch (...) { return; }
    if (!choosing_ || j.value("schema", std::string()) != "aquatype-ui-fallback-response/v1" || j.value("client_generation", (uint64_t)0) != pick_gen_) return;
    std::vector<Candidate> more;
    for (auto& r : j.value("candidates", json::array())) {
        if (r.contains("consumed_keys") && r["consumed_keys"].is_number_integer()) continue;
        const std::wstring w = widen(r.value("text_utf8", std::string()));
        if (!all_han(w) || code_points(w).size() != 1) continue;
        auto same = [&](const Candidate& c) { return c.wtext == w; };
        if (std::any_of(pick_.begin(), pick_.end(), same) || std::any_of(more.begin(), more.end(), same)) continue;
        Candidate c; c.wtext = w; c.text = narrow(w); c.group = 2; c.provenance = {"PICK"}; more.push_back(std::move(c));
        if (more.size() >= 60) break;
    }
    if (more.empty()) return;
    const int at = std::max(0, std::min(pick_engine_from_, (int)pick_.size() - (pick_bopomofo_.empty() ? 0 : 1)));   // before the bopomofo
    pick_.insert(pick_.begin() + at, more.begin(), more.end()); pick_engine_from_ = at + (int)more.size();
    panel_version_++;
}
void Composer::pick(int index) {
    if (!choosing_ || index < 0 || index >= (int)pick_.size()) return;
    const int k = pick_k_; locks_[k] = pick_[index].wtext; close_pick(); panel_version_++;
    const int n = (int)slots().size(); caret_ = k + 1 >= n ? -1 : k + 1;  // on to the next character, as Microsoft Bopomofo does
    refresh_preedit();
}
void Composer::delete_before_caret() {
    const int c = caret_, n = chinese_slots(); const auto segs = segments(panel_raw_);
    if (c <= 0) return;
    if (c > n || (int)segs.size() != n) { host_.beep(); return; }
    std::string keep; for (int i = 0; i < n; i++) if (i != c - 1) keep += segs[i];
    const std::string r = keep + raw_.substr(panel_raw_.size());
    std::map<int, std::wstring> l; for (auto& [i, t] : locks_) { if (i < c - 1) l[i] = t; else if (i > c - 1) l[i - 1] = t; } locks_ = l;
    caret_ = c - 1;
    if (r.empty()) { clear_composition(); return; }
    // the shown sentence loses that character at once; the new answer replaces it
    std::vector<Candidate> cs;
    for (auto cd : cands_) { if (cd.consumed || cd.group == 3) continue; auto cp = code_points(cd.wtext); if ((int)cp.size() != n) continue;
        cp.erase(cp.begin() + (c - 1)); std::wstring w; for (char32_t v : cp) w += from_cp(v); cd.wtext = w; cd.text = narrow(w); cs.push_back(std::move(cd)); }
    cands_ = std::move(cs); panel_raw_ = cands_.empty() ? std::string() : keep;
    begin_seq(); set_raw(r);
}
Result Composer::sentence_key(const Key& k, char, bool* handled) {
    *handled = true;
    if (choosing_) {
        switch (k.vk) {
            case VK_DOWN: move(pick_hi_ + 1); return Result::Eaten;
            case VK_UP: move(pick_hi_ - 1); return Result::Eaten;
            case VK_NEXT: page(true); return Result::Eaten;
            case VK_PRIOR: page(false); return Result::Eaten;
            case VK_RETURN: case VK_SPACE: pick(pick_hi_); return Result::Eaten;
            case VK_ESCAPE: case VK_BACK: close_pick(); panel_version_++; return Result::Eaten;
            case VK_LEFT: case VK_RIGHT: case VK_HOME: case VK_END: close_pick(); panel_version_++; break;   // the list closes, the caret moves
            default: {
                // While the list is open the digits pick, as in Microsoft Bopomofo: the n-th on this page (the panel
                // numbers the whole list, so on the second page 1 picks the one shown as 10), from the main row or the
                // numeric keypad.  The keypad's 0 and + - * / . are any other key.  A page without an n-th: nothing.
                const int n = k.vk >= '1' && k.vk <= '9' && !k.shift ? (int)(k.vk - '0') : numpad_digit(k.vk);
                if (n) { const int i = page_row(n); if (i >= 0) pick(i); return Result::Eaten; }
                close_pick(); panel_version_++; *handled = false; return Result::Pass;   // any other key does what it always does
            }
        }
    }
    const int n = (int)slots().size(), c0 = caret_ < 0 ? n : caret_;
    switch (k.vk) {
        case VK_LEFT: caret_ = std::max(0, c0 - 1); refresh_preedit(); return Result::Eaten;
        case VK_RIGHT: caret_ = c0 + 1 >= n ? -1 : c0 + 1; refresh_preedit(); return Result::Eaten;
        case VK_HOME: caret_ = 0; refresh_preedit(); return Result::Eaten;
        case VK_END: caret_ = -1; refresh_preedit(); return Result::Eaten;
        case VK_DOWN: if (waiting_for_current()) wait_for_answer(commit_wait_ms(raw_.size())); open_pick(); refresh_preedit(); return Result::Eaten;
        case VK_UP: case VK_TAB: case VK_NEXT: case VK_PRIOR: return Result::Eaten;
        case VK_BACK: if (c0 < n) { delete_before_caret(); return Result::Eaten; } break;   // at the end: the last syllable, as always
        default: break;
    }
    *handled = false; return Result::Pass;
}

// ---------------------------------------------------------------- clauses and separators (spec §3-§5)
// The composition is a row of parts: clauses (keys, shown as bopomofo while in focus and as the Chinese picked for them
// otherwise) and separators (punctuation, English).  The focus is on a clause or a punctuation mark, never on English,
// or on a place between parts where the next keys go: an empty clause, which goes away as soon as the focus does.
// ← → stop on each clause and mark, after each mark, before everything and after everything.  The clause in focus is
// decoded on its own, with the document and every part before it as its context; it lives in raw_ / pieces_ / cands_
// and is written back to segs_ when the focus leaves it.  Clauses side by side stay apart: they are never joined.
static std::string drop_last_syllable(std::string r) {                    // Backspace: a whole syllable (its tone, keys and a tone-1 Space), or the last key
    if (!r.empty() && is_tone(r.back())) {
        while (!r.empty() && r.back() == ' ') r.pop_back();
        if (!r.empty()) r.erase(r.size() - std::max<size_t>(1, last_syllable_keys(r)));
    } else if (!r.empty()) r.pop_back();
    return r;
}

int Composer::index_of(uint64_t id) const { for (int i = 0; i < (int)segs_.size(); i++) if (segs_[i].id == id) return i; return -1; }
Seg Composer::new_seg(Seg::Kind kind) { Seg s; s.kind = kind; s.id = next_id_++; return s; }
void Composer::start_clause() { segs_.push_back(new_seg(Seg::Clause)); enter((int)segs_.size() - 1); }

std::string Composer::clause_context() const {
    std::wstring w = host_.secret_input() ? std::wstring() : widen(host_.context_before_caret());   // a password field's text stays in the app
    if (!sentence_mode()) { for (int i = 0; i < focus_ && i < (int)segs_.size(); i++) w += segs_[i].text; w += pieces_text(pieces_); }
    if (w.size() > 256) w.erase(0, w.size() - 256);
    if (!w.empty() && w[0] >= 0xDC00 && w[0] <= 0xDFFF) w.erase(0, 1); // never start inside a surrogate pair
    std::string s = narrow(w);
    while (s.size() > 768) { w.erase(0, (w[0] >= 0xD800 && w[0] <= 0xDBFF) ? 2 : 1); s = narrow(w); }
    return s;
}

int Composer::whole_pick() const {
    if (raw_.empty() || panel_raw_ != raw_ || cands_.empty()) return -1;
    auto whole = [&](int i) { return !cands_[i].english && (!cands_[i].consumed || *cands_[i].consumed >= (int)raw_.size()); };
    if (highlighted_ >= 0 && highlighted_ < (int)cands_.size() && whole(highlighted_)) return highlighted_;
    for (int i = 0; i < (int)cands_.size(); i++) if (whole(i)) return i;
    return -1;
}

void Composer::drop_clause_state() {
    raw_.clear(); pieces_.clear(); cands_.clear(); panel_raw_.clear(); highlighted_ = 0; queued_raw_.reset(); rehighlight_.clear();
    begin_seq(); clause_floor_ = seq_; panel_version_++; chinese_from_.reset();
}
void Composer::reset_all() {
    mixed_.clear(); undo_.part = 0; chinese_from_.reset(); whole_raw_.clear(); whole_cands_.clear();
    raw_.clear(); panel_raw_.clear(); cands_.clear(); highlighted_ = 0; pieces_.clear(); queued_raw_.reset(); begin_seq(); clause_floor_ = seq_;
    drop_suggestion(); asked_.clear(); closed_part_ = 0;
    caret_ = -1; locks_.clear(); close_pick(); segs_.clear(); focus_ = -1; punct_cands_.clear(); punct_hi_ = 0; rehighlight_.clear(); panel_version_++;
}

void Composer::leave_focus() {
    const int i = focus_; focus_ = -1;
    if (i < 0 || i >= (int)segs_.size()) return;
    Seg& s = segs_[i];
    if (s.kind == Seg::Punct) { punct_cands_.clear(); punct_hi_ = 0; panel_version_++; return; }
    if (s.kind != Seg::Clause) return;
    if (raw_.empty() && pieces_.empty()) {                                // an empty clause goes; English on both sides of it becomes one
        segs_.erase(segs_.begin() + i);
        if (i > 0 && i < (int)segs_.size() && segs_[i - 1].kind == Seg::English && segs_[i].kind == Seg::English) { segs_[i - 1].text += segs_[i].text; segs_.erase(segs_.begin() + i); }
        drop_clause_state(); return;
    }
    if (waiting_for_current()) wait_for_answer(commit_wait_ms(raw_.size()));
    s.raw = raw_; s.pieces = pieces_; s.cands = cands_; s.cands_raw = panel_raw_; s.cands_ctx = context_; s.chosen.clear(); s.han = false;
    if (!raw_.empty()) {
        const int p = whole_pick();
        if (p >= 0) { s.chosen = cands_[p].wtext; s.han = cands_[p].group != 3; }
        else s.chosen = bopomofo_text(raw_);                                // no answer covers it (no engine): the bopomofo, never learned
    }
    s.text = pieces_text(pieces_) + s.chosen;
    drop_clause_state();
}

void Composer::enter(int i) {
    focus_ = i; Seg& s = segs_[i];
    if (s.kind == Seg::Punct) { open_punct_list(); refresh_preedit(); return; }
    raw_ = s.raw; pieces_ = s.pieces; cands_ = s.cands; panel_raw_ = s.cands_raw; highlighted_ = 0; queued_raw_.reset();
    begin_seq(); clause_floor_ = seq_; rehighlight_ = s.chosen; panel_version_++;
    if (!raw_.empty()) {
        // its earlier pick is highlighted again; the candidates are asked for again when what is before it changed
        for (int k = 0; k < (int)cands_.size(); k++) if (!cands_[k].consumed && cands_[k].wtext == rehighlight_) { highlighted_ = k; break; }
        const std::string ctx = clause_context();
        if (panel_raw_ == raw_ && !cands_.empty() && ctx == s.cands_ctx) { context_ = ctx; context_seq_ = seq_; published_seq_ = seq_; rehighlight_.clear(); }
        else request(raw_);
    }
    refresh_preedit();
}

int Composer::total_chars() const {
    int n = 0;
    for (int i = 0; i < (int)segs_.size(); i++)
        if (i == focus_ && segs_[i].kind == Seg::Clause) n += (int)code_points(pieces_text(pieces_)).size() + (int)segments(raw_).size();
        else n += (int)code_points(segs_[i].text).size();
    return n;
}

void Composer::insert_part(Seg s) {
    settle_letters();
    if (segs_.empty()) { segs_.push_back(std::move(s)); start_clause(); return; }
    if (on_empty_clause()) { segs_.insert(segs_.begin() + focus_, std::move(s)); focus_++; refresh_preedit(); return; }   // before the empty clause, which keeps the focus
    const uint64_t id = segs_[focus_].id; leave_focus();
    const int at = index_of(id) + 1;
    segs_.insert(segs_.begin() + at, std::move(s)); segs_.insert(segs_.begin() + at + 1, new_seg(Seg::Clause)); enter(at + 1);
}

void Composer::type_english(wchar_t ch) {
    settle_letters();
    if (total_chars() >= kMaxChars) { host_.beep(); return; }
    if (on_empty_clause() && focus_ > 0 && segs_[focus_ - 1].kind == Seg::English) { segs_[focus_ - 1].text += ch; refresh_preedit(); return; }
    Seg e = new_seg(Seg::English); e.text = std::wstring(1, ch); insert_part(std::move(e));
}

// ---- 英文補完 (spec §9.1).  After each key: when the focus is right after English, the word at its end is asked about,
// and the engine's answer, a fraction of a millisecond later, reaches the panel as candidates do.  No key waits for it.
// A word already suggested stays up while what is typed still fits it, so the panel does not blink at every letter.
static bool ascii_letter(wchar_t c) { return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z'); }
static bool in_word(wchar_t c) { return ascii_letter(c) || (c >= L'0' && c <= L'9') || c == L'.' || c == L'-' || c == L'_' || c == L'\'' || c == L'@' || c == L'+'; }
static wchar_t lower(wchar_t c) { return c >= L'A' && c <= L'Z' ? (wchar_t)(c + 32) : c; }
// one run of word characters: a + joins only in an address (a+b@c.tw; the numeric keypad's + between two words does not)
static size_t after_plus(const std::wstring& run) { const size_t p = run.find(L'@') == std::wstring::npos ? run.rfind(L'+') : std::wstring::npos; return p == std::wstring::npos ? 0 : p + 1; }
size_t Composer::word_start(const std::wstring& t) {
    size_t i = t.size(); while (i > 0 && in_word(t[i - 1])) i--;
    i += after_plus(t.substr(i));
    while (i < t.size() && !ascii_letter(t[i]) && !(t[i] >= L'0' && t[i] <= L'9')) i++;   // no word begins with a mark
    return i;
}
std::vector<std::string> Composer::english_words(const std::wstring& t) {
    std::vector<std::string> out;
    auto add = [&](std::wstring w) {
        while (!w.empty() && !ascii_letter(w.back()) && !(w.back() >= L'0' && w.back() <= L'9')) w.pop_back();   // a full stop ends the sentence, not the word
        w.erase(0, word_start(w));
        if (w.size() >= 3 && w.size() <= 64 && std::any_of(w.begin(), w.end(), ascii_letter)) out.push_back(narrow(w));
    };
    for (size_t i = 0; i < t.size();) {
        if (!in_word(t[i])) { i++; continue; }
        size_t e = i; while (e < t.size() && in_word(t[e])) e++;
        std::wstring run = t.substr(i, e - i); i = e;
        if (run.find(L'@') == std::wstring::npos) for (size_t p; (p = run.find(L'+')) != std::wstring::npos; run.erase(0, p + 1)) add(run.substr(0, p));
        add(run);
    }
    return out;
}
bool Composer::at_english_end() const {
    if (!on_empty_clause() || focus_ == 0 || segs_[focus_ - 1].kind != Seg::English) return false;
    return focus_ + 1 >= (int)segs_.size() || segs_[focus_ + 1].kind != Seg::English;      // (not in the middle of English)
}
void Composer::update_suggestion() {
    std::wstring word; uint64_t part = 0; size_t at = 0;
    if (settings_.english_completion && at_english_end() && !host_.secret_input()) {        // a password field: never
        const Seg& e = segs_[focus_ - 1]; at = word_start(e.text); word = e.text.substr(at); part = e.id;
    } else if (settings_.english_completion && letters_shown() && run_of(raw_).letters()) {                           // 中英混打: the letters typed so far
        const Run r = run_of(raw_); word = widen(r.typed()); part = segs_[focus_].id; at = r.from;
    }
    if (word.empty()) { drop_suggestion(); asked_.clear(); if (part == closed_part_ && at == closed_at_) closed_part_ = 0; return; }   // (deleted: another word begins here)
    if (word == asked_ && part == asked_part_ && at == asked_at_) return;                   // this key changed nothing here
    if (part == closed_part_ && at == closed_at_) return;
    asked_ = word; asked_part_ = part; asked_at_ = at; ask_seq_++;
    if (suggesting()) {
        const std::wstring& s = suggestion_[0].wtext;
        if (s.size() <= word.size() || !std::equal(word.begin(), word.end(), s.begin(), [](wchar_t a, wchar_t b) { return lower(a) == lower(b); })) drop_suggestion();
    }
    if (word.size() < 2 || word.size() > 64 || std::none_of(word.begin(), word.end(), ascii_letter)) { drop_suggestion(); return; }
    if (!engine_.send(json({{"schema", kEnglishSchema}, {"op", "complete"}, {"client_id", client_id_}, {"seq", ask_seq_}, {"typed", narrow(word)}}).dump() + "\n")) drop_suggestion();
}
void Composer::close_suggestion() {
    if (asked_.empty()) return;
    drop_suggestion(); ask_seq_++; closed_part_ = asked_part_; closed_at_ = asked_at_;      // (an answer on its way is not for anything)
}
void Composer::take_suggestion() {
    if (suggesting() && letters_shown() && run_of(raw_).letters()) {                                // 中英混打: English from here on
        const std::wstring w = suggestion_[0].wtext; drop_suggestion(); to_english(run_of(raw_), w);
        const Seg& e = segs_[focus_ - 1]; ask_seq_++; asked_ = w; asked_part_ = e.id; asked_at_ = word_start(e.text); return;
    }
    if (!suggesting() || !at_english_end()) return;
    Seg& e = segs_[focus_ - 1]; const size_t at = word_start(e.text); const std::wstring w = suggestion_[0].wtext;
    if (total_chars() + (int)(w.size() - (e.text.size() - at)) > kMaxChars) { host_.beep(); return; }
    e.text = e.text.substr(0, at) + w;
    drop_suggestion(); ask_seq_++; asked_ = w; asked_part_ = e.id; asked_at_ = at;          // the word is whole: nothing more until it changes
    refresh_preedit();
}

// ---- 中英混打 (spec §9.3): English typed on the bopomofo keys.  The letters since the last tone are asked about after each
// key, and the answer comes long before the next one.  Space after an exact word: the clause ends before the letters, they
// become English (the Space too, as typed), and the next keys go after them.  The decoder never knows: it goes on
// answering the keys as Chinese, and that answer is what ↓ brings back.
std::string Composer::Run::typed() const { return narrow(stem) + keys; }
bool Composer::Run::letters() const { return !keys.empty() && std::all_of(keys.begin(), keys.end(), [](char c) { return c >= 'a' && c <= 'z'; }); }
Composer::Run Composer::run_of(const std::string& raw) const {
    Run r; size_t i = raw.size(); while (i > 0 && !is_tone(raw[i - 1])) i--;
    r.from = i; r.keys = raw.substr(i);
    if (r.keys.size() > 64 || (!r.keys.empty() && !(r.keys[0] >= 'a' && r.keys[0] <= 'z'))) r.keys.clear();
    if (r.keys.empty()) return r;
    if (i == 0 && pieces_.empty() && focus_ > 0 && focus_ < (int)segs_.size() && segs_[focus_ - 1].kind == Seg::English) {   // Taipei: T with Shift, then the rest
        const std::wstring& t = segs_[focus_ - 1].text; size_t s = t.size(); while (s > 0 && ascii_letter(t[s - 1])) s--;
        if (t.size() - s <= 32) r.stem = t.substr(s);
    }
    return r;
}
size_t Composer::shown_letters() const {
    if (!mixed() || !on_clause() || raw_.empty()) return 0;
    const Run r = run_of(raw_); if (r.keys.empty() || (chinese_from_ && *chinese_from_ == r.from)) return 0;
    auto letters = [&](const Run& x) -> size_t {
        const MixedAnswer* a = mixed_answer(x); if (!a || !a->free) return 0;
        if (a->kind == MixedAnswer::Split) return a->length >= 3 && a->length > r.stem.size() ? a->length - r.stem.size() : 0;
        return a->kind == MixedAnswer::Word || a->kind == MixedAnswer::Begins ? x.keys.size() : 0;
    };
    if (mixed_answer(r)) return letters(r);
    Run before = r; before.keys.pop_back(); if (before.keys.empty()) return 0;   // the answer is on its way: as it was a key ago, not bopomofo for a moment
    const size_t n = letters(before); return n && n == before.keys.size() && r.letters() ? n + 1 : n;
}
std::wstring Composer::clause_text() const {
    const std::wstring p = pieces_text(pieces_);
    if (!letters_shown()) return p + echo(raw_);
    const Run r = run_of(raw_); const std::wstring b = echo(raw_.substr(0, r.from));
    const size_t n = shown_letters();
    return p + b + (b.empty() ? L"" : L" ") + widen(r.keys.substr(0, n)) + (n < r.keys.size() ? L" " + echo(r.keys.substr(n)) : L"");
}
void Composer::ask_mixed() {
    if (!mixed() || !on_clause() || raw_.empty()) return;
    const Run r = run_of(raw_); const std::string t = r.typed();
    if (r.keys.empty() || t.size() < 2 || mixed_answer(r)) return;
    engine_.send(json({{"schema", kEnglishSchema}, {"op", "mixed"}, {"client_id", client_id_}, {"typed", t}}).dump() + "\n");
}
const Composer::MixedAnswer* Composer::wait_mixed(const Run& r) {
    if (r.keys.empty() || r.typed().size() < 2) return nullptr;
    if (!mixed_answer(r)) engine_.send(json({{"schema", kEnglishSchema}, {"op", "mixed"}, {"client_id", client_id_}, {"typed", r.typed()}}).dump() + "\n");
    const uint64_t until = GetTickCount64() + 60; std::string line;       // it takes a fraction of a millisecond, the first one 30 (the lists are read)
    while (!mixed_answer(r) && !engine_unavailable_) {
        const uint64_t now = GetTickCount64(); if (now >= until) break;
        if (engine_.next_line(&line, (uint32_t)(until - now))) handle_line(line); else if (engine_.lost()) break;
    }
    return mixed_answer(r);
}
void Composer::to_english(const Run& r, const std::wstring& text, bool space) {   // space: made by the Space just typed, not in the keys yet
    const std::string raw = space ? raw_ + " " : raw_, before = raw_.substr(0, r.from); int i = focus_; uint64_t clause = 0;
    chinese_from_.reset();
    if (!before.empty() || !pieces_.empty()) {                            // the Chinese before the letters: a clause of its own, as it was answered
        clause = segs_[i].id; raw_ = before; rehighlight_.clear(); highlighted_ = 0; begin_seq(); clause_floor_ = seq_;
        if (!before.empty() && whole_raw_ == before && whole_ctx_ == context_) { cands_ = whole_cands_; panel_raw_ = before; context_seq_ = seq_; published_seq_ = seq_; }
        else { cands_.clear(); panel_raw_.clear(); if (!before.empty()) request(before); }
        leave_focus();
    } else { drop_clause_state(); segs_.erase(segs_.begin() + i); focus_ = -1; i--; }
    size_t at = 0;
    if (i >= 0 && segs_[i].kind == Seg::English) { std::wstring& t = segs_[i].text; t.erase(t.size() - r.stem.size()); at = t.size(); t += text; }
    else { Seg e = new_seg(Seg::English); e.text = text; i++; segs_.insert(segs_.begin() + i, std::move(e)); }
    undo_.part = segs_[i].id; undo_.before = clause; undo_.at = at; undo_.end = at + text.size(); undo_.from = r.from; undo_.raw = raw; undo_.stem = r.stem;
    segs_.insert(segs_.begin() + i + 1, new_seg(Seg::Clause)); enter(i + 1); panel_version_++;
}
void Composer::split_letters(const Run& r, const MixedAnswer& a) {
    const size_t n = a.length - r.stem.size(); const std::string rest = r.keys.substr(n); const std::wstring word = a.word;
    Run w = r; w.keys = r.keys.substr(0, n); to_english(w, word);
    set_raw(rest);
}
void Composer::settle_letters() {
    if (!mixed() || !on_clause() || raw_.empty()) return;
    const Run r = run_of(raw_); wait_mixed(r);                            // (typed faster than the answers come)
    const MixedAnswer* a = mixed_answer(r); if (!a || !letters_shown()) return;
    if (a->kind == MixedAnswer::Split) { split_letters(r, *a); return; }
    to_english(r, a->kind == MixedAnswer::Word ? a->word : widen(r.typed()));
}
bool Composer::back_to_chinese() {
    if (letters_shown()) { chinese_from_ = run_of(raw_).from; panel_version_++; refresh_preedit(); return true; }
    const int e = focus_ - 1;
    if (!on_empty_clause() || e < 0 || !undo_.part || segs_[e].id != undo_.part || segs_[e].text.size() != undo_.end) return false;
    segs_[e].text = segs_[e].text.substr(0, undo_.at) + undo_.stem;
    int i = undo_.before ? index_of(undo_.before) : e + 1; if (i < 0) return false;
    Seg& s = segs_[i]; s.raw = undo_.raw; s.chosen.clear(); s.cands.clear(); s.cands_raw.clear(); s.han = false;
    if (undo_.before) segs_.erase(segs_.begin() + focus_);                 // (the empty clause; the keys go back to the one before the English)
    if (segs_[e].text.empty()) { segs_.erase(segs_.begin() + e); if (i > e) i--; }
    undo_.part = 0; focus_ = -1; enter(i); chinese_from_ = undo_.from; refresh_preedit(); return true;
}

void Composer::open_punct_list() {
    punct_cands_.clear(); punct_hi_ = 0; panel_version_++;
    const Seg& s = segs_[focus_];
    for (const auto& t : punctuation_choices(s.typed, s.deflt)) {
        if (t != s.text && !host_.drawable(t)) continue;
        Candidate c; c.wtext = t; c.text = narrow(t); c.provenance = {"PUNCTUATION"}; punct_cands_.push_back(std::move(c));
    }
    bool shown = false;
    for (int k = 0; k < (int)punct_cands_.size(); k++) if (punct_cands_[k].wtext == s.text) { punct_hi_ = k; shown = true; }
    if (!shown) { Candidate c; c.wtext = s.text; c.text = narrow(s.text); c.provenance = {"PUNCTUATION"}; punct_cands_.insert(punct_cands_.begin(), std::move(c)); punct_hi_ = 0; }
}
void Composer::replace_punct(int to) {                                    // ↑ ↓ on a punctuation mark change it at once (spec §4.1)
    if (punct_cands_.empty()) return;
    to = std::max(0, std::min((int)punct_cands_.size() - 1, to));
    punct_hi_ = to; panel_version_++;
    Seg& s = segs_[focus_];
    if (s.text != punct_cands_[to].wtext) { s.text = punct_cands_[to].wtext; s.picked = true; refresh_preedit(); }
}

// The empty clause in focus after the part before it went: a clause before it takes over (its earlier pick highlighted);
// after a separator it stays where the next keys go.
void Composer::empty_clause_settles() {
    const int e = focus_;
    if (e > 0 && segs_[e - 1].kind == Seg::Clause) { focus_on(segs_[e - 1].id); return; }
    if (segs_.size() == 1) { clear_composition(); return; }
    refresh_preedit();
}

void Composer::clause_backspace() {
    if (on_punct()) { remove_punct(false); return; }
    if (!on_clause()) return;
    if (!raw_.empty()) {                                                  // the clause's last syllable (or key)
        std::string r = drop_last_syllable(raw_); if (echo(r).empty()) r.clear();
        rehighlight_.clear();
        if (!r.empty()) { begin_seq(); set_raw(r, /*preserve_panel=*/true); return; }
        raw_.clear(); cands_.clear(); panel_raw_.clear(); highlighted_ = 0; queued_raw_.reset(); begin_seq(); panel_version_++;
        if (pieces_.empty() && segs_.size() == 1) { clear_composition(); return; }
        refresh_preedit(); return;
    }
    if (!pieces_.empty()) {                                               // a part fixed by Enter: bopomofo again, its text highlighted
        const auto [pt, pk] = pieces_.back(); pieces_.pop_back();
        begin_seq(); clause_floor_ = seq_; rehighlight_ = widen(pt); cands_.clear(); panel_raw_.clear(); highlighted_ = 0; set_raw(pk); return;
    }
    // an empty clause: the punctuation or English letter before it goes
    const int e = focus_;
    if (e <= 0) { if (segs_.size() == 1) clear_composition(); return; }
    Seg& p = segs_[e - 1];
    if (p.kind == Seg::English) {
        auto cp = code_points(p.text); cp.pop_back(); p.text.clear(); for (char32_t v : cp) p.text += from_cp(v);
        if (!p.text.empty()) { refresh_preedit(); return; }
    }
    if (p.kind != Seg::Clause) { segs_.erase(segs_.begin() + e - 1); focus_ = e - 1; }
    empty_clause_settles();
}

// Backspace (forward false) or Delete on the punctuation in focus: it goes.  Backspace: a clause before it takes over;
// Delete, or no clause before: the focus stays where the mark was (the place after a mark is where ← → stop next).
void Composer::remove_punct(bool forward) {
    const int p = focus_; leave_focus(); segs_.erase(segs_.begin() + p);
    if (segs_.empty()) { clear_composition(); return; }
    if (!forward && p > 0 && segs_[p - 1].kind == Seg::Clause) { enter(p - 1); return; }
    segs_.insert(segs_.begin() + p, new_seg(Seg::Clause)); enter(p);
}

// Delete on a clause (or the empty place in focus): the mark right after it, or the first letter of English right after
// it.  A clause right after it stays as it is: clauses are never joined.
void Composer::clause_delete() {
    if (on_punct()) { remove_punct(true); return; }
    if (!on_clause()) return;
    const int i = focus_;
    if (i + 1 >= (int)segs_.size()) return;
    Seg& n = segs_[i + 1];
    if (n.kind == Seg::Punct) segs_.erase(segs_.begin() + i + 1);
    else if (n.kind == Seg::English) {
        auto cp = code_points(n.text); cp.erase(cp.begin()); n.text.clear(); for (char32_t v : cp) n.text += from_cp(v);
        if (n.text.empty()) segs_.erase(segs_.begin() + i + 1);
    } else return;
    refresh_preedit();
}

// Where ← → stop, as positions in the parts without the empty clause in focus: 2i+1 the part i (a clause or a mark),
// 2i the place before it.  The places that are stops: before everything, after each mark, and after everything when it
// ends with English.
std::vector<int> Composer::stops() const {
    std::vector<const Seg*> s;
    for (int j = 0; j < (int)segs_.size(); j++) if (!(j == focus_ && on_empty_clause())) s.push_back(&segs_[j]);
    std::vector<int> out{0};
    for (int i = 0; i < (int)s.size(); i++) {
        if (s[i]->kind == Seg::English) continue;
        out.push_back(2 * i + 1);
        if (s[i]->kind == Seg::Punct) out.push_back(2 * i + 2);
    }
    const int n = (int)s.size();
    if (n > 0 && s[n - 1]->kind == Seg::English) out.push_back(2 * n);
    return out;
}
int Composer::position() const { return on_empty_clause() ? 2 * focus_ : 2 * focus_ + 1; }   // only the part in focus can be an empty clause
void Composer::go_to(int pos) {
    const bool place = on_empty_clause(); const int e = focus_;
    if (pos == position()) return;
    // English on both sides of the empty clause left behind becomes one: every part after it moves back one
    const bool joins = place && e > 0 && e + 1 < (int)segs_.size() && segs_[e - 1].kind == Seg::English && segs_[e + 1].kind == Seg::English;
    leave_focus();
    int i = pos / 2; if (joins && i > e) i--;
    if (pos % 2 == 0) segs_.insert(segs_.begin() + i, new_seg(Seg::Clause));
    enter(i);
}
void Composer::move_cell(int dir) {                                       // ← →: the next stop that way; at either end they stay
    const auto s = stops(); const int at = position();
    if (dir > 0) { for (int p : s) if (p > at) { go_to(p); return; } }
    else for (int k = (int)s.size() - 1; k >= 0; k--) if (s[k] < at) { go_to(s[k]); return; }
}

void Composer::fix_piece() {
    const Candidate c = cands_[highlighted_];
    pieces_.push_back({c.text, raw_.substr(0, *c.consumed)});
    const std::string rest = raw_.substr(*c.consumed);
    panel_raw_.clear(); cands_.clear(); highlighted_ = 0; rehighlight_.clear(); begin_seq(); clause_floor_ = seq_; set_raw(rest);
}

void Composer::commit_all(bool remember) { leave_focus(); commit_parts((int)segs_.size(), remember); }

// The first n parts (the one in focus not among them) go into the document as one piece of text; each clause is
// remembered on its own (spec §5), a clause picked in parts also as a whole.  Punctuation and English are not.  The parts
// after them stay in the composition, the focus with them.
void Composer::commit_parts(int n, bool remember) {
    n = std::max(0, std::min(n, (int)segs_.size()));
    if (n < (int)segs_.size() && focus_ < n) { commit_all(remember); return; }   // (never: the focus is after them)
    const bool rest = n < (int)segs_.size() && !(segs_.size() == (size_t)n + 1 && on_empty_clause());   // more than the empty place in focus
    std::wstring t; for (int i = 0; i < n; i++) t += segs_[i].text;
    std::vector<std::pair<std::string, std::string>> learn; std::vector<std::pair<std::string, std::wstring>> punct;
    if (remember && !host_.secure_input())
        for (int i = 0; i < n; i++) {
            const Seg& s = segs_[i];
            if (s.kind != Seg::Clause) continue;
            for (auto& [pt, pk] : s.pieces) learn.push_back({pk, pt});
            if (!s.raw.empty() && s.han) learn.push_back({s.raw, narrow(s.chosen)});
            if (!s.pieces.empty() && (s.raw.empty() || s.han)) {
                std::string all_text, all_keys; for (auto& [pt, pk] : s.pieces) { all_text += pt; all_keys += pk; } all_text += narrow(s.chosen); all_keys += s.raw;
                const size_t chars = code_points(widen(all_text)).size(), parts = s.pieces.size() + (s.raw.empty() ? 0 : 1);
                if (parts >= 2 && chars >= 2 && chars <= kMaxSentenceChars && all_text.size() <= 256 && !all_keys.empty() && all_keys.size() <= 256) learn.push_back({all_keys, all_text});
            }
        }
    std::vector<std::string> english;                                     // 英文補完 learns the English words (spec §9.1)
    if (remember && (settings_.english_completion || settings_.mixed_typing) && !host_.secure_input() && !host_.secret_input())
        for (int i = 0; i < n; i++) if (segs_[i].kind == Seg::English) for (auto& w : english_words(segs_[i].text)) english.push_back(w);
    if (settings_.remember_punctuation)
        for (int i = 0; i < n; i++) if (segs_[i].kind == Seg::Punct && segs_[i].picked && !segs_[i].key.empty()) punct.push_back({segs_[i].key, segs_[i].text});
    if (rest) {                                                           // the document gets the first parts; the composition goes on after them
        segs_.erase(segs_.begin(), segs_.begin() + n); focus_ -= n; panel_version_++;
        if (!t.empty()) host_.commit(t);
        refresh_preedit();
    } else {
        reset_all();
        if (!t.empty()) host_.commit(t); else host_.set_preedit(L"");
    }
    for (auto& [k, x] : learn) record(k, x);
    if (!english.empty()) engine_.send(json({{"schema", kEnglishSchema}, {"op", "learn"}, {"client_id", client_id_}, {"words", english}}).dump() + "\n");
    for (auto& [k, x] : punct) { host_.remember_punctuation(k, x); share_punctuation(k, x); }   // this app at once; every app through the engine
}

Result Composer::clause_key(const Key& k) {
    const bool comp = composing(); const char c = key_char(k.vk);
    if (k.ctrl || k.alt) {
        if (comp && k.ctrl && !k.alt && k.vk == VK_SPACE) { if (ascii_mode()) close_suggestion(); ascii_global_ = !ascii_mode(); ascii_session_ = false; return Result::Eaten; }   // 中/英, the composition stays
        if (k.ctrl && !k.alt && !ascii_mode() && windows_punctuation()) {     // Microsoft Bopomofo's Ctrl keys (spec §2)
            if (const wchar_t* sym = windows_ctrl_symbol(k)) return type_punctuation(sym, punct_key_id(true, k, c));
            if (comp && windows_ctrl_swallowed(k)) return Result::Eaten;       // nothing happens, the composition stays
        }
        if (!comp) return Result::Pass;
        if (k.alt && !k.ctrl && k.vk == VK_BACK) { clear_composition(); return Result::Eaten; }
        if (k.ctrl && !k.alt && (k.vk == VK_BACK || k.vk == 'H')) { clause_backspace(); return Result::Eaten; }
        if (k.ctrl && !k.alt && (k.vk == VK_HOME || k.vk == VK_END)) settle_letters();
        if (k.ctrl && !k.alt && k.vk == VK_HOME) { go_to(stops().front()); return Result::Eaten; }   // before everything
        if (k.ctrl && !k.alt && k.vk == VK_END) { go_to(stops().back()); return Result::Eaten; }     // the last clause, or after everything
        commit_whole(/*remember=*/false); return Result::Pass;                 // a shortcut ends the composition; what it committed is not learned
    }
    // 英文補完: the keys that take or close the word suggested, only once the panel has shown it (an answer that came
    // together with this key was never seen).  Enter, Space and the rest do what they always do, to what was typed.  → takes
    // it at the composition's end, where it does nothing else; with more after the word it moves on, as always: most
    // suggestions are not the word meant (spec §9.1), and someone moving on would take one without wanting it.
    if (comp && suggesting() && suggestion_shown_) {
        const bool last = focus_ + 1 >= (int)segs_.size();
        if ((k.vk == VK_TAB || (k.vk == VK_RIGHT && last)) && !k.shift) { take_suggestion(); return Result::Eaten; }
        if (k.vk == VK_ESCAPE) { close_suggestion(); return Result::Eaten; }                   // the next Esc clears, as always
    }
    // 用數字小鍵盤選字 (off by default): while the list shows, the keypad's 1-9 pick the n-th candidate on the page shown
    // (as 整句直出's digits do; the panel keeps numbering the whole list), as a click on it does (a sentence or a part of
    // it, learned the same way; a punctuation mark's list: the mark changes).  Nothing to pick - the answer for the keys
    // typed has not come yet, or the page has no n-th - and the key does nothing: a digit put into the composition
    // instead is not what the person meant.  No list (the place after a mark or English): the digit joins, as below.
    if (const int n = numpad_digit(k.vk); n && comp && settings_.numpad_select && panel_visible() && !suggesting()) {
        if (const int i = page_row(n); i >= 0) select(i);
        return Result::Eaten;
    }
    if (const char d = numpad_char(k.vk)) {                                     // the numeric keypad joins the composition, as English does
        if (!comp) return Result::Pass;
        type_english((wchar_t)d); return Result::Eaten;
    }
    if (ascii_mode()) {
        if (!comp) return Result::Pass;
        if (c) {                                                                // English joins the composition (spec §4)
            wchar_t ch = (wchar_t)(k.shift ? shifted(c) : c);
            if (c >= 'a' && c <= 'z' && k.caps) ch = (wchar_t)(k.shift ? c : std::toupper((unsigned char)c));
            type_english(ch); return Result::Eaten;
        }
    } else {
        if (!comp && k.vk == VK_RETURN && !k.shift && pressed_while_waiting(k)) { waited_to_ = 0; return Result::Eaten; }   // a repeated Enter (see key())
        if (k.caps && settings_.caps_english && c && c != ' ') { if (comp) commit_whole(); return Result::Pass; }
    }
    if (comp && mixed() && !raw_.empty()) switch (k.vk) { case VK_DOWN: case VK_TAB: case VK_LEFT: case VK_RIGHT: case VK_RETURN: wait_mixed(run_of(raw_)); break; default: break; }
    if (comp && letters_shown()) switch (k.vk) {                                // 中英混打: letters show, and no list
        case VK_DOWN: back_to_chinese(); return Result::Eaten;
        case VK_TAB: case VK_UP: case VK_NEXT: case VK_PRIOR: case VK_HOME: case VK_END: return Result::Eaten;
        case VK_LEFT: case VK_RIGHT: case VK_RETURN: settle_letters(); break;
        default: break;
    }
    if (comp) switch (k.vk) {
        case VK_BACK: clause_backspace(); return Result::Eaten;
        case VK_DELETE: clause_delete(); return Result::Eaten;
        case VK_ESCAPE:                                                         // the last clause's bopomofo, else everything
            if (on_clause() && focus_ == (int)segs_.size() - 1 && !raw_.empty()) {
                if (segs_.size() == 1) { clear_composition(); return Result::Eaten; }
                drop_clause_state(); refresh_preedit(); return Result::Eaten;
            }
            clear_composition(); return Result::Eaten;
        case VK_TAB: if (!on_punct() && !k.shift && !cands_.empty() && panel_raw_ == raw_ && !raw_.empty()) { const int g = cands_[highlighted_].group; int i = highlighted_ + 1;
                         while (i < (int)cands_.size() && cands_[i].group == g) i++; move(i < (int)cands_.size() ? i : 0); }
                     return Result::Eaten;
        case VK_DOWN:
            if (on_empty_clause() && focus_ > 0 && segs_[focus_ - 1].kind == Seg::Punct) { focus_on(segs_[focus_ - 1].id); return Result::Eaten; }   // the mark just typed: its list
            if (back_to_chinese()) return Result::Eaten;                        // English just made of the keys: Chinese again, with its list
            if (on_punct()) replace_punct(punct_hi_ + 1); else if (panel_raw_ == raw_ && !raw_.empty()) move(highlighted_ + 1);
            return Result::Eaten;
        case VK_UP: if (on_punct()) replace_punct(punct_hi_ - 1); else if (panel_raw_ == raw_ && !raw_.empty()) move(highlighted_ - 1); return Result::Eaten;
        case VK_RIGHT: case VK_LEFT:
            if (segs_.size() > 1) move_cell(k.vk == VK_RIGHT ? 1 : -1); else page(k.vk == VK_RIGHT);   // one clause alone: the pages, as before
            return Result::Eaten;
        case VK_NEXT: page(true); return Result::Eaten;
        case VK_PRIOR: page(false); return Result::Eaten;
        case VK_HOME: if (on_punct()) replace_punct(0); else if (panel_raw_ == raw_) move(0); return Result::Eaten;
        case VK_END: if (on_punct()) replace_punct((int)punct_cands_.size() - 1); else if (panel_raw_ == raw_) move((int)cands_.size() - 1); return Result::Eaten;
        case VK_RETURN:
            if (k.shift) { commit_whole(); return Result::Pass; }
            if (on_clause() && !raw_.empty()) {
                if (waiting_for_current()) wait_for_answer(commit_wait_ms(raw_.size()));
                if (!commit_highlighted()) commit_whole();
            } else commit_whole();
            return Result::Eaten;
        default: break;
    }
    if (k.shift && k.vk >= 'A' && k.vk <= 'Z') {                          // a capital joins the composition; the mode stays Chinese (as Microsoft Bopomofo)
        if (!comp) return Result::Pass;
        type_english((wchar_t)k.vk); return Result::Eaten;
    }
    if (c && !k.shift && is_raw_key(c)) {
        if (c == ' ') {
            if (!comp) return Result::Pass;
            if (on_punct()) { if (settings_.space_paging) page(true); return Result::Eaten; }
            if (raw_.empty()) return Result::Eaten;                             // nothing to give a tone to
        }
        if (is_tone(c) && mixed() && on_clause()) {                             // 中英混打: letters that are a word, and Space; or a word and a whole syllable
            Run r = run_of(raw_);
            if (!r.keys.empty() && !(chinese_from_ && *chinese_from_ == r.from)) {
                if (c == ' ' && r.letters()) {
                    const MixedAnswer* a = wait_mixed(r);
                    if (a && a->kind == MixedAnswer::Word && total_chars() + (int)a->word.size() < kMaxChars) { const std::wstring t = a->word + L" "; to_english(r, t, true); return Result::Eaten; }
                }
                if (r.typed().size() >= 4) {                                    // (a syllable has three keys at most before its tone)
                    Run whole = r; whole.keys += c; const MixedAnswer* a = wait_mixed(whole);
                    if (a && a->kind == MixedAnswer::Split && a->length > r.stem.size() && a->length < r.typed().size()) split_letters(r, *a);   // the tone goes on below, to the syllable
                }
            }
        }
        if (!comp) start_clause();
        else if (on_punct()) {                                                  // a new clause after the mark
            const uint64_t id = segs_[focus_].id; leave_focus(); const int at = index_of(id) + 1;
            segs_.insert(segs_.begin() + at, new_seg(Seg::Clause)); enter(at);
        }
        // An initial that is no syllable on its own (ㄅ…ㄒ), then Space: the symbol itself, for writing bopomofo
        if (c == ' ' && settings_.initial_symbol && raw_.size() == 1 && pieces_.empty() && std::strchr("1qaz2wsxedcrfv", raw_[0])) {
            if (segs_.size() == 1) { commit_bopomofo(); return Result::Eaten; }
            const std::wstring sym = bopomofo_text(raw_); drop_clause_state();    // the clause becomes the symbol, kept like English
            Seg& s = segs_[focus_]; s.kind = Seg::English; s.text = sym; s.raw.clear();
            const int at = focus_ + 1; focus_ = -1; segs_.insert(segs_.begin() + at, new_seg(Seg::Clause)); enter(at);
            return Result::Eaten;
        }
        if (c == ' ' && is_tone(raw_.back())) {                                 // the syllable already has its tone (see key()); 空白鍵翻頁: the next page
            if (settings_.space_paging) page(true); return Result::Eaten;
        }
        if (raw_.size() >= kKeyCap && !is_tone(c)) { host_.beep(); return Result::Eaten; }
        if ((raw_.empty() || is_tone(raw_.back())) && total_chars() >= kMaxChars) { host_.beep(); return Result::Eaten; }   // a key that would begin one more character
        rehighlight_.clear(); begin_seq(); set_raw(raw_ + c); return Result::Eaten;
    }
    if (c) return punctuation(k, c);
    if (comp) { commit_whole(); return Result::Pass; }                    // F-keys, the numeric keypad, ...: the composition goes first
    return Result::Pass;
}

// ---------------------------------------------------------------- modes and focus
void Composer::shift_tapped() {
    settle_letters();
    if (ascii_mode()) { close_suggestion(); ascii_global_ = false; ascii_session_ = false; return; }   // back to 中: the English word is done
    if (composing() && !sentence_mode()) { ascii_global_ = true; return; }    // 中/英 switches, the composition stays (spec §1)
    if (composing()) {
        if (waiting_for_current()) wait_for_answer(commit_wait_ms(raw_.size()));
        const bool whole = panel_raw_ == raw_ && std::any_of(cands_.begin(), cands_.end(), [](const Candidate& c) { return !c.consumed && c.group != 3; });
        if (!whole) return;                                               // nothing in Chinese to commit: the mode stays
        commit_whole();
    }
    ascii_global_ = true;
}
void Composer::focus_lost() { if (composing()) commit_whole(); pieces_.clear(); ascii_session_ = false; }

}  // namespace aqtip
