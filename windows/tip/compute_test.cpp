// compute_test: what 運算方式「自動」 chooses, by the measurement, the CPU and the battery (docs/compute-device-spec.md §4.3).
// Nothing is measured, read or saved.
#include "compute.h"
#include <cstdio>
using namespace aqtip;
int main() {
    using R = ComputeReason;
    struct Case { const char* what; int setting, cpu, gpu; bool avx2, battery, want_gpu; R why; };      // cpu 0: not measured; gpu 0: not usable
    const Case cases[] = {
        {"a new desktop", kComputeAuto, 45, 30, true, false, false, R::AutoCpuFast},
        {"quick enough, the GPU a little quicker", kComputeAuto, 93, 75, true, false, false, R::AutoCpuFast},
        {"quick enough, the GPU slower", kComputeAuto, 89, 112, true, false, false, R::AutoCpuFast},
        {"just quick enough", kComputeAuto, 120, 60, true, false, false, R::AutoCpuFast},
        {"just too slow", kComputeAuto, 121, 60, true, false, true, R::AutoGpuFaster},
        {"an old desktop with a graphics card", kComputeAuto, 500, 100, false, false, true, R::AutoGpuFaster},
        {"slow, the GPU slower still", kComputeAuto, 300, 320, false, false, false, R::AutoCpuNoBetter},
        {"slow, no GPU to use", kComputeAuto, 300, 0, false, false, false, R::AutoCpuNoBetter},
        {"a slow laptop on its battery", kComputeAuto, 200, 80, true, true, false, R::AutoBattery},
        {"not measured", kComputeAuto, 0, 0, true, false, false, R::AutoUnmeasured},
        {"not measured, no AVX2", kComputeAuto, 0, 0, false, false, true, R::AutoNoAvx2Gpu},
        {"CPU chosen by hand", kComputeCpu, 500, 100, false, false, false, R::ManualCpu},
        {"GPU chosen by hand, on battery", kComputeGpu, 45, 90, true, true, true, R::ManualGpu},
    };
    int bad = 0;
    for (const Case& c : cases) {
        ComputeMeasure m; m.valid = c.cpu > 0; m.cpu_ms = c.cpu; m.gpu_ms = c.gpu;
        const ComputeChoice got = decide_compute(c.setting, m, c.avx2, c.battery); const bool ok = got.gpu == c.want_gpu && got.reason == c.why; bad += !ok;
        std::printf("%s %-42s CPU %3d GPU %3d -> %s, reason %d\n", ok ? "ok  " : "FAIL", c.what, c.cpu, c.gpu, got.gpu ? "GPU" : "CPU", (int)got.reason);
    }
    std::printf(bad ? "%d failed\n" : "all passed\n", bad); return bad != 0;
}
