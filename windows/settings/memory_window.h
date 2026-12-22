// 「管理個人記憶」: what the personal memory holds, and taking single rows out of it (windows/docs/personal-memory-manager-spec.md).
// Rows deleted leave the list at once and the file only with 「確定」; 「取消」 leaves everything as it was.
#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <functional>
#include <string>

struct MemoryWindow {
    HWND owner; bool dark; COLORREF back, text, field;     // the settings window's colors, light or dark
    std::wstring file;                                     // personal_memory.v2.tsv
    std::function<void()> written;                         // rows are gone from the file: the engine has to read it again
};
// Modal: returns when the window is closed.  off_screen: shown for a picture and left open (settings --bmp ... memory);
// returns the window.
HWND open_memory_window(const MemoryWindow& how, bool off_screen = false);
