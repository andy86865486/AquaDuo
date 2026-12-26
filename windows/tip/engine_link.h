// The text service's connection to the engine: the per-user named pipe of AquaDuoEngine --command serve-pipe, accepted
// only when it is this user's engine that serves it (identity.h).  The engine is started (windowless, detached) when the
// pipe is not there and this app runs at the user's ordinary level; replies are read on a thread of their own and
// handed to the composer through a queue, with an optional window message to say one has arrived.
//
// Starting the engine takes seconds (the model, the dictionaries, a warm-up decode), so nothing here waits for it: the
// text service starts it when the input method comes on (prestart, as the Mac input method does in activateServer),
// a key that finds no engine is answered without one, and a watcher thread says when the pipe has appeared, so the
// keys typed meanwhile are asked for at once rather than at the next key.
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include "composer.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace aqtip {

struct EngineLaunch {                // how to start the engine when it is not running
    std::wstring exe, args;          // empty exe: never start it, only connect
};
EngineLaunch default_launch(HMODULE self);   // the engine and its data beside this module (see windows/README.md)

class PipeEngine : public EngineLink {
public:
    PipeEngine(std::wstring pipe, EngineLaunch launch);   // no pipe name: there is no engine, and every key is answered without one
    ~PipeEngine() override;
    void set_notify(HWND hwnd, UINT msg) { std::lock_guard<std::mutex> g(m_); notify_hwnd_ = hwnd; notify_msg_ = msg; }
    bool send(const std::string& line) override;
    bool send_now(const std::string& line) override;
    bool next_line(std::string* line, uint32_t wait_ms) override;
    bool came_up() override { return came_up_.exchange(false); }
    bool lost() override { std::lock_guard<std::mutex> g(m_); return pipe_ == INVALID_HANDLE_VALUE && lines_.empty(); }
    // Starts the engine if it is not running, without waiting for it (and without connecting: an app that never types
    // costs the engine nothing).  Called when the input method comes on in an app.
    void prestart();
private:
    bool connect(bool patient = true);   // not patient: no wait for a busy pipe, and nothing is started
    bool write(HANDLE p, const std::string& line, DWORD wait_ms);
    void launch();                   // at most once every ten seconds, and only from an app that may (may_start_engine)
    void watch();                    // the watcher thread, unless it is already looking
    void reader(HANDLE pipe);
    std::wstring pipe_name_; EngineLaunch launch_; bool may_start_;
    std::mutex m_; std::condition_variable cv_; std::deque<std::string> lines_;
    HANDLE pipe_ = INVALID_HANDLE_VALUE; std::thread reader_;
    HANDLE stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);   // set: the reader cancels its read and ends
    HANDLE quit_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);   // set: the watcher ends
    std::thread watcher_; std::atomic<bool> watching_{false}, came_up_{false};
    HWND notify_hwnd_ = nullptr; UINT notify_msg_ = 0;
    ULONGLONG last_launch_ = 0, not_before_ = 0; bool closing_ = false;
};

}  // namespace aqtip
