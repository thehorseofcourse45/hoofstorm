/**
 * @file skin_palette_test.cpp
 * @brief Test of LLSkinPalette. With arguments it recolours raw pictures instead:
 *        <9 colours as hex, in the order of the parts>, then lines "<in> <out> <tabs 0 or 1>" on standard input (RGBA bytes).
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * $/LicenseInfo$
 */

#include "../llskinpalette.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace
{
    int sChecks = 0, sFailed = 0;

    void expect(const char* what, bool ok)
    {
        ++sChecks;
        if (!ok)
        {
            ++sFailed;
            printf("FAIL %s\n", what);
        }
    }

    using P = LLSkinPalette;

    P::Color named(const P& palette, const char* name, P::Color c, bool* changed = nullptr)
    {
        float rgb[3] = { c[0] / 255.f, c[1] / 255.f, c[2] / 255.f };
        const bool res = palette.mapNamed(name, rgb);
        if (changed)
        {
            *changed = res;
        }
        return { uint8_t(std::lround(rgb[0] * 255.f)), uint8_t(std::lround(rgb[1] * 255.f)), uint8_t(std::lround(rgb[2] * 255.f)) };
    }

    // An image of 100 pixels in the first colour, 100 in the second, and one in between.
    std::vector<uint8_t> image(P::Color a, P::Color b, P::Color between)
    {
        std::vector<uint8_t> out;
        for (int i = 0; i < 201; ++i)
        {
            const P::Color& c = i < 100 ? a : i < 200 ? b : between;
            out.insert(out.end(), { c[0], c[1], c[2], uint8_t(i) });
        }
        return out;
    }

    P::Color pixel(const std::vector<uint8_t>& px, int i)
    {
        return { px[i * 4], px[i * 4 + 1], px[i * 4 + 2] };
    }
}

