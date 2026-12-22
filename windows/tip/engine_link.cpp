#include "engine_link.h"
#include "identity.h"
#include <shlobj.h>

namespace aqtip {

EngineLaunch default_launch(HMODULE self) {
    wchar_t path[MAX_PATH]; GetModuleFileNameW(self, path, MAX_PATH);
    std::wstring dir = path; dir = dir.substr(0, dir.find_last_of(L'\\'));
    EngineLaunch l; l.exe = dir + L"\\AquaTypeEngine.exe";
    if (GetFileAttributesW(l.exe.c_str()) == INVALID_FILE_ATTRIBUTES) {      // a 32-bit copy of the text service sits in a subfolder
        std::wstring up = dir.substr(0, dir.find_last_of(L'\\'));
        if (GetFileAttributesW((up + L"\\AquaTypeEngine.exe").c_str()) != INVALID_FILE_ATTRIBUTES) { dir = up; l.exe = dir + L"\\AquaTypeEngine.exe"; }
    }
    std::wstring log; PWSTR local = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) { log = std::wstring(local) + L"\\AquaType"; CreateDirectoryW(log.c_str(), nullptr); log += L"\\engine.log"; CoTaskMemFree(local); }
    const std::wstring d = dir + L"\\data";
    l.args = L"--command serve-pipe --decoder-dir \"" + d + L"\\decoder\" --char-to-keys \"" + d + L"\\char_to_keys.json\" --fallback-aqds \"" + d +
             L"\\dict_store\\dictionary_fallback.v1.aqds\" --fallback-manifest \"" + d + L"\\dict_store\\dictionary_fallback.v1.aqds.manifest.json\"";
    if (!log.empty()) l.args += L" --log \"" + log + L"\"";
    return l;
}

PipeEngine::PipeEngine(std::wstring pipe, EngineLaunch launch) : pipe_name_(std::move(pipe)), launch_(std::move(launch)), may_start_(!launch_.exe.empty() && may_start_engine()) {}

// The pipe is opened for overlapped I/O: a synchronous handle serialises a write behind the reader's pending read, and
// the read only completes when the engine answers the request that write is carrying.
PipeEngine::~PipeEngine() {
    HANDLE p; { std::lock_guard<std::mutex> g(m_); p = pipe_; pipe_ = INVALID_HANDLE_VALUE; notify_hwnd_ = nullptr; closing_ = true; }
    SetEvent(stop_); SetEvent(quit_);
    if (reader_.joinable()) reader_.join();
    if (watcher_.joinable()) watcher_.join();
    if (p != INVALID_HANDLE_VALUE) CloseHandle(p);
    CloseHandle(stop_); CloseHandle(quit_);
}
// Whether the engine's pipe is there, without connecting to it.  (A timeout of 0 would mean the pipe's default wait.)
static bool pipe_exists(const std::wstring& name) { return WaitNamedPipeW(name.c_str(), 1) || GetLastError() != ERROR_FILE_NOT_FOUND; }

