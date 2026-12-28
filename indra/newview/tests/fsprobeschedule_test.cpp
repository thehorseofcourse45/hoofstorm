// Standalone test of fsprobeschedule.h. Build and run:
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
    auto check_interval = [&](bool can_idle, bool low_fps, int probes, float fps, int expected) {
        const int got = fsProbeInterval(can_idle, low_fps, probes, fps);
        if (got != expected) { ++failed; printf("FAIL idle=%d low=%d probes=%d: got %d, expected %d\n", can_idle, low_fps, probes, got, expected); }
    };
    check_interval(false, false, 3, 80.f, 2);   // something changes, fast enough: as before
    check_interval(false, true, 3, 36.f, 4);
    check_interval(true, true, 3, 36.f, 8);     // idle is slower already
    check_interval(true, true, 256, 36.f, 4);   // idle would be at full rate with this many
    check_interval(true, false, 34, 55.f, 8);
    if (!fsProbeLowFps(false, 49.f) || fsProbeLowFps(false, 51.f) || !fsProbeLowFps(true, 59.f) || fsProbeLowFps(true, 61.f))
    { ++failed; printf("FAIL low FPS limits\n"); }
    printf(failed ? "PROBE_SCHEDULE FAIL\n" : "PROBE_SCHEDULE PASS\n");
    return failed ? 1 : 0;
}
