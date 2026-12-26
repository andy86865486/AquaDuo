// composer_test: the composition state machine against the real engine (serve-pipe), with a host that records what the
// text service would do.  Each case types keys and checks the text committed.
//   composer_test <AquaDuoEngine.exe> <payload dir> <char_to_keys.json> [english_words.txt] [keys|spread|clauses|sentence|english|mixed|typing|safety]
// english_words.txt: the common words for 英文補完's cases (by default the one beside char_to_keys.json).  The last: one part
// of the cases, all of them without it.  Each run has an engine and a state folder of its own, so the parts can run at
// once, in a third of the time.
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <vector>
#include "composer.h"
#include "engine_link.h"
#include "english_typing.h"
#include "identity.h"
#include <nlohmann/json.hpp>
#include <psapi.h>

using namespace aqtip;
using nlohmann::json;

struct RecordingHost : Host {
    std::wstring preedit, committed; bool secure = false, unlearned = false; int beeps = 0, caret = -1, mark_from = -1, mark_len = 0; std::map<std::string, std::wstring> memory; std::string before;
    void set_preedit(const std::wstring& t, int c, int mf, int ml) override { preedit = t; caret = c; mark_from = mf; mark_len = ml; }
    void commit(const std::wstring& t) override { committed += t; preedit.clear(); }
    void beep() override { beeps++; }
    std::string context_before_caret() override { return before; }
    bool secure_input() override { return secure || unlearned; }
    bool secret_input() override { return secure; }
    std::wstring punctuation_memory(const std::string& k) override { auto it = memory.find(k); return it == memory.end() ? std::wstring() : it->second; }
    void remember_punctuation(const std::string& k, const std::wstring& sym) override { memory[k] = sym; }
    void shared_punctuation(const std::map<std::string, std::wstring>& by_key) override { for (auto& [k, v] : by_key) memory[k] = v; }
};

static std::string u8(const std::wstring& w) { if (w.empty()) return {}; int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr); std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr); return s; }
static uint32_t vk_of(char c) {
    if (c >= 'a' && c <= 'z') return c - 'a' + 'A'; if (c >= '0' && c <= '9') return c;
    switch (c) { case ' ': return VK_SPACE; case ';': return VK_OEM_1; case ',': return VK_OEM_COMMA; case '-': return VK_OEM_MINUS; case '.': return VK_OEM_PERIOD; case '/': return VK_OEM_2; }
    return 0;
}
static void type(Composer& c, const std::string& keys) { for (char ch : keys) { Key k; k.vk = vk_of(ch); std::printf("%c", ch); c.key(k); } std::printf("|\n"); }
static void press(Composer& c, uint32_t vk, bool shift = false) { Key k; k.vk = vk; k.shift = shift; c.key(k); }
static void settle(Composer& c) { for (int i = 0; i < 100; i++) { c.pump(); Sleep(20); } c.refresh_preedit(); }
static void classic(Composer& c) { Settings s; s.sentence_preedit = false; c.set_settings(s); }   // the bopomofo shown, picked from the panel (the default)
static void sentence(Composer& c) { Settings s; s.sentence_preedit = true; c.set_settings(s); }   // 整句直出, an option
static void windows(Composer& c) { Settings s; s.punctuation_style = 1; c.set_settings(s); }      // 標點符號習慣: Microsoft Bopomofo's
static Key ctrl_key(uint32_t vk, bool shift = false) { Key k; k.vk = vk; k.ctrl = true; k.shift = shift; return k; }
static void keep_all(Composer& c) { Settings s; s.punctuation_commit = false; c.set_settings(s); }   // 打標點時自動送出 off: every mark stays
static std::wstring highlighted(const Composer& c) { const PanelView v = c.panel(); return v.cands && v.highlighted >= 0 && v.highlighted < (int)v.cands->size() ? (*v.cands)[v.highlighted].wtext : L""; }
// the n-th candidate (counting from 0) that covers every key, and highlights it
static std::wstring pick_nth(Composer& c, int n) { const PanelView v = c.panel(); if (!v.cands) return L"";
    for (int i = 0, seen = 0; i < (int)v.cands->size(); i++) if (!(*v.cands)[i].consumed && (*v.cands)[i].group != 3) { if (seen++ == n) { for (int k = v.highlighted; k < i; k++) press(c, VK_DOWN); return (*v.cands)[i].wtext; } }
    return L""; }
// the candidate with this text that covers every key: highlighted (true), or not there (false)
static bool pick_text(Composer& c, const std::wstring& t) { const PanelView v = c.panel(); if (!v.cands) return false;
    for (int i = 0; i < (int)v.cands->size(); i++) if (!(*v.cands)[i].consumed && (*v.cands)[i].wtext == t) {
        for (int k = v.highlighted; k < i; k++) press(c, VK_DOWN); for (int k = v.highlighted; k > i; k--) press(c, VK_UP); return true; }
    return false; }
// where a candidate that covers every key comes, counting from 1, once the list for these keys is there; 0 when it is not in it
static int place_of(Composer& c, const std::string& keys, const std::wstring& t) {
    type(c, keys); for (int i = 0; i < 1000 && c.panel_raw() != keys; i++) { Sleep(5); c.pump(); }
    const PanelView v = c.panel(); if (v.cands && c.panel_raw() == keys) for (int i = 0; i < (int)v.cands->size(); i++) if (!(*v.cands)[i].consumed && (*v.cands)[i].wtext == t) return i + 1;
    return 0; }
// a candidate with this text from the character table (G_CHAR_TABLE)
static bool table_offers(const Composer& c, const std::wstring& t) { const PanelView v = c.panel(); if (!v.cands) return false;
    for (auto& x : *v.cands) if (x.wtext == t && std::find(x.provenance.begin(), x.provenance.end(), "G_CHAR_TABLE") != x.provenance.end()) return true;
    return false; }

// English typed a key at a time (in 英 mode, or in 中 with Shift held for every letter); its suggestion once the engine has
// answered, as the panel shows it (L"" for none: given 150 ms, hundreds of times what an answer takes)
static void type_english(Composer& c, const std::string& text) {
    static const std::string marks = "@_+", keys = "2-=";
    for (char ch : text) { Key k; const size_t m = marks.find(ch); const bool cap = ch >= 'A' && ch <= 'Z'; k.shift = cap || m != std::string::npos; k.vk = m != std::string::npos ? vk_of(keys[m]) : cap ? (uint32_t)ch : vk_of(ch); if (ch == '+') k.vk = VK_OEM_PLUS; c.key(k); }
    std::printf("%s|\n", text.c_str());
}
static std::wstring suggestion(Composer& c, bool wanted = true) {
    for (int i = 0; i < (wanted ? 200 : 15) && !c.suggesting(); i++) { Sleep(wanted ? 5 : 10); c.pump(); }
    if (wanted) for (int i = 0; i < 5; i++) { Sleep(5); c.pump(); }                 // one kept from the letter before may be replaced
    const PanelView v = c.panel(); return c.panel_visible() && v.suggestion && v.cands && v.rows.size() == 1 && v.highlighted < 0 ? (*v.cands)[0].wtext : L"";
}
static void completing(Composer& c) { Settings s; s.english_completion = 1; c.set_settings(s); }

