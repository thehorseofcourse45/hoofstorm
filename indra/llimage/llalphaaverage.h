/**
 * @file llalphaaverage.h
 * @brief Averages pictures with transparency, drawn with small shifts to smooth their outlines.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

#ifndef LL_LLALPHAAVERAGE_H
#define LL_LLALPHAAVERAGE_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

// Pixels are RGBA bytes, the colour not multiplied by alpha, as in a PNG. A colour counts as much as it covers: the black of
// empty pixels must not darken the outline.
class LLAlphaAverage
{
public:
    static constexpr uint32_t MAX_SAMPLES = 8;  // colour * alpha / 8, eight times, just fits into 16 bits

    explicit LLAlphaAverage(size_t pixels) : mSum(pixels * 4) {}

    // At most MAX_SAMPLES times
    void add(const uint8_t* rgba)
    {
        ++mSamples;
        for (size_t i = 0; i < mSum.size(); i += 4)
        {
            const uint32_t alpha = rgba[i + 3];
            if (!alpha) continue;
            for (size_t c = 0; c < 3; ++c) mSum[i + c] += (uint16_t) ((rgba[i + c] * alpha + 4) / 8);
            mSum[i + 3] += (uint16_t) alpha;
        }
    }

    // False when the picture is empty
    bool finish(uint8_t* rgba) const
    {
        bool visible = false;
        for (size_t i = 0; i < mSum.size(); i += 4)
        {
            const uint32_t total = mSum[i + 3];
            const uint32_t alpha = mSamples ? (total + mSamples / 2) / mSamples : 0;
            for (size_t c = 0; c < 3; ++c)
            {
                rgba[i + c] = alpha ? (uint8_t) std::min(255u, (mSum[i + c] * 8u + total / 2) / total) : 0;
            }
            rgba[i + 3] = (uint8_t) alpha;
            visible = visible || alpha;
        }
        return visible;
    }

private:
    std::vector<uint16_t> mSum;
    uint32_t mSamples = 0;
};

#endif
