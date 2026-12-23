// Standalone test of fsProbeIdleInterval. Build and run:
//   cl /nologo /EHsc /std:c++17 indra\newview\tests\fsprobeschedule_test.cpp /Fe:fsprobeschedule_test.exe
#include "../fsprobeschedule.h"
#include <cstdio>

int main()
{
    int failed = 0;
    auto check = [&](int probes, float fps, int expected) {
        const int got = fsProbeIdleInterval(probes, fps);
        if (got != expected) { ++failed; printf("FAIL probes=%d fps=%.1f: got %d, expected %d\n", probes, fps, got, expected); }
    };
    check(0, 55.f, 8);
    check(1, 55.f, 8);
    check(34, 55.f, 8);
    check(35, 55.f, 6);
    check(68, 55.f, 4);
    check(69, 55.f, 2);
    check(256, 55.f, 2);
    check(10, 0.f, 2);
    check(10, 1.f, 2);
    check(256, 1000.f, 8);
    for (int probes = 0; probes <= 256; ++probes)
        for (float fps = 5.f; fps <= 240.f; fps += 5.f)
        {
            const int n = fsProbeIdleInterval(probes, fps);
            const bool cycle_ok = n == 2 || 12.f * probes * n / fps <= 60.01f;
            if (n < 2 || n > 8 || n % 2 || !cycle_ok) { ++failed; printf("FAIL limits probes=%d fps=%.0f n=%d\n", probes, fps, n); }
        }
    printf(failed ? "PROBE_SCHEDULE FAIL\n" : "PROBE_SCHEDULE PASS\n");
    return failed ? 1 : 0;
}
