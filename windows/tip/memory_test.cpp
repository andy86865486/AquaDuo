// memory_test: taking single rows out of the personal memory (windows/docs/personal-memory-manager-spec.md): the settings
// window's file work and the window itself, the right button on the candidate window (both on a desktop of their own, not
// on anyone's screen), then 「忘記」 and its undo by a right click on a candidate, against the real engine.
//   memory_test                                                          all but the engine
//   memory_test <AquaDuoEngine.exe> <payload dir> <char_to_keys.json>    the engine as well
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include "composer.h"
#include "engine_link.h"
#include "memory_file.h"
#include "tsf/candwin.h"
#include "../settings/memory_window.h"
#include <commctrl.h>

namespace aqtsf { HINSTANCE g_module = GetModuleHandleW(nullptr); std::atomic<long> g_locks{0}; }
using namespace aqtip;

static int g_failed = 0;
static void ok(bool good, const char* name) { std::printf("%s %s\n", good ? "ok  " : "FAIL", name); g_failed += !good; }
static std::string slurp(const std::wstring& p) { std::ifstream f(p.c_str(), std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }
static void put(const std::wstring& p, const std::string& s) { std::ofstream f(p.c_str(), std::ios::binary | std::ios::trunc); f << s; }
static std::vector<MemoryRow> rows_of(const std::wstring& p) { std::vector<MemoryRow> r; if (!read_memory_file(p, &r)) std::printf("     (not read)\n"); return r; }
static int count_files(const std::wstring& pattern) { WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(pattern.c_str(), &d); if (h == INVALID_HANDLE_VALUE) return 0; int n = 1; while (FindNextFileW(h, &d)) n++; FindClose(h); return n; }

static void file_cases(const std::wstring& dir) {
    const std::wstring f = dir + L"\\personal_memory.v2.tsv";
    // a row, the same word by other keys, a line of another kind, one with a CR, a rare character, no line end at the last
    const std::string a = "會意\tcjo4u4\tcjo4u4\t11,12\t3.0\t1700000000\n", b = "會意\tcjo4u6\t\t11,12\t1.0\t1700000100\n", odd = "# not a row\n", c = "到\t2l4\t2l4\t21\t2.5\t1700000200\r\n",
                      rare = "\xF0\xA9\x9A\xBE\t1\t1\t\t1.0\t1700000300\n", last = "你好\tsu3cl3\tsu3cl3\t31,32\t1.0\t1700000400";
    std::vector<MemoryRow> r;
    ok(read_memory_file(f, &r) && r.empty(), "no file: no rows"); ok(remove_from_memory_file(f, {MemoryRow{"會意", "cjo4u4"}}) && GetFileAttributesW(f.c_str()) == INVALID_FILE_ATTRIBUTES, "no file: nothing to take out, none made");
    put(f, a + b + odd + c + rare + last); r = rows_of(f);
    ok(r.size() == 5 && r[0].word == L"會意" && r[0].keys == L"ㄏㄨㄟˋㄧˋ" && r[0].count == 3 && r[2].count == 2.5 && r[2].last == 1700000200 && r[3].word.size() == 2 && r[3].keys == L"ㄅ", "rows read, the other line left out");
    ok(remove_from_memory_file(f, {r[1]}) && slurp(f) == a + odd + c + rare + last, "one taken out: the same word by other keys stays, the rest byte for byte");
    put(f, a + b + odd + c + rare + last + "\n謝謝\tvu,4vu,4\t\t\t1.0\t1700000500\n");                 // the engine added one while the window was open
    ok(remove_from_memory_file(f, {r[0], r[3], r[4]}) && slurp(f) == b + odd + c + "謝謝\tvu,4vu,4\t\t\t1.0\t1700000500\n", "several taken out; one added meanwhile stays");
    const std::string before = slurp(f); ok(remove_from_memory_file(f, {r[0]}) && slurp(f) == before, "already gone: nothing changes");
    {   HANDLE h = CreateFileW(f.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);   // someone reading it who does not let it be replaced
        ok(!remove_from_memory_file(f, {r[1]}) && slurp(f) == before && count_files(dir + L"\\*.tmp") == 0, "in use: says so, the file as it was, nothing left behind"); CloseHandle(h); }
    {   HANDLE h = CreateFileW(f.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr); std::vector<MemoryRow> n; ok(!read_memory_file(f, &n), "not readable: says so"); CloseHandle(h); }
    {   HANDLE h = CreateFileW((f + L".lock").c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr); OVERLAPPED ov{}; LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &ov);
        std::thread t([&] { Sleep(300); UnlockFileEx(h, 0, 1, 0, &ov); }); const ULONGLONG t0 = GetTickCount64(); const bool done = remove_from_memory_file(f, {r[1]}); const ULONGLONG ms = GetTickCount64() - t0; t.join(); CloseHandle(h);
        ok(done && ms >= 250 && rows_of(f).size() == 2, "waits while the engine is writing"); }
    {   std::string many; for (int i = 0; i < 4000; i++) many += "字\tk" + std::to_string(i) + "\t\t1\t1.0\t17000000" + std::to_string(10 + i % 90) + "\n"; put(f, many); const ULONGLONG t0 = GetTickCount64(); auto all = rows_of(f); const bool done = all.size() == 4000 && remove_from_memory_file(f, all);
        std::printf("     4,000 rows read and taken out in %llu ms\n", GetTickCount64() - t0); ok(done && slurp(f).empty(), "all of 4,000"); }
    tm t{}; t.tm_year = 126; t.tm_mon = 11; t.tm_mday = 22; t.tm_hour = 21; t.tm_isdst = -1; const int64_t now = mktime(&t); auto at = [&](int mon, int day, int h, int m, int y = 126) { tm x{}; x.tm_year = y; x.tm_mon = mon - 1; x.tm_mday = day; x.tm_hour = h; x.tm_min = m; x.tm_isdst = -1; return (int64_t)mktime(&x); };
    ok(memory_time_text(at(12, 22, 0, 5), now) == L"今天 00:05" && memory_time_text(at(12, 21, 23, 59), now) == L"昨天 23:59" && memory_time_text(at(12, 20, 8, 1), now) == L"12/20 08:01" && memory_time_text(at(12, 31, 8, 1, 125), now) == L"2025/12/31" && memory_time_text(0, now).empty(), "times as they are shown");
    ok(keys_as_bopomofo("rup wu0 ") == L"ㄐㄧㄣㄊㄧㄢ" && keys_as_bopomofo("su3cl3") == L"ㄋㄧˇㄏㄠˇ", "keys as they are shown"); DeleteFileW(f.c_str());
}

