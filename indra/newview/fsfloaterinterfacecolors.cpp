/**
 * @file fsfloaterinterfacecolors.cpp
 * @brief Adjustable colours of the Hoofstorm skin, and the window for them.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

#include "llviewerprecompiledheaders.h"

#include "fsfloaterinterfacecolors.h"

#include "llcallbacklist.h"
#include "llcolorswatch.h"
#include "lldir.h"
#include "llimage.h"
#include "llimagegl.h"
#include "llpanel.h"
#include "llradiogroup.h"
#include "llsliderctrl.h"
#include "lltextbox.h"
#include "lluicolortable.h"
#include "llviewercontrol.h"
#include "llviewertexture.h"
#include "llviewertexturelist.h"

namespace
{
    const std::string SETTING = "HoofstormInterfaceColors";
    constexpr F32 READABLE = 4.5f;      // the usual minimum for text
    constexpr F32 SAVEABLE = 2.f;       // below this the way back would be hard to find
    constexpr F32 IMAGE_INTERVAL = 0.2f;

    LLSkinPalette sPalette;
    bool sImagesPending = false;

    void updateNamedColors()
    {
        LLUIColorTable::instance().changeSkinColors([](const std::string& name, const LLColor4& original)
        {
            LLColor4 color = original;
            sPalette.mapNamed(name, color.mV);
            return color;
        });
    }

    void save()
    {
        if (sPalette.textContrast() < SAVEABLE)
        {
            return;
        }
        LLSD changed = LLSD::emptyMap();
        for (S32 i = 0; i < LLSkinPalette::PART_COUNT; ++i)
        {
            const auto part = LLSkinPalette::Part(i);
            const LLSkinPalette::Color color = sPalette.get(part);
            if (color != LLSkinPalette::original(part))
            {
                changed[LLSkinPalette::name(part)] = LLSD::emptyArray().with(0, S32(color[0])).with(1, S32(color[1])).with(2, S32(color[2]));
            }
        }
        gSavedSettings.setLLSD(SETTING, changed);
    }

    void applyChange()
    {
        updateNamedColors();
        save();
        // About 200 images: a few times a second is enough while a slider moves.
        if (!sImagesPending)
        {
            sImagesPending = true;
            doAfterInterval([]()
            {
                sImagesPending = false;
                LLUIImageList::instance().updateSkinColors();
            }, IMAGE_INTERVAL);
        }
    }

    LLColor4 toColor4(const LLSkinPalette::Color& c)
    {
        return LLColor4(c[0] / 255.f, c[1] / 255.f, c[2] / 255.f, 1.f);
    }

    U8 toByte(F64 v)
    {
        return U8(llclamp(ll_round(F32(v)), 0, 255));
    }
}

bool FSInterfaceColors::isAvailable()
{
    return gDirUtilp->getSkinFolder() == "hoofstorm";
}

bool FSInterfaceColors::isChanged()
{
    return isAvailable() && sPalette.isChanged();
}

void FSInterfaceColors::load()
{
    if (!isAvailable())
    {
        return;
    }
    sPalette = LLSkinPalette();
    const LLSD saved = gSavedSettings.getLLSD(SETTING);
    for (S32 i = 0; i < LLSkinPalette::PART_COUNT; ++i)
    {
        const auto part = LLSkinPalette::Part(i);
        const LLSD color = saved[LLSkinPalette::name(part)];
        if (color.isArray() && color.size() == 3)
        {
            sPalette.set(part, { toByte(color[0].asReal()), toByte(color[1].asReal()), toByte(color[2].asReal()) });
        }
    }
    if (sPalette.isChanged())
    {
        updateNamedColors();
    }
}

void FSInterfaceColors::updateImage(LLViewerFetchedTexture* texture)
{
    // The images as they are on disk, by path. Never freed: it would happen after the image system is gone.
    static auto& originals = *new std::map<std::string, LLPointer<LLImageRaw>>;

    if (!texture || texture->getUrl().compare(0, 7, "file://") != 0)
    {
        return;
    }
    const std::string path = texture->getUrl().substr(7);
    std::string plain = path;
    std::replace(plain.begin(), plain.end(), '\\', '/');
    const size_t folder = plain.find("/skins/hoofstorm/textures/");
    LLImageGL* gl_image = texture->getGLTexture();
    if (folder == std::string::npos || !gl_image || !gl_image->getHasGLTexture() || gl_image->getDiscardLevel() != 0)
    {
        return;     // an image that is still loading gets its colours when it is there
    }

    LLPointer<LLImageRaw>& original = originals[path];
    if (original.isNull())
    {
        LLPointer<LLImageFormatted> file = LLImageFormatted::createFromExtension(path);
        LLPointer<LLImageRaw> raw = new LLImageRaw;
        if (file.isNull() || !file->load(path) || !file->decode(raw, 0.f))
        {
            LL_WARNS() << "Cannot read " << path << LL_ENDL;
            return;
        }
        original = raw;
    }

    LLPointer<LLImageRaw> image = new LLImageRaw(original->getData(), original->getWidth(), original->getHeight(), original->getComponents());
    std::string name = plain.substr(plain.rfind('/') + 1);
    LLStringUtil::toLower(name);
    sPalette.mapImage(image->getData(), size_t(image->getWidth()) * image->getHeight(), image->getComponents(), name.compare(0, 3, "tab") == 0);
    image->expandToPowerOfTwo(MAX_IMAGE_SIZE, false);   // as LLViewerFetchedTexture does for local files
    if (image->getWidth() != gl_image->getWidth() || image->getHeight() != gl_image->getHeight() || image->getComponents() != gl_image->getComponents())
    {
        LL_WARNS() << "Size of " << path << " does not match its texture" << LL_ENDL;
        return;
    }
    gl_image->setSubImage(image, 0, 0, image->getWidth(), image->getHeight());
}

bool FSFloaterInterfaceColors::postBuild()
{
    mParts = getChild<LLRadioGroup>("parts");
    mParts->setCommitCallback([this](LLUICtrl*, const LLSD&) { mSwatch->closeFloaterColorPicker(); refreshControls(); });
    const char* names[] = { "red", "green", "blue" };
    for (S32 i = 0; i < 3; ++i)
    {
        mSliders[i] = getChild<LLSliderCtrl>(names[i]);
        mSliders[i]->setCommitCallback([this](LLUICtrl*, const LLSD&) { onSlider(); });
    }
    mSwatch = getChild<LLColorSwatchCtrl>("swatch");
    mSwatch->setCommitCallback([this](LLUICtrl*, const LLSD&) { onSwatch(); });
    mWarning = getChild<LLTextBox>("warning");
    getChild<LLUICtrl>("reset_part")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onReset(false); });
    getChild<LLUICtrl>("reset_all")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onReset(true); });
    return true;
}

void FSFloaterInterfaceColors::onOpen(const LLSD& key)
{
    refreshControls();
}

LLSkinPalette::Part FSFloaterInterfaceColors::part() const
{
    return LLSkinPalette::Part(llclamp(mParts->getSelectedIndex(), 0, LLSkinPalette::PART_COUNT - 1));
}

void FSFloaterInterfaceColors::onSlider()
{
    setColor({ toByte(mSliders[0]->getValueF32()), toByte(mSliders[1]->getValueF32()), toByte(mSliders[2]->getValueF32()) });
}

void FSFloaterInterfaceColors::onSwatch()
{
    const LLColor4 color = mSwatch->get();
    setColor({ toByte(color.mV[0] * 255.f), toByte(color.mV[1] * 255.f), toByte(color.mV[2] * 255.f) });
}

void FSFloaterInterfaceColors::setColor(const LLSkinPalette::Color& color)
{
    if (!FSInterfaceColors::isAvailable() || sPalette.get(part()) == color)
    {
        return;
    }
    sPalette.set(part(), color);
    applyChange();
    refreshControls();
}

void FSFloaterInterfaceColors::onReset(bool all)
{
    if (!FSInterfaceColors::isAvailable())
    {
        return;
    }
    mSwatch->closeFloaterColorPicker();
    if (all)
    {
        sPalette = LLSkinPalette();
    }
    else
    {
        sPalette.set(part(), LLSkinPalette::original(part()));
    }
    applyChange();
    refreshControls();
}

void FSFloaterInterfaceColors::refreshControls()
{
    for (S32 i = 0; i < LLSkinPalette::PART_COUNT; ++i)
    {
        getChild<LLPanel>(llformat("patch_%d", i))->setBackgroundColor(toColor4(sPalette.get(LLSkinPalette::Part(i))));
    }
    const LLSkinPalette::Color color = sPalette.get(part());
    for (S32 i = 0; i < 3; ++i)
    {
        mSliders[i]->setValue(LLSD(S32(color[i])));
    }
    mSwatch->set(toColor4(color));

    const F32 contrast = sPalette.textContrast();
    mWarning->setText(contrast < SAVEABLE ? getString("not_saved") : contrast < READABLE ? getString("hard_to_read") : std::string());
}
