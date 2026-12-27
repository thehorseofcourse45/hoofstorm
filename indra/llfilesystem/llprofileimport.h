/**
 * @file llprofileimport.h
 * @brief First start with an own settings folder: copies the one shared with Firestorm. See doc/vulkan/own-identity-design.md.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

#ifndef LL_LLPROFILEIMPORT_H
#define LL_LLPROFILEIMPORT_H

#include <filesystem>
#include <string>

namespace LLProfileImport
{
    struct Folders
    {
        std::filesystem::path mOldSettings, mNewSettings;
        std::filesystem::path mOldCache, mNewCache;     // only for paths saved in settings files, the cache is not copied
    };

    enum class Result
    {
        NOT_NEEDED,     // the new folder exists already, or there is no old one
        DONE,
        FAILED,         // nothing is left behind, so the next start can try again
    };

    // Never changes anything in the old folder.
    Result run(const Folders& folders, std::string& error);
}

#endif // LL_LLPROFILEIMPORT_H