// 「管理個人記憶」: searched, sorted, rows deleted, then 「取消」 and 「確定」 (the ids are memory_window.cpp's)
static void window_cases(const std::wstring& dir) {
    enum { kSearch = 100, kList, kCount, kDelete, kOk, kCancel };
    const std::wstring f = dir + L"\\personal_memory.v2.tsv"; HWND owner = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr); int written = 0;
    const std::string a = "會意\tcjo4u4\t\t11,12\t3.0\t1700000000\n", b = "到\t2l4\t2l4\t21\t2.5\t1700000200\n", c = "會議\tcjo4u4\t\t11,13\t1.0\t1700000100\n"; put(f, a + b + c);
    auto open = [&] { return open_memory_window({owner, false, RGB(255, 255, 255), RGB(0, 0, 0), RGB(255, 255, 255), f, [&] { written++; }}, true); };
    auto count = [](HWND w) { return (int)SendDlgItemMessageW(w, kList, LVM_GETITEMCOUNT, 0, 0); };
    auto cell = [](HWND w, int row, int col) { wchar_t t[200] = L""; LVITEMW i{}; i.iSubItem = col; i.pszText = t; i.cchTextMax = 200; SendDlgItemMessageW(w, kList, LVM_GETITEMTEXTW, row, (LPARAM)&i); return std::wstring(t); };
    auto select = [](HWND w, int row) { LVITEMW i{}; i.stateMask = i.state = LVIS_SELECTED; SendDlgItemMessageW(w, kList, LVM_SETITEMSTATE, row, (LPARAM)&i); };
    auto click = [](HWND w, int id) { SendMessageW(w, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), (LPARAM)GetDlgItem(w, id)); };
    auto status = [](HWND w) { wchar_t t[200] = L""; GetDlgItemTextW(w, kCount, t, 200); return std::wstring(t); };
    auto title = [](HWND w, int col) { wchar_t t[40] = L""; LVCOLUMNW c{LVCF_TEXT}; c.pszText = t; c.cchTextMax = 40; SendDlgItemMessageW(w, kList, LVM_GETCOLUMNW, col, (LPARAM)&c); return std::wstring(t); };
    auto sort = [](HWND w, int col) { NMLISTVIEW n{}; n.hdr = {GetDlgItem(w, kList), kList, (UINT)LVN_COLUMNCLICK}; n.iSubItem = col; SendMessageW(w, WM_NOTIFY, kList, (LPARAM)&n); };
    HWND w = open(); ok(w && count(w) == 3 && title(w, 0) == L"字詞" && title(w, 3) == L"最後使用" && cell(w, 0, 0) == L"到" && cell(w, 0, 1) == L"ㄉㄠˋ" && cell(w, 0, 2) == L"2.5" && cell(w, 2, 0) == L"會意", "window: the rows, the newest first");
    ok(!IsWindowEnabled(GetDlgItem(w, kDelete)), "window: nothing chosen, nothing to delete");
    sort(w, 2); ok(cell(w, 0, 0) == L"會意" && cell(w, 2, 0) == L"會議", "window: by times, the most first"); sort(w, 2); ok(cell(w, 0, 0) == L"會議", "window: and the other way round");
    SetDlgItemTextW(w, kSearch, L"ㄏㄨㄟˋ"); ok(count(w) == 2 && status(w) == L"找到 2 筆，共 3 筆", "window: searched by bopomofo"); SetDlgItemTextW(w, kSearch, L"議"); ok(count(w) == 1 && cell(w, 0, 0) == L"會議", "window: searched by text");
    select(w, 0); ok(IsWindowEnabled(GetDlgItem(w, kDelete)), "window: one chosen"); click(w, kDelete); ok(count(w) == 0 && slurp(f) == a + b + c, "window: deleted from the list, not from the file yet");
    SendMessageW(w, WM_COMMAND, IDOK, 0); ok(IsWindow(w) && slurp(f) == a + b + c, "window: Enter does not write");
    click(w, kCancel); ok(!IsWindow(w) && slurp(f) == a + b + c && written == 0, "window: 「取消」 leaves everything");
    w = open(); select(w, 0); select(w, 2); NMLVKEYDOWN k{}; k.hdr = {GetDlgItem(w, kList), kList, (UINT)LVN_KEYDOWN}; k.wVKey = VK_DELETE; SendMessageW(w, WM_NOTIFY, kList, (LPARAM)&k); ok(count(w) == 1 && cell(w, 0, 0) == L"會議", "window: two chosen, the Delete key");
    put(f, a + b + c + a.substr(0, a.find('\t')) + "\tother\t\t\t1.0\t1700000900\n"); click(w, kOk); ok(!IsWindow(w) && slurp(f) == c + "會意\tother\t\t\t1.0\t1700000900\n" && written == 1, "window: 「確定」 writes, and keeps what came meanwhile");
    w = open(); click(w, kOk); ok(!IsWindow(w) && written == 1, "window: 「確定」 with nothing deleted leaves the engine alone");
    DestroyWindow(owner); DeleteFileW(f.c_str());
}
// The right button on the candidate window: which row, and only when it was pressed there too
static void button_cases() {
    std::vector<Candidate> list(3); for (int i = 0; i < 3; i++) { list[i].wtext = std::wstring(1, L"到道倒"[i]); list[i].memory = i == 0; } int forgot = -1, times = 0, picked = -1;
    aqtsf::CandidateWindow w; w.on_forget = [&](int i) { forgot = i; times++; }; w.on_select = [&](int i) { picked = i; };
    PanelView v; v.cands = &list; v.rows = {0, 1, 2}; v.highlighted = 0; w.show(v, RECT{200, 200, 210, 220}); HWND h = FindWindowW(L"AquaDuoCandidateWindow", nullptr); RECT r{}; if (h) GetClientRect(h, &r);
    const float s = h ? GetDpiForWindow(h) / 96.f : 1; auto at = [&](int row) { return MAKELPARAM(r.right / 2, (int)((14.5f + 25 * row + 12) * s)); };
    ok(h != nullptr, "candidates: shown"); SendMessageW(h, WM_RBUTTONDOWN, 0, at(0)); SendMessageW(h, WM_RBUTTONUP, 0, at(0)); ok(forgot == 0 && times == 1 && picked < 0, "candidates: a right click on the first row, which picks nothing");
    SendMessageW(h, WM_RBUTTONDOWN, 0, at(0)); SendMessageW(h, WM_RBUTTONUP, 0, at(2)); ok(times == 1, "candidates: let go on another row: nothing");
    SendMessageW(h, WM_RBUTTONDOWN, 0, at(2)); SendMessageW(h, WM_RBUTTONUP, 0, at(2)); ok(forgot == 2 && times == 2, "candidates: the third row");
    v.interim = true; w.update(v); SendMessageW(h, WM_RBUTTONDOWN, 0, at(0)); SendMessageW(h, WM_RBUTTONUP, 0, at(0)); ok(times == 2, "candidates: an answer for fewer keys: nothing"); w.hide();
}