void PipeEngine::prestart() {
    { std::lock_guard<std::mutex> g(m_); if (pipe_ != INVALID_HANDLE_VALUE) return; }
    if (pipe_name_.empty() || launch_.exe.empty() || pipe_exists(pipe_name_)) return;
    launch(); watch();
}
// Never waits for an engine that is not there: the key that finds none is answered without it (bopomofo), the engine is
// started, and the watcher reports when it can be reached.
bool PipeEngine::connect(bool patient) {
    if (pipe_ != INVALID_HANDLE_VALUE) return true;
    if (pipe_name_.empty()) { SetLastError(ERROR_FILE_NOT_FOUND); return false; }
    for (int attempt = 0; attempt < 2; attempt++) {
        // SECURITY_IDENTIFICATION: whatever serves the pipe may learn who we are, never act as us
        HANDLE h = CreateFileW(pipe_name_.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (h != INVALID_HANDLE_VALUE && !engine_pipe_trusted(h, launch_.exe)) { CloseHandle(h); SetLastError(ERROR_ACCESS_DENIED); return false; }
        if (h != INVALID_HANDLE_VALUE) {
            if (reader_.joinable()) reader_.join();                              // the previous connection's reader has ended with it
            ResetEvent(stop_);
            { std::lock_guard<std::mutex> g(m_); pipe_ = h; }
            reader_ = std::thread(&PipeEngine::reader, this, h); return true;
        }
        const DWORD e = GetLastError();
        if (!patient) { SetLastError(e); return false; }
        if (e == ERROR_PIPE_BUSY) { WaitNamedPipeW(pipe_name_.c_str(), 200); continue; }   // running; its next instance comes at once
        if (e == ERROR_FILE_NOT_FOUND && !launch_.exe.empty()) { launch(); watch(); }
        return false;
    }
    return false;
}
// Not running: start it, at most once every ten seconds.  An app that may not (elevated, sandboxed: may_start_engine)
// simply finds no engine and composes bopomofo until one is running, which the watcher looks for all the same.  Two engines started at once (this and the one started
// at logon, or two apps') do not both load the model: the second finds the first's claim on the name and exits.
void PipeEngine::launch() {
    if (!may_start_) return;
    if (GetTickCount64() - last_launch_ <= 10000) return;
    last_launch_ = GetTickCount64();
    std::wstring cmd = L"\"" + launch_.exe + L"\" " + launch_.args; STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
    if (CreateProcessW(launch_.exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW | DETACHED_PROCESS | CREATE_BREAKAWAY_FROM_JOB, nullptr, nullptr, &si, &pi)
        || CreateProcessW(launch_.exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW | DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
}
// Looks for the pipe every 100 ms for up to a minute (a cold start after a reboot reads ~300 MB from disk), then says it
// has come up: came_up() and the notify message, which has the composer ask for the keys typed while it was starting.
void PipeEngine::watch() {
    if (watching_) return;
    if (watcher_.joinable()) watcher_.join();                                    // the last one has finished looking
    watching_ = true;
    watcher_ = std::thread([this] {
        const ULONGLONG deadline = GetTickCount64() + 60000;
        do {
            if (pipe_exists(pipe_name_)) {
                came_up_ = true;
                std::lock_guard<std::mutex> g(m_); if (notify_hwnd_) PostMessageW(notify_hwnd_, notify_msg_, 0, 0);
                break;
            }
        } while (GetTickCount64() < deadline && WaitForSingleObject(quit_, 100) == WAIT_TIMEOUT);
        watching_ = false;
    });
}

void PipeEngine::reader(HANDLE pipe) {
    std::string pending; char buf[16384]; DWORD got = 0;
    OVERLAPPED ov{}; ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    // Stopping waits on an event rather than cancelling from outside: a cancel sent while no read is pending (a reply
    // being handled) would be lost, and the next read would then wait forever.
    const HANDLE wait[2] = {ov.hEvent, stop_};
    while (true) {
        ResetEvent(ov.hEvent);
        if (!ReadFile(pipe, buf, sizeof buf, nullptr, &ov) && GetLastError() != ERROR_IO_PENDING) break;
        if (WaitForMultipleObjects(2, wait, FALSE, INFINITE) != WAIT_OBJECT_0) { CancelIoEx(pipe, &ov); GetOverlappedResult(pipe, &ov, &got, TRUE); break; }
        if (!GetOverlappedResult(pipe, &ov, &got, FALSE) || got == 0) break;
        pending.append(buf, got); size_t nl; bool any = false;
        { std::lock_guard<std::mutex> g(m_);
          while ((nl = pending.find('\n')) != std::string::npos) { lines_.push_back(pending.substr(0, nl)); pending.erase(0, nl + 1); any = true; }
          if (any && notify_hwnd_) PostMessageW(notify_hwnd_, notify_msg_, 0, 0); }
        if (any) cv_.notify_all();
    }
    CloseHandle(ov.hEvent);
    bool close;
    { std::lock_guard<std::mutex> g(m_); if (pipe_ == pipe) pipe_ = INVALID_HANDLE_VALUE; close = !closing_; }   // the engine went away: the next send reconnects (or restarts it)
    if (close) CloseHandle(pipe);                                                // on shutdown the destructor closes it
    cv_.notify_all();
}

bool PipeEngine::send(const std::string& line) {
    HANDLE p;
    { std::lock_guard<std::mutex> g(m_); p = pipe_; }
    if (p == INVALID_HANDLE_VALUE) { if (!connect()) return false; std::lock_guard<std::mutex> g(m_); p = pipe_; }
    return write(p, line, 2000);
}
// The pipe takes a line of this size at once unless the engine has stopped reading: then the connection is given up, as
// for any line it does not take, and not tried again for two seconds.
bool PipeEngine::send_now(const std::string& line) {
    HANDLE p;
    { std::lock_guard<std::mutex> g(m_); p = pipe_; }
    if (p == INVALID_HANDLE_VALUE) {
        if (GetTickCount64() < not_before_) return false;
        if (!connect(false)) { if (GetLastError() != ERROR_PIPE_BUSY) not_before_ = GetTickCount64() + 2000; return false; }   // (busy: its next instance comes at once, so the next key tries)
        std::lock_guard<std::mutex> g(m_); p = pipe_;
    }
    if (write(p, line, 5)) return true;
    not_before_ = GetTickCount64() + 2000; return false;
}
bool PipeEngine::write(HANDLE p, const std::string& line, DWORD wait_ms) {
    OVERLAPPED ov{}; ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr); DWORD w = 0;
    bool ok = WriteFile(p, line.data(), (DWORD)line.size(), nullptr, &ov) || GetLastError() == ERROR_IO_PENDING;
    if (ok) { if (WaitForSingleObject(ov.hEvent, wait_ms) != WAIT_OBJECT_0) { CancelIoEx(p, &ov); ok = false; } GetOverlappedResult(p, &ov, &w, TRUE); }
    CloseHandle(ov.hEvent);
    if (!ok || w != line.size()) { std::lock_guard<std::mutex> g(m_); if (pipe_ == p) { pipe_ = INVALID_HANDLE_VALUE; SetEvent(stop_); } return false; }   // the reader ends and closes it
    return true;
}
bool PipeEngine::next_line(std::string* line, uint32_t wait_ms) {
    std::unique_lock<std::mutex> g(m_);
    if (lines_.empty() && wait_ms > 0) cv_.wait_for(g, std::chrono::milliseconds(wait_ms), [&] { return !lines_.empty() || pipe_ == INVALID_HANDLE_VALUE; });
    if (lines_.empty()) return false;
    *line = std::move(lines_.front()); lines_.pop_front(); return true;
}

}  // namespace aqtip
