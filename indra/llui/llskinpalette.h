/**
 * @file llskinpalette.h
 * @brief The base colours of the Hoofstorm skin and what the user made of them. See doc/vulkan/interface-colors-design.md.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

#ifndef LL_LLSKINPALETTE_H
#define LL_LLSKINPALETTE_H

#include <array>
#include <cstdint>
#include <string_view>

class LLSkinPalette
{
public:
    enum Part { WINDOWS, TITLES, BUTTONS, FIELDS, BORDERS, TEXT, QUIET_TEXT, ACCENT, SELECTED, PART_COUNT };
    using Color = std::array<uint8_t, 3>;

    LLSkinPalette();

    static Color original(Part part);
    // Name of the part in the saved setting.
    static const char* name(Part part);

    Color get(Part part) const { return mColors[part]; }
    void set(Part part, const Color& color) { mColors[part] = color; }
    bool isChanged() const;

    // A named colour of the skin: true if it follows a part, rgb (0 to 1) then has the new colour.
    bool mapNamed(std::string_view name, float* rgb) const;

    // An image of the skin, 3 or 4 bytes per pixel, in place. Tabs that are not selected have
    // the title bar colour in the skin, but belong to the buttons.
    void mapImage(uint8_t* pixels, size_t count, int components, bool tabs) const;

    // Contrast between two colours as in WCAG, 1 to 21.
    static float contrast(const Color& a, const Color& b);
    // Lowest contrast of the main text on windows, title bars, buttons and fields.
    float textContrast() const;

private:
    // How far each base colour moves.
    std::array<int, 3> shift(size_t base, bool tabs) const;

    std::array<Color, PART_COUNT> mColors;
};

#endif // LL_LLSKINPALETTE_H