struct TestHost : Host {
    std::wstring preedit, committed;
    void set_preedit(const std::wstring& t, int, int, int) override { preedit = t; } void commit(const std::wstring& t) override { committed += t; preedit.clear(); } void beep() override {}
    std::string context_before_caret() override { return {}; } bool secure_input() override { return false; }
};
struct Tap : EngineLink {            // the engine, with its answers to 「忘記」 held back when asked
    PipeEngine& e; bool mute = false; int asked = 0; explicit Tap(PipeEngine& p) : e(p) {}
    bool send(const std::string& l) override { if (l.find("personal-forget") != std::string::npos) { asked++; if (mute) return true; } return e.send(l); }
    bool next_line(std::string* l, uint32_t ms) override { return e.next_line(l, ms); } bool came_up() override { return e.came_up(); }
};
static void type(Composer& c, const std::string& keys) {
    for (char ch : keys) { Key k; k.vk = ch >= 'a' && ch <= 'z' ? ch - 'a' + 'A' : ch == ' ' ? VK_SPACE : ch == '/' ? VK_OEM_2 : ch == ';' ? VK_OEM_1 : ch == ',' ? VK_OEM_COMMA : ch == '.' ? VK_OEM_PERIOD : ch == '-' ? VK_OEM_MINUS : ch; c.key(k); }
    for (int i = 0; i < 1000 && c.panel().interim | (c.panel_raw() != c.raw_for_test()); i++) { Sleep(5); c.pump(); }
}
static void press(Composer& c, uint32_t vk) { Key k; k.vk = vk; c.key(k); }
static int find(Composer& c, const std::wstring& t) { const auto v = c.panel(); if (v.cands) for (int i = 0; i < (int)v.cands->size(); i++) if ((*v.cands)[i].wtext == t && !(*v.cands)[i].consumed) return i; return -1; }
static void right_click(Composer& c, int i) { c.toggle_memory(i); for (int k = 0; k < 40; k++) { Sleep(5); c.pump(); } }

