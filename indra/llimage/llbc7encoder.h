/**
 * @file llbc7encoder.h
 * @brief Encodes pictures as BC7, mode 6 only. See doc/vulkan/compressed-textures-design.md.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

#ifndef LL_LLBC7ENCODER_H
#define LL_LLBC7ENCODER_H

#include <cstddef>
#include <cstdint>

namespace LLBC7
{
    // Difference between a picture and its encoded version, in steps of 0 to 255.
    struct Error
    {
        float mColor = 0.f;         // root mean square over red, green and blue
        float mAlpha = 0.f;
        float mWorstColor = 0.f;    // 99 of 100 blocks are at most this far off
        float mWorstAlpha = 0.f;
    };

    // 16 bytes for every 4x4 pixels, sides rounded up
    size_t encodedSize(int width, int height);

    // Encodes one picture (one mip level). components is 3 or 4; three mean fully opaque. Rows are packed, out holds encodedSize() bytes.
    // Blocks that are fully opaque decode to an alpha of exactly 255. Thread safe.
    Error encode(const uint8_t* pixels, int width, int height, int components, uint8_t* out);
}

#endif // LL_LLBC7ENCODER_H
