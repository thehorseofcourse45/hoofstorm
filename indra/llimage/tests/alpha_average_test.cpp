/**
 * @file alpha_average_test.cpp
 * @brief Test of LLAlphaAverage.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * $/LicenseInfo$
 */

#include "../llalphaaverage.h"

#include <cstdio>
#include <cstdlib>

static int sChecks = 0, sFailed = 0;

static void expect(const char* what, bool ok)
{
    ++sChecks;
    if (!ok)
    {
        ++sFailed;
        printf("FAIL %s\n", what);
    }
}

static bool near(const uint8_t* p, int r, int g, int b, int a, int tolerance)
{
    return abs(p[0] - r) <= tolerance && abs(p[1] - g) <= tolerance && abs(p[2] - b) <= tolerance && abs(p[3] - a) <= tolerance;
}

int main()
{
    uint8_t out[4];
    {
        LLAlphaAverage average(1);
        const uint8_t red[4] = {255, 0, 0, 255}, empty[4] = {0, 0, 0, 0};
        for (int i = 0; i < 4; ++i) { average.add(red); average.add(empty); }
        expect("an edge pixel is visible", average.finish(out));
        expect("a half covered red edge stays pure red", near(out, 255, 0, 0, 128, 0));
    }
    {
        LLAlphaAverage average(1);
        const uint8_t junk[4] = {200, 100, 50, 0};
        average.add(junk);
        expect("an empty picture is reported", !average.finish(out));
        expect("empty pixels are zero", near(out, 0, 0, 0, 0, 0));
    }
    {
        LLAlphaAverage average(1);
        const uint8_t white[4] = {255, 255, 255, 255};
        for (uint32_t i = 0; i < LLAlphaAverage::MAX_SAMPLES; ++i) average.add(white);
        average.finish(out);
        expect("the brightest picture does not overflow", near(out, 255, 255, 255, 255, 0));
    }
    {
        LLAlphaAverage average(1);
        const uint8_t blue[4] = {0, 0, 255, 255}, red[4] = {255, 0, 0, 85};
        average.add(blue); average.add(red);
        average.finish(out);
        expect("colours count as much as they cover", near(out, 64, 0, 191, 170, 1));
    }
    bool same = true;
    for (int samples : {1, 8})
    {
        for (int alpha = 1; alpha < 256; ++alpha)
        {
            for (int value = 0; value < 256; value += 5)
            {
                const uint8_t in[4] = {(uint8_t) value, (uint8_t) (255 - value), 128, (uint8_t) alpha};
                LLAlphaAverage average(1);
                for (int i = 0; i < samples; ++i) average.add(in);
                average.finish(out);
                // rounding to an eighth: the error in the finished picture, after covering, stays below one step
                for (int c = 0; c < 3; ++c) same = same && abs(out[c] - in[c]) * alpha <= 255 + alpha / 2;
                same = same && out[3] == alpha;
            }
        }
    }
    expect("the average of equal pictures is that picture", same);
    printf("ALPHA_AVERAGE_CHECKS=%d %s\n", sChecks, sFailed ? "FAIL" : "PASS");
    return sFailed ? 1 : 0;
}
