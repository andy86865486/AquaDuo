// AquaDuo's text service for Windows (TSF): identities and module-wide state.  The structure follows Microsoft's
// SampleIME (Windows-classic-samples, MIT); the composition logic is windows/tip/composer.*.
#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <msctf.h>
#include <atomic>

namespace aqtsf {

// {145D04D2-C197-4126-959D-2235F303CF3F}
inline constexpr CLSID CLSID_AquaDuo = {0x145d04d2, 0xc197, 0x4126, {0x95, 0x9d, 0x22, 0x35, 0xf3, 0x03, 0xcf, 0x3f}};
// {BCCE4F97-C754-4215-97E4-F6639A594A90}
inline constexpr GUID GUID_Profile = {0xbcce4f97, 0xc754, 0x4215, {0x97, 0xe4, 0xf6, 0x63, 0x9a, 0x59, 0x4a, 0x90}};
// {08FE51AA-4D81-48F4-996F-FF021081B2CD}: the composition's display attribute (a dotted underline)
inline constexpr GUID GUID_DisplayAttributeInput = {0x08fe51aa, 0x4d81, 0x48f4, {0x99, 0x6f, 0xff, 0x02, 0x10, 0x81, 0xb2, 0xcd}};
// {9A62D46E-C477-47A2-850D-742B88250BBA}: the part in focus among several (a punctuation mark whose list is open): a bold underline
inline constexpr GUID GUID_DisplayAttributeTarget = {0x9a62d46e, 0xc477, 0x47a2, {0x85, 0x0d, 0x74, 0x2b, 0x88, 0x25, 0x0b, 0xba}};
// {548A53ED-FA1A-4D64-8974-BC0714C38C0D}: Shift released on its own (the preserved key that switches 中/英)
inline constexpr GUID GUID_PreservedShift = {0x548a53ed, 0xfa1a, 0x4d64, {0x89, 0x74, 0xbc, 0x07, 0x14, 0xc3, 0x8c, 0x0d}};
inline constexpr LANGID kLangId = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL);   // zh-TW
inline constexpr wchar_t kDescription[] = L"AquaDuo 注音";

extern HINSTANCE g_module;
extern std::atomic<long> g_locks;      // objects alive + server locks: DllCanUnloadNow
inline void lock_module() { g_locks++; }
inline void unlock_module() { g_locks--; }

}  // namespace aqtsf
