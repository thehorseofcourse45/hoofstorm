/**
 * @file profile_import_test.cpp
 * @brief Test of LLProfileImport, in a temporary folder.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * $/LicenseInfo$
 */

#include "../llprofileimport.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>

#include <windows.h>

namespace fs = std::filesystem;
using LLProfileImport::Result;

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

    void write(const fs::path& file, const std::string& text)
    {
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << text;
    }

    std::string read(const fs::path& file)
    {
        std::ifstream in(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }

    // every file and folder with its content and date; the date in a folder listing can be a little old
    std::map<std::wstring, std::pair<std::string, fs::file_time_type>> snapshot(const fs::path& folder)
    {
        std::map<std::wstring, std::pair<std::string, fs::file_time_type>> out;
        for (const auto& entry : fs::recursive_directory_iterator(folder))
        {
            out[fs::relative(entry.path(), folder).wstring()] = { entry.is_regular_file() ? read(entry.path()) : "", fs::last_write_time(entry.path()) };
        }
        return out;
    }

    std::string utf8(const fs::path& path)
    {
        const std::u8string text = path.u8string();
        return std::string(text.begin(), text.end());
    }
}

int main()
{
    // the user's name in Windows can have accents
    const fs::path base = fs::temp_directory_path() / (L"profile_import_test_J\u00f6rg_" + std::to_wstring(GetCurrentProcessId()));
    fs::remove_all(base);
    const LLProfileImport::Folders folders = { base / "Roaming" / "Firestorm_x64", base / "Roaming" / "Hoofstorm_x64",
                                               base / "Local" / "Firestorm_x64", base / "Local" / "Hoofstorm_x64" };
    const fs::path& from = folders.mOldSettings;
    const fs::path& to = folders.mNewSettings;
    fs::path partial = to;
    partial += ".import";
    std::string error;
    fs::create_directories(base / "Roaming");

    expect("no old folder: nothing to do", LLProfileImport::run(folders, error) == Result::NOT_NEEDED && !fs::exists(to));

    std::string upper = utf8(folders.mOldCache);
    for (char& c : upper)
    {
        c = c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c;
    }
    const std::string settings = "<string>" + utf8(folders.mOldCache) + "</string><string>" + upper + "\\sounds</string><string>"
                                 + utf8(folders.mOldCache) + "2</string><string>D:\\chat</string>";
    const fs::path japanese = L"\u99ac\u5c4b.txt";
    write(from / "user_settings" / "settings.xml", settings);
    write(from / "user_settings" / "bin_conf.dat", std::string("\0\1\2\r\n\xff", 6));
    write(from / "user_settings" / "presets" / "graphic" / "Mine.xml", "preset");
    write(from / "first_resident" / "settings_per_account.xml", "<string>" + utf8(from) + "</string>");
    write(from / "second_resident" / "settings_per_account.xml", "<string>" + utf8(from) + "\\logs2</string>");
    write(from / "first_resident" / japanese, "chat");
    write(from / "first_resident" / "logs" / "kept.txt", "a folder of that name further down");
    write(from / "logs" / "Firestorm.log", "log");
    write(from / "loose.txt", "loose");
    const auto before = snapshot(from);

    write(partial / "user_settings" / "stale.xml", "from an import that was cut off");
    expect("the import works", LLProfileImport::run(folders, error) == Result::DONE && error.empty());
    expect("files are the same", read(to / "user_settings" / "bin_conf.dat") == std::string("\0\1\2\r\n\xff", 6)
           && read(to / "user_settings" / "presets" / "graphic" / "Mine.xml") == "preset" && read(to / "loose.txt") == "loose");
    expect("foreign letters in file names work", read(to / "first_resident" / japanese) == "chat");
    expect("only the viewer's own logs are left out", !fs::exists(to / "logs") && fs::exists(to / "first_resident" / "logs" / "kept.txt"));
    expect("paths into the old cache are changed, others stay", read(to / "user_settings" / "settings.xml")
           == "<string>" + utf8(folders.mNewCache) + "</string><string>" + utf8(folders.mNewCache) + "\\sounds</string><string>"
              + utf8(folders.mOldCache) + "2</string><string>D:\\chat</string>");
    expect("paths are changed for every account", read(to / "first_resident" / "settings_per_account.xml") == "<string>" + utf8(to) + "</string>"
           && read(to / "second_resident" / "settings_per_account.xml") == "<string>" + utf8(to) + "\\logs2</string>");
    expect("nothing remains of the import that was cut off", !fs::exists(partial) && !fs::exists(to / "user_settings" / "stale.xml"));
    expect("the old folder is unchanged", snapshot(from) == before);

    write(to / "user_settings" / "settings.xml", "changed since");
    expect("it only happens once", LLProfileImport::run(folders, error) == Result::NOT_NEEDED && read(to / "user_settings" / "settings.xml") == "changed since");

    fs::remove_all(to);
    HANDLE locked = CreateFileW((from / "user_settings" / "bin_conf.dat").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    expect("a file that cannot be read: the import fails", LLProfileImport::run(folders, error) == Result::FAILED && !error.empty());
    expect("and leaves nothing behind", !fs::exists(to) && !fs::exists(partial));
    CloseHandle(locked);
    expect("the next start tries again", LLProfileImport::run(folders, error) == Result::DONE && fs::exists(to / "user_settings" / "bin_conf.dat"));
    expect("the old folder is still unchanged", snapshot(from) == before);

    fs::remove_all(base);
    printf("PROFILE_IMPORT_CHECKS=%d %s\n", sChecks, sFailed ? "FAIL" : "PASS");
    return sFailed ? 1 : 0;
}
