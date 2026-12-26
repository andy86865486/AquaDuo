// aquadecoder.dll on Windows: the C API, forwarded to the best build of the decoder this CPU can run, from the same
// folder - aquadecoder_avx2.dll (AVX2, FMA and F16C), aquadecoder_avx.dll (AVX and F16C: Ivy Bridge; Sandy Bridge has
// no F16C) or aquadecoder_sse.dll (SSE4.1).  The two AVX builds also need an OS that saves the YMM registers.  All are
// full decoders built from the same sources; only the instruction set differs, so nothing compiled for AVX2 can reach a
// CPU without it.  AQ_ISA=avx or AQ_ISA=sse picks that build instead, when the CPU can run it (to test it on a newer
// machine).  aq_version() ends in the build loaded: /avx2, /avx or /sse.
#include "aquadecoder.h"
#include <windows.h>
#include <intrin.h>
#include <cstdlib>
#include <mutex>
#include <string>
#include <type_traits>

namespace {
struct Api {
    decltype(&aq_open) open; decltype(&aq_close) close; decltype(&aq_decode) decode; decltype(&aq_reset) reset;
    decltype(&aq_maintain) maintain; decltype(&aq_char_id) char_id; decltype(&aq_readings) readings; decltype(&aq_free) free;
    decltype(&aq_last_error) last_error; decltype(&aq_version) version; decltype(&aq_tier) tier; decltype(&aq_set_tier) set_tier; decltype(&aq_abort) abort;
    decltype(&aq_set_low_impact) set_low_impact; decltype(&aq_set_device) set_device; decltype(&aq_device_name) device_name;
};
Api api{}; bool loaded = false; std::string err, version; std::once_flag once;

// the best build this CPU runs: "avx2", "avx", "sse", or empty (not even SSE4.1)
std::string best_isa() {
    int r[4]; __cpuid(r, 0); const int top = r[0];
    __cpuid(r, 1); const int c = r[2];
    const bool sse41 = (c >> 19) & 1, fma = (c >> 12) & 1;
    // AVX, F16C and OSXSAVE, and only then XGETBV: the OS saves XMM and YMM
    const bool avx = ((c >> 28) & 1) && ((c >> 29) & 1) && ((c >> 27) & 1) && (_xgetbv(0) & 6) == 6;
    if (avx && fma && top >= 7) { __cpuidex(r, 7, 0); if ((r[1] >> 5) & 1) return "avx2"; }
    return avx ? "avx" : sse41 ? "sse" : "";
}

std::wstring own_dir() {
    HMODULE m = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&own_dir, &m);
    wchar_t p[2048]; const DWORD n = GetModuleFileNameW(m, p, 2048); std::wstring s(p, n);
    return s.substr(0, s.find_last_of(L"\\/") + 1);
}

void load() {
    std::string isa = best_isa();
    if (isa.empty()) { err = "this CPU has no SSE4.1"; return; }
    if (const char* force = std::getenv("AQ_ISA")) {               // a lower build than the best: sse anywhere, avx where AVX is
        const std::string f = force;
        if (f == "sse" || (f == "avx" && isa == "avx2")) isa = f;
    }
    const std::string name = "aquadecoder_" + isa + ".dll";
    const std::wstring path = own_dir() + std::wstring(name.begin(), name.end());
    // OpenMP's idle workers spin by default.  On a machine whose cores are busy with other programs the spinning threads
    // take the CPU from the one still working, and a keystroke's p95 went from 0.15 s to 8.8 s (4 cores, 2 busy
    // programs).  Sleeping workers cost a few ms on an idle machine.  vcomp reads this when it loads, with the variant.
    wchar_t wp[16];
    if (!GetEnvironmentVariableW(L"OMP_WAIT_POLICY", wp, 16)) SetEnvironmentVariableW(L"OMP_WAIT_POLICY", L"PASSIVE");
    // Nothing leaves this computer.  ONNX Runtime's WebGPU library reports its errors, the computer's model and an
    // identifier made for it to Microsoft over HTTPS unless this is set before it loads (its Privacy.md).
    SetEnvironmentVariableW(L"ORT_DISABLE_TELEMETRY", L"1");
    HMODULE h = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!h) { err = "cannot load " + name + " (error " + std::to_string(GetLastError()) + ")"; return; }
    bool ok = true;
    auto get = [&](auto& f, const char* sym) { f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(GetProcAddress(h, sym)); if (!f) ok = false; };
    get(api.open, "aq_open"); get(api.close, "aq_close"); get(api.decode, "aq_decode"); get(api.reset, "aq_reset");
    get(api.maintain, "aq_maintain"); get(api.char_id, "aq_char_id"); get(api.readings, "aq_readings"); get(api.free, "aq_free");
    get(api.last_error, "aq_last_error"); get(api.version, "aq_version"); get(api.tier, "aq_tier"); get(api.set_tier, "aq_set_tier"); get(api.abort, "aq_abort");
    get(api.set_low_impact, "aq_set_low_impact"); get(api.set_device, "aq_set_device"); get(api.device_name, "aq_device_name");
    if (!ok) { err = name + " lacks part of the C API"; return; }
    version = std::string(api.version()) + "/" + isa;
    loaded = true;
}
bool ready() { std::call_once(once, load); return loaded; }
}  // namespace

extern "C" {
aq_decoder* aq_open(const char* model_dir, const char* metallib_path) { return ready() ? api.open(model_dir, metallib_path) : nullptr; }
void aq_close(aq_decoder* d) { if (d && ready()) api.close(d); }
char* aq_decode(aq_decoder* d, const char* keys, const char* ctx_json) { return ready() ? api.decode(d, keys, ctx_json) : nullptr; }
void aq_abort(aq_decoder* d) { if (d && ready()) api.abort(d); }
void aq_reset(aq_decoder* d) { if (ready()) api.reset(d); }
void aq_maintain(aq_decoder* d) { if (ready()) api.maintain(d); }
int aq_char_id(aq_decoder* d, const char* c) { return ready() ? api.char_id(d, c) : -1; }
char* aq_readings(aq_decoder* d, const char* keys) { return ready() ? api.readings(d, keys) : nullptr; }
int aq_tier(aq_decoder* d) { return d && ready() ? api.tier(d) : 0; }
void aq_set_tier(aq_decoder* d, int fast) { if (d && ready()) api.set_tier(d, fast); }
void aq_set_low_impact(aq_decoder* d, int on) { if (d && ready()) api.set_low_impact(d, on); }
int aq_set_device(aq_decoder* d, int mode) { return d && ready() ? api.set_device(d, mode) : 0; }
char* aq_device_name(aq_decoder* d) { return d && ready() ? api.device_name(d) : nullptr; }
void aq_free(char* p) { if (p && ready()) api.free(p); }
const char* aq_last_error(void) { return ready() ? api.last_error() : err.c_str(); }
const char* aq_version(void) { return ready() ? version.c_str() : "unloaded"; }
}
