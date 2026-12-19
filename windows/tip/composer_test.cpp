// composer_test: the composition state machine against the real engine (serve-pipe), with a host that records what the
// text service would do.  Each case types keys and checks the text committed.
//   composer_test <AquaTypeEngine.exe> <payload dir> <char_to_keys.json>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
#include "composer.h"
#include "engine_link.h"

using namespace aqtip;

struct RecordingHost : Host {
    std::wstring preedit, committed; int beeps = 0, caret = -1;
    void set_preedit(const std::wstring& t, int c) override { preedit = t; caret = c; }
    void commit(const std::wstring& t) override { committed += t; preedit.clear(); }
    void beep() override { beeps++; }
    std::string context_before_caret() override { return ""; }
    bool secure_input() override { return false; }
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

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8); setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 4) { std::fprintf(stderr, "usage: composer_test <engine.exe> <payload dir> <char_to_keys.json>\n"); return 2; }
    {   // which Shift switches 中/英: each side on its own; one that does not say which, if either would
        Settings s; s.shift_left = false; s.shift_right = true;
        const bool ok = !s.shift_toggles(ShiftSide::Left) && s.shift_toggles(ShiftSide::Right) && s.shift_toggles(ShiftSide::Either)
            && (s.shift_right = false, !s.shift_toggles(ShiftSide::Either)) && Settings{}.shift_toggles(ShiftSide::Left) && !Settings{}.start_english;
        std::printf("%s Shift sides and defaults\n", ok ? "ok  " : "FAIL"); if (!ok) return 1;
    }
    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); const std::wstring state = std::wstring(tmp) + L"aq-composer-test-" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(state.c_str(), nullptr); DeleteFileW((state + L"\\personal_memory.v2.tsv").c_str());
    // a pipe and a state folder of this run's own: two sessions running the test at once must not share an engine
    const std::wstring pipe = L"\\\\.\\pipe\\AquaTypeEngine-composer-test-" + std::to_wstring(GetCurrentProcessId());
    auto w = [](const char* s) { std::string t(s); return std::wstring(t.begin(), t.end()); };
    const std::wstring P = w(argv[2]);
    std::wstring cmd = L"\"" + w(argv[1]) + L"\" --command serve-pipe --pipe " + pipe + L" --decoder-dir \"" + P + L"\\decoder\" --char-to-keys \"" + w(argv[3]) + L"\" --state-dir \"" + state +
                       L"\" --fallback-aqds \"" + P + L"\\dict_store\\dictionary_fallback.v1.aqds\" --fallback-manifest \"" + P + L"\\dict_store\\dictionary_fallback.v1.aqds.manifest.json\"";
    STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) { std::fprintf(stderr, "cannot start the engine\n"); return 1; }
    std::printf("engine started\n");
    { HANDLE h; while ((h = CreateFileW(pipe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr)) == INVALID_HANDLE_VALUE) Sleep(100); CloseHandle(h); }   // the model is loaded
    std::printf("engine ready\n");

    int failed = 0;
    auto check = [&](const char* name, const std::function<void(Composer&, RecordingHost&)>& body, const std::wstring& want) {
        std::printf("-- %s\n", name); RecordingHost host; PipeEngine engine(pipe, EngineLaunch{}); Composer c(host, engine);
        auto t0 = GetTickCount64(); body(c, host);
        const bool ok = host.committed == want; failed += !ok;
        std::printf("%s %-34s committed \"%s\"%s (%llu ms)\n", ok ? "ok  " : "FAIL", name, u8(host.committed).c_str(), ok ? "" : (" want \"" + u8(want) + "\"").c_str(), GetTickCount64() - t0);
    };
    // the engine loads its model first; the first case waits for it through the reply timeout of Enter
    check("sentence, Enter right away", [](Composer& c, RecordingHost&) { type(c, "rup wu0 wu0 fu4cp3cl3"); press(c, VK_RETURN); }, L"今天天氣很好");
    check("sentence, Enter after the panel", [](Composer& c, RecordingHost&) { type(c, "ji3ap7au/6wu0 vu84j3d9 cjo4"); settle(c); press(c, VK_RETURN); }, L"我們明天下午開會");
    check("echo while composing", [](Composer& c, RecordingHost& h) { classic(c); type(c, "rup wu0 "); if (h.preedit != L"ㄐㄧㄣˉ ㄊㄧㄢˉ") h.committed = L"echo:" + h.preedit; else { press(c, VK_ESCAPE); } }, L"");
    check("Escape cancels", [](Composer& c, RecordingHost&) { type(c, "rup wu0 "); press(c, VK_ESCAPE); }, L"");
    check("Backspace takes a syllable", [](Composer& c, RecordingHost&) { type(c, "rup wu0 cl3"); press(c, VK_BACK); settle(c); press(c, VK_RETURN); }, L"今天");
    check("Tab to words, piece by piece", [](Composer& c, RecordingHost&) { classic(c); type(c, "rup wu0 wu0 fu4cp3cl3"); settle(c); press(c, VK_TAB); press(c, VK_RETURN); settle(c); press(c, VK_RETURN); }, L"今天天氣很好");
    check("punctuation commits first", [](Composer& c, RecordingHost&) { type(c, "rup wu0 "); press(c, VK_OEM_COMMA, true); }, L"今天，");
    check("full stop alone", [](Composer& c, RecordingHost&) { press(c, VK_OEM_PERIOD, true); }, L"。");
    check("quotes alternate", [](Composer& c, RecordingHost&) { press(c, VK_OEM_7, true); press(c, VK_OEM_7, true); }, L"“”");
    check("a typo is read through", [](Composer& c, RecordingHost&) { type(c, "rupp wu0 wu0 fu4cp3cl3"); settle(c); press(c, VK_RETURN); }, L"今天天氣很好");
    check("Shift tap: English, then back", [](Composer& c, RecordingHost&) { type(c, "rup wu0 "); settle(c); c.shift_tapped(); Key k; k.vk = 'A'; if (c.key(k) != Result::Pass) throw 1; c.shift_tapped(); type(c, "cl3"); settle(c); press(c, VK_RETURN); }, L"今天好");

    check("Shift+letter: a capital, still Chinese", [](Composer& c, RecordingHost&) { type(c, "rup wu0 "); settle(c); Key k; k.vk = 'A'; k.shift = true; if (c.key(k) != Result::Pass || c.ascii_mode()) throw 1; type(c, "cl3"); settle(c); press(c, VK_RETURN); }, L"今天好");
    check("Space after a tone: nothing", [](Composer& c, RecordingHost&) { type(c, "cl3"); settle(c); Key k; k.vk = VK_SPACE; if (c.key(k) != Result::Eaten || !c.composing()) throw 1; press(c, VK_RETURN); }, L"好");
    check("Backspace: the last syllable only", [](Composer& c, RecordingHost& h) { type(c, "sucl3"); press(c, VK_BACK); if (h.preedit != L"ㄋㄧ") h.committed = L"preedit:" + h.preedit; else press(c, VK_ESCAPE); }, L"");
    check("the pointer moves the highlight", [](Composer& c, RecordingHost& h) { type(c, "cl3"); settle(c); const PanelView v = c.panel(); if (v.cands->size() < 2 || !c.hover(1)) throw 1;
        const std::wstring want = (*v.cands)[1].wtext; press(c, VK_RETURN); if (h.committed != want) h.committed = L"not the hovered one: " + h.committed; else h.committed = L"ok"; }, L"ok");
    check("a repeated Enter is dropped", [](Composer& c, RecordingHost&) { type(c, "rup wu0 "); Key k; k.vk = VK_RETURN; k.time = GetTickCount(); c.key(k);   // waits for the answer
        Key again = k; again.time = k.time + 1; if (!c.wants(again) || c.key(again) != Result::Eaten) throw 1;
        Key later; later.vk = VK_RETURN; later.time = GetTickCount() + 1000; if (c.wants(later)) throw 2; }, L"今天");
    check("initial + Space: the symbol", [](Composer& c, RecordingHost&) { Settings s; s.initial_symbol = true; c.set_settings(s); type(c, "1 q "); if (c.composing()) throw 1; }, L"ㄅㄆ");
    check("the bopomofo, last candidate", [](Composer& c, RecordingHost&) { Settings s; s.bopomofo_candidate = true; c.set_settings(s); type(c, "cl3"); settle(c); press(c, VK_END); press(c, VK_RETURN); }, L"ㄏㄠˇ");
    check("CapsLock ignored when chosen", [](Composer& c, RecordingHost&) { Settings s; s.caps_english = false; c.set_settings(s); for (char ch : std::string("cl3")) { Key k; k.vk = vk_of(ch); k.caps = true; c.key(k); } settle(c); press(c, VK_RETURN); }, L"好");
    check("CapsLock: English", [](Composer& c, RecordingHost&) { Key k; k.vk = 'C'; k.caps = true; if (c.wants(k) || c.key(k) != Result::Pass) throw 1; }, L"");
    // 標點符號習慣 Windows (spec §2)
    check("Windows: Ctrl+' types 、", [](Composer& c, RecordingHost&) { windows(c); const Key k = ctrl_key(VK_OEM_7); if (!c.wants(k) || c.key(k) != Result::Eaten) throw 1; }, L"、");
    check("Windows: Ctrl+, after a sentence", [](Composer& c, RecordingHost&) { windows(c); type(c, "rup wu0 "); if (c.key(ctrl_key(VK_OEM_COMMA)) != Result::Eaten) throw 1; }, L"今天，");
    check("Windows: Ctrl and Ctrl+Shift symbols", [](Composer& c, RecordingHost&) { windows(c);
        for (auto [vk, sh] : {std::pair<uint32_t, bool>{VK_OEM_4, false}, {VK_OEM_6, false}, {VK_OEM_PERIOD, false}, {VK_OEM_1, false}, {'1', true}, {VK_OEM_1, true}, {VK_OEM_2, true}, {VK_OEM_4, true}, {VK_OEM_6, true}})
            if (c.key(ctrl_key(vk, sh)) != Result::Eaten) throw 1; }, L"【】。；！：？｛｝");
    check("Windows: half width goes to the app", [](Composer& c, RecordingHost&) { windows(c); Key k; k.vk = '1'; k.shift = true; Key b; b.vk = VK_OEM_4;
        if (c.wants(k) || c.wants(b) || c.key(k) != Result::Pass) throw 1;
        Key m = ctrl_key(VK_OEM_2); if (c.wants(m)) throw 2; }, L"");   // Ctrl+/ with nothing composed: the app's
    check("Windows: [ after a sentence", [](Composer& c, RecordingHost&) { windows(c); type(c, "rup wu0 "); press(c, VK_OEM_4); }, L"今天[");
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

    {   // a second engine for the same pipe leaves at once instead of loading the model to find the pipe taken
        STARTUPINFOW si2{}; si2.cb = sizeof si2; PROCESS_INFORMATION p2{}; std::wstring again = cmd; const ULONGLONG t0 = GetTickCount64();
        const bool started = CreateProcessW(nullptr, &again[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si2, &p2) != 0;
        const bool gone = started && WaitForSingleObject(p2.hProcess, 1500) == WAIT_OBJECT_0;
        if (started && !gone) TerminateProcess(p2.hProcess, 0);
        if (started) { CloseHandle(p2.hProcess); CloseHandle(p2.hThread); }
        std::printf("%s %-34s (%llu ms)\n", gone ? "ok  " : "FAIL", "a second engine leaves at once", GetTickCount64() - t0); failed += !gone;
    }
    {   // cold start: the input method comes on with no engine running, and the person types at once.  The keys are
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
    TerminateProcess(pi.hProcess, 0); WaitForSingleObject(pi.hProcess, 5000); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    std::printf("%s\n", failed ? "FAILED" : "all passed");
    return failed ? 1 : 0;
}