int main(int argc, char** argv)
{
    if (argc == P::PART_COUNT + 1)
    {
        P palette;
        for (int i = 0; i < P::PART_COUNT; ++i)
        {
            const unsigned long c = strtoul(argv[i + 1], nullptr, 16);
            palette.set(P::Part(i), { uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c) });
        }
        std::string in, out;
        int tabs = 0;
        while (std::cin >> in >> out >> tabs)
        {
            std::ifstream file(in, std::ios::binary);
            std::vector<char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            palette.mapImage(reinterpret_cast<uint8_t*>(data.data()), data.size() / 4, 4, tabs != 0);
            std::ofstream(out, std::ios::binary).write(data.data(), std::streamsize(data.size()));
        }
        return 0;
    }

    const P::Color WINDOW = { 15, 18, 22 }, RAISED = { 23, 27, 33 }, CONTROL = { 32, 37, 44 }, OVER = { 43, 50, 59 }, LINE = { 52, 57, 65 };
    const P::Color PURPLE = { 167, 139, 250 }, PURPLE_OVER = { 196, 176, 255 }, INK = { 11, 13, 16 }, TEXT = { 242, 243, 245 }, WHITE = { 255, 255, 255 };

    P same;
    bool changed = true;
    expect("a new palette is unchanged", !same.isChanged());
    expect("nothing changed: a named colour stays", named(same, "SL-Background", WINDOW, &changed) == WINDOW && !changed);
    std::vector<uint8_t> px = image(WINDOW, LINE, { 33, 37, 43 }), before = px;
    same.mapImage(px.data(), 201, 4, false);
    expect("nothing changed: an image stays", px == before);

    P p;
    p.set(P::WINDOWS, { 60, 20, 20 });
    expect("it knows it is changed", p.isChanged());
    expect("a base colour becomes exactly the new one", named(p, "SL-Background", WINDOW, &changed) == P::Color{ 60, 20, 20 } && changed);
    expect("other parts stay", named(p, "DkGray2", RAISED) == RAISED && named(p, "LtGray", TEXT) == TEXT);
    expect("a foreign colour stays", named(p, "Red", { 186, 0, 31 }) == P::Color{ 186, 0, 31 });
    p.mapImage(px.data(), 201, 4, false);
    expect("an image: base colours are exact", pixel(px, 0) == P::Color{ 60, 20, 20 } && pixel(px, 150) == LINE);
    const P::Color mid = pixel(px, 200);
    expect("an image: a smoothed edge lies between both", mid[0] > 52 && mid[0] < 60 && mid[1] > 20 && mid[1] < 57);
    bool alpha = true;
    for (int i = 0; i < 201; ++i)
    {
        alpha = alpha && px[i * 4 + 3] == uint8_t(i);
    }
    expect("an image: opacity is kept", alpha);

    P buttons;
    buttons.set(P::BUTTONS, { 200, 0, 0 });
    px = before;    // the pixel in between is almost exactly the button colour
    buttons.mapImage(px.data(), 201, 4, false);
    expect("a smoothed edge that looks like a button is not one", px == before);
    expect("a following shade keeps its distance", named(buttons, "x", OVER) == P::Color{ 211, 13, 15 });
    px = image(RAISED, RAISED, RAISED);
    buttons.mapImage(px.data(), 201, 4, true);
    expect("tabs follow the buttons", pixel(px, 0) == P::Color{ 191, 0, 0 });
    px = image(RAISED, RAISED, RAISED);
    buttons.mapImage(px.data(), 201, 4, false);
    expect("title bars do not", pixel(px, 0) == RAISED);

    P accent;
    accent.set(P::ACCENT, { 250, 240, 120 });
    expect("shades of the accent stop at the end of the range", named(accent, "HTMLLinkColor", PURPLE_OVER) == P::Color{ 255, 255, 125 });
    expect("marks stay dark on a light accent", named(accent, "BadgeLabelColor", INK) == INK);
    accent.set(P::ACCENT, { 60, 0, 90 });
    expect("marks become light on a dark accent", named(accent, "BadgeLabelColor", INK) == TEXT);
    expect("script colours stay", named(accent, "SyntaxLslControlFlow", PURPLE_OVER) == PURPLE_OVER);
    std::vector<uint8_t> rgb = { 167, 139, 250, 167, 139, 250 };
    accent.mapImage(rgb.data(), 2, 3, false);
    expect("images without opacity work", rgb == std::vector<uint8_t>{ 60, 0, 90, 60, 0, 90 });
    std::vector<uint8_t> grey = { 167, 139 };
    accent.mapImage(grey.data(), 1, 2, false);
    expect("grey images are left alone", grey == std::vector<uint8_t>{ 167, 139 });
    px = image(WHITE, WHITE, WHITE);
    accent.mapImage(px.data(), 201, 4, false);
    expect("white images stay white", pixel(px, 0) == WHITE);

    P text;
    text.set(P::TEXT, { 100, 200, 100 });
    expect("white text follows the main text", named(text, "ToolTipTextColor", WHITE) == P::Color{ 100, 200, 100 });
    expect("other white stays", named(text, "White", WHITE) == WHITE && named(text, "IconEnabledColor", WHITE) == WHITE);

    expect("contrast of black and white is 21", std::abs(P::contrast(WHITE, { 0, 0, 0 }) - 21.f) < .01f);
    expect("the skin itself is readable", same.textContrast() > 13.f);
    text.set(P::TEXT, CONTROL);
    expect("text in the colour of the buttons is not", text.textContrast() < 1.1f);

    bool names = true;
    for (int i = 0; i < P::PART_COUNT; ++i)
    {
        for (int j = 0; j < i; ++j)
        {
            names = names && std::string(P::name(P::Part(i))) != P::name(P::Part(j));
        }
    }
    expect("every part has its own name", names);

    printf("SKIN_PALETTE_CHECKS=%d %s\n", sChecks, sFailed ? "FAIL" : "PASS");
    return sFailed ? 1 : 0;
}
