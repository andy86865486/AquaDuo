#include "compute.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dxgi1_6.h>
#include <intrin.h>
#include <algorithm>
#include <vector>

namespace aqtip {
namespace {
const wchar_t kMeasureKey[] = L"Software\\AquaType\\ComputeMeasure";
const wchar_t kStateKey[] = L"Software\\AquaType\\ComputeState";

bool get_dword(HKEY k, const wchar_t* name, DWORD* out) {
    DWORD v = 0, n = sizeof v;
    if (RegGetValueW(k, nullptr, name, RRF_RT_REG_DWORD, nullptr, &v, &n) != ERROR_SUCCESS) return false;
    *out = v; return true;
}
std::wstring get_string(HKEY k, const wchar_t* name) {
    DWORD n = 0;
    if (RegGetValueW(k, nullptr, name, RRF_RT_REG_SZ, nullptr, nullptr, &n) != ERROR_SUCCESS || n < sizeof(wchar_t)) return {};
    std::wstring s(n / sizeof(wchar_t), L'\0');
    if (RegGetValueW(k, nullptr, name, RRF_RT_REG_SZ, nullptr, s.data(), &n) != ERROR_SUCCESS) return {};
    while (!s.empty() && s.back() == 0) s.pop_back();
    return s;
}
// the key rewritten as a whole: values a newer state no longer has do not linger
HKEY create_fresh(const wchar_t* path) {
    RegDeleteTreeW(HKEY_CURRENT_USER, path);
    HKEY k = nullptr;
    return RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) == ERROR_SUCCESS ? k : nullptr;
}
bool put_dword(HKEY k, const wchar_t* name, DWORD v) { return RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&v, sizeof v) == ERROR_SUCCESS; }
bool put_string(HKEY k, const wchar_t* name, const std::wstring& s) {
    return RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)s.c_str(), (DWORD)((s.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}
}  // namespace

ComputeMeasure ComputeMeasure::load() {
    ComputeMeasure m; HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kMeasureKey, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) return m;
    DWORD v = 0;
    if (get_dword(k, L"CpuMs", &v) && v > 0) { m.valid = true; m.cpu_ms = (int)v; }
    if (get_dword(k, L"GpuMs", &v)) m.gpu_ms = (int)v;
    m.date = get_string(k, L"Date"); m.cpu_name = get_string(k, L"CpuName"); m.gpu_name = get_string(k, L"GpuName");
    m.gpu_error = get_string(k, L"GpuError"); m.isa = get_string(k, L"Isa");
    RegCloseKey(k); return m;
}
bool ComputeMeasure::save() const {
    HKEY k = create_fresh(kMeasureKey); if (!k) return false;
    bool ok = put_dword(k, L"CpuMs", (DWORD)cpu_ms) && put_dword(k, L"GpuMs", (DWORD)gpu_ms) && put_string(k, L"Date", date)
           && put_string(k, L"CpuName", cpu_name) && put_string(k, L"GpuName", gpu_name) && put_string(k, L"Isa", isa);
    if (!gpu_error.empty()) ok = put_string(k, L"GpuError", gpu_error) && ok;
    RegCloseKey(k); return ok;
}
bool ComputeMeasure::hardware_changed() const { return valid && (cpu_name != aqtip::cpu_name() || gpu_name != gpu_names()); }

ComputeChoice decide_compute(int setting, const ComputeMeasure& m, bool avx2, bool battery) {
    if (setting == kComputeCpu) return {false, ComputeReason::ManualCpu};
    if (setting == kComputeGpu) return {true, ComputeReason::ManualGpu};
    ComputeChoice c;
    if (!m.valid) c = avx2 ? ComputeChoice{false, ComputeReason::AutoUnmeasured} : ComputeChoice{true, ComputeReason::AutoNoAvx2Gpu};   // rule 5
    else if (m.cpu_ms <= kCpuFastEnoughMs) c = {false, ComputeReason::AutoCpuFast};                                               // rule 1
    else if (m.gpu_ms > 0 && m.gpu_ms < m.cpu_ms) c = {true, ComputeReason::AutoGpuFaster};                                       // rule 2
    else c = {false, ComputeReason::AutoCpuNoBetter};                                                                             // rule 3
    if (c.gpu && battery) c = {false, ComputeReason::AutoBattery};                                                               // rule 4
    return c;
}
ComputeReason gpu_missing(ComputeReason r) {
    return r == ComputeReason::ManualGpu ? ComputeReason::ManualGpuMissing : r == ComputeReason::AutoNoAvx2Gpu ? ComputeReason::AutoNoAvx2NoGpu : ComputeReason::AutoGpuMissing;
}

