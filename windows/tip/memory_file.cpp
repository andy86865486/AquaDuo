#include "memory_file.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <set>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>

namespace aqtip {
namespace {
std::wstring wide(const std::string& s) {
    if (s.empty()) return {}; const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0'); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w;
}
// missing: there is no file, which is no failure
bool read_all(const std::wstring& path, std::string* out, bool* missing) {
    out->clear(); *missing = false;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) { const DWORD e = GetLastError(); *missing = e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND; return *missing; }
    char buf[65536]; DWORD n = 0; bool ok = false;
    while ((ok = ReadFile(f, buf, sizeof buf, &n, nullptr) != 0) && n > 0) out->append(buf, n);
    CloseHandle(f); return ok;
}
// The fields of a line the engine would take for a row (six or more, a text in the first); empty for any other
std::vector<std::string> fields(std::string line) {
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
    std::vector<std::string> f; size_t at = 0;
    for (size_t tab; (tab = line.find('\t', at)) != std::string::npos; at = tab + 1) f.push_back(line.substr(at, tab - at));
    f.push_back(line.substr(at));
    if (f.size() < 6 || f[0].empty()) f.clear(); return f;
}
// Each line with its line end
template <class F> void each_line(const std::string& all, const F& f) {
    for (size_t at = 0; at < all.size();) { size_t e = all.find('\n', at); e = e == std::string::npos ? all.size() : e + 1; f(all.substr(at, e - at)); at = e; }
}
struct Lock {                        // the engine's (PersonalMemoryStore::with_exclusive_lock); waits five seconds at most
    HANDLE f = INVALID_HANDLE_VALUE; bool held = false; OVERLAPPED ov{};
    explicit Lock(const std::wstring& path) {
        f = CreateFileW((path + L".lock").c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return;
        for (int i = 0; i < 100 && !(held = LockFileEx(f, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &ov) != 0); i++) Sleep(50);
    }
    ~Lock() { if (held) UnlockFileEx(f, 0, 1, 0, &ov); if (f != INVALID_HANDLE_VALUE) CloseHandle(f); }
};
}  // namespace

std::wstring memory_file_path() {
    PWSTR home = nullptr; std::wstring p;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &home))) p = std::wstring(home) + L"\\.aquaduo\\personal_memory.v2.tsv";
    CoTaskMemFree(home); return p;
}

bool read_memory_file(const std::wstring& path, std::vector<MemoryRow>* rows) {
    rows->clear(); std::string all; bool missing = false; if (!read_all(path, &all, &missing)) return false;
    each_line(all, [&](const std::string& line) {
        const auto f = fields(line); if (f.empty()) return;
        MemoryRow r; r.text = f[0]; r.typed = f[1]; r.word = wide(f[0]); r.keys = keys_as_bopomofo(f[1]);
        r.count = std::strtod(f[4].c_str(), nullptr); r.last = std::strtoll(f[5].c_str(), nullptr, 10); rows->push_back(std::move(r));
    });
    return true;
}

bool remove_from_memory_file(const std::wstring& path, const std::vector<MemoryRow>& rows) {
    if (rows.empty()) return true;
    std::set<std::pair<std::string, std::string>> gone; for (auto& r : rows) gone.insert({r.text, r.typed});
    Lock lock(path); if (!lock.held) return false;
    std::string all, kept; bool missing = false; if (!read_all(path, &all, &missing)) return false;
    if (missing) return true;
    each_line(all, [&](const std::string& line) { const auto f = fields(line); if (f.empty() || !gone.count({f[0], f[1]})) kept += line; });
    if (kept.size() == all.size()) return true;                                  // someone else forgot them meanwhile
    // beside the file and then over it, as the engine does (which also clears away one a crash leaves behind: the same name)
    const size_t slash = path.find_last_of(L"\\/");
    const std::wstring tmp = path.substr(0, slash + 1) + L"." + path.substr(slash + 1) + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); if (f == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0; bool ok = WriteFile(f, kept.data(), (DWORD)kept.size(), &n, nullptr) && n == kept.size() && FlushFileBuffers(f); CloseHandle(f);
    if (ok) { ok = false; for (int i = 0; i < 20 && !(ok = MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0); i++) Sleep(25); }   // someone reading the old file
    if (!ok) DeleteFileW(tmp.c_str());
    return ok;
}

std::wstring keys_as_bopomofo(const std::string& keys) {
    static const char typed[] = "1qaz2wsxedcrfv5tgbyhnujm8ik,9ol.0p;/-6347";
    static const wchar_t marks[] = L"ㄅㄆㄇㄈㄉㄊㄋㄌㄍㄎㄏㄐㄑㄒㄓㄔㄕㄖㄗㄘㄙㄧㄨㄩㄚㄛㄜㄝㄞㄟㄠㄡㄢㄣㄤㄥㄦˊˇˋ˙";
    static_assert(sizeof typed == sizeof marks / sizeof *marks, "a mark for each key");
    std::wstring o;
    for (char c : keys) { if (c == ' ') continue; const char* p = std::strchr(typed, c); o += p ? marks[p - typed] : (wchar_t)(unsigned char)c; }
    return o;
}

std::wstring memory_time_text(int64_t t, int64_t now) {
    if (t <= 0) return L"";
    tm a{}, b{}; if (_localtime64_s(&a, &t) || _localtime64_s(&b, &now)) return L"";
    auto same_day = [](const tm& x, const tm& y) { return x.tm_year == y.tm_year && x.tm_yday == y.tm_yday; };
    tm y = b; y.tm_mday--; y.tm_hour = 12; y.tm_isdst = -1; mktime(&y);          // noon of the day before
    wchar_t s[40];
    if (same_day(a, b)) swprintf_s(s, L"今天 %02d:%02d", a.tm_hour, a.tm_min);
    else if (same_day(a, y)) swprintf_s(s, L"昨天 %02d:%02d", a.tm_hour, a.tm_min);
    else if (a.tm_year == b.tm_year) swprintf_s(s, L"%d/%d %02d:%02d", a.tm_mon + 1, a.tm_mday, a.tm_hour, a.tm_min);
    else swprintf_s(s, L"%d/%d/%d", a.tm_year + 1900, a.tm_mon + 1, a.tm_mday);
    return s;
}

}  // namespace aqtip