static void engine_cases(const std::wstring& dir, const std::wstring& pipe) {
    const std::wstring f = dir + L"\\personal_memory.v2.tsv"; PipeEngine p(pipe, EngineLaunch{}); Tap e(p); TestHost h; Composer c(h, e);
    auto cand = [&](int i) { return (*c.panel().cands)[i]; };
    const std::string keys = "2jo4o4"; const std::wstring word = L"對誒"; const std::string start = slurp(f);
    type(c, keys); int i = find(c, word); ok(i == 0 && cand(i).memory, "a remembered word comes first, with 「記憶」");
    const int other = find(c, L"對欸"); const std::wstring second = cand(1).wtext;
    right_click(c, 1); ok(e.asked == 0 && !cand(1).forgotten, "a right click on a row without 「記憶」 does nothing");
    c.hover(0); right_click(c, 0);
    ok(cand(0).wtext == word && cand(0).forgotten && !cand(0).memory && cand(1).wtext == second, "forgotten: the row says so, in its place");
    ok(slurp(f).find("對誒") == std::string::npos && slurp(f).find("到\t2l4") != std::string::npos, "gone from the file, by the other keys of the same sound too; the rest stays");
    ok(c.panel().highlighted == 1 && !c.hover(0) && c.panel().highlighted == 1, "the highlight leaves it, also with the pointer still there");
    right_click(c, 0); ok(cand(0).memory && !cand(0).forgotten && c.panel().highlighted == 0 && slurp(f) == start, "a second right click: back as it was, counts and times too");
    right_click(c, 0); press(c, VK_ESCAPE); type(c, keys); i = find(c, word);
    ok(other >= 0 && i != 0 && (i < 0 || !cand(i).memory), "typed again: no longer first, no 「記憶」"); std::printf("     its place now: %d\n", i + 1);
    press(c, VK_ESCAPE);
    // picked all the same: remembered again, from one
    type(c, "2l4"); i = find(c, L"到"); ok(i >= 0 && cand(i).memory, "one character"); right_click(c, i); c.select(i); Sleep(300);
    auto rows = rows_of(f); int n = 0; double count = 0; for (auto& r : rows) if (r.word == L"到") { n++; count = r.count; }
    ok(h.committed == L"到" && n == 1 && count == 1, "a click on the forgotten row takes it, and it is remembered from one again");
    // a sent composition ends what can be undone, and an engine that does not answer changes nothing
    type(c, "2l4"); i = find(c, L"到"); e.mute = true; const int asked = e.asked; const std::string now = slurp(f); right_click(c, i); right_click(c, i);
    ok(cand(i).memory && !cand(i).forgotten && e.asked == asked + 1 && slurp(f) == now, "no answer: the row stays as it was, asked once"); e.mute = false; press(c, VK_ESCAPE);
    // the file cannot be written
    type(c, "2l4"); i = find(c, L"到");
    {   HANDLE x = CreateFileW(f.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); right_click(c, i); Sleep(300); c.pump(); ok(cand(i).memory && !cand(i).forgotten, "not written: not shown as forgotten"); CloseHandle(x); }
    right_click(c, i); ok(cand(i).forgotten && slurp(f).find("到\t") == std::string::npos, "and the next right click works"); press(c, VK_ESCAPE);
    // an undo nobody asked a forget for, and lines that are no such thing
    std::string l; PipeEngine q(pipe, EngineLaunch{}); auto ask = [&](const std::string& s) { l.clear(); q.send(s + "\n"); q.next_line(&l, 3000); return l; };
    ok(ask("{\"schema\":\"aquatype-ui-personal-forget/v1\",\"op\":\"restore\",\"client_id\":\"x\",\"event_id\":\"y\"}").find("\"done\":false") != std::string::npos, "nothing to undo: done is false");
    ok(ask("{\"schema\":\"aquatype-ui-personal-forget/v1\",\"op\":\"erase\",\"client_id\":\"x\",\"event_id\":\"y\"}").find("failure") != std::string::npos, "an unknown request is refused");
}

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8); setvbuf(stdout, nullptr, _IONBF, 0);
    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); const std::wstring dir = std::wstring(tmp) + L"aq-memory-test-\u5c0f\u660e-" + std::to_wstring(GetCurrentProcessId()); CreateDirectoryW(dir.c_str(), nullptr);
    file_cases(dir);
    std::thread([&] { HDESK d = CreateDesktopW((L"aq-memory-test-" + std::to_wstring(GetCurrentProcessId())).c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        if (!d || !SetThreadDesktop(d)) { ok(false, "a desktop for the windows"); return; } window_cases(dir); button_cases(); }).join();
    if (argc >= 4) {
        auto w = [](const char* s) { std::string t(s); return std::wstring(t.begin(), t.end()); };
        // 對誒 by its own keys and by a slip of them with the same readings (which the engine would find it by all the same)
        put(dir + L"\\personal_memory.v2.tsv", "對誒\t2jo4o4\t\t501,502\t3.0\t1766000000\n到\t2l4\t2l4\t\t2.0\t1766000100\n對誒\t2jo4o6\t\t501,502\t1.0\t1766000200\n");
        const std::wstring pipe = L"\\\\.\\pipe\\AquaDuoEngine-memory-test-" + std::to_wstring(GetCurrentProcessId()), P = w(argv[2]);
        std::wstring cmd = L"\"" + w(argv[1]) + L"\" --command serve-pipe --pipe " + pipe + L" --decoder-dir \"" + P + L"\\decoder\" --char-to-keys \"" + w(argv[3]) + L"\" --state-dir \"" + dir + L"\" --fallback-aqds \"" + P + L"\\dict_store\\dictionary_fallback.v1.aqds\" --fallback-manifest \"" + P + L"\\dict_store\\dictionary_fallback.v1.aqds.manifest.json\"";
        STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
        if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) { std::fprintf(stderr, "cannot start the engine\n"); return 1; }
        bool up = false; for (int i = 0; i < 600 && !up && WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT; i++) { up = WaitNamedPipeW(pipe.c_str(), 1) != 0; if (!up) Sleep(100); }
        ok(up, "the engine started"); if (up) engine_cases(dir, pipe);
        TerminateProcess(pi.hProcess, 0); WaitForSingleObject(pi.hProcess, 3000); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &d); if (h != INVALID_HANDLE_VALUE) { do DeleteFileW((dir + L"\\" + d.cFileName).c_str()); while (FindNextFileW(h, &d)); FindClose(h); } RemoveDirectoryW(dir.c_str());
    std::printf("%s\n", g_failed ? "FAILED" : "all ok"); return g_failed ? 1 : 0;
}
