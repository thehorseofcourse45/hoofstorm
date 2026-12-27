/**
 * @file llskinpalette.cpp
 * @brief The base colours of the Hoofstorm skin and what the user made of them.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

#include "llskinpalette.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace
{
    struct Base
    {
        const char* mName;      // as in scripts/hoofstorm_skin.py, whose check mode compares them
        uint32_t mColor;
        LLSkinPalette::Part mPart;
    };

    constexpr Base BASES[] = {
        { "WINDOW", 0x0F1216, LLSkinPalette::WINDOWS },
        { "RAISED", 0x171B21, LLSkinPalette::TITLES },
        { "CONTROL", 0x20252C, LLSkinPalette::BUTTONS },
        { "CONTROL_OVER", 0x2B323B, LLSkinPalette::BUTTONS },
        { "FIELD", 0x080A0C, LLSkinPalette::FIELDS },
        { "LINE", 0x343941, LLSkinPalette::BORDERS },
        { "EDGE", 0x6B7280, LLSkinPalette::BORDERS },
        { "THUMB", 0x4D5561, LLSkinPalette::BORDERS },
        { "TEXT", 0xF2F3F5, LLSkinPalette::TEXT },
        { "QUIET", 0xB4B8BF, LLSkinPalette::QUIET_TEXT },
        { "FAINT", 0x8A9099, LLSkinPalette::QUIET_TEXT },
        { "PURPLE", 0xA78BFA, LLSkinPalette::ACCENT },
        { "PURPLE_OVER", 0xC4B0FF, LLSkinPalette::ACCENT },
        { "PURPLE_DOWN", 0x8B6BEF, LLSkinPalette::ACCENT },
        { "FLASH", 0x7250DB, LLSkinPalette::ACCENT },
        { "SELECTED", 0x4A3486, LLSkinPalette::SELECTED },
        { "SELECTED_DIM", 0x2A2246, LLSkinPalette::SELECTED },
        { "INK", 0x0B0D10, LLSkinPalette::ACCENT },
    };
    constexpr size_t BASE_COUNT = sizeof(BASES) / sizeof(BASES[0]);
    constexpr size_t BASE_RAISED = 1, BASE_TEXT = 8, BASE_PURPLE = 11, BASE_INK = 17;

    // The base colour each part shows in the window, in the order of the parts, and its name in the setting.
    constexpr size_t PART_BASE[] = { 0, BASE_RAISED, 2, 4, 5, BASE_TEXT, 9, BASE_PURPLE, 15 };
    constexpr const char* PART_NAMES[] = { "windows", "titles", "buttons", "fields", "borders", "text", "quiet_text", "accent", "selected" };
    static_assert(sizeof(PART_BASE) / sizeof(PART_BASE[0]) == LLSkinPalette::PART_COUNT);
    static_assert(sizeof(PART_NAMES) / sizeof(PART_NAMES[0]) == LLSkinPalette::PART_COUNT);

    // These mean something and stay, although some have a base colour.
    constexpr std::string_view KEPT_PREFIXES[] = { "NetMap", "SyntaxLsl", "ColorPaletteEntry", "OutputMonitor" };

    // Text that is pure white in the skin.
    constexpr std::string_view WHITE_TEXT[] = {
        "AgentChatColor", "AgentIMColor", "AgentLinkColor", "ButtonLabelDisabledColor", "ButtonLabelSelectedColor",
        "ButtonLabelSelectedDisabledColor", "ChatTimestampColor", "FriendsChatColor", "GroupLinkColor", "GroupNotifyTextColor",
        "HealthTextColor", "InventoryItemHighlightFgColor", "InventoryItemLibraryColor", "InventoryItemSuffixColor",
        "LabelDisabledColor", "LabelSelectedColor", "LabelSelectedDisabledColor", "MediaListItemColor", "MenuItemHighlightFgColor",
        "MeshImportTableNormalColor", "NotifyTextColor", "PieMenuTextColor", "ScrollDisabledColor", "ScrollSelectedFGColor",
        "ToolTipTextColor", "UserChatColor",
    };

    using Color = LLSkinPalette::Color;

    constexpr Color unpack(uint32_t c)
    {
        return { uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c) };
    }

    bool isClose(const Color& a, const Color& b, int tolerance)
    {
        return std::abs(a[0] - b[0]) <= tolerance && std::abs(a[1] - b[1]) <= tolerance && std::abs(a[2] - b[2]) <= tolerance;
    }

    uint8_t clampByte(float v)
    {
        return uint8_t(std::clamp(std::lround(v), 0L, 255L));
    }

    struct Anchor
    {
        Color mColor;
        std::array<int, 3> mShift;
    };

    // Moves a colour like the anchors it lies between: images only have base colours and, on smoothed edges, mixtures of two.
    // distance: how far the colour is from the nearest such mixture, squared.
    Color moved(const Color& c, const std::vector<Anchor>& anchors, float* distance_sq = nullptr)
    {
        float best = 1e9f, move[3] = {};
        for (size_t i = 0; i < anchors.size(); ++i)
        {
            for (size_t j = i; j < anchors.size(); ++j)
            {
                const Anchor &a = anchors[i], &b = anchors[j];
                float dot = 0.f, length = 0.f;
                for (int k = 0; k < 3; ++k)
                {
                    const float d = float(b.mColor[k] - a.mColor[k]);
                    dot += d * float(c[k] - a.mColor[k]);
                    length += d * d;
                }
                const float t = length > 0.f ? std::clamp(dot / length, 0.f, 1.f) : 0.f;
                float distance = 0.f;
                for (int k = 0; k < 3; ++k)
                {
                    const float d = float(c[k]) - (float(a.mColor[k]) + t * float(b.mColor[k] - a.mColor[k]));
                    distance += d * d;
                }
                if (distance < best)
                {
                    best = distance;
                    for (int k = 0; k < 3; ++k)
                    {
                        move[k] = float(a.mShift[k]) + t * float(b.mShift[k] - a.mShift[k]);
                    }
                }
            }
        }
        if (distance_sq)
        {
            *distance_sq = best;
        }
        return { clampByte(float(c[0]) + move[0]), clampByte(float(c[1]) + move[1]), clampByte(float(c[2]) + move[2]) };
    }
}

LLSkinPalette::LLSkinPalette()
{
    for (int i = 0; i < PART_COUNT; ++i)
    {
        mColors[i] = original(Part(i));
    }
}

LLSkinPalette::Color LLSkinPalette::original(Part part)
{
    return unpack(BASES[PART_BASE[part]].mColor);
}

const char* LLSkinPalette::name(Part part)
{
    return PART_NAMES[part];
}

bool LLSkinPalette::isChanged() const
{
    for (int i = 0; i < PART_COUNT; ++i)
    {
        if (mColors[i] != original(Part(i)))
        {
            return true;
        }
    }
    return false;
}

std::array<int, 3> LLSkinPalette::shift(size_t base, bool tabs) const
{
    const Part part = tabs && base == BASE_RAISED ? BUTTONS : BASES[base].mPart;
    const Color old_part = original(part);
    const Color& new_part = mColors[part];
    if (new_part == old_part)
    {
        return { 0, 0, 0 };
    }
    const Color old_color = unpack(BASES[base].mColor);
    Color new_color;
    if (base == BASE_INK)
    {
        // on top of the accent: whichever is easier to see
        const Color light = unpack(BASES[BASE_TEXT].mColor);
        new_color = contrast(light, new_part) > contrast(old_color, new_part) ? light : old_color;
    }
    else
    {
        for (int k = 0; k < 3; ++k)
        {
            new_color[k] = uint8_t(std::clamp(new_part[k] + old_color[k] - old_part[k], 0, 255));
        }
    }
    return { new_color[0] - old_color[0], new_color[1] - old_color[1], new_color[2] - old_color[2] };
}

bool LLSkinPalette::mapNamed(std::string_view name, float* rgb) const
{
    for (std::string_view prefix : KEPT_PREFIXES)
    {
        if (name.substr(0, prefix.size()) == prefix)
        {
            return false;
        }
    }
    const Color old_color = { clampByte(rgb[0] * 255.f), clampByte(rgb[1] * 255.f), clampByte(rgb[2] * 255.f) };
    const bool white_text = old_color == Color{ 255, 255, 255 } && std::find(std::begin(WHITE_TEXT), std::end(WHITE_TEXT), name) != std::end(WHITE_TEXT);
    for (size_t i = 0; i < BASE_COUNT; ++i)
    {
        const Color base = unpack(BASES[i].mColor);
        if (white_text ? i == BASE_TEXT : old_color == base)
        {
            const std::array<int, 3> move = shift(i, false);
            if (move == std::array<int, 3>{ 0, 0, 0 })
            {
                return false;
            }
            for (int k = 0; k < 3; ++k)
            {
                rgb[k] = float(base[k] + move[k]) / 255.f;
            }
            return true;
        }
    }
    return false;
}

void LLSkinPalette::mapImage(uint8_t* pixels, size_t count, int components, bool tabs) const
{
    if (components < 3 || !isChanged())
    {
        return;
    }

    // Which base colours the image really has. A mixture of two can look like a third one, so a rare one
    // only counts if it is not close to a mixture of the others.
    std::vector<Anchor> all;
    for (size_t i = 0; i < BASE_COUNT; ++i)
    {
        all.push_back({ unpack(BASES[i].mColor), shift(i, tabs) });
    }
    all.push_back({ { 255, 255, 255 }, { 0, 0, 0 } });
    all.push_back({ { 0, 0, 0 }, { 0, 0, 0 } });
    std::vector<size_t> found(all.size(), 0);
    size_t visible = 0, matched = 0;
    for (size_t p = 0; p < count; ++p)
    {
        const uint8_t* px = pixels + p * components;
        if (components == 4 && px[3] < 8)
        {
            continue;
        }
        ++visible;
        for (size_t i = 0; i < all.size(); ++i)
        {
            if (isClose({ px[0], px[1], px[2] }, all[i].mColor, 1))
            {
                ++found[i];
                ++matched;
                break;
            }
        }
    }
    std::vector<Anchor> anchors;
    for (size_t i = 0; i < all.size(); ++i)
    {
        if (found[i] * 50 >= visible && found[i])
        {
            anchors.push_back(all[i]);
        }
    }
    const std::vector<Anchor> common = anchors;
    for (size_t i = 0; i < all.size(); ++i)
    {
        float distance_sq = 0.f;
        if (found[i] > 1 && found[i] * 50 < visible && !common.empty())
        {
            moved(all[i].mColor, common, &distance_sq);
            if (distance_sq > 100.f)
            {
                anchors.push_back(all[i]);
            }
        }
    }
    if (matched * 2 < visible || common.empty())
    {
        // an icon of the standard skin, shaded, with orange turned into purple
        anchors = { all[BASE_PURPLE], all[BASE_COUNT], all[BASE_COUNT + 1] };
    }

    std::unordered_map<uint32_t, Color> done;
    for (size_t p = 0; p < count; ++p)
    {
        uint8_t* px = pixels + p * components;
        const Color c = { px[0], px[1], px[2] };
        const auto entry = done.try_emplace(uint32_t(c[0]) << 16 | uint32_t(c[1]) << 8 | c[2]);
        if (entry.second)
        {
            entry.first->second = moved(c, anchors);
        }
        memcpy(px, entry.first->second.data(), 3);
    }
}

float LLSkinPalette::contrast(const Color& a, const Color& b)
{
    auto luminance = [](const Color& c)
    {
        float v[3];
        for (int k = 0; k < 3; ++k)
        {
            const float x = float(c[k]) / 255.f;
            v[k] = x <= .03928f ? x / 12.92f : std::pow((x + .055f) / 1.055f, 2.4f);
        }
        return .2126f * v[0] + .7152f * v[1] + .0722f * v[2];
    };
    const float la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + .05f) / (std::min(la, lb) + .05f);
}

float LLSkinPalette::textContrast() const
{
    float lowest = 21.f;
    for (Part part : { WINDOWS, TITLES, BUTTONS, FIELDS })
    {
        lowest = std::min(lowest, contrast(mColors[TEXT], mColors[part]));
    }
    return lowest;
}