// 英文模式也補: an app's text box - it gets every key the suggestion does not take, and says what is around its caret
struct TextBox {
    EnglishTyping t; PipeEngine* pipe = nullptr; EngineLink& engine; std::wstring text; size_t at = 0, selected = 0; bool secret = false, tells = true, late = false, keep = true; std::vector<uint32_t> got; double slowest = 0;
    TextBox(EngineLink& e, int accept = 0, bool can_replace = true) : t(e), engine(e) { t.set_accept(accept); t.set_can_replace(can_replace); }
    CaretText around() const { CaretText c; c.readable = !secret; c.keep = keep; if (secret) return c; c.selected = selected > 0; c.line_empty = true;
        for (size_t i = at + selected; i < text.size() && text[i] != L'\n'; i++) if (text[i] != L' ') c.line_empty = false;
        const size_t from = at > EnglishTyping::max_before ? at - EnglishTyping::max_before : 0; c.before = text.substr(from, at - from); return c; }
    void changed() { if (tells && t.wants_text()) t.changed(around()); }
    void put(const std::wstring& w) { text.replace(at, selected, w); at += w.size(); selected = 0; }
    void read_answers() { std::string l; while (engine.next_line(&l, 0)) { const size_t q = l.find("\"seq\":"), w = l.find("\"word\":\""); if (l.find("\"typing\"") == std::string::npos || w == std::string::npos) continue;
        const std::string word = l.substr(w + 8, l.find('"', w + 8) - w - 8); t.answer(std::strtoull(l.c_str() + q + 6, nullptr, 10), std::wstring(word.begin(), word.end())); } }
    // what is suggested once the engine has answered, shown now (wanted: some; else given 60 ms, hundreds of times what an answer takes)
    std::wstring offer(bool wanted = true) { for (int i = 0; i < (wanted ? 200 : 12); i++) { read_answers(); if (wanted && !t.word().empty()) break; Sleep(5); } if (!t.word().empty()) t.shown(GetTickCount()); return t.word(); }
    void key(uint32_t vk, wchar_t ch = 0, bool shift = false, bool ctrl = false, bool repeat = false) {
        Key k; k.vk = vk; k.shift = shift; k.ctrl = ctrl; k.time = GetTickCount(); LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
        const auto how = t.takes(k, repeat); bool taken = how != EnglishTyping::Take::None;
        if (how == EnglishTyping::Take::Close) t.close();
        else if (taken) { if (const auto in = t.take(how, around())) { at -= in->erase; text.erase(at, in->erase); put(in->text); } else taken = false; }
        if (!taken) { t.passed(k); got.push_back(vk); if (vk == VK_BACK && at) text.erase(--at, 1); else if (vk == VK_RIGHT && at < text.size()) at++; else if (vk == VK_RETURN) put(L"\n"); else if (ch && !ctrl) put(std::wstring(1, ch)); }
        if (!late) changed(); QueryPerformanceCounter(&b); slowest = std::max(slowest, (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart); }
    void type(const std::string& s) { static const std::string marks = "@_+:(", keys = "2-=;9";
        for (char c : s) { const size_t m = marks.find(c); const bool cap = c >= 'A' && c <= 'Z'; key(m != std::string::npos ? (keys[m] == '=' ? VK_OEM_PLUS : vk_of(keys[m])) : cap ? (uint32_t)c : c == '\\' ? VK_OEM_5 : vk_of(c), (wchar_t)(unsigned char)c, cap || m != std::string::npos); } }
    bool app_got(uint32_t vk) const { return !got.empty() && got.back() == vk; }
};
struct SilentEngine : EngineLink { int lines = 0; bool there = true; bool send(const std::string&) override { throw 1; } bool send_now(const std::string&) override { lines++; return there; } bool next_line(std::string*, uint32_t) override { return false; } };

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8); setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 4) { std::fprintf(stderr, "usage: composer_test <engine.exe> <payload dir> <char_to_keys.json>\n"); return 2; }
    {   // which Shift switches 中/英: each side on its own; one that does not say which, if either would
        Settings s; s.shift_left = false; s.shift_right = true;
        const bool ok = !s.shift_toggles(ShiftSide::Left) && s.shift_toggles(ShiftSide::Right) && s.shift_toggles(ShiftSide::Either)
            && (s.shift_right = false, !s.shift_toggles(ShiftSide::Either)) && Settings{}.shift_toggles(ShiftSide::Left) && !Settings{}.start_english
            && !Settings{}.numpad_select && Settings{}.english_completion == 0 && !Settings{}.mixed_typing && Settings{}.english_accept == 0 && !Settings{}.english_skip
            && Settings{}.skips(L"code.exe") && Settings{}.skips(L"EXCEL.EXE") && Settings{}.skips(L"Antigravity IDE.exe") && !Settings{}.skips(L"notepad.exe") && !Settings{}.skips(L"Obsidian.exe")
            && (s.english_skip = std::vector<std::wstring>{L"notepad.exe"}, s.skips(L"Notepad.exe") && !s.skips(L"Code.exe"));
        std::printf("%s Shift sides and defaults\n", ok ? "ok  " : "FAIL"); if (!ok) return 1;
    }
    {   // the settings kept and read again, in a key of this run's own: the programs left alone - none stored (the default list), some, an empty list
        const std::wstring name = L"Software\\AquaDuoComposerTest-" + std::to_wstring(GetCurrentProcessId()); HKEY mine = nullptr; RegCreateKeyExW(HKEY_CURRENT_USER, name.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &mine, nullptr); RegOverridePredefKey(HKEY_CURRENT_USER, mine);
        Settings s; s.english_completion = 2; s.english_accept = 1; s.mixed_typing = true; s.unlearned_shield = false; bool ok = Settings().unlearned_shield && s.save() && Settings::load() == s && !Settings::load().english_skip;
        s.english_skip = std::vector<std::wstring>{L"Antigravity IDE.exe", L"\u7a0b\u5f0f.exe"}; ok = ok && s.save() && Settings::load() == s; s.english_skip = std::vector<std::wstring>{}; ok = ok && s.save() && Settings::load() == s && !Settings::load().skips(L"Code.exe");
        s.english_skip.reset(); ok = ok && s.save() && Settings::load() == s && Settings::load().skips(L"Code.exe");
        RegOverridePredefKey(HKEY_CURRENT_USER, nullptr); RegCloseKey(mine); RegDeleteTreeW(HKEY_CURRENT_USER, name.c_str()); std::printf("%s settings kept and read again\n", ok ? "ok  " : "FAIL"); if (!ok) return 1;
    }
    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); const std::wstring state = std::wstring(tmp) + L"aq-composer-test-\u5c0f\u660e-" + std::to_wstring(GetCurrentProcessId());   // in Chinese, as a user's folder can be: what is kept there must be kept
    CreateDirectoryW(state.c_str(), nullptr); DeleteFileW((state + L"\\personal_memory.v2.tsv").c_str());
    // a pipe and a state folder of this run's own: two sessions running the test at once must not share an engine
    const std::wstring pipe = L"\\\\.\\pipe\\AquaDuoEngine-composer-test-" + std::to_wstring(GetCurrentProcessId());
    auto w = [](const char* s) { std::string t(s); return std::wstring(t.begin(), t.end()); };
    const std::wstring P = w(argv[2]);
    const std::string part = argc > 5 ? argv[5] : ""; std::string now = "keys";      // the part asked for, and the one the cases are in
    auto skipped = [&] { return !part.empty() && part != now; };
    std::wstring cmd = L"\"" + w(argv[1]) + L"\" --command serve-pipe --pipe " + pipe + L" --decoder-dir \"" + P + L"\\decoder\" --char-to-keys \"" + w(argv[3]) + L"\" --state-dir \"" + state +
                       L"\" --fallback-aqds \"" + P + L"\\dict_store\\dictionary_fallback.v1.aqds\" --fallback-manifest \"" + P + L"\\dict_store\\dictionary_fallback.v1.aqds.manifest.json\" --log \"" + state + L"\\engine.log\"" + (argc > 4 ? L" --english-words \"" + w(argv[4]) + L"\"" : L"");
    STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) { std::fprintf(stderr, "cannot start the engine\n"); return 1; }
    std::printf("engine started\n");
    { HANDLE h; while ((h = CreateFileW(pipe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr)) == INVALID_HANDLE_VALUE) Sleep(100); CloseHandle(h); }   // the model is loaded
    std::printf("engine ready\n");

    int failed = 0;
    auto check = [&](const char* name, const std::function<void(Composer&, RecordingHost&)>& body, const std::wstring& want) {
        if (skipped()) return;
        std::printf("-- %s\n", name); RecordingHost host; PipeEngine engine(pipe, EngineLaunch{}); Composer c(host, engine);
        auto t0 = GetTickCount64(); try { body(c, host); } catch (int e) { host.committed = L"threw " + std::to_wstring(e) + L" (committed \"" + host.committed + L"\", preedit \"" + host.preedit + L"\")"; }
        const bool ok = host.committed == want; failed += !ok;
        std::printf("%s %-34s committed \"%s\"%s (%llu ms)\n", ok ? "ok  " : "FAIL", name, u8(host.committed).c_str(), ok ? "" : (" want \"" + u8(want) + "\"").c_str(), GetTickCount64() - t0);
    };
    // the engine loads its model first; the first case waits for it through the reply timeout of Enter
    check("sentence, Enter right away", [](Composer& c, RecordingHost&) { type(c, "rup wu0 wu0 fu4cp3cl3"); press(c, VK_RETURN); }, L"今天天氣很好");
    check("sentence, Enter after the panel", [](Composer& c, RecordingHost&) { type(c, "ji3ap7au/6wu0 vu84j3d9 cjo4"); settle(c); press(c, VK_RETURN); }, L"我們明天下午開會");
    check("echo while composing", [](Composer& c, RecordingHost& h) { classic(c); type(c, "rup wu0 "); if (h.preedit != L"ㄐㄧㄣˉ ㄊㄧㄢˉ") h.committed = L"echo:" + h.preedit; else { press(c, VK_ESCAPE); } }, L"");
    check("Escape cancels", [](Composer& c, RecordingHost&) { type(c, "rup wu0 "); press(c, VK_ESCAPE); }, L"");
    check("Backspace takes a syllable", [](Composer& c, RecordingHost&) { type(c, "rup wu0 cl3"); press(c, VK_BACK); settle(c); press(c, VK_RETURN); }, L"今天");
    // the order of the candidates (windows/docs/candidate-order.md): the model's first two, then what sounds as typed
    struct Placed { const char* keys; const wchar_t* text; int at; };
    for (const Placed& p : {Placed{"u0 ", L"煙", 5}, {"rup ", L"津", 4}, {"o4", L"欸", 3}, {"o3", L"欸", 3}, {"p4", L"嗯", 3}, {"c84", L"蛤", 3}, {"u,4", L"耶", 12}, {"9 ", L"唉", 4}, {"9 ", L"哎", 5}, {"2jo4o6", L"對欸", 3}, {"2jo4o6", L"對誒", 4},
                            {"g4i ", L"是噢", 4}, {"g4i6", L"是喔", 3}, {"g4i4", L"是喔", 3}, {"cl3u,4", L"好耶", 3}, {"p4p4", L"嗯嗯", 3}, {"g4g4", L"世事", 5}, {"5p 2k7o6", L"真的欸", 3}, {"5j0 u,4", L"專業", 1}})
        check(("order: " + u8(p.text) + " " + p.keys).c_str(), [&](Composer& c, RecordingHost&) { const int at = place_of(c, p.keys, p.text); if (at < 1 || at > p.at) throw at; press(c, VK_ESCAPE); }, L"");
    check("order: 葉 before 耶, no 專耶", [&](Composer& c, RecordingHost&) { const int leaf = place_of(c, "u,4", L"葉"); press(c, VK_ESCAPE); const int yeah = place_of(c, "u,4", L"耶"); press(c, VK_ESCAPE); if (!leaf || leaf > yeah) throw 1;
        if (place_of(c, "5j0 u,4", L"專耶")) throw 2; press(c, VK_ESCAPE); }, L"");
    // picked once, a word in no dictionary comes first, also by a reading the model does not have
    for (const Placed& p : {Placed{"cl3u,4", L"好耶", 1}, {"p4", L"嗯", 1}, {"c.6", L"齁", 1}, {"2jo4o4", L"對誒", 1}})
        check(("order: " + u8(p.text) + " picked, then first").c_str(), [&](Composer& c, RecordingHost& h) { if (!place_of(c, p.keys, p.text) || !pick_text(c, p.text)) throw 1; press(c, VK_RETURN); Sleep(100); h.committed.clear();
            const int at = place_of(c, p.keys, p.text); if (at != 1) throw at; press(c, VK_ESCAPE); }, L"");
    // whose pipe it is: another program's of this user's, another account's (a service's, there on every Windows), none
    if (!skipped()) {
        const std::wstring exe = std::filesystem::absolute(std::filesystem::path(w(argv[1]))).wstring(), mine = pipe + L"-mine"; const std::string ask = "{\"schema\":\"x\"}\n";
        const HANDLE other = CreateNamedPipeW(mine.c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT, PIPE_UNLIMITED_INSTANCES, 4096, 4096, 0, nullptr);
        PipeEngine right(pipe, EngineLaunch{exe, L""}), relative(pipe, EngineLaunch{w(argv[1]), L""}), wrong(mine, EngineLaunch{exe, L""}), theirs(L"\\\\.\\pipe\\wkssvc", EngineLaunch{}), none(L"", EngineLaunch{});
        HANDLE service = CreateFileW(L"\\\\.\\pipe\\wkssvc", GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        const bool there = service != INVALID_HANDLE_VALUE, refused = there && !engine_pipe_trusted(service, L""); if (there) CloseHandle(service);
        const bool a = right.send(ask), b = relative.send(ask), c = wrong.send(ask), d = theirs.send(ask), e = none.send(ask) || none.send_now(ask); none.prestart(); CloseHandle(other);
        const bool ok = a && b && !c && !d && !e && refused && may_start_engine(); failed += !ok;
        std::printf("%s %-34s the engine's %d %d, another program's %d, another account's %d (reached %d, refused %d), no name %d; may start one %d\n", ok ? "ok  " : "FAIL", "whose pipe it is", a, b, c, d, there, refused, e, may_start_engine());
    }
    // a password field: the text before the caret stays in the app.  (A field that is only not to be learned still sends it.)
    if (!skipped()) {
        struct Tap : SilentEngine { std::string sent; bool send(const std::string& l) override { sent += l; return true; } }; bool ok = true;
        for (int kind = 0; kind < 3; kind++) { RecordingHost h; h.before = "hunter2"; h.secure = kind == 2; h.unlearned = kind == 1; Tap t; Composer c(h, t); type(c, "ji3"); ok = ok && !t.sent.empty() && (t.sent.find("hunter2") != std::string::npos) == (kind != 2); }
        failed += !ok; std::printf("%s a password field's text is not sent\n", ok ? "ok  " : "FAIL");
    }
    // a character's other readings, Taiwan's (char_readings_tw.tsv: McBopomofo's and the Ministry's), and Terra Pinyin's for
    // the characters Taiwan's list does not have: 欸 ㄟˋ, 切 ㄑㄧㄝ, 嚼 ㄐㄧㄠˊ, 聽 ㄊㄧㄥˋ, 和 ㄏㄢˋ, 這 ㄓㄟˋ.  From the table
    // itself: the model may offer some of them too, far down or not at all.
    check("other readings: Taiwan's", [](Composer& c, RecordingHost&) { classic(c);
        const std::pair<const char*, const wchar_t*> cases[] = {{"o4", L"欸"}, {"fu, ", L"切"}, {"rul6", L"嚼"}, {"wu/4", L"聽"}, {"c04", L"和"}, {"5o4", L"這"}};
        int i = 0; for (auto& [keys, ch] : cases) { type(c, keys); settle(c); if (!table_offers(c, ch) || !pick_text(c, ch)) throw 10 + i; press(c, VK_RETURN); i++; } }, L"欸切嚼聽和這");
    // ... and not Terra Pinyin's for a character Taiwan's list has (欸 eh1 ㄝ, 蒙 meng3 ㄇㄥˇ), nor keys one or two
    // characters' Taiwan readings once made up for a whole syllable (啊 a1 as ㄧㄚ, 台 tai1 as ㄉㄞ)
    check("other readings: not the Mainland's", [](Composer& c, RecordingHost&) { classic(c);
        const std::pair<const char*, const wchar_t*> cases[] = {{", ", L"欸"}, {"a/3", L"蒙"}, {"u8 ", L"啊"}, {"29 ", L"台"}};
        int i = 0; for (auto& [keys, ch] : cases) { type(c, keys); settle(c); if (table_offers(c, ch)) throw 10 + i; press(c, VK_ESCAPE); i++; } }, L"");
    // a character the table reads as the Mainland does (期 ㄑㄧ; Taiwan ㄑㄧˊ): typed so, after the ones that read so, though the
    // model puts it first; typed Taiwan's way, where the model puts it
    check("other readings: the Mainland's after", [](Composer& c, RecordingHost&) { classic(c);
        auto at = [&](const std::wstring& t) { const PanelView v = c.panel(); if (v.cands) for (int i = 0; i < (int)v.cands->size(); i++) if ((*v.cands)[i].wtext == t && !(*v.cands)[i].consumed) return i; return -1; };
        type(c, "fu "); settle(c); if (at(L"期") < 0 || at(L"七") < 0 || at(L"期") < at(L"七") || at(L"期") < at(L"妻")) throw 1; press(c, VK_ESCAPE);
        type(c, "jo "); settle(c); if (at(L"微") < 0 || at(L"微") < at(L"威")) throw 2; press(c, VK_ESCAPE);
        type(c, "fu6"); settle(c); if (at(L"期") < 0 || at(L"期") > 8) throw 3; press(c, VK_ESCAPE); }, L"");
    check("Tab to words, piece by piece", [](Composer& c, RecordingHost&) { classic(c); type(c, "rup wu0 wu0 fu4cp3cl3"); settle(c); press(c, VK_TAB); press(c, VK_RETURN); settle(c); press(c, VK_RETURN); }, L"今天天氣很好");
    check("punctuation commits first", [](Composer& c, RecordingHost&) { type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true); }, L"今天，");
    check("full stop alone", [](Composer& c, RecordingHost&) { press(c, VK_OEM_PERIOD, true); }, L"。");
    check("quotes alternate", [](Composer& c, RecordingHost&) { press(c, VK_OEM_7, true); press(c, VK_OEM_7, true); press(c, VK_RETURN); }, L"“”");   // marks that end no sentence stay in the composition
    check("a typo is read through", [](Composer& c, RecordingHost&) { type(c, "rupp wu0 wu0 fu4cp3cl3"); settle(c); press(c, VK_RETURN); }, L"今天天氣很好");
    check("Shift tap: English joins, then back", [](Composer& c, RecordingHost& h) { type(c, "rup wu0 "); settle(c); c.shift_tapped(); if (!c.composing() || !c.ascii_mode()) throw 1;
        Key k; k.vk = 'A'; if (!c.wants(k) || c.key(k) != Result::Eaten) throw 2; if (h.preedit != L"今天a") { h.committed = L"preedit:" + h.preedit; return; }
        c.shift_tapped(); type(c, "cl3"); settle(c); press(c, VK_RETURN); }, L"今天a好");

    check("Shift+letter: a capital, still Chinese", [](Composer& c, RecordingHost&) { type(c, "rup wu0 "); settle(c); Key k; k.vk = 'A'; k.shift = true; if (c.key(k) != Result::Eaten || c.ascii_mode() || !c.composing()) throw 1; type(c, "cl3"); settle(c); press(c, VK_RETURN); }, L"今天A好");
    check("Shift+letter alone: typed as it is", [](Composer& c, RecordingHost&) { Key k; k.vk = 'A'; k.shift = true; if (c.wants(k) || c.key(k) != Result::Pass) throw 1; }, L"");
    check("Space after a tone: nothing", [](Composer& c, RecordingHost&) { type(c, "cl3"); settle(c); Key k; k.vk = VK_SPACE; if (c.key(k) != Result::Eaten || !c.composing()) throw 1; press(c, VK_RETURN); }, L"好");
    check("Backspace: the last syllable only", [](Composer& c, RecordingHost& h) { type(c, "sucl3"); press(c, VK_BACK); if (h.preedit != L"ㄋㄧ") h.committed = L"preedit:" + h.preedit; else press(c, VK_ESCAPE); }, L"");
    // PrtSc and the Windows key (Win+Shift+S): the app's, and nothing here changes - so the candidate window can be in the picture
    for (int mode = 0; mode < 3; mode++) check((std::string("PrtSc, the Windows key: ") + std::vector<const char*>{"nothing changes", "整句直出", "英 mode"}[mode]).c_str(), [mode](Composer& c, RecordingHost& h) {
        if (mode == 1) sentence(c); type(c, "cl3"); if (mode == 2) { c.set_ascii(true); type(c, "ok"); } settle(c); if (mode != 2) press(c, VK_DOWN); settle(c);
        auto rows = [&] { std::wstring t; if (c.panel_visible()) for (const auto& x : *c.panel().cands) t += x.wtext + L"/"; return t + std::to_wstring(c.panel_visible() ? c.panel().highlighted : -1); };
        auto takes = [&](uint32_t vk, bool win, bool shift) { Key k; k.vk = vk; k.win = win; k.shift = shift; return c.wants(k) || c.key(k) != Result::Pass; };
        const std::wstring list = rows(), text = h.preedit; if (c.panel_visible() != (mode != 2)) throw 1;
        for (uint32_t vk : {VK_SNAPSHOT, VK_LWIN, VK_RWIN}) if (takes(vk, false, false) || takes(vk, false, true) || takes(vk, true, false)) throw 2;
        for (uint32_t vk : {(int)'S', (int)'V', VK_OEM_PERIOD, VK_LEFT, VK_RETURN, VK_SPACE, VK_ESCAPE, VK_F5}) if (takes(vk, true, false) || takes(vk, true, true)) throw 3;
        if (!c.composing() || !h.committed.empty() || h.preedit != text || rows() != list) throw 4;
        Key f; f.vk = VK_F5; c.key(f); if (c.composing() || h.committed.empty()) throw 5; h.committed.clear(); }, L"");                     // an F-key as ever: what is being typed goes first
    check("a repeated Enter is dropped", [](Composer& c, RecordingHost&) { type(c, "rup wu0 "); Key k; k.vk = VK_RETURN; k.time = GetTickCount(); c.key(k);   // waits for the answer
        Key again = k; again.time = k.time + 1; if (!c.wants(again) || c.key(again) != Result::Eaten) throw 1;
        Key later; later.vk = VK_RETURN; later.time = GetTickCount() + 1000; if (c.wants(later)) throw 2; }, L"今天");
    check("initial + Space: the symbol", [](Composer& c, RecordingHost&) { Settings s; s.initial_symbol = true; c.set_settings(s); type(c, "1 q "); if (c.composing()) throw 1; }, L"ㄅㄆ");
    check("the bopomofo, last candidate", [](Composer& c, RecordingHost&) { Settings s; s.bopomofo_candidate = true; c.set_settings(s); type(c, "cl3"); settle(c); press(c, VK_END); press(c, VK_RETURN); }, L"ㄏㄠˇ");
    for (const auto& [keys, text] : {std::pair{"8 ", L"ㄚ"}, {"5 ", L"ㄓ"}, {"su3cl3", L"ㄋㄧˇㄏㄠˇ"}})   // as the README says it: every symbol, and no mark for the first tone
        check(("the bopomofo, last: " + u8(text)).c_str(), [&](Composer& c, RecordingHost&) { Settings s; s.bopomofo_candidate = true; c.set_settings(s); type(c, keys); settle(c); press(c, VK_END); press(c, VK_RETURN); }, text);
    check("CapsLock ignored when chosen", [](Composer& c, RecordingHost&) { Settings s; s.caps_english = false; c.set_settings(s); for (char ch : std::string("cl3")) { Key k; k.vk = vk_of(ch); k.caps = true; c.key(k); } settle(c); press(c, VK_RETURN); }, L"好");
    check("CapsLock: English", [](Composer& c, RecordingHost&) { Key k; k.vk = 'C'; k.caps = true; if (c.wants(k) || c.key(k) != Result::Pass) throw 1; }, L"");
    // 標點符號習慣 Windows (spec §2)
    check("Windows: Ctrl+' types 、", [](Composer& c, RecordingHost&) { windows(c); const Key k = ctrl_key(VK_OEM_7); if (!c.wants(k) || c.key(k) != Result::Eaten || !c.composing()) throw 1; press(c, VK_RETURN); }, L"、");
    check("Windows: Ctrl+, after a sentence", [](Composer& c, RecordingHost&) { windows(c); type(c, "rup wu0 "); if (c.key(ctrl_key(VK_OEM_COMMA)) != Result::Eaten) throw 1; }, L"今天，");
    check("Windows: Ctrl and Ctrl+Shift symbols", [](Composer& c, RecordingHost&) { windows(c);
        for (auto [vk, sh] : {std::pair<uint32_t, bool>{VK_OEM_4, false}, {VK_OEM_6, false}, {VK_OEM_PERIOD, false}, {VK_OEM_1, false}, {'1', true}, {VK_OEM_1, true}, {VK_OEM_2, true}, {VK_OEM_4, true}, {VK_OEM_6, true}})
            if (c.key(ctrl_key(vk, sh)) != Result::Eaten) throw 1; press(c, VK_RETURN); }, L"【】。；！：？｛｝");
    check("Windows: half width goes to the app", [](Composer& c, RecordingHost&) { windows(c); Key k; k.vk = '1'; k.shift = true; Key b; b.vk = VK_OEM_4;
        if (c.wants(k) || c.wants(b) || c.key(k) != Result::Pass) throw 1;
        Key m = ctrl_key(VK_OEM_2); if (c.wants(m)) throw 2; }, L"");   // Ctrl+/ with nothing composed: the app's
    check("Windows: [ after a sentence", [](Composer& c, RecordingHost&) { windows(c); type(c, "rup wu0 "); press(c, VK_OEM_4); if (!c.composing()) throw 1; press(c, VK_RETURN); }, L"今天[");
    check("Windows: Ctrl+/ keeps the composition", [](Composer& c, RecordingHost&) { windows(c); type(c, "rup wu0 ");
        if (c.wants(ctrl_key(VK_CONTROL)) || c.key(ctrl_key(VK_LCONTROL)) != Result::Pass) throw 2;   // Ctrl itself comes first, and is nothing yet
        if (c.key(ctrl_key(VK_OEM_2)) != Result::Eaten || c.key(ctrl_key('5', true)) != Result::Eaten || !c.composing()) throw 1; press(c, VK_RETURN); }, L"今天");
    check("Windows: Ctrl+A commits and goes on", [](Composer& c, RecordingHost&) { windows(c); type(c, "rup wu0 "); if (c.key(ctrl_key('A')) != Result::Pass || c.composing()) throw 1; }, L"今天");
    check("Windows: English mode keeps Ctrl+'", [](Composer& c, RecordingHost&) { windows(c); c.set_ascii(true); const Key k = ctrl_key(VK_OEM_7); if (c.wants(k) || c.key(k) != Result::Pass) throw 1; }, L"");
    check("Mac: Ctrl+' goes to the app", [](Composer& c, RecordingHost&) { const Key k = ctrl_key(VK_OEM_7); if (c.wants(k)) throw 1; type(c, "rup wu0 "); if (c.key(k) != Result::Pass) throw 2; }, L"今天");
    check("整句直出 keeps the Mac keys", [](Composer& c, RecordingHost&) { Settings s; s.sentence_preedit = true; s.punctuation_style = 1; c.set_settings(s);
        if (c.wants(ctrl_key(VK_OEM_7))) throw 1; type(c, "rup wu0 "); settle(c); press(c, VK_OEM_COMMA, true); }, L"今天，");
    check("空白鍵翻頁: Space turns the page", [](Composer& c, RecordingHost& h) { Settings s; s.space_paging = true; c.set_settings(s); type(c, "cl3"); settle(c);
        const PanelView before = c.panel(); if (before.highlighted != 0) throw 1;
        Key k; k.vk = VK_SPACE; if (c.key(k) != Result::Eaten || !c.composing()) throw 2;
        const PanelView after = c.panel(); h.committed = after.highlighted == before.rows.size() ? L"ok" : L"highlighted " + std::to_wstring(after.highlighted); press(c, VK_ESCAPE); }, L"ok");

    now = "spread";
    // what was sent once, in other sentences of the same sounds (PersonalMemoryStore::fuse): sent {keys, text}, then the keys
    // of a sentence and the first candidate wanted.  Merely sent, it changes nothing; a name that was picked comes by itself,
    // but not where a word of the same sounds is meant.
    int forgotten = 0; auto in_base64 = [](const std::string& b) { static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; std::string o;
        for (size_t i = 0; i < b.size(); i += 3) { uint32_t v = 0; for (size_t k = 0; k < 3; k++) v = v << 8 | (i + k < b.size() ? (uint8_t)b[i + k] : 0); for (size_t k = 0; k < 4; k++) o += i + k > b.size() ? '=' : T[(v >> (18 - 6 * k)) & 63]; } return o; };
    struct Spread { const char* name; std::vector<std::pair<const char*, const wchar_t*>> sent; const char* keys; const wchar_t* want; };
    for (const Spread& p : {Spread{"在家 sent, then 再加一點糖", {{"y94ru8 ", L"在家"}}, "y94ru8 u 2u03w;6", L"再加一點糖"},
                            {"公式 sent, then 公事包", {{"ej/ g4", L"公式"}}, "ej/ g41l ", L"公事包"},
                            {"權利 sent, then 總統的權力很大", {{"fm06xu4", L"權利"}}, "yj/3wj/32k7fm06xu4cp3284", L"總統的權力很大"},
                            {"在看 sent, then 明天再看一次", {{"y94d04", L"在看"}}, "au/6wu0 y94d04u h4", L"明天再看一次"},
                            {"目前 sent, then 他在墓前放了一束花", {{"aj4fu06", L"目前"}}, "w8 y94aj4fu06z;4xk7u gj4cj8 ", L"他在墓前放了一束花"},
                            {"志成 picked, then 志成明天會來", {{"54t/6", L"志成"}}, "54t/6au/6wu0 cjo4x96", L"志成明天會來"},
                            {"志成 picked, then 玻璃製成的", {{"54t/6", L"志成"}}, "1i xu654t/62k7", L"玻璃製成的"},
                            {"曾祐辰 picked, then 我跟曾祐辰很熟", {{"y/ u.4tp6", L"曾祐辰"}}, "ji3ep y/ u.4tp6cp3g.6", L"我跟曾祐辰很熟"}})
        check(("spread: " + std::string(p.name)).c_str(), [&](Composer& c, RecordingHost& h) {
            for (auto& [keys, text] : p.sent) { if (!place_of(c, keys, text) || !pick_text(c, text)) throw 1; press(c, VK_RETURN); Sleep(100); }
            // asked from another window: the text just sent would be what the sentence goes on from, and the model has its say about that
            RecordingHost there; PipeEngine line(pipe, EngineLaunch{}); Composer other(there, line); type(other, p.keys); for (int i = 0; i < 1000 && other.panel_raw() != p.keys; i++) { Sleep(5); other.pump(); }
            const PanelView v = other.panel(); const std::wstring got = v.cands && !v.cands->empty() ? (*v.cands)[0].wtext : std::wstring(); press(other, VK_ESCAPE);
            for (auto& [keys, text] : p.sent) line.send("{\"schema\":\"aquatype-ui-personal-forget/v1\",\"op\":\"forget\",\"client_id\":\"spread\",\"event_id\":\"" + std::to_string(++forgotten) + "\",\"raw_keys\":\"" + keys + "\",\"raw_identity\":\"" + in_base64(keys) + "\",\"selected_text\":\"" + u8(text) + "\"}\n");
            Sleep(100); h.committed = got == p.want ? L"as wanted" : got; }, L"as wanted");
    // corrected by choosing the whole sentence, it is learned for the others: a word put in that was not meant (帶上, then 把帽子戴上
    // chosen), a word kept out that was (refused at first, chosen, then in by itself); what the word's own keys give stays
    struct Learned { const char* name; const char* keys; const wchar_t* text; const char* first; const wchar_t* chosen; const char* then; const wchar_t* want; };
    for (const Learned& p : {Learned{"戴上 chosen in a sentence", "294g;4", L"帶上", "183al4y7294g;4", L"把帽子戴上", "183g.3wl4294g;4", L"把手套戴上"},
                             {"沉默 chosen in a sentence", "tp6ai4", L"沈默", "w8 tp6ai4xk7cp3ru.3", L"他沉默了很久", "284ru8 2. tp6ai41j4gji cj84", L"大家都沉默不說話"},
                             {"佳庭 chosen in a sentence", "ru8 wu/6", L"佳庭", "ru8 wu/6u/ e9 5 2l4yp3ak7tj3xu3", L"佳庭應該知道怎麼處理", "ru8 wu/62k7yji4u,4vu,3j06xk7", L"佳庭的作業寫完了"}})
        check(("learned: " + std::string(p.name)).c_str(), [&](Composer& c, RecordingHost& h) {
            if (!place_of(c, p.keys, p.text) || !pick_text(c, p.text)) throw 1; press(c, VK_RETURN); Sleep(100);
            RecordingHost there; PipeEngine line(pipe, EngineLaunch{}); Composer other(there, line);
            if (place_of(other, p.then, p.want) == 1) throw 3; press(other, VK_ESCAPE);      // (else there would be nothing to learn)
            const int before = place_of(other, p.first, p.chosen); if (before != 2) throw 10 + before; if (!pick_text(other, p.chosen)) throw 2; press(other, VK_RETURN); Sleep(100);
            RecordingHost new_one; PipeEngine line3(pipe, EngineLaunch{}); Composer third(new_one, line3);
            const int after = place_of(third, p.then, p.want); press(third, VK_ESCAPE); const int alone = place_of(third, p.keys, p.text); press(third, VK_ESCAPE);
            for (auto& [keys, text] : std::vector<std::pair<const char*, const wchar_t*>>{{p.keys, p.text}, {p.first, p.chosen}}) line.send("{\"schema\":\"aquatype-ui-personal-forget/v1\",\"op\":\"forget\",\"client_id\":\"spread\",\"event_id\":\"" + std::to_string(++forgotten) + "\",\"raw_keys\":\"" + keys + "\",\"raw_identity\":\"" + in_base64(keys) + "\",\"selected_text\":\"" + u8(text) + "\"}\n");
            Sleep(100); h.committed = after == 1 && alone == 1 ? L"learned" : L"places " + std::to_wstring(after) + L" " + std::to_wstring(alone); }, L"learned");

    now = "clauses";
    // the composition keeps clauses and marks (spec §3-§5)
    check("、 stays, 。 sends everything", [](Composer& c, RecordingHost& h) { type(c, "rup wu0 "); press(c, VK_OEM_5);
        if (!c.composing() || h.preedit != L"今天、") { h.committed = L"preedit:" + h.preedit; return; }
        type(c, "wu0 fu4"); if (h.preedit != L"今天、ㄊㄧㄢˉ ㄑㄧˋ") { h.committed = L"preedit:" + h.preedit; return; } press(c, VK_OEM_PERIOD, true); if (c.composing()) throw 1; }, L"今天、天氣。");
    check("自動送出 off: Enter sends", [](Composer& c, RecordingHost&) { keep_all(c); type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true); if (!c.composing()) throw 1;
        type(c, "wu0 fu4cp3cl3"); settle(c); press(c, VK_RETURN); }, L"今天，天氣很好");
    check("← → over clauses, marks and places", [](Composer& c, RecordingHost& h) { keep_all(c); type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true); type(c, "cl3"); settle(c);
        // after the mark, the mark, the clause, before everything (and it stays), then back
        const std::wstring P = L"今天，好", B = L"ㄐㄧㄣˉ ㄊㄧㄢˉ，好";
        const std::wstring want[] = {P, P, B, P, P, B, P, P, L"今天，ㄏㄠˇ", L"今天，ㄏㄠˇ"};
        const int caret[] = {3, 2, 9, 0, 0, 9, 2, 3, -1, -1}, mark[] = {0, 1, 0, 0, 0, 0, 1, 0, 0, 0};
        const uint32_t keys[] = {VK_LEFT, VK_LEFT, VK_LEFT, VK_LEFT, VK_LEFT, VK_RIGHT, VK_RIGHT, VK_RIGHT, VK_RIGHT, VK_RIGHT};
        for (int i = 0; i < 10; i++) { press(c, keys[i]);
            if (h.preedit != want[i] || h.caret != caret[i] || h.mark_len != mark[i]) { h.committed = L"step " + std::to_wstring(i) + L" preedit:" + h.preedit + L" caret " + std::to_wstring(h.caret); return; } }
        press(c, VK_LEFT); press(c, VK_LEFT); if (!c.on_punct() || h.mark_from != 2 || h.mark_len != 1 || !c.panel_visible()) throw 1;
        press(c, VK_RETURN); }, L"今天，好");
    check("→ back to after English", [](Composer& c, RecordingHost& h) { type(c, "rup wu0 "); Key a; a.vk = 'A'; a.shift = true; c.key(a); press(c, VK_LEFT);
        if (h.preedit != L"ㄐㄧㄣˉ ㄊㄧㄢˉA") { h.committed = L"1 preedit:" + h.preedit; return; }
        press(c, VK_RIGHT); if (h.preedit != L"今天A" || h.caret != -1) { h.committed = L"2 preedit:" + h.preedit; return; } type(c, "cl3"); settle(c); press(c, VK_RETURN); }, L"今天A好");
    check("a sentence's end in the middle", [](Composer& c, RecordingHost& h) { type(c, "rup wu0 "); press(c, VK_OEM_5); type(c, "cl3"); settle(c);
        press(c, VK_LEFT); press(c, VK_LEFT); press(c, VK_LEFT); press(c, VK_OEM_COMMA, true);   // on 今天: ， after it sends 今天， only
        if (h.committed != L"今天，" || !c.composing() || h.preedit != L"、好" || h.caret != 0) { h.committed = L"committed " + h.committed + L" preedit:" + h.preedit; return; }
        press(c, VK_RETURN); }, L"今天，、好");
    check("numeric keypad joins", [](Composer& c, RecordingHost& h) { Key n; n.vk = VK_NUMPAD1; if (c.wants(n) || c.key(n) != Result::Pass) throw 1;
        type(c, "rup wu0 "); for (uint32_t vk : {VK_NUMPAD1, VK_NUMPAD2, VK_DECIMAL, VK_ADD}) press(c, vk);
        if (h.preedit != L"今天12.+" || !c.composing()) { h.committed = L"preedit:" + h.preedit; return; } type(c, "cl3"); settle(c); press(c, VK_RETURN); }, L"今天12.+好");
    // 用數字小鍵盤選字 (off by default).  Each case its own syllable: what it commits is learned, and other cases count on
    // the order of theirs.
    auto numpad = [](Composer& c, bool keep = false) { Settings s; s.numpad_select = true; s.punctuation_commit = !keep; c.set_settings(s); };
    check("numpad off: digits join, list or not", [](Composer& c, RecordingHost& h) { classic(c); type(c, "xu4"); settle(c);
        if (!c.panel_visible()) throw 1;
        const std::wstring hl = highlighted(c); press(c, VK_NUMPAD2); press(c, VK_NUMPAD0);
        if (h.preedit != hl + L"20" || !c.composing()) { h.committed = L"preedit:" + h.preedit; return; }
        press(c, VK_RETURN); h.committed = h.committed == hl + L"20" ? L"ok" : h.committed + L" not " + hl + L"20"; }, L"ok");
    check("numpad on: 2 picks the second", [&](Composer& c, RecordingHost& h) { numpad(c); type(c, "g4"); settle(c);
        const PanelView v = c.panel(); if (v.rows.size() < 2) throw 1;
        const Candidate& second = (*v.cands)[v.rows[1]]; if (second.consumed) throw 2; const std::wstring want = second.wtext;
        Key n; n.vk = VK_NUMPAD2; if (!c.wants(n) || c.key(n) != Result::Eaten || c.composing()) throw 3;
        h.committed = h.committed == want ? L"ok" : h.committed + L" not " + want; }, L"ok");
    // on the second page 1 picks the first row there, the one the panel shows as 10 (it numbers the whole list)
    check("numpad on: 1 on the second page", [&](Composer& c, RecordingHost& h) { numpad(c); type(c, "xu3"); settle(c); press(c, VK_NEXT);
        const PanelView v = c.panel(); if (v.rows.empty() || v.rows[0] == 0) throw 1;     // (a list of one page)
        const Candidate& first = (*v.cands)[v.rows[0]]; if (first.consumed) throw 2; const std::wstring want = first.wtext;
        press(c, VK_NUMPAD1); if (c.composing()) throw 3;
        h.committed = h.committed == want ? L"ok" : h.committed + L" not " + want; }, L"ok");
    check("numpad on: 0 and + type, no list: digits", [&](Composer& c, RecordingHost& h) { numpad(c); type(c, "53"); settle(c); const std::wstring hl = highlighted(c);
        press(c, VK_NUMPAD0); press(c, VK_ADD); if (h.preedit != hl + L"0+") { h.committed = L"1 preedit:" + h.preedit; return; }
        press(c, VK_NUMPAD1); if (h.preedit != hl + L"0+1" || c.panel_visible()) { h.committed = L"2 preedit:" + h.preedit; return; }   // the place after them: no list
        press(c, VK_RETURN); h.committed = h.committed == hl + L"0+1" ? L"ok" : h.committed; }, L"ok");
    check("numpad on: a mark's list", [&](Composer& c, RecordingHost& h) { numpad(c, true); type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true);
        press(c, VK_DOWN); const PanelView v = c.panel(); if (!c.on_punct() || v.rows.size() != 4 || (*v.cands)[v.rows[3]].wtext != L"、") throw 1;
        Key n9; n9.vk = VK_NUMPAD9; if (c.key(n9) != Result::Eaten || h.preedit != L"今天，" || !c.on_punct()) { h.committed = L"9 preedit:" + h.preedit; return; }   // no 9 on this page: nothing
        press(c, VK_NUMPAD4); if (h.preedit != L"今天、" || !c.on_punct()) { h.committed = L"4 preedit:" + h.preedit; return; }   // the mark changes, as a click does
        press(c, VK_RETURN); }, L"今天、");
    check("numpad on: after a mark, the digit joins", [&](Composer& c, RecordingHost& h) { numpad(c, true); type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true);
        press(c, VK_NUMPAD3); if (h.preedit != L"今天，3") { h.committed = L"preedit:" + h.preedit; return; } press(c, VK_RETURN); }, L"今天，3");
    check("↓ after a mark: its list", [](Composer& c, RecordingHost& h) { keep_all(c); type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true);
        press(c, VK_DOWN); if (!c.on_punct() || highlighted(c) != L"，") { h.committed = L"highlighted:" + highlighted(c); return; }
        press(c, VK_DOWN); if (h.preedit != L"今天﹐" || highlighted(c) != L"﹐") { h.committed = L"preedit:" + h.preedit; return; }
        press(c, VK_UP); press(c, VK_DOWN); press(c, VK_RETURN); }, L"今天﹐");
    check("the list puts vertical forms last", [](Composer&, RecordingHost& h) { const auto l = Composer::punctuation_choices(L"【", L"【");
        std::wstring all; for (auto& x : l) all += x; h.committed = all; }, L"【『〔﹝「︹︻﹁﹃");
    check("記住上次選的標點", [](Composer& c, RecordingHost& h) { Settings s; s.punctuation_style = 1; s.remember_punctuation = true; c.set_settings(s);
        c.key(ctrl_key(VK_OEM_4)); press(c, VK_DOWN); for (int i = 0; i < 4; i++) press(c, VK_DOWN); if (h.preedit != L"「") { h.committed = L"preedit:" + h.preedit; return; }
        press(c, VK_RETURN); if (h.memory["w:C["] != L"「") throw 1;
        c.key(ctrl_key(VK_OEM_4)); if (h.preedit != L"「") throw 2; press(c, VK_DOWN); const PanelView v = c.panel(); if (!v.cands || v.cands->size() < 2 || (*v.cands)[1].wtext != L"【") throw 3;
        press(c, VK_RETURN);
        s.remember_punctuation = false; c.set_settings(s); c.key(ctrl_key(VK_OEM_4)); press(c, VK_RETURN); }, L"「「【");
    check("記住: a remembered mark that ends nothing stays", [](Composer& c, RecordingHost& h) { Settings s; s.punctuation_style = 1; s.remember_punctuation = true; c.set_settings(s);
        h.memory["w:C,"] = L"﹐"; type(c, "rup wu0 "); c.key(ctrl_key(VK_OEM_COMMA)); if (!c.composing()) throw 1; press(c, VK_RETURN); }, L"今天﹐");
    // State every app shares, kept by the engine (windows/docs/input-mode-memory.md): another composer on a connection of
    // its own stands for another app.  The engine of this run started with no 中/英 (-1), and keeps what it is told.
    auto other_app = [&](const std::function<void(Composer&, RecordingHost&)>& body) { RecordingHost h2; PipeEngine e2(pipe, EngineLaunch{}); Composer c2(h2, e2); c2.set_sharing(true); body(c2, h2); };
    auto answer = [](Composer& c) { c.ask_shared_state(); for (int i = 0; i < 100; i++) { c.pump(); if (auto a = c.take_shared_ascii()) return *a; Sleep(10); } return -9; };
    check("shared: 中/英 from app to app", [&](Composer& c, RecordingHost& h) { c.set_sharing(true);
        int got = answer(c); if (got != -1) throw 10 + got;                           // a new engine: none yet
        c.share_ascii(true); other_app([&](Composer& c2, RecordingHost&) { if (answer(c2) != 1) throw 2; c2.share_ascii(false); });
        if (answer(c) != 0) throw 3;
        // chosen here after the question went out: the answer, older than the choice, decides nothing
        c.ask_shared_state(); c.share_ascii(true); for (int i = 0; i < 50; i++) { c.pump(); Sleep(10); } if (c.take_shared_ascii()) throw 4;
        other_app([&](Composer& c2, RecordingHost&) { if (answer(c2) != 1) throw 5; });
        c.set_sharing(false); c.ask_shared_state(); for (int i = 0; i < 30; i++) { c.pump(); Sleep(10); } if (c.take_shared_ascii()) throw 6;   // not sharing: nothing asked
        c.set_sharing(true); c.share_ascii(false); h.committed = L"ok"; }, L"ok");
    check("shared: punctuation picked in one app types in another", [&](Composer& c, RecordingHost& h) { Settings s; s.punctuation_style = 1; s.remember_punctuation = true; c.set_settings(s); c.set_sharing(true);
        c.key(ctrl_key(VK_OEM_6)); for (int i = 0; i < 5; i++) press(c, VK_DOWN); const std::wstring picked = h.preedit; if (picked.empty() || picked == L"】") throw 1;
        press(c, VK_RETURN); if (h.committed != picked) throw 2;
        other_app([&](Composer& c2, RecordingHost& h2) { c2.set_settings(s); for (int i = 0; i < 20 && h2.memory["w:C]"] != picked; i++) answer(c2);   // (two connections: the question can overtake what the first app said a moment ago)
            if (h2.memory["w:C]"] != picked) throw 3;
            c2.key(ctrl_key(VK_OEM_6)); press(c2, VK_RETURN); if (h2.committed != picked) throw 4; });
        std::string file; if (FILE* f = _wfopen((state + L"\\shared_state.json").c_str(), L"rb")) { char b[4096]; file.assign(b, std::fread(b, 1, sizeof b, f)); std::fclose(f); }
        if (file.find("\"w:C]\"") == std::string::npos) throw 5;                   // kept on disk, for the next engine
        h.committed = L"ok"; }, L"ok");
    check("Backspace back over a mark", [](Composer& c, RecordingHost& h) { keep_all(c); type(c, "rup wu0 "); settle(c); press(c, VK_OEM_COMMA, true); type(c, "cl3"); settle(c);
        press(c, VK_BACK); if (h.preedit != L"今天，") { h.committed = L"1 preedit:" + h.preedit; return; }
        press(c, VK_BACK); if (h.preedit != L"ㄐㄧㄣˉ ㄊㄧㄢˉ") { h.committed = L"2 preedit:" + h.preedit; return; }
        settle(c); press(c, VK_RETURN); }, L"今天");
    check("Backspace on a mark", [](Composer& c, RecordingHost& h) { keep_all(c); type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true); press(c, VK_OEM_5); press(c, VK_LEFT);
        if (!c.on_punct()) throw 1;
        press(c, VK_BACK); if (h.preedit != L"今天，" || c.on_punct() || h.caret != -1) { h.committed = L"preedit:" + h.preedit; return; }   // the place after ，
        press(c, VK_DOWN); if (!c.on_punct()) throw 2; press(c, VK_RETURN); }, L"今天，");
    check("Delete a mark: the clauses stay apart", [](Composer& c, RecordingHost& h) { keep_all(c); type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true); type(c, "wu0 fu4"); settle(c);
        press(c, VK_LEFT); press(c, VK_LEFT); press(c, VK_DELETE); if (h.preedit != L"今天天氣" || h.caret != 2 || c.parts().size() != 3) { h.committed = L"preedit:" + h.preedit; return; }
        press(c, VK_RETURN); }, L"今天天氣");
    check("Delete after a clause", [](Composer& c, RecordingHost& h) { keep_all(c); type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true); type(c, "wu0 fu4"); settle(c);
        press(c, VK_LEFT); press(c, VK_LEFT); press(c, VK_LEFT); press(c, VK_DELETE); if (h.preedit != L"ㄐㄧㄣˉ ㄊㄧㄢˉ天氣" || c.parts().size() != 2) { h.committed = L"1 preedit:" + h.preedit; return; }
        press(c, VK_DELETE); if (h.preedit != L"ㄐㄧㄣˉ ㄊㄧㄢˉ天氣" || c.parts().size() != 2) { h.committed = L"2 preedit:" + h.preedit; return; }   // a clause after it: nothing
        settle(c); press(c, VK_RETURN); }, L"今天天氣");
    check("Esc: the last clause only", [](Composer& c, RecordingHost& h) { keep_all(c); type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true); type(c, "cl3");
        press(c, VK_ESCAPE); if (h.preedit != L"今天，" || !c.composing()) { h.committed = L"preedit:" + h.preedit; return; } press(c, VK_RETURN); }, L"今天，");
    check("Esc on a mark: everything", [](Composer& c, RecordingHost&) { keep_all(c); type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true); press(c, VK_DOWN); press(c, VK_ESCAPE); if (c.composing()) throw 1; }, L"");
    check("Ctrl+Space: English joins", [](Composer& c, RecordingHost&) { type(c, "rup wu0 "); if (c.key(ctrl_key(VK_SPACE)) != Result::Eaten || !c.ascii_mode() || !c.composing()) throw 1;
        Key o; o.vk = 'O'; c.key(o); Key sp; sp.vk = VK_SPACE; c.key(sp); Key k2; k2.vk = 'K'; k2.shift = true; c.key(k2);
        c.key(ctrl_key(VK_SPACE)); if (c.ascii_mode()) throw 2; type(c, "cl3"); settle(c); press(c, VK_RETURN); }, L"今天o K好");
    check("Backspace into English", [](Composer& c, RecordingHost& h) { type(c, "rup wu0 "); Key a; a.vk = 'A'; a.shift = true; c.key(a); c.key(a); type(c, "cl3");
        press(c, VK_BACK); if (h.preedit != L"今天AA") { h.committed = L"1 preedit:" + h.preedit; return; }
        press(c, VK_BACK); press(c, VK_BACK); if (h.preedit != L"ㄐㄧㄣˉ ㄊㄧㄢˉ") { h.committed = L"2 preedit:" + h.preedit; return; } press(c, VK_RETURN); }, L"今天");
    check("keys on a mark: a new clause after it", [](Composer& c, RecordingHost&) { keep_all(c); type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true); type(c, "cl3"); settle(c);
        press(c, VK_LEFT); press(c, VK_LEFT); if (!c.on_punct()) throw 1; type(c, "su3"); settle(c); press(c, VK_RETURN); }, L"今天，你好");
    check("Ctrl+Home, Ctrl+End", [](Composer& c, RecordingHost& h) { keep_all(c); type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true); type(c, "cl3"); settle(c);
        c.key(ctrl_key(VK_HOME)); if (h.preedit != L"今天，好" || h.caret != 0) { h.committed = L"1 preedit:" + h.preedit; return; }
        press(c, VK_BACK); if (h.preedit != L"今天，好" || h.caret != 0) { h.committed = L"2 preedit:" + h.preedit; return; }   // nothing before it
        c.key(ctrl_key(VK_END)); if (h.preedit != L"今天，ㄏㄠˇ") { h.committed = L"3 preedit:" + h.preedit; return; } press(c, VK_RETURN); }, L"今天，好");
    check("keys before everything", [](Composer& c, RecordingHost& h) { keep_all(c); type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true); type(c, "cl3"); settle(c);
        c.key(ctrl_key(VK_HOME)); type(c, "su3"); if (h.preedit != L"ㄋㄧˇ今天，好" || c.parts().size() != 4) { h.committed = L"preedit:" + h.preedit; return; } press(c, VK_ESCAPE); }, L"");
    check("Ctrl+End after a last mark", [](Composer& c, RecordingHost& h) { keep_all(c); type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true); press(c, VK_LEFT); press(c, VK_LEFT);
        c.key(ctrl_key(VK_END)); if (h.preedit != L"今天，" || h.caret != -1 || c.on_punct()) { h.committed = L"preedit:" + h.preedit; return; } press(c, VK_RETURN); }, L"今天，");
    check("one clause: ← → turn pages", [](Composer& c, RecordingHost& h) { type(c, "cl3"); settle(c); const PanelView before = c.panel();
        press(c, VK_RIGHT); h.committed = c.panel().highlighted == (int)before.rows.size() ? L"ok" : L"highlighted " + std::to_wstring(c.panel().highlighted);
        press(c, VK_NEXT); press(c, VK_PRIOR); press(c, VK_PRIOR); if (c.panel().highlighted != 0) h.committed = L"PgUp"; press(c, VK_ESCAPE); }, L"ok");
    check("Enter on a part, after a mark", [](Composer& c, RecordingHost&) { keep_all(c); type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true); type(c, "wu0 fu4cp3cl3"); settle(c);
        press(c, VK_TAB); press(c, VK_RETURN); if (!c.composing()) throw 1; settle(c); press(c, VK_RETURN); }, L"今天，天氣很好");
    check("a clause back in focus keeps its pick", [](Composer& c, RecordingHost& h) { keep_all(c); type(c, "cl3"); settle(c); const std::wstring w = pick_nth(c, 2);
        press(c, VK_OEM_5); type(c, "rup wu0 "); settle(c); press(c, VK_LEFT); press(c, VK_LEFT); press(c, VK_LEFT);
        if (h.preedit != L"ㄏㄠˇ、今天") { h.committed = L"preedit:" + h.preedit; return; } settle(c);
        if (highlighted(c) != w) { h.committed = L"highlighted " + highlighted(c) + L" not " + w; return; } press(c, VK_ESCAPE); }, L"");
    check("Shift+Space keeps the composition", [](Composer& c, RecordingHost&) { type(c, "rup wu0 "); Key k; k.vk = VK_SPACE; k.shift = true; if (c.key(k) != Result::Eaten || !c.composing()) throw 1; press(c, VK_RETURN); }, L"今天");
    check("500 characters at most", [](Composer& c, RecordingHost& h) { keep_all(c); for (int i = 0; i < Composer::kMaxChars; i++) press(c, VK_OEM_5);
        if (h.beeps) throw 1; press(c, VK_OEM_5); type(c, "c3"); if (h.beeps != 3 || !c.composing() || c.parts().size() != (size_t)Composer::kMaxChars + 1) throw 2; press(c, VK_ESCAPE); }, L"");

    now = "sentence";
    // 整句直出 (an option)
    check("sentence shown in the composition", [](Composer& c, RecordingHost& h) { sentence(c); type(c, "rup wu0 wu0 fu4cp3cl3"); settle(c); if (h.preedit != L"今天天氣很好") { h.committed = L"preedit:" + h.preedit; return; } press(c, VK_RETURN); }, L"今天天氣很好");
    check("go back and pick 妳", [](Composer& c, RecordingHost& h) { sentence(c);
        type(c, "su3cl3"); settle(c); press(c, VK_LEFT); press(c, VK_LEFT); if (h.caret != 0) throw 1;
        press(c, VK_DOWN); settle(c); const PanelView v = c.panel(); int at = -1;
        for (int i = 0; i < (int)v.cands->size(); i++) if ((*v.cands)[i].wtext == L"妳") at = i;
        if (at < 0) { h.committed = L"no 妳 in the list"; return; }
        c.select(at); if (h.preedit != L"妳好") { h.committed = L"preedit:" + h.preedit; return; } press(c, VK_RETURN); }, L"妳好");
    check("a pick holds while typing on", [](Composer& c, RecordingHost& h) { sentence(c);
        type(c, "su3"); settle(c); press(c, VK_DOWN); settle(c); const PanelView v = c.panel(); int at = -1;
        for (int i = 0; i < (int)v.cands->size(); i++) if ((*v.cands)[i].wtext == L"妳") at = i;
        if (at < 0) { h.committed = L"no 妳 in the list"; return; }
        c.select(at); type(c, "cl3"); settle(c); press(c, VK_RETURN); }, L"妳好");
    check("Backspace inside the sentence", [](Composer& c, RecordingHost&) { sentence(c); type(c, "su3cl3"); settle(c); press(c, VK_LEFT); press(c, VK_BACK); settle(c); press(c, VK_RETURN); }, L"好");
    check("Esc closes the list, Enter commits", [](Composer& c, RecordingHost&) { sentence(c); type(c, "rup wu0 "); settle(c); press(c, VK_DOWN); press(c, VK_ESCAPE); if (c.panel_visible()) throw 1; press(c, VK_RETURN); }, L"今天");   // (你好 is 妳好 by now: the earlier cases taught the memory)
    check("整句直出: Space after a tone commits", [](Composer& c, RecordingHost&) { sentence(c); type(c, "cl3"); settle(c); Key k; k.vk = VK_SPACE; c.key(k); if (c.composing()) throw 1; }, L"好");

    check("整句直出: Shift+letter commits", [](Composer& c, RecordingHost&) { sentence(c); type(c, "rup wu0 "); settle(c); Key k; k.vk = 'A'; k.shift = true; if (c.key(k) != Result::Pass || c.composing()) throw 1; }, L"今天");
    // 整句直出's list: the keypad's 1-9 pick as the main row's do (whatever 用數字小鍵盤選字 says): the n-th on the page shown
    check("整句直出: keypad 3 picks the third", [](Composer& c, RecordingHost& h) { sentence(c); type(c, "g3"); settle(c); press(c, VK_DOWN); settle(c);
        const PanelView v = c.panel(); if (v.rows.size() < 3) throw 1; const std::wstring want = (*v.cands)[v.rows[2]].wtext;
        Key n; n.vk = VK_NUMPAD3; if (c.key(n) != Result::Eaten || c.panel_visible() || h.preedit != want) { h.committed = L"preedit:" + h.preedit + L" not " + want; return; }
        press(c, VK_RETURN); h.committed = h.committed == want ? L"ok" : h.committed + L" not " + want; }, L"ok");
    check("整句直出: keypad 1 on the second page", [](Composer& c, RecordingHost& h) { sentence(c); type(c, "u3"); settle(c); press(c, VK_DOWN); settle(c); press(c, VK_NEXT);
        const PanelView v = c.panel(); if (v.rows.empty() || v.rows[0] == 0) throw 1;          // (a list of one page)
        const std::wstring want = (*v.cands)[v.rows[0]].wtext;
        press(c, VK_NUMPAD1); if (h.preedit != want) { h.committed = L"preedit:" + h.preedit + L" not " + want; return; }
        press(c, VK_RETURN); h.committed = h.committed == want ? L"ok" : h.committed + L" not " + want; }, L"ok");
    check("整句直出: keypad 0 closes and commits", [](Composer& c, RecordingHost&) { sentence(c); type(c, "rup wu0 "); settle(c); press(c, VK_DOWN); settle(c);
        Key n; n.vk = VK_NUMPAD0; if (c.key(n) != Result::Pass || c.composing()) throw 1; }, L"今天");   // the 0 itself goes to the app
    // each clause is remembered on its own (spec §5): picked once, it comes first the next time
    {
        std::wstring x, y;
        check("two clauses picked", [&](Composer& c, RecordingHost& h) { keep_all(c); type(c, "u4"); settle(c); x = pick_nth(c, 3); press(c, VK_OEM_5); type(c, "ru4"); settle(c); y = pick_nth(c, 3); press(c, VK_RETURN);
            h.committed = h.committed == x + L"、" + y && !x.empty() && !y.empty() ? L"ok" : h.committed + L" not " + x + L"、" + y; }, L"ok");
        check("... each remembered", [&](Composer& c, RecordingHost& h) { if (x.empty() || y.empty()) throw 1; type(c, "u4"); settle(c); const std::wstring a = highlighted(c); press(c, VK_ESCAPE);
            type(c, "ru4"); settle(c); const std::wstring b = highlighted(c); press(c, VK_ESCAPE);
            h.committed = a == x && b == y ? L"ok" : a + L"、" + b + L" not " + x + L"、" + y; }, L"ok");
    }
    if (!skipped()) {   // 用數字小鍵盤選字 while the answer for the keys typed has not come (an engine that never answers): the keypad's digit
        // does nothing - nothing picked, no digit in the composition
        struct Silent : EngineLink { bool send(const std::string&) override { return true; } bool next_line(std::string*, uint32_t) override { return false; } } silent;
        RecordingHost host; Composer c(host, silent); Settings s; s.numpad_select = true; c.set_settings(s);
        type(c, "cl3"); Key n; n.vk = VK_NUMPAD1; const bool eaten = c.key(n) == Result::Eaten;
        const bool ok = eaten && c.composing() && host.preedit == L"ㄏㄠˇ" && host.committed.empty(); failed += !ok;
        std::printf("%s %-34s preedit \"%s\"\n", ok ? "ok  " : "FAIL", "numpad on: no answer yet, nothing", u8(host.preedit).c_str());
    }
    if (!skipped()) {   // a second engine for the same pipe leaves at once instead of loading the model to find the pipe taken
        STARTUPINFOW si2{}; si2.cb = sizeof si2; PROCESS_INFORMATION p2{}; std::wstring again = cmd; const ULONGLONG t0 = GetTickCount64();
        const bool started = CreateProcessW(nullptr, &again[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si2, &p2) != 0;
        const bool gone = started && WaitForSingleObject(p2.hProcess, 1500) == WAIT_OBJECT_0;
        if (started && !gone) TerminateProcess(p2.hProcess, 0);
        if (started) { CloseHandle(p2.hProcess); CloseHandle(p2.hThread); }
        std::printf("%s %-34s (%llu ms)\n", gone ? "ok  " : "FAIL", "a second engine leaves at once", GetTickCount64() - t0); failed += !gone;
    }
    if (!skipped()) {   // cold start: the input method comes on with no engine running, and the person types at once.  The keys are
        // answered without waiting (bopomofo), and the candidates come by themselves once the engine is up.
        const std::wstring pipe2 = pipe + L"-cold", state2 = state + L"-cold"; CreateDirectoryW(state2.c_str(), nullptr);
        EngineLaunch l; l.exe = w(argv[1]);
        l.args = L"--command serve-pipe --pipe " + pipe2 + L" --decoder-dir \"" + P + L"\\decoder\" --char-to-keys \"" + w(argv[3]) + L"\" --state-dir \"" + state2 +
                 L"\" --fallback-aqds \"" + P + L"\\dict_store\\dictionary_fallback.v1.aqds\" --fallback-manifest \"" + P + L"\\dict_store\\dictionary_fallback.v1.aqds.manifest.json\"";
        RecordingHost host; PipeEngine engine(pipe2, l); Composer c(host, engine);
        const ULONGLONG t0 = GetTickCount64(); engine.prestart(); type(c, "rup wu0 "); const ULONGLONG typed = GetTickCount64() - t0;
        while (c.panel_raw() != "rup wu0 " && GetTickCount64() - t0 < 30000) { c.pump(); Sleep(20); }
        const ULONGLONG shown = GetTickCount64() - t0; const bool answered = c.panel_raw() == "rup wu0 ";
        press(c, VK_RETURN);
        const bool ok = typed < 300 && answered && host.committed == L"今天"; failed += !ok;
        std::printf("%s %-34s keys %llu ms, candidates at %llu ms, committed \"%s\"\n", ok ? "ok  " : "FAIL", "cold start: keys never wait", typed, shown, u8(host.committed).c_str());
        HANDLE h = CreateFileW(pipe2.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr); ULONG pid = 0;   // the engine it started, by its pipe
        if (h != INVALID_HANDLE_VALUE) { if (GetNamedPipeServerProcessId(h, &pid)) if (HANDLE e = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid)) { TerminateProcess(e, 0); WaitForSingleObject(e, 5000); CloseHandle(e); } CloseHandle(h); }
    }
    // 英文補完 (spec §9.1).  今天, then 英 mode, unless a case says otherwise.
    now = "english";
    const std::wstring own_file = state + L"\\english_words.tsv"; const std::string before_it = "Zwonce\t1\t5\nZwtwice\t2\t5\n";   // (an early build wrote words typed once, too)
    if (!skipped()) if (FILE* f = _wfopen(own_file.c_str(), L"wb")) { std::fwrite(before_it.data(), 1, before_it.size(), f); std::fclose(f); }
    if (!skipped()) {   // what it adds to the engine's memory, once the list is read, and the CPU time of three idle seconds after
        auto memory = [&] { PROCESS_MEMORY_COUNTERS_EX m{}; m.cb = sizeof m; K32GetProcessMemoryInfo(pi.hProcess, (PROCESS_MEMORY_COUNTERS*)&m, sizeof m); return (double)m.PrivateUsage / 1048576; };
        auto cpu = [&] { FILETIME a, b, k, u; GetProcessTimes(pi.hProcess, &a, &b, &k, &u); auto t = [](FILETIME f) { return ((uint64_t)f.dwHighDateTime << 32 | f.dwLowDateTime) / 10000.0; }; return t(k) + t(u); };
        PipeEngine e(pipe, EngineLaunch{}); std::string l; Sleep(1500);
        e.send("{\"schema\":\"aquatype-ui-shared-state/v1\",\"op\":\"get\",\"client_id\":\"t\"}\n"); e.next_line(&l, 5000);      // (the connection's own share)
        const double before = memory(); e.send("{\"schema\":\"aquatype-ui-english/v1\",\"op\":\"complete\",\"client_id\":\"t\",\"seq\":1,\"typed\":\"iph\"}\n");
        const bool answered = e.next_line(&l, 5000) && l.find("iPhone") != std::string::npos; const double after = memory(), c0 = cpu(); Sleep(3000); const double used = cpu() - c0;
        const bool ok = answered && after - before < 8 && used < 50; failed += !ok;
        std::printf("%s %-34s %.1f MB more (%.0f MB before), %.0f ms of CPU in 3 idle seconds\n", ok ? "ok  " : "FAIL", "補完: memory and idle CPU", after - before, before, used);
    }
    auto own_words = [&] { std::string t; if (FILE* f = _wfopen(own_file.c_str(), L"rb")) { char b[65536]; t.assign(b, std::fread(b, 1, sizeof b, f)); std::fclose(f); } return t; };
    auto today = [](Composer& c) { completing(c); type(c, "rup wu0 "); c.shift_tapped(); };
    // another app: a connection of its own, the same engine
    auto say = [&](const std::string& english, bool secure = false) { RecordingHost h2; h2.secure = secure; PipeEngine e2(pipe, EngineLaunch{}); Composer c2(h2, e2);
        completing(c2); type(c2, "rup wu0 "); c2.shift_tapped(); type_english(c2, english); press(c2, VK_RETURN); Sleep(80); return h2.committed; };
    auto offered = [&](const std::string& english, bool wanted = true) { RecordingHost h2; PipeEngine e2(pipe, EngineLaunch{}); Composer c2(h2, e2);
        completing(c2); type(c2, "rup wu0 "); c2.shift_tapped(); type_english(c2, english); const std::wstring s = suggestion(c2, wanted); press(c2, VK_ESCAPE); press(c2, VK_ESCAPE); return s; };
    check("英文補完 off: nothing changes", [&](Composer& c, RecordingHost& h) { for (int i = 0; i < 2; i++) { c.set_ascii(false); type(c, "rup wu0 "); c.shift_tapped(); type_english(c, "iphq");
        if (!suggestion(c, false).empty() || c.panel_visible()) throw 1;
        press(c, VK_TAB); press(c, VK_RIGHT); if (h.preedit != L"今天iphq" || !c.composing()) throw 2;   // neither key does anything there
        press(c, VK_RETURN); Sleep(80); } if (own_words() != before_it) throw 3; }, L"今天iphq今天iphq");   // nor is anything learned, typed twice
    check("補完: the file's words typed once are dropped", [&](Composer&, RecordingHost& h) { if (!offered("zwo", false).empty()) throw 1; h.committed = offered("zwt"); }, L"Zwtwice");
    check("補完: three letters for a common word", [&](Composer& c, RecordingHost& h) { today(c); type_english(c, "ip"); if (!suggestion(c, false).empty()) throw 1;
        type_english(c, "h"); const std::wstring s = suggestion(c); if (s != L"iPhone") { h.committed = L"suggested:" + s; return; }
        int o = 0, n = 0; if (h.preedit != L"今天iph" || !c.target_span(&o, &n) || o != 2 || n != 3) throw 2;   // only in the panel, which lines up with the word
        press(c, VK_TAB); if (h.preedit != L"今天iPhone" || !c.composing() || c.panel_visible()) throw 3; press(c, VK_RETURN); }, L"今天iPhone");
    check("補完: → takes it", [&](Composer& c, RecordingHost&) { today(c); type_english(c, "iph"); if (suggestion(c).empty()) throw 1; press(c, VK_RIGHT); press(c, VK_RIGHT); press(c, VK_RETURN); }, L"今天iPhone");
    check("補完: a click takes it", [&](Composer& c, RecordingHost&) { today(c); type_english(c, "iph"); if (suggestion(c).empty()) throw 1; c.select(0); press(c, VK_RETURN); }, L"今天iPhone");
    check("補完: Enter sends what was typed", [&](Composer& c, RecordingHost&) { today(c); type_english(c, "iph"); if (suggestion(c).empty()) throw 1; press(c, VK_RETURN); }, L"今天iph");
    check("補完: a full stop sends what was typed", [&](Composer& c, RecordingHost&) { completing(c); type(c, "rup wu0 "); type_english(c, "IPH"); if (suggestion(c).empty()) throw 1; press(c, VK_OEM_PERIOD, true); }, L"今天IPH。");
    check("補完: Esc closes it, then clears", [&](Composer& c, RecordingHost& h) { today(c); type_english(c, "iph"); if (suggestion(c).empty()) throw 1;
        press(c, VK_ESCAPE); if (h.preedit != L"今天iph" || c.panel_visible()) throw 2;
        type_english(c, "o"); if (!suggestion(c, false).empty()) throw 3;                                  // closed for this word
        type_english(c, " iph"); if (suggestion(c) != L"iPhone") throw 4; press(c, VK_ESCAPE);              // the next word has its own
        press(c, VK_ESCAPE); if (c.composing()) throw 5; }, L"");
    check("補完: a key that came with the answer", [&](Composer& c, RecordingHost& h) { today(c); type_english(c, "iph"); for (int i = 0; i < 200 && !c.suggesting(); i++) { Sleep(5); c.pump(); }
        press(c, VK_TAB); if (h.preedit != L"今天iph") throw 1; c.panel(); press(c, VK_TAB); press(c, VK_RETURN); }, L"今天iPhone");   // not shown yet: Tab is no answer to it
    check("補完: capitals", [&](Composer& c, RecordingHost& h) { completing(c); type(c, "rup wu0 "); std::wstring got;
        for (const char* t : {"IPH", "INF"}) { type_english(c, t); got += suggestion(c) + L" "; press(c, VK_TAB); type(c, "cl3"); }   // 中 mode, Shift held: all capitals
        c.shift_tapped(); for (const char* t : {"Iph", "inf", "Inf", "taiw", "Taiw"}) { type_english(c, t); got += suggestion(c) + L" "; press(c, VK_ESCAPE); type_english(c, " "); }
        press(c, VK_ESCAPE); h.committed = got; }, L"iPhone INFORMATION iPhone information Information Taiwan Taiwan ");
    check("補完: ... kept although something is reading the file", [&](Composer&, RecordingHost& h) { say("Zyqualba");      // (a backup, a virus scanner: the file cannot be replaced for a moment)
        RecordingHost h2; PipeEngine e2(pipe, EngineLaunch{}); Composer c2(h2, e2); today(c2); type_english(c2, "Zyqualba");
        FILE* reading = _wfopen(own_file.c_str(), L"rb"); if (!reading) throw 1; press(c2, VK_RETURN); Sleep(40);
        std::fseek(reading, 0, SEEK_SET); char b[65536]; const std::string held(b, std::fread(b, 1, sizeof b, reading)); std::fclose(reading); if (held.find("Zyqualba") != std::string::npos) throw 2;
        Sleep(400); if (own_words().find("Zyqualba\t2\t") == std::string::npos) throw 3; h.committed = h2.committed; }, L"今天Zyqualba");
    check("補完: one's own word, after two times", [&](Composer&, RecordingHost& h) { if (say("Zqorblax") != L"今天Zqorblax") throw 1; if (!offered("zqo", false).empty()) throw 2;
        if (own_words().find("Zqorblax") != std::string::npos) throw 5;                                      // the first time: in memory only
        say("Zqorblax"); if (own_words().find("Zqorblax\t2\t") == std::string::npos || own_words().find("Zwonce") != std::string::npos) throw 3;
        if (!offered("z", false).empty()) throw 4; h.committed = offered("zq"); }, L"Zqorblax");              // from another app, two letters
    check("補完: an address is one word", [&](Composer&, RecordingHost& h) { for (int i = 0; i < 2; i++) say("ming.w+x@example.tw."); if (own_words().find("ming.w+x@example.tw\t2\t") == std::string::npos) throw 1;
        h.committed = offered("mi") + L" " + offered("ming.w+x@e"); }, L"ming.w+x@example.tw ming.w+x@example.tw");
    check("補完: words followed by Chinese are learned", [&](Composer&, RecordingHost& h) {
        for (int i = 0; i < 2; i++) { RecordingHost h2; PipeEngine e2(pipe, EngineLaunch{}); Composer c2(h2, e2); completing(c2); type(c2, "rup wu0 "); c2.shift_tapped(); type_english(c2, "Quuxify and Quibbo"); c2.shift_tapped(); type(c2, "cl3"); press(c2, VK_RETURN); Sleep(80); if (h2.committed != L"今天Quuxify and Quibbo好") throw 1; }
        h.committed = offered("quu") + L" " + offered("qui"); }, L"Quuxify Quibbo");
    check("補完: nothing in a password field", [&](Composer& c, RecordingHost& h) { for (int i = 0; i < 2; i++) say("Hunterpass", true); say("Hunterpass"); if (own_words().find("Hunterpass") != std::string::npos || !offered("hunterp", false).empty()) throw 1;   // elsewhere once: still its first time
        h.secure = true; today(c); type_english(c, "iph"); if (!suggestion(c, false).empty()) throw 2; press(c, VK_ESCAPE); }, L"");
    check("補完: a private window: shown, not learned", [&](Composer& c, RecordingHost& h) { h.unlearned = true; for (int i = 0; i < 2; i++) { c.set_ascii(false); today(c); type_english(c, "Privaxle"); press(c, VK_RETURN); Sleep(80); }
        if (own_words().find("Privaxle") != std::string::npos || !offered("privax", false).empty()) throw 1; c.set_ascii(false); today(c); type_english(c, "iph"); if (suggestion(c) != L"iPhone") throw 2; press(c, VK_TAB); press(c, VK_RETURN); }, L"今天Privaxle今天Privaxle今天iPhone");
    check("補完: a shortcut's commit is not learned", [&](Composer& c, RecordingHost&) { for (int i = 0; i < 2; i++) { c.set_ascii(false); today(c); type_english(c, "Vexqillar"); c.key(ctrl_key('A')); Sleep(80); }
        say("Vexqillar"); if (own_words().find("Vexqillar") != std::string::npos || !offered("vexq", false).empty()) throw 1; }, L"今天Vexqillar今天Vexqillar");
    check("補完: nothing when the likeliest is a letter away", [&](Composer& c, RecordingHost&) { today(c); for (const char* t : {"informatio", "hav", "peopl", "Taiwa"}) { type_english(c, t); if (!suggestion(c, false).empty()) throw 1; press(c, VK_TAB); type_english(c, " "); }
        type_english(c, "havi"); if (suggestion(c) != L"having") throw 2; press(c, VK_TAB); press(c, VK_RETURN); }, L"今天informatio hav peopl Taiwa having");
    check("補完: only the last word", [&](Composer& c, RecordingHost& h) { today(c); type_english(c, "my iph"); if (suggestion(c) != L"iPhone") throw 1; int o = 0, n = 0; if (!c.target_span(&o, &n) || o != 5 || n != 3) throw 2;
        press(c, VK_TAB); if (h.preedit != L"今天my iPhone") throw 3; type_english(c, " inf"); if (suggestion(c) != L"information") throw 4; press(c, VK_TAB); press(c, VK_RETURN); }, L"今天my iPhone information");
    check("補完: keypad digits, then a word", [&](Composer& c, RecordingHost& h) { completing(c); type(c, "rup wu0 "); press(c, VK_NUMPAD3); if (!suggestion(c, false).empty()) throw 1;
        type_english(c, "IPH"); if (suggestion(c) != L"3iPhone") throw 2; press(c, VK_TAB); if (h.preedit != L"今天3iPhone") throw 3;
        Settings s = c.settings(); s.numpad_select = true; c.set_settings(s); press(c, VK_ADD); type_english(c, "IPH"); if (suggestion(c) != L"iPhone") throw 4;
        press(c, VK_NUMPAD1); if (h.preedit != L"今天3iPhone+IPH1" || c.suggesting()) throw 5; type(c, "cl3"); settle(c); press(c, VK_RETURN); }, L"今天3iPhone+IPH1好");   // 用數字小鍵盤選字: a digit is no pick here
    check("補完: Chinese after it", [&](Composer& c, RecordingHost& h) { today(c); type_english(c, "iph"); if (suggestion(c).empty()) throw 1; c.shift_tapped(); if (c.suggesting()) throw 2;
        type(c, "cl3"); settle(c); const PanelView v = c.panel(); if (v.suggestion || !c.panel_visible() || highlighted(c) != L"好") throw 3; press(c, VK_TAB); if (h.preedit != L"今天iphㄏㄠˇ") throw 4; press(c, VK_HOME); press(c, VK_RETURN); }, L"今天iph好");
    check("補完: in the middle of a sentence", [&](Composer& c, RecordingHost& h) { completing(c); type(c, "rup wu0 "); press(c, VK_OEM_5); type(c, "cl3"); settle(c); press(c, VK_LEFT);   // 今天、|好
        type_english(c, "IPH"); if (suggestion(c) != L"iPhone") throw 1; press(c, VK_RIGHT); if (h.preedit != L"今天、IPHㄏㄠˇ" || c.suggesting()) { h.committed = L"1 preedit:" + h.preedit; return; }   // → moves on, as always
        press(c, VK_LEFT); type_english(c, "IPH"); if (!suggestion(c, false).empty()) throw 2; press(c, VK_ESCAPE); if (c.composing()) throw 3;            // right before other English: none
        type(c, "rup wu0 "); press(c, VK_OEM_5); type(c, "cl3"); settle(c); press(c, VK_LEFT); type_english(c, "IPH"); if (suggestion(c) != L"iPhone") throw 4;
        press(c, VK_TAB); if (h.preedit != L"今天、iPhone好" || h.caret != 9) { h.committed = L"2 preedit:" + h.preedit; return; } press(c, VK_RETURN); }, L"今天、iPhone好");
    check("補完: Backspace asks again", [&](Composer& c, RecordingHost&) { today(c); type_english(c, "iphq"); if (!suggestion(c, false).empty()) throw 1; press(c, VK_BACK); if (suggestion(c) != L"iPhone") throw 2;
        for (int i = 0; i < 3; i++) press(c, VK_BACK); if (c.suggesting()) throw 3; press(c, VK_ESCAPE); }, L"");
    check("補完: 整句直出 has none", [&](Composer& c, RecordingHost&) { Settings s; s.sentence_preedit = true; s.english_completion = 1; c.set_settings(s); type(c, "rup wu0 "); settle(c); Key k; k.vk = 'I'; k.shift = true;
        if (c.key(k) != Result::Pass || c.composing() || c.panel_visible()) throw 1; }, L"今天");
    check("補完: which words are learned", [](Composer&, RecordingHost& h) { std::wstring t; for (const wchar_t* x : {L"Hello, my e-mail: a_b@c.io. GPT-4 is ok (v2.0)", L"iPhone+iPad 12.5 -x- don't ㄅ"}) for (auto& s : Composer::english_words(x)) t += std::wstring(s.begin(), s.end()) + L"|"; h.committed = t; }, L"Hello|e-mail|a_b@c.io|GPT-4|v2.0|iPhone|iPad|don't|");
    if (!skipped()) {   // its cost: the engine's memory before and after the list is read is in the engine's log; here the time an answer takes, the
        // engine idle and while it decodes for another app - and that decode's answer still comes (a lookup stops nothing)
        auto rounds = [&](PipeEngine& e, int n, int pause) { LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); std::vector<double> ms; std::string l;
            for (int i = 0; i < n; i++) { QueryPerformanceCounter(&a); e.send("{\"schema\":\"aquatype-ui-english/v1\",\"op\":\"complete\",\"client_id\":\"t\",\"seq\":1,\"typed\":\"con\"}\n"); if (!e.next_line(&l, 5000)) return -1.0; QueryPerformanceCounter(&b); ms.push_back((b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart); Sleep(pause); }
            std::sort(ms.begin(), ms.end()); std::printf("     answers: median %.2f ms, 95%% %.2f ms, longest %.2f ms (%d)\n", ms[ms.size() / 2], ms[ms.size() * 95 / 100], ms.back(), n); return ms[ms.size() / 2]; };
        PipeEngine e(pipe, EngineLaunch{}); const double idle = rounds(e, 100, 2);
        RecordingHost host; PipeEngine other(pipe, EngineLaunch{}); Composer c(host, other); type(c, "rup wu0 wu0 fu4cp3cl3ji3ap7au/6wu0 vu84j3d9 cjo4");
        const double busy = rounds(e, 40, 2); press(c, VK_RETURN);
        const bool ok = idle >= 0 && idle < 5 && busy >= 0 && busy < 20 && host.committed.size() >= 14; failed += !ok;
        std::printf("%s %-34s committed \"%s\"\n", ok ? "ok  " : "FAIL", "補完: beside a decode", u8(host.committed).c_str());
    }
    // Lines of keys from a file, typed at full speed with 中英混打 on and sent with Enter (capitals: Shift): one line each with
    // what was sent, how many English parts it had, and the English offered in the list for the last keys.  For scoring sets of
    // mixed typing, which are not kept here.
    if (part == "keysfile" && argc > 7) {
        FILE* in = _wfopen(w(argv[6]).c_str(), L"rb"); FILE* out = _wfopen(w(argv[7]).c_str(), L"wb"); if (!in || !out) return 2;
        PipeEngine e(pipe, EngineLaunch{}); static char line[8192]; const bool off = argc > 8;
        while (std::fgets(line, sizeof line, in)) {
            std::string keys = line; while (!keys.empty() && (keys.back() == '\n' || keys.back() == '\r')) keys.pop_back();
            RecordingHost h; Composer c(h, e); Settings s; s.mixed_typing = !off; c.set_settings(s);
            for (char ch : keys) { Key k; const bool cap = ch >= 'A' && ch <= 'Z'; const char* sh = std::strchr("<,>.?/:;\"'{[}]!1@2(9)0_-+=", ch); k.shift = cap; k.vk = cap ? (uint32_t)ch : 0;
                if (!cap) { const size_t at = sh ? sh - "<,>.?/:;\"'{[}]!1@2(9)0_-+=" : 1; if (sh && at % 2 == 0) { k.shift = true; k.vk = vk_of(sh[1]); } else k.vk = vk_of(ch); } c.key(k); }
            std::string offer; int english = 0;
            if (c.composing() && !c.on_empty_clause_for_test()) { for (int i = 0; i < 400 && c.panel_raw() != c.raw_for_test(); i++) { Sleep(2); c.pump(); } const PanelView v = c.panel(); if (v.cands) for (auto& x : *v.cands) if (x.english) offer = x.text; }
            if (c.preedit_stale()) c.refresh_preedit();
            for (auto& p : c.parts()) english += p.kind == Seg::English; english += c.letters_shown();
            for (int i = 0; i < 9 && c.composing(); i++) press(c, VK_RETURN);
            std::fprintf(out, "%s\t%d\t%s\n", u8(h.committed).c_str(), english, offer.c_str());
        }
        std::fclose(in); std::fclose(out); TerminateProcess(pi.hProcess, 0); return 0;
    }

    // 中英混打 (spec §9.3)
    now = "mixed";
    auto mix = [](Composer& c) { Settings s; s.mixed_typing = true; c.set_settings(s); };
    // the letters as the composition shows them, once the engine has said what they are
    auto shows = [](Composer& c, RecordingHost& h, const std::wstring& want) { for (int i = 0; i < 200; i++) { c.pump(); if (c.preedit_stale()) c.refresh_preedit(); if (h.preedit == want) return true; Sleep(5); } return false; };
    check("混打 off: nothing changes", [&](Composer& c, RecordingHost& h) { type(c, "iphone "); for (auto& p : c.parts()) if (p.kind == Seg::English) throw 1; if (h.preedit.find(L'i') != std::wstring::npos) throw 2; press(c, VK_ESCAPE); }, L"");
    check("混打: a word in a sentence", [&](Composer& c, RecordingHost&) { mix(c); type(c, "ji3m/4iphone q9 5l4"); press(c, VK_RETURN); }, L"我用iPhone 拍照");
    check("混打: typed slowly", [&](Composer& c, RecordingHost& h) { mix(c); type(c, "ji3m/4"); settle(c); type(c, "iph"); settle(c); if (h.preedit.find(L"iph") != std::wstring::npos) throw 1;
        type(c, "o"); if (!shows(c, h, L"ㄨㄛˇ ㄩㄥˋ ipho") || c.panel_visible()) throw 2; int o = 0, n = 0; if (!c.target_span(&o, &n) || o != 8 || n != 4) throw 3;
        type(c, "ne "); if (h.preedit != L"我用iPhone ") throw 4; type(c, "q9 5l4"); press(c, VK_RETURN); }, L"我用iPhone 拍照");
    check("混打: Enter sends the letters shown", [&](Composer& c, RecordingHost& h) { mix(c); type(c, "ji3m/4meeting"); if (!shows(c, h, L"ㄨㄛˇ ㄩㄥˋ meeting")) throw 1; press(c, VK_RETURN); }, L"我用meeting");
    check("混打: a full stop after the letters", [&](Composer& c, RecordingHost& h) { mix(c); type(c, "ji3m/4github"); if (!shows(c, h, L"ㄨㄛˇ ㄩㄥˋ github")) throw 1; press(c, VK_OEM_PERIOD, true); }, L"我用GitHub。");
    check("混打: words one after another", [&](Composer& c, RecordingHost&) { mix(c); type(c, "good morning cl3"); press(c, VK_RETURN); }, L"good morning 好");
    check("混打: ↓ brings the Chinese back", [&](Composer& c, RecordingHost& h) { mix(c); type(c, "ji3cup "); if (h.preedit != L"我cup ") throw 1; press(c, VK_DOWN); if (h.preedit != L"ㄨㄛˇ ㄏㄧㄣˉ" || !c.panel_visible() || c.parts().size() != 1) throw 2;
        settle(c); const PanelView v = c.panel(); if (!v.cands || v.cands->size() < 2 || !(*v.cands)[1].english || (*v.cands)[1].wtext != L"cup") throw 3;
        press(c, VK_DOWN); press(c, VK_RETURN); if (h.preedit != L"我cup ") throw 4; press(c, VK_RETURN); }, L"我cup ");
    check("混打: ↓ on the letters shown", [&](Composer& c, RecordingHost& h) { mix(c); type(c, "meet"); if (!shows(c, h, L"meet")) throw 1; press(c, VK_DOWN); if (h.preedit != L"ㄩㄍㄍㄔ") throw 2; if (!c.panel_visible()) throw 3; press(c, VK_ESCAPE); if (c.composing()) throw 4; }, L"");
    check("混打: 因 stays first, up is offered", [&](Composer& c, RecordingHost& h) { mix(c); type(c, "up "); settle(c); if (h.preedit != L"ㄧㄣˉ") throw 1; const PanelView v = c.panel(); if (!v.cands || (*v.cands)[0].english || !(*v.cands)[1].english) throw 2;
        press(c, VK_DOWN); press(c, VK_RETURN); if (h.preedit != L"up ") throw 3; press(c, VK_RETURN); }, L"up ");
    check("混打: ok needs no choice", [&](Composer& c, RecordingHost&) { mix(c); type(c, "ok rup wu0 "); press(c, VK_RETURN); }, L"ok 今天");
    check("混打: a word no list has is offered", [&](Composer& c, RecordingHost& h) { mix(c); type(c, "ji3zqvexil "); settle(c); const PanelView v = c.panel(); if (!v.cands || v.cands->size() < 2 || !(*v.cands)[1].english) throw 1;
        press(c, VK_DOWN); press(c, VK_RETURN); if (h.preedit != L"我zqvexil ") throw 2; press(c, VK_RETURN); }, L"我zqvexil ");
    check("混打: ... and known after two times", [&](Composer& c, RecordingHost&) { mix(c); type(c, "zqvexil "); settle(c); press(c, VK_DOWN); press(c, VK_RETURN); press(c, VK_RETURN); Sleep(50); type(c, "zqvexil "); press(c, VK_RETURN); }, L"zqvexil zqvexil ");
    check("混打: a capital first", [&](Composer& c, RecordingHost& h) { mix(c); type(c, "ji3"); Key k; k.vk = 'T'; k.shift = true; c.key(k); type(c, "aipei "); if (h.preedit != L"我Taipei ") throw 1; press(c, VK_DOWN); if (h.preedit.find(L"我T") != 0 || h.preedit.find(L"aipei") != std::wstring::npos) throw 2; press(c, VK_ESCAPE); press(c, VK_RETURN); }, L"我T");
    check("混打: Backspace takes the space", [&](Composer& c, RecordingHost& h) { mix(c); type(c, "ji3m/4iphone "); press(c, VK_BACK); if (h.preedit != L"我用iPhone") throw 1; type(c, "q9 5l4"); press(c, VK_RETURN); }, L"我用iPhone拍照");
    check("混打: ← and Shift+a letter after the letters", [&](Composer& c, RecordingHost& h) { mix(c); type(c, "ji3meeting"); if (!shows(c, h, L"ㄨㄛˇ meeting")) throw 1; press(c, VK_LEFT); if (h.preedit != L"ㄨㄛˇmeeting") throw 2; press(c, VK_RIGHT); Key k; k.vk = 'A'; k.shift = true; c.key(k); if (h.preedit != L"我meetingA") throw 3; press(c, VK_RETURN); }, L"我meetingA");
    check("混打: 補完 takes the letters", [&](Composer& c, RecordingHost& h) { Settings s; s.mixed_typing = true; s.english_completion = 1; c.set_settings(s); type(c, "ji3info"); if (!shows(c, h, L"ㄨㄛˇ info")) throw 1; if (suggestion(c) != L"information") throw 2; press(c, VK_TAB); if (h.preedit != L"我information") throw 3; press(c, VK_RETURN); }, L"我information");
    check("混打: Chinese right after a word", [&](Composer& c, RecordingHost& h) { mix(c); type(c, "ji3y94m/4pythonvu"); if (!shows(c, h, L"ㄨㄛˇ ㄗㄞˋ ㄩㄥˋ python ㄒㄧ")) throw 1; type(c, ",3t/6g4"); if (h.preedit.find(L"我在用Python") != 0) throw 2; press(c, VK_RETURN); }, L"我在用Python寫程式");
    check("混打: ... with the first tone, short words", [&](Composer& c, RecordingHost&) { mix(c); type(c, "1; ji3checku vu84"); press(c, VK_RETURN); press(c, VK_RETURN); type(c, "5k4u;4oka87"); press(c, VK_RETURN); }, L"幫我check一下這樣ok嗎");
    check("混打: ... Backspace, ↓: Chinese again", [&](Composer& c, RecordingHost& h) { mix(c); type(c, "ji3m/4pythonvu,3"); press(c, VK_BACK); if (h.preedit != L"我用Python") throw 1; press(c, VK_DOWN); if (h.preedit.find(L"ython") != std::wstring::npos) throw 2; press(c, VK_ESCAPE); press(c, VK_ESCAPE); }, L"");
    check("混打: ok shows, and a full stop", [&](Composer& c, RecordingHost& h) { mix(c); type(c, "ok"); if (!shows(c, h, L"ok")) throw 1; press(c, VK_OEM_PERIOD, true); }, L"ok。");
    check("混打: cut at the commoner word, acronyms", [&](Composer& c, RecordingHost&) { mix(c); type(c, "y94officeru8 10 "); press(c, VK_RETURN); press(c, VK_RETURN); type(c, "2k7cpucp3dj94"); press(c, VK_RETURN); }, L"在office加班的CPU很快");
    check("混打: a password field has none", [&](Composer& c, RecordingHost& h) { h.secure = true; mix(c); type(c, "meeting "); for (auto& p : c.parts()) if (p.kind == Seg::English) throw 1; press(c, VK_ESCAPE); }, L"");
    check("混打: 整句直出 has none", [&](Composer& c, RecordingHost&) { Settings s; s.sentence_preedit = true; s.mixed_typing = true; c.set_settings(s); type(c, "ok "); press(c, VK_ESCAPE); }, L"");
    check("混打: plain Chinese as before", [&](Composer& c, RecordingHost&) { mix(c); type(c, "rup wu0 wu0 fu4cp3cl3"); press(c, VK_RETURN); }, L"今天天氣很好");
    // 英文模式也補 (spec §9.2): English typed straight into an app.  The document is a TextBox; the engine is the real one.
    now = "typing";
    auto box = [&](const char* name, int accept, const std::function<void(TextBox&)>& body, const std::wstring& want, bool can_replace = true) {
        if (skipped()) return;
        PipeEngine engine(pipe, EngineLaunch{}); engine.send("{\"schema\":\"aquatype-ui-shared-state/v1\",\"op\":\"get\",\"client_id\":\"t\"}\n");   // connected: these keys come faster than any person's
        TextBox b(engine, accept, can_replace); int threw = 0;
        try { body(b); } catch (int e) { threw = e; }
        const bool ok = !threw && b.text == want; failed += !ok;
        std::printf("%s %-46s \"%s\"%s\n", ok ? "ok  " : "FAIL", name, u8(b.text).c_str(), ok ? "" : (" threw " + std::to_string(threw) + ", want \"" + u8(want) + "\"").c_str()); };
    box("英文模式: four letters, then Tab", 0, [](TextBox& b) { b.type("goo"); if (!b.offer(false).empty()) throw 1; b.type("g"); if (b.offer() != L"google" && b.offer() != L"Google") throw 2; b.key(VK_TAB); if (b.app_got(VK_TAB) || !b.t.word().empty()) throw 3; b.key(VK_TAB); if (!b.app_got(VK_TAB)) throw 4; }, L"Google");
    box("英文模式: an ordinary word", 0, [](TextBox& b) { b.type("I need infor"); if (b.offer() != L"information") throw 1; const PanelView v = b.t.panel(); if (!v.suggestion || std::wstring(v.key) != L"Tab" || v.rows.size() != 1 || v.highlighted >= 0) throw 2; b.key(VK_TAB); b.type("."); }, L"I need information.");
    box("英文模式: → takes it too", 0, [](TextBox& b) { b.type("infor"); if (b.offer().empty()) throw 1; b.key(VK_RIGHT); if (b.app_got(VK_RIGHT)) throw 2; b.key(VK_RIGHT); if (!b.app_got(VK_RIGHT)) throw 3; }, L"information");
    box("英文模式: nothing for a word as it is", 0, [](TextBox& b) { for (const char* w : {"port", "even", "Peng", "Kang", "Chen", "univ", "struct", "multi", "corp", "Kuan"}) { b.type(w); if (!b.offer(false).empty()) { b.text += L"→" + b.t.word(); return; } b.key(VK_TAB); if (!b.app_got(VK_TAB)) throw 1; b.type(" "); } b.text = L"none"; }, L"none");
    box("英文模式: Space takes it, with a space", 1, [](TextBox& b) { b.type("infor"); if (b.offer().empty()) throw 1; if (std::wstring(b.t.panel().key) != L"空白鍵") throw 2; Sleep(320); b.key(VK_SPACE, L' '); if (b.app_got(VK_SPACE)) throw 3; b.type("ab"); }, L"information ab");
    box("英文模式: Space right after is a space", 1, [](TextBox& b) { b.type("situat"); if (b.offer().empty()) throw 1; Sleep(100); b.key(VK_SPACE, L' '); if (!b.app_got(VK_SPACE)) throw 2; }, L"situat ");
    box("英文模式: shown over several letters, from the first", 1, [](TextBox& b) { b.type("info"); if (!b.offer(false).empty()) throw 1; b.type("r"); if (b.offer() != L"information") throw 2; Sleep(320); b.type("m"); if (!b.offer(false).empty() && b.t.word() != L"information") throw 3; b.type("a"); if (b.offer() != L"information") throw 4; }, L"informa");
    box("英文模式: Shift+Space, a held Space", 1, [](TextBox& b) { b.type("populat"); if (b.offer().empty()) throw 1; Sleep(320); b.key(VK_SPACE, L' ', true); if (!b.app_got(VK_SPACE)) throw 2; b.type("condit"); if (b.offer().empty()) throw 3; Sleep(320); b.key(VK_SPACE, L' ', false, false, true); if (!b.app_got(VK_SPACE)) throw 4; }, L"populat condit ");
    box("英文模式: with Space chosen, Tab is the app's", 1, [](TextBox& b) { b.type("docume"); if (b.offer().empty()) throw 1; b.key(VK_TAB); if (!b.app_got(VK_TAB)) throw 2; }, L"docume");
    box("英文模式: with Tab chosen, Space is the app's", 0, [](TextBox& b) { b.type("equipm"); if (b.offer().empty()) throw 1; Sleep(320); b.key(VK_SPACE, L' '); if (!b.app_got(VK_SPACE)) throw 2; }, L"equipm ");
    box("英文模式: only →", 2, [](TextBox& b) { b.type("improv"); b.type("em"); if (b.offer().empty() || std::wstring(b.t.panel().key) != L"→") throw 1; b.key(VK_TAB); if (!b.app_got(VK_TAB)) throw 2; b.type("e"); if (b.offer().empty()) throw 3; Sleep(320); b.key(VK_RIGHT); if (b.app_got(VK_RIGHT)) throw 4; }, L"improvement");
    box("英文模式: Shift+Tab, Ctrl+→ are the app's", 0, [](TextBox& b) { b.type("infor"); if (b.offer().empty()) throw 1; b.key(VK_TAB, 0, true); if (!b.app_got(VK_TAB)) throw 2; b.type("ma"); if (b.offer().empty()) throw 3; b.key(VK_RIGHT, 0, false, true); if (!b.app_got(VK_RIGHT)) throw 4; }, L"informa");
    box("英文模式: Esc closes it, and only it", 0, [](TextBox& b) { b.type("infor"); if (b.offer().empty()) throw 1; b.key(VK_ESCAPE); if (b.app_got(VK_ESCAPE) || !b.t.word().empty()) throw 2; b.type("ma"); if (!b.offer(false).empty()) throw 3;
        b.key(VK_ESCAPE); if (!b.app_got(VK_ESCAPE)) throw 4; b.type(" infor"); if (b.offer().empty()) throw 5; }, L"informa infor");
    box("英文模式: a key before the text is read", 0, [](TextBox& b) { b.type("mathem"); if (b.offer().empty()) throw 1; b.late = true; b.type("a"); if (b.t.word().empty()) throw 2; b.key(VK_TAB); if (!b.app_got(VK_TAB)) throw 3; }, L"mathema");   // (what shows stays up, but no key takes it)
    box("英文模式: something after the caret", 0, [](TextBox& b) { b.text = L" more"; b.type("infor"); if (!b.offer(false).empty()) throw 1; b.text = L"\nnext line"; b.at = 0; b.t.leave(); b.type("infor"); if (b.offer().empty()) throw 2; b.key(VK_RIGHT); }, L"information\nnext line");
    box("英文模式: capitals", 0, [](TextBox& b) { for (const char* w : {"ipho", "IPHO", "Infor", "INFOR", "taiw"}) { b.type(w); if (b.offer().empty()) throw 1; b.key(VK_TAB); b.type(" "); } }, L"iPhone iPhone Information INFORMATION Taiwan ");
    box("英文模式: letters that cannot be replaced", 0, [](TextBox& b) { b.type("ipho"); if (!b.offer(false).empty()) throw 1; b.type(" iPho"); if (b.offer() != L"iPhone") throw 2; b.key(VK_TAB); }, L"ipho iPhone", false);
    box("英文模式: not in a path or an address", 0, [](TextBox& b) { for (const char* w : {"/infor", "\\infor", "a:infor", "--infor", ".infor"}) { b.type(w); if (!b.offer(false).empty()) throw 1; b.type(" "); } b.type("(infor"); if (b.offer().empty()) throw 2; b.text = L"用"; b.at = 1; b.t.leave(); b.type("infor"); if (b.offer().empty()) throw 3; b.key(VK_TAB); }, L"用information");
    box("英文模式: Backspace, then on", 0, [](TextBox& b) { b.type("infox"); if (!b.offer(false).empty()) throw 1; b.key(VK_BACK); if (!b.offer(false).empty()) throw 2; b.type("r"); if (b.offer() != L"information") throw 3; b.key(VK_BACK); if (!b.t.word().empty()) throw 4; }, L"info");
    box("英文模式: a click elsewhere", 0, [](TextBox& b) { b.type("ab infor"); if (b.offer().empty()) throw 1; b.at = 2; b.changed(); if (!b.t.word().empty()) throw 2; b.key(VK_TAB); if (!b.app_got(VK_TAB)) throw 3; b.at = b.text.size(); b.changed(); if (!b.offer(false).empty()) throw 4; b.type("m"); b.type("a"); if (b.offer().empty()) throw 5; }, L"ab informa");
    box("英文模式: something selected", 0, [](TextBox& b) { b.type("infor"); if (b.offer().empty()) throw 1; b.at = 0; b.selected = 5; b.changed(); if (!b.t.word().empty()) throw 2; b.type("x"); if (!b.offer(false).empty()) throw 3; }, L"x");
    box("英文模式: the text changed meanwhile", 0, [](TextBox& b) { b.type("infor"); if (b.offer().empty()) throw 1; b.text = L"other"; b.key(VK_TAB); if (!b.app_got(VK_TAB)) throw 2; }, L"other");   // an app that has not said so: Tab stays the app's
    box("英文模式: a password field", 0, [](TextBox& b) { b.secret = true; for (int i = 0; i < 3; i++) b.type("Secretpass "); if (!b.offer(false).empty()) throw 1; }, L"Secretpass Secretpass Secretpass ");
    // what is learned: words the lists do not have, letters alone, typed to their end, from their first letter; the second time
    auto twice = [&](TextBox& b, const std::string& w) { for (int i = 0; i < 2; i++) b.type(w); b.offer(false); Sleep(60); };
    box("英文模式: one's own word", 0, [&](TextBox& b) { b.type("Vorblatt "); Sleep(60); if (own_words().find("Vorblatt") != std::string::npos) throw 1; b.type("Vo"); if (!b.offer(false).empty()) throw 2; b.type("rblatt,"); Sleep(60); if (own_words().find("Vorblatt\t2\t") == std::string::npos) throw 3;
        b.type(" Vo"); if (b.offer() != L"Vorblatt") throw 4; b.key(VK_TAB); if (!b.offer(false).empty()) throw 5; }, L"Vorblatt Vorblatt, Vorblatt");
    if (!skipped()) check("補完: a word learned in 英 mode", [&](Composer&, RecordingHost& h) { h.committed = offered("vor"); }, L"Vorblatt");
    box("英文模式: nothing when the likeliest is a letter away", 0, [](TextBox& b) { for (const char* w : {"informatio", "peopl", "documen"}) { b.type(w); if (!b.offer(false).empty()) throw 1; b.key(VK_TAB); if (!b.app_got(VK_TAB)) throw 2; b.type(" "); } b.text = L"none"; }, L"none");
    box("英文模式: short common words are not learned", 0, [&](TextBox& b) { for (int i = 0; i < 6; i++) b.type("the port with vote "); b.offer(false); Sleep(60); for (const char* w : {"the\t", "port\t", "with\t", "vote\t"}) if (("\n" + own_words()).find(std::string("\n") + w) != std::string::npos) throw 1; b.text.clear(); }, L"");
    // what only begins a common word has to come five times; a name or an abbreviation that begins one, twice as any other
    box("英文模式: a beginning typed on past the word", 0, [&](TextBox& b) { for (int i = 0; i < 4; i++) { b.type("environm"); if (b.offer() != L"environment") throw 10 + i; b.type(" "); } Sleep(60); if (own_words().find("environm\t") != std::string::npos) throw 1;
        b.type("environm "); Sleep(60); if (own_words().find("environm\t5\t") == std::string::npos) throw 2; b.type("environm"); if (!b.offer(false).empty()) throw 3; b.text.clear(); }, L"");
    box("英文模式: names and abbreviations, the second time", 0, [&](TextBox& b) { for (int i = 0; i < 2; i++) b.type("Peng Dept Univ Orestio "); b.offer(false); Sleep(60); for (const char* w : {"Peng\t", "Dept\t2\t", "Univ\t2\t", "Orestio\t2\t"}) if (own_words().find(w) == std::string::npos) throw 1; b.text.clear(); }, L"");
    if (!skipped()) { say("popula"); say("popula"); }   // learned twice in a Chinese composition, whose rule is its own
    box("英文模式: ... nor by a composition's two times", 0, [&](TextBox& b) { if (own_words().find("popula\t2\t") == std::string::npos) throw 1; b.type("popula"); if (b.offer().empty()) throw 2; b.text.clear(); }, L"");
    box("英文模式: what is not learned", 0, [&](TextBox& b) { twice(b, "information "); twice(b, "Pa55word "); twice(b, "my-secret_x "); twice(b, "Wuzzlex1 "); b.type("Wuzzl"); b.offer(false); b.t.leave(); b.type("Wuzzl"); b.t.leave();
        b.text = L"Pastedd"; b.at = 7; b.changed(); for (int i = 0; i < 2; i++) { b.type("x "); b.text = L"Pastedd"; b.at = 7; b.t.leave(); } Sleep(60);
        for (const char* w : {"information", "Pa55", "secret", "Wuzz", "Pasted", "Secretpass"}) if (own_words().find(w) != std::string::npos) throw 1; b.text.clear(); }, L"");
    box("英文模式: a private window: shown, not learned", 1, [&](TextBox& b) { b.keep = false; for (int i = 0; i < 2; i++) { b.type("Privaxle, "); b.type("Privaxlo"); b.key(VK_RETURN); } Sleep(60); if (own_words().find("Privax") != std::string::npos) throw 1;
        b.text.clear(); b.at = 0; b.type("infor"); if (b.offer().empty()) throw 2; Sleep(320); b.key(VK_SPACE, L' '); }, L"information ");
    box("英文模式: an address, a word before Enter", 0, [&](TextBox& b) { for (int i = 0; i < 2; i++) { b.type("lo.w@example.tw "); b.type("Brindlex"); b.key(VK_RETURN); } Sleep(60); if (own_words().find("lo.w@example.tw\t2\t") == std::string::npos) throw 1; if (own_words().find("Brindlex\t2\t") == std::string::npos) throw 2;
        b.text.clear(); b.at = 0; b.type("lo"); if (!b.offer(false).empty()) throw 3; b.type("."); if (b.offer() != L"lo.w@example.tw") throw 4; b.key(VK_TAB); }, L"lo.w@example.tw");
    box("英文模式: a word taken counts as typed", 1, [&](TextBox& b) { b.type("Vo"); if (b.offer() != L"Vorblatt") throw 1; Sleep(320); b.key(VK_SPACE, L' '); Sleep(60); if (own_words().find("Vorblatt\t2\t") == std::string::npos) throw 2;   // (not written for that alone ...)
        b.type("Quendrix Quendrix "); Sleep(60); if (own_words().find("Vorblatt\t3\t") == std::string::npos) throw 3; }, L"Vorblatt Quendrix Quendrix ");   // ... but with the next new word
    if (!skipped()) {   // keys that must not wait: no engine there (and none started), one that does not answer, a game's keys
        const std::wstring none = L"\\\\.\\pipe\\AquaDuoEngine-nobody-" + std::to_wstring(GetCurrentProcessId()); PipeEngine e(none, EngineLaunch{L"C:\\Windows\\System32\\cmd.exe", L"/c exit"}); TextBox b(e); b.type("information about it "); const bool quick = b.slowest < 2 && b.t.word().empty();
        SilentEngine s; TextBox m(s); m.type("informatio"); const int asked = s.lines; SilentEngine g; TextBox w(g); w.tells = false; for (int i = 0; i < 50; i++) w.type("wasd"); const bool ok = quick && asked == 1 && g.lines == 0; failed += !ok;
        std::printf("%s %-46s slowest key %.2f ms with no engine; %d question to one that does not answer; %d from keys that change no text\n", ok ? "ok  " : "FAIL", "英文模式: a key never waits", b.slowest, asked, g.lines);
    }
    // ---- when something is wrong with the engine, or with another program that uses it
    now = "safety";
    if (!skipped()) {
        auto say2 = [&](bool ok, const char* name, const std::string& saw) { failed += !ok; std::printf("%s %-46s %s\n", ok ? "ok  " : "FAIL", name, saw.c_str()); };
        auto open = [&] { HANDLE h; for (int i = 0; (h = CreateFileW(pipe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr)) == INVALID_HANDLE_VALUE && i < 200; i++) Sleep(10); return h; };
        auto put = [](HANDLE h, const std::string& l) { DWORD n = 0; return WriteFile(h, l.data(), (DWORD)l.size(), &n, nullptr) && n == l.size(); };
        auto answers = [&](const char* keys) { RecordingHost h; PipeEngine e(pipe, EngineLaunch{}); Composer c(h, e); const ULONGLONG t = GetTickCount64(); type(c, keys); press(c, VK_RETURN); std::printf("   %s after %llu ms\n", u8(h.committed).c_str(), GetTickCount64() - t); return std::make_pair(h.committed, GetTickCount64() - t); };
        // a message that cannot be read: the log says so, and nothing of what was typed (it is a file people send with a report)
        { HANDLE h = open(); put(h, "{\"schema\":\"aquatype-ui-personal-commit/v1\",\"selected_text\":\"SECRETTEXT\n{\"schema\":\"aquatype-ui-fallback-request/v1\",\"raw_keys\": SECRETBARE}\n{\"schema\":\"aquatype-ui-fallback-request/v1\",\"client_id\":\"SECRETNAME\",\"raw_keys\":\"SECRETKEYS\"}\n{\"schema\":\"SECRETSCHEMA\"}\n");
          Sleep(500); CloseHandle(h); std::string log; if (FILE* f = _wfopen((state + L"\\engine.log").c_str(), L"rb")) { char b[4096]; for (size_t n; (n = std::fread(b, 1, sizeof b, f)) > 0;) log.append(b, n); std::fclose(f); }
          int told = 0; for (size_t at = 0; (at = log.find("request failed", at)) != std::string::npos; at++) told++; say2(told == 3 && log.find("SECRET") == std::string::npos, "a broken message: nothing of it in the log", std::to_string(told) + " noted"); }
        // a program that asks and never reads (hung, or put to sleep by Windows): the others get their answers all the same
        { HANDLE h = open(); std::string ask; for (int i = 0; i < 40; i++) { const std::string keys = "ji3g4284503y94t/6g4u3"; ask += "{\"schema\":\"aquatype-ui-fallback-request/v1\",\"client_id\":\"hung" + std::to_string(i) + "\",\"client_generation\":1,\"raw_keys\":\"" + keys + "\",\"raw_identity\":\"" + "amkzZzQyODQ1MDN5OTR0LzZnNHUz" + "\",\"committed_context_utf8\":\"\",\"context_identity\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\",\"max_candidates\":63}\n"; }
          const bool sent = put(h, ask); Sleep(3500); const auto [t, ms] = answers("rup wu0 "); say2(sent && t == L"今天" && ms < 1500, "a program that never reads holds nobody up", std::to_string(ms) + " ms"); CloseHandle(h); }
        // a line without an end: given up, not kept for ever
        { HANDLE h = open(); const std::string piece(65536, 'x'); int sent = 0; while (sent < 256 && put(h, piece)) sent++; CloseHandle(h); const auto [t, ms] = answers("rup wu0 "); say2(sent < 64 && t == L"今天", "a line without an end is given up", std::to_string(sent * 64) + " KB taken"); }
        // the engine goes while Enter waits for its answer: what there is goes in at once, the program does not stand still
        { const std::wstring gone = pipe + L"-gone"; std::thread server([&] { HANDLE p = CreateNamedPipeW(gone.c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT, 1, 65536, 65536, 0, nullptr); ConnectNamedPipe(p, nullptr); char b[4096]; DWORD n; ReadFile(p, b, sizeof b, &n, nullptr); Sleep(300); CloseHandle(p); });
          Sleep(200); RecordingHost h; PipeEngine e(gone, EngineLaunch{}); Composer c(h, e); type(c, "ji3"); const ULONGLONG t = GetTickCount64(); press(c, VK_RETURN); const ULONGLONG ms = GetTickCount64() - t; server.join(); say2(ms < 1500 && h.committed == L"ㄨㄛˇ", "the engine gone while Enter waits", std::to_string(ms) + " ms, " + u8(h.committed)); }
        // the connection lost but an engine there: asked again, and Enter has its answer
        struct Lossy : EngineLink { PipeEngine e; bool dropped = false, lost_ = false; explicit Lossy(const std::wstring& p) : e(p, EngineLaunch{}) {}
            bool send(const std::string& l) override { if (!dropped && l.find("\"rup wu0 \"") != std::string::npos) { dropped = lost_ = true; return true; } lost_ = false; return e.send(l); }
            bool next_line(std::string* l, uint32_t ms) override { if (lost_) return false; return e.next_line(l, ms); } bool lost() override { return lost_; } };
        { RecordingHost h; Lossy e(pipe); Composer c(h, e); const ULONGLONG t = GetTickCount64(); type(c, "rup wu0 "); press(c, VK_RETURN); const ULONGLONG ms = GetTickCount64() - t; say2(h.committed == L"今天" && ms < 3000, "the connection lost: asked again", std::to_string(ms) + " ms, " + u8(h.committed)); }
        // an answer that cannot be read, while a clause being left waits for it: the composition stays whole, and the next keys find it so
        struct Nonsense : EngineLink { std::deque<std::string> out; bool send(const std::string& l) override { const json q = json::parse(l); if (q.value("schema", std::string()) != "aquatype-ui-fallback-request/v1") return true; json a = q; a["schema"] = "aquatype-ui-fallback-response/v1"; a["visible_path"] = json::object(); out.push_back(a.dump()); return true; }
            bool next_line(std::string* l, uint32_t) override { if (out.empty()) return false; *l = out.front(); out.pop_front(); return true; } };
        { bool threw = false; RecordingHost h; Nonsense e; Composer c(h, e); const ULONGLONG t = GetTickCount64(); for (int turn = 0; turn < 2; turn++) try { type(c, "ji3"); for (uint32_t vk : {(uint32_t)'A', (uint32_t)'B'}) press(c, vk, true); type(c, "g4"); } catch (const std::exception&) { threw = true; std::printf("|\n"); break; }
          if (!threw) press(c, VK_RETURN); const ULONGLONG ms = GetTickCount64() - t; say2(!threw && h.committed == L"ㄨㄛˇABㄕˋㄨㄛˇABㄕˋ" && ms < 3000, "an answer that cannot be read", (threw ? "threw, " : "") + std::to_string(ms) + " ms, " + u8(h.committed)); }
        // candidates for keys that are not there (fewer than none, more than typed): left out
        struct Wild : Nonsense { bool send(const std::string& l) override { const json q = json::parse(l); if (q.value("schema", std::string()) != "aquatype-ui-fallback-request/v1") return true; json a = q; a["schema"] = "aquatype-ui-fallback-response/v1"; a["visible_path"] = "DECODER_V1"; const json by = json::array({"G_DECODER_MODEL"});
            a["candidates"] = json::array({{{"text_utf8", "一"}, {"provenance", by}, {"consumed_keys", -1}}, {{"text_utf8", "二"}, {"provenance", by}, {"consumed_keys", 2147483647}}, {{"text_utf8", "三"}, {"provenance", by}, {"consumed_keys", 0}}, {{"text_utf8", "我"}, {"provenance", by}}}); out.push_back(a.dump()); return true; } };
        { RecordingHost h; Wild e; Composer c(h, e); type(c, "ji3"); c.pump(); const PanelView v = c.panel(); std::wstring saw; if (v.cands) for (auto& x : *v.cands) if (x.group != 3) saw += x.wtext; press(c, VK_RETURN); say2(saw == L"我" && h.committed == L"我", "candidates for keys that are not there", u8(saw)); }
    }
    TerminateProcess(pi.hProcess, 0); WaitForSingleObject(pi.hProcess, 5000); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    std::printf("%s\n", failed ? "FAILED" : "all passed");
    return failed ? 1 : 0;
}
