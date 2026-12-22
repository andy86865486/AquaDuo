// 運算方式 (windows/docs/compute-device-spec.md): where the syllable model runs - the CPU or the GPU - and why.  Shared by
// the engine, which decides and says what it did, and AquaDuoSettings.exe, which shows it and measures the machine.
//   HKCU\Software\AquaDuo\ComputeDevice   the person's choice (Settings::compute_device): 0 自動, 1 CPU, 2 顯示卡
//   HKCU\Software\AquaDuo\ComputeMeasure  the measurement (§4.1-4.2): written by AquaDuoEngine --command measure
//   HKCU\Software\AquaDuo\ComputeState    what the running engine does and why: written by the engine at start and on
//                                          each change, read by the settings app
#pragma once
#include <string>

namespace aqtip {

enum ComputeSetting { kComputeAuto = 0, kComputeCpu = 1, kComputeGpu = 2 };
// §4.3 rule 1: a CPU this fast per key (the median of the measurement) keeps the syllable model, even with a GPU that is
// faster: a few hundredths of a second are not felt, while the GPU is shared with games and cannot be asked to let them go
// first.
inline constexpr int kCpuFastEnoughMs = 120;

// The measurement: one per machine, until 「重新量測」.  Per key = the median decode time of a fixed set of sentences typed
// a key at a time, with the engine's polite settings (below-normal priority, its usual threads).
struct ComputeMeasure {
    bool valid = false;            // there is one
    int cpu_ms = 0;                // the CPU alone
    int gpu_ms = 0;                // the syllable model on the GPU; 0: the GPU could not be used (gpu_error says why)
    std::wstring date;             // yyyy-mm-dd
    std::wstring cpu_name, gpu_name, gpu_error, isa;   // the machine as it was measured (gpu_name: gpu_names(); isa: the
                                                       // decoder build, avx2, avx or sse - only avx2 has AVX2)
    static ComputeMeasure load();
    bool save() const;
    // the CPU or the GPUs are not those it was measured on (a part changed): the settings app suggests measuring again
    bool hardware_changed() const;
};

// Why the engine runs where it does.  Stored as a number: append only.
enum class ComputeReason {
    ManualCpu = 0, ManualGpu = 1, ManualGpuMissing = 2,
    AutoUnmeasured = 3,            // not measured, a CPU with AVX2: the CPU
    AutoNoAvx2Gpu = 4,             // not measured, no AVX2, a usable GPU: the GPU (rule 5)
    AutoNoAvx2NoGpu = 5,           // not measured, no AVX2, no usable GPU: the CPU
    AutoCpuFast = 6,               // measured, the CPU within kCpuFastEnoughMs (rule 1)
    AutoGpuFaster = 7,             // measured, the CPU slower than that and the GPU faster than the CPU (rule 2)
    AutoCpuNoBetter = 8,           // measured, the GPU no faster or not usable (rule 3)
    AutoBattery = 9,               // the GPU would be chosen, but a laptop on battery does not wake it (rule 4)
    AutoGpuMissing = 10,           // measured, the GPU chosen, but it cannot be used now
};
struct ComputeChoice { bool gpu = false; ComputeReason reason = ComputeReason::ManualCpu; };
// §4.3: the setting, the measurement, whether the CPU has AVX2 and whether the machine runs on its battery.  gpu: try the
// GPU; when it cannot be used, the CPU, for gpu_missing(reason).
ComputeChoice decide_compute(int setting, const ComputeMeasure& m, bool avx2, bool on_battery);
ComputeReason gpu_missing(ComputeReason chosen);

// What the running engine does (one engine per user).
struct ComputeState {
    bool valid = false;
    int setting = 0;               // the ComputeDevice it read at start
    bool gpu = false;              // the syllable model is on the GPU now
    ComputeReason reason = ComputeReason::ManualCpu;
    std::wstring gpu_name;         // the GPU it runs on, as ONNX Runtime names it
    std::wstring gpu_error;        // why the GPU could not be used, when it was tried
    static ComputeState load();
    bool save() const;
};

bool cpu_has_avx2();               // AVX2, FMA and F16C, with an OS that saves the YMM registers (aq_dispatch.cpp's test
                                   // for its AVX2 build; a CPU with AVX alone gets the AVX build and counts as no AVX2)
bool on_battery();                 // a machine with a battery, running on it
std::wstring cpu_name();           // as Windows names it
std::wstring gpu_names();          // the hardware GPUs (DXGI), " + " between them
std::wstring today();              // yyyy-mm-dd, local time

}  // namespace aqtip
