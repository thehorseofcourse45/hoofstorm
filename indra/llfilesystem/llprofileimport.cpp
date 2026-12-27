/**
 * @file llprofileimport.cpp
 * @brief First start with an own settings folder: copies the one shared with Firestorm.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

#include "llprofileimport.h"

#include <fstream>
#include <iterator>
#include <stdexcept>
#include <system_error>

namespace fs = std::filesystem;

namespace
{
    // By hand, because a chat log folder may be a link to another drive. Its contents are copied like the rest.
    void copyFolder(const fs::path& from, const fs::path& to, bool top)
    {
        fs::create_directory(to);
        for (const fs::directory_entry& entry : fs::directory_iterator(from))
        {
            const fs::path name = entry.path().filename();
            if (entry.is_directory())
            {
                if (!top || name != "logs")
                {
                    copyFolder(entry.path(), to / name, false);
                }
            }
            else if (entry.is_regular_file())
            {
                fs::copy_file(entry.path(), to / name);
            }
        }
    }

    std::string utf8(const fs::path& path)
    {
        const std::u8string text = path.u8string();
        std::string out;
        for (const char8_t c : text)
        {
            // as it stands in an XML file
            if (c == u8'&')
            {
                out += "&amp;";
            }
            else
            {
                out += char(c);
            }
        }
        return out;
    }

    char lower(char c)
    {
        return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c == '/' ? '\\' : c;
    }

    // Replaces a folder in a settings file. Upper and lower case and the direction of slashes do not matter.
    bool replaceFolder(std::string& text, const std::string& from, const std::string& to)
    {
        bool changed = false;
        for (size_t i = 0; !from.empty() && i + from.size() <= text.size(); ++i)
        {
            size_t n = 0;
            while (n < from.size() && lower(text[i + n]) == lower(from[n]))
            {
                ++n;
            }
            const char next = i + n < text.size() ? text[i + n] : '<';
            if (n == from.size() && (next == '<' || next == '\\' || next == '/'))
            {
                text.replace(i, n, to);
                i += to.size() - 1;
                changed = true;
            }
        }
        return changed;
    }

    void updatePaths(const fs::path& file, const LLProfileImport::Folders& folders)
    {
        std::string text;
        {
            std::ifstream in(file, std::ios::binary);
            text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            if (!in)
            {
                throw std::runtime_error("cannot read " + utf8(file));
            }
        }
        const bool settings = replaceFolder(text, utf8(folders.mOldSettings), utf8(folders.mNewSettings));
        const bool cache = replaceFolder(text, utf8(folders.mOldCache), utf8(folders.mNewCache));
        if (settings || cache)
        {
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out.write(text.data(), std::streamsize(text.size()));
            out.close();
            if (!out)
            {
                throw std::runtime_error("cannot write " + utf8(file));
            }
        }
    }
}

LLProfileImport::Result LLProfileImport::run(const Folders& folders, std::string& error)
{
    std::error_code ignored;
    if (fs::exists(folders.mNewSettings, ignored) || !fs::is_directory(folders.mOldSettings, ignored))
    {
        return Result::NOT_NEEDED;
    }

    fs::path partial = folders.mNewSettings;
    partial += ".import";
    try
    {
        fs::remove_all(partial);    // from an import that was cut off
        copyFolder(folders.mOldSettings, partial, true);

        // settings.xml for the viewer, settings_per_account.xml for every account
        for (const fs::directory_entry& folder : fs::directory_iterator(partial))
        {
            for (const char* name : { "settings.xml", "settings_per_account.xml" })
            {
                if (fs::is_regular_file(folder.path() / name))
                {
                    updatePaths(folder.path() / name, folders);
                }
            }
        }
        fs::rename(partial, folders.mNewSettings);
        return Result::DONE;
    }
    catch (const std::exception& e)
    {
        error = e.what();
        fs::remove_all(partial, ignored);
        return Result::FAILED;
    }
}