ComputeState ComputeState::load() {
    ComputeState s; HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kStateKey, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) return s;
    DWORD v = 0;
    if (get_dword(k, L"Setting", &v)) { s.valid = true; s.setting = (int)v; }
    if (get_dword(k, L"Gpu", &v)) s.gpu = v != 0;
    if (get_dword(k, L"Reason", &v)) s.reason = (ComputeReason)v;
    s.gpu_name = get_string(k, L"GpuName"); s.gpu_error = get_string(k, L"GpuError");
    RegCloseKey(k); return s;
}
bool ComputeState::save() const {
    HKEY k = create_fresh(kStateKey); if (!k) return false;
    bool ok = put_dword(k, L"Setting", (DWORD)setting) && put_dword(k, L"Gpu", gpu ? 1 : 0) && put_dword(k, L"Reason", (DWORD)reason);
    if (!gpu_name.empty()) ok = put_string(k, L"GpuName", gpu_name) && ok;
    if (!gpu_error.empty()) ok = put_string(k, L"GpuError", gpu_error) && ok;
    RegCloseKey(k); return ok;
}

bool cpu_has_avx2() {
    int r[4]; __cpuid(r, 0); if (r[0] < 7) return false;
    __cpuid(r, 1); const int c = r[2];
    if (!((c >> 12) & 1) || !((c >> 27) & 1) || !((c >> 28) & 1) || !((c >> 29) & 1)) return false;   // FMA, OSXSAVE, AVX, F16C
    if ((_xgetbv(0) & 6) != 6) return false;                                                              // the OS saves XMM and YMM
    __cpuidex(r, 7, 0); return (r[1] >> 5) & 1;
}
bool on_battery() {
    SYSTEM_POWER_STATUS ps{};
    if (!GetSystemPowerStatus(&ps)) return false;
    return ps.ACLineStatus == 0 && ps.BatteryFlag != 128 && ps.BatteryFlag != 255;   // offline, with a battery (128: none; 255: unknown)
}
std::wstring cpu_name() {
    std::wstring s; HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_QUERY_VALUE, &k) == ERROR_SUCCESS) { s = get_string(k, L"ProcessorNameString"); RegCloseKey(k); }
    while (!s.empty() && s.back() == L' ') s.pop_back();
    size_t a = 0; while (a < s.size() && s[a] == L' ') a++;
    return s.substr(a);
}
std::wstring gpu_names() {
    std::vector<std::wstring> names;
    IDXGIFactory1* f = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&f))) {
        IDXGIAdapter1* a = nullptr;
        for (UINT i = 0; f->EnumAdapters1(i, &a) != DXGI_ERROR_NOT_FOUND; i++) {
            DXGI_ADAPTER_DESC1 d{};
            if (SUCCEEDED(a->GetDesc1(&d)) && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) names.push_back(d.Description);
            a->Release();
        }
        f->Release();
    }
    std::sort(names.begin(), names.end()); names.erase(std::unique(names.begin(), names.end()), names.end());
    std::wstring s; for (auto& n : names) { if (!s.empty()) s += L" + "; s += n; }
    return s;
}
std::wstring today() {
    SYSTEMTIME t; GetLocalTime(&t); wchar_t b[16];
    swprintf_s(b, L"%04u-%02u-%02u", t.wYear, t.wMonth, t.wDay); return b;
}

}  // namespace aqtip
