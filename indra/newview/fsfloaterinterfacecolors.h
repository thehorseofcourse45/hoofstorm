/**
 * @file fsfloaterinterfacecolors.h
 * @brief Adjustable colours of the Hoofstorm skin, and the window for them. Design: doc/vulkan/interface-colors-design.md.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

#ifndef FS_FSFLOATERINTERFACECOLORS_H
#define FS_FSFLOATERINTERFACECOLORS_H

#include "llfloater.h"
#include "llskinpalette.h"

class LLColorSwatchCtrl;
class LLRadioGroup;
class LLSliderCtrl;
class LLTextBox;
class LLViewerFetchedTexture;

namespace FSInterfaceColors
{
    // Only the Hoofstorm skin has a fixed set of colours.
    bool isAvailable();
    bool isChanged();
    // Reads the setting and changes the named colours. Call after the colour table has been loaded.
    void load();
    // Gives an image of the skin its current colours. Leaves all other images alone.
    void updateImage(LLViewerFetchedTexture* texture);
}

class FSFloaterInterfaceColors final : public LLFloater
{
    friend class LLFloaterReg;

public:
    bool postBuild() override;
    void onOpen(const LLSD& key) override;

private:
    FSFloaterInterfaceColors(const LLSD& key) : LLFloater(key) {}

    LLSkinPalette::Part part() const;
    void onSlider();
    void onSwatch();
    void onReset(bool all);
    void setColor(const LLSkinPalette::Color& color);
    void refreshControls();

    LLRadioGroup* mParts = nullptr;
    LLSliderCtrl* mSliders[3] = {};
    LLColorSwatchCtrl* mSwatch = nullptr;
    LLTextBox* mWarning = nullptr;
};

#endif // FS_FSFLOATERINTERFACECOLORS_H
