/**
 * @file fsprobeschedule.h
 * @brief How often reflection probes refresh while nothing important changes. See doc/vulkan/slipstream-batch-1-design.md.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */
#ifndef FS_PROBESCHEDULE_H
#define FS_PROBESCHEDULE_H

#include <algorithm>

// Frames between two probe faces while idle: even, 2 (today's rate) to 8, so that refreshing every probe takes at most 60 seconds.
inline int fsProbeIdleInterval(int probes, float fps)
{
    constexpr float FULL_CYCLE_SECONDS = 60.f;
    constexpr float FACES_PER_PROBE = 12.f;     // 6 irradiance + 6 radiance
    const float frames = FULL_CYCLE_SECONDS * fps / (FACES_PER_PROBE * (float) std::max(probes, 1));
    return (int) std::clamp(frames, 2.f, 8.f) / 2 * 2;
}

// Below 50 FPS a face costs more than live reflections are worth. Leaves again only above 60 FPS, because drawing fewer faces
// raises the frame rate by itself.
inline bool fsProbeLowFps(bool was_low, float fps)
{
    return fps < (was_low ? 60.f : 50.f);
}

inline int fsProbeInterval(bool can_idle, bool low_fps, int probes, float fps)
{
    return std::max(can_idle ? fsProbeIdleInterval(probes, fps) : 2, low_fps ? 4 : 2);
}

#endif // FS_PROBESCHEDULE_H
