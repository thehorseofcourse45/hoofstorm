/**
 * @file llbc7encoder.cpp
 * @brief Encodes pictures as BC7, mode 6 only. See doc/vulkan/compressed-textures-design.md.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

// Mode 6 describes a 4x4 block as 16 steps on one line between two RGBA colours. The end points have 7 bits per channel plus one
// bit shared by all four channels. The line starts along the main direction of the block's colours and is refined twice.

// No viewer headers, so that llvulkan_bc7_test can compile this file on its own.
#include "llbc7encoder.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
    const int WEIGHTS[16] = { 0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64 };    // of 64, from the BC7 format

    struct Fit
    {
        int mEnd[2][4];     // 8 bits per channel, the lowest bit is the shared one
        int mIndex[16];
        float mColorError;  // sum of squares
        float mAlphaError;
        float error() const { return mColorError + mAlphaError; }
    };

    // rounds the line a-b to what mode 6 can store and picks the nearest step for every pixel
    void fitLine(const float (&pixels)[16][4], const float (&ends)[2][4], bool opaque, Fit& fit)
    {
        for (int e = 0; e < 2; ++e)
        {
            float best = 1e30f;
            // an alpha of 255 needs the shared bit
            for (int shared = opaque ? 1 : 0; shared < 2; ++shared)
            {
                int value[4];
                float error = 0.f;
                for (int c = 0; c < 4; ++c)
                {
                    value[c] = std::clamp((int)((ends[e][c] - shared) * 0.5f + 0.5f), 0, 127) * 2 + shared;
                    const float d = value[c] - ends[e][c];
                    error += d * d;
                }
                if (error < best)
                {
                    best = error;
                    std::copy(value, value + 4, fit.mEnd[e]);
                }
            }
        }

        float dir[4];
        float length2 = 0.f;
        for (int c = 0; c < 4; ++c)
        {
            dir[c] = (float)(fit.mEnd[1][c] - fit.mEnd[0][c]);
            length2 += dir[c] * dir[c];
        }
        float palette[16][4];
        for (int i = 0; i < 16; ++i)
        {
            for (int c = 0; c < 4; ++c)
            {
                palette[i][c] = (float)(((64 - WEIGHTS[i]) * fit.mEnd[0][c] + WEIGHTS[i] * fit.mEnd[1][c] + 32) >> 6);
            }
        }

        const float scale = length2 > 0.f ? 15.f / length2 : 0.f;
        fit.mColorError = fit.mAlphaError = 0.f;
        for (int i = 0; i < 16; ++i)
        {
            float t = 0.f;
            for (int c = 0; c < 4; ++c)
            {
                t += (pixels[i][c] - fit.mEnd[0][c]) * dir[c];
            }
            const int index = std::clamp((int)(t * scale + 0.5f), 0, 15);
            fit.mIndex[i] = index;
            float d[4];
            for (int c = 0; c < 4; ++c)
            {
                d[c] = pixels[i][c] - palette[index][c];
            }
            fit.mColorError += d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
            fit.mAlphaError += d[3] * d[3];
        }
    }

    // One flat colour, exact in nearly every case: with end points one step below and above, the middle index gives the value between
    // them. Out of reach are 0 with the shared bit set and 255 without it, so opaque black becomes 1.
    void fitFlat(const float (&color)[4], bool opaque, Fit& fit)
    {
        const bool has_zero = color[0] == 0.f || color[1] == 0.f || color[2] == 0.f || color[3] == 0.f;
        const int shared = (opaque || !has_zero) ? 1 : 0;
        const int middle = 7;
        fit.mColorError = fit.mAlphaError = 0.f;
        for (int c = 0; c < 4; ++c)
        {
            const int value = (int)color[c];
            const int apart = (value & 1) == shared ? 0 : 1;
            fit.mEnd[0][c] = std::clamp(value - apart, shared, 254 + shared);
            fit.mEnd[1][c] = std::clamp(value + apart, shared, 254 + shared);
            const float d = color[c] - (((64 - WEIGHTS[middle]) * fit.mEnd[0][c] + WEIGHTS[middle] * fit.mEnd[1][c] + 32) >> 6);
            (c == 3 ? fit.mAlphaError : fit.mColorError) += 16.f * d * d;
        }
        std::fill(fit.mIndex, fit.mIndex + 16, middle);
    }

    void fitBlock(const float (&pixels)[16][4], bool opaque, Fit& best)
    {
        float mean[4] = {};
        for (const auto& pixel : pixels)
        {
            for (int c = 0; c < 4; ++c)
            {
                mean[c] += pixel[c] / 16.f;
            }
        }
        float covariance[4][4] = {};
        for (const auto& pixel : pixels)
        {
            for (int a = 0; a < 4; ++a)
            {
                for (int b = 0; b < 4; ++b)
                {
                    covariance[a][b] += (pixel[a] - mean[a]) * (pixel[b] - mean[b]);
                }
            }
        }

        // main direction by power iteration, starting with the channel that varies most
        int widest = 0;
        for (int c = 1; c < 4; ++c)
        {
            if (covariance[c][c] > covariance[widest][widest]) widest = c;
        }
        if (covariance[widest][widest] <= 0.f)
        {
            fitFlat(pixels[0], opaque, best);
            return;
        }
        float ends[2][4];
        float axis[4];
        std::copy(covariance[widest], covariance[widest] + 4, axis);
        for (int pass = 0; pass < 4; ++pass)
        {
            float next[4] = {};
            float largest = 1e-20f;
            for (int a = 0; a < 4; ++a)
            {
                for (int b = 0; b < 4; ++b)
                {
                    next[a] += covariance[a][b] * axis[b];
                }
                largest = std::max(largest, std::fabs(next[a]));
            }
            for (int c = 0; c < 4; ++c)
            {
                axis[c] = next[c] / largest;
            }
        }
        const float inverse = 1.f / std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2] + axis[3] * axis[3] + 1e-20f);
        float low = 1e30f;
        float high = -1e30f;
        for (const auto& pixel : pixels)
        {
            float t = 0.f;
            for (int c = 0; c < 4; ++c)
            {
                t += (pixel[c] - mean[c]) * axis[c] * inverse;
            }
            low = std::min(low, t);
            high = std::max(high, t);
        }
        for (int c = 0; c < 4; ++c)
        {
            ends[0][c] = std::clamp(mean[c] + axis[c] * inverse * low, 0.f, 255.f);
            ends[1][c] = std::clamp(mean[c] + axis[c] * inverse * high, 0.f, 255.f);
        }

        fitLine(pixels, ends, opaque, best);
        for (int pass = 0; pass < 2 && best.error() > 16.f; ++pass)
        {
            // least squares: the end points that suit the chosen steps best
            float aa = 0.f, ab = 0.f, bb = 0.f;
            float ax[4] = {}, bx[4] = {};
            for (int i = 0; i < 16; ++i)
            {
                const float b = WEIGHTS[best.mIndex[i]] / 64.f;
                const float a = 1.f - b;
                aa += a * a;
                ab += a * b;
                bb += b * b;
                for (int c = 0; c < 4; ++c)
                {
                    ax[c] += a * pixels[i][c];
                    bx[c] += b * pixels[i][c];
                }
            }
            const float determinant = aa * bb - ab * ab;
            if (std::fabs(determinant) < 1e-4f)
            {
                break;
            }
            for (int c = 0; c < 4; ++c)
            {
                ends[0][c] = std::clamp((ax[c] * bb - bx[c] * ab) / determinant, 0.f, 255.f);
                ends[1][c] = std::clamp((bx[c] * aa - ax[c] * ab) / determinant, 0.f, 255.f);
            }
            Fit fit;
            fitLine(pixels, ends, opaque, fit);
            if (fit.error() >= best.error())
            {
                break;
            }
            best = fit;
        }
    }

    void writeBlock(Fit& fit, uint8_t* out)
    {
        if (fit.mIndex[0] > 7)
        {
            // the first index is stored without its highest bit, so the line has to run the other way
            std::swap(fit.mEnd[0], fit.mEnd[1]);
            for (int& index : fit.mIndex)
            {
                index = 15 - index;
            }
        }
        std::fill(out, out + 16, (uint8_t)0);
        int position = 0;
        auto put = [&](int value, int bits)
        {
            for (int b = 0; b < bits; ++b, ++position)
            {
                out[position >> 3] |= (uint8_t)(((value >> b) & 1) << (position & 7));
            }
        };
        put(1 << 6, 7);     // mode 6
        for (int c = 0; c < 4; ++c)
        {
            put(fit.mEnd[0][c] >> 1, 7);
            put(fit.mEnd[1][c] >> 1, 7);
        }
        put(fit.mEnd[0][0] & 1, 1);
        put(fit.mEnd[1][0] & 1, 1);
        for (int i = 0; i < 16; ++i)
        {
            put(fit.mIndex[i], i ? 4 : 3);
        }
    }

    // the value that 99 of 100 blocks stay at or below, as root mean square per channel
    float worstOf(std::vector<float>& blocks, int channels)
    {
        const size_t rank = blocks.size() - 1 - blocks.size() / 100;
        std::nth_element(blocks.begin(), blocks.begin() + rank, blocks.end());
        return std::sqrt(blocks[rank] / (16.f * channels));
    }
}

size_t LLBC7::encodedSize(int width, int height)
{
    return (size_t)((width + 3) / 4) * (size_t)((height + 3) / 4) * 16;
}

LLBC7::Error LLBC7::encode(const uint8_t* pixels, int width, int height, int components, uint8_t* out)
{
    Error result;
    if (!pixels || !out || width < 1 || height < 1 || (components != 3 && components != 4))
    {
        return result;
    }

    const size_t count = encodedSize(width, height) / 16;
    std::vector<float> color_errors;
    std::vector<float> alpha_errors;
    color_errors.reserve(count);
    alpha_errors.reserve(count);
    double color_sum = 0.0;
    double alpha_sum = 0.0;
    for (int by = 0; by < height; by += 4)
    {
        for (int bx = 0; bx < width; bx += 4, out += 16)
        {
            float block[16][4];
            bool opaque = true;
            for (int i = 0; i < 16; ++i)
            {
                // past the edge of a small level the last pixel repeats
                const int x = std::min(bx + (i & 3), width - 1);
                const int y = std::min(by + (i >> 2), height - 1);
                const uint8_t* pixel = pixels + ((size_t)y * width + x) * components;
                block[i][0] = pixel[0];
                block[i][1] = pixel[1];
                block[i][2] = pixel[2];
                block[i][3] = components == 4 ? pixel[3] : 255.f;
                opaque = opaque && block[i][3] == 255.f;
            }
            Fit fit;
            fitBlock(block, opaque, fit);
            writeBlock(fit, out);
            color_sum += fit.mColorError;
            alpha_sum += fit.mAlphaError;
            color_errors.push_back(fit.mColorError);
            alpha_errors.push_back(fit.mAlphaError);
        }
    }
    result.mColor = (float)std::sqrt(color_sum / (count * 48.0));
    result.mAlpha = (float)std::sqrt(alpha_sum / (count * 16.0));
    result.mWorstColor = worstOf(color_errors, 3);
    result.mWorstAlpha = worstOf(alpha_errors, 1);
    return result;
}

void LLBC7::decode(const uint8_t* blocks, int width, int height, int components, uint8_t* out)
{
    for (int by = 0; by < height; by += 4)
    {
        for (int bx = 0; bx < width; bx += 4, blocks += 16)
        {
            int position = 0;
            auto take = [&](int bits)
            {
                int value = 0;
                for (int b = 0; b < bits; ++b, ++position)
                {
                    value |= ((blocks[position >> 3] >> (position & 7)) & 1) << b;
                }
                return value;
            };
            const bool known = take(7) == 1 << 6;
            int ends[2][4];
            for (int c = 0; c < 4; ++c)
            {
                ends[0][c] = take(7) << 1;
                ends[1][c] = take(7) << 1;
            }
            for (auto& end : ends)
            {
                const int shared = take(1);
                for (int& value : end)
                {
                    value |= shared;
                }
            }
            for (int i = 0; i < 16; ++i)
            {
                const int weight = WEIGHTS[take(i ? 4 : 3)];
                const int x = bx + (i & 3);
                const int y = by + (i >> 2);
                if (x < width && y < height)
                {
                    uint8_t* pixel = out + ((size_t)y * width + x) * components;
                    for (int c = 0; c < components; ++c)
                    {
                        pixel[c] = known ? (uint8_t)(((64 - weight) * ends[0][c] + weight * ends[1][c] + 32) >> 6) : 0;
                    }
                }
            }
        }
    }
}

std::shared_ptr<const LLBC7::Levels> LLBC7::encodeLevels(const uint8_t* pixels, int width, int height, int components)
{
    // Limits from a sample of 260 cached textures, see the design: 42 dB, and hardly any block far off
    const float MAX_ERROR = 2.02f;
    const float MAX_WORST_BLOCK = 8.f;
    const int MIN_PIXELS = 128 * 128;

    if (!pixels || (components != 3 && components != 4) || width < 4 || height < 4 || width * height < MIN_PIXELS
        || (width & (width - 1)) || (height & (height - 1)))
    {
        return nullptr;
    }

    auto levels = std::make_shared<Levels>();
    levels->mWidth = width;
    levels->mHeight = height;
    size_t total = 0;
    for (int w = width, h = height;; w = std::max(1, w / 2), h = std::max(1, h / 2))
    {
        total += encodedSize(w, h);
        if (w == 1 && h == 1) break;
    }
    levels->mData.resize(total);

    uint8_t* out = levels->mData.data();
    const Error error = encode(pixels, width, height, components, out);
    if (error.mColor > MAX_ERROR || error.mAlpha > MAX_ERROR || error.mWorstColor > MAX_WORST_BLOCK || error.mWorstAlpha > MAX_WORST_BLOCK)
    {
        return nullptr;
    }

    std::vector<uint8_t> larger;
    std::vector<uint8_t> smaller;
    const uint8_t* source = pixels;
    int w = width;
    int h = height;
    while (w > 1 || h > 1)
    {
        out += encodedSize(w, h);
        const int half_w = std::max(1, w / 2);
        const int half_h = std::max(1, h / 2);
        smaller.resize((size_t)half_w * half_h * components);
        for (int y = 0; y < half_h; ++y)
        {
            const uint8_t* row0 = source + (size_t)std::min(y * 2, h - 1) * w * components;
            const uint8_t* row1 = source + (size_t)std::min(y * 2 + 1, h - 1) * w * components;
            for (int x = 0; x < half_w; ++x)
            {
                const int x0 = std::min(x * 2, w - 1) * components;
                const int x1 = std::min(x * 2 + 1, w - 1) * components;
                for (int c = 0; c < components; ++c)
                {
                    smaller[((size_t)y * half_w + x) * components + c] =
                        (uint8_t)((row0[x0 + c] + row0[x1 + c] + row1[x0 + c] + row1[x1 + c] + 2) >> 2);
                }
            }
        }
        larger.swap(smaller);
        source = larger.data();
        w = half_w;
        h = half_h;
        encode(source, w, h, components, out);
    }
    return levels;
}
