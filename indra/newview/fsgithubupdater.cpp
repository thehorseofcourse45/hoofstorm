/**
 * @file fsgithubupdater.cpp
 * @brief Hoofstorm auto-update from GitHub releases
 *
 * Flow: at the login screen, read the newest non-draft release (pre-releases count), compare
 * the version in its "-win64.zip" asset name with ours, download the zip in the background
 * with Windows' curl.exe, then offer "Restart now". On restart a PowerShell script waits for
 * the viewer to exit, copies the zip's top folder over the install directory and relaunches.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * $/LicenseInfo$
 */

#include "llviewerprecompiledheaders.h"

#include "fsgithubupdater.h"

#include "llapp.h"
#include "llappviewer.h"
#include "llcorehttputil.h"
#include "llcoros.h"
#include "lleventcoro.h"
#include "llfile.h"
#include "llsdjson.h"
#include "llnotificationsutil.h"
#include "llprocess.h"
#include "llversioninfo.h"
#include "llviewercontrol.h"

#include <array>
#include <boost/json.hpp>
#include <boost/regex.hpp>

namespace
{
const std::string RELEASES_URL = "https://api.github.com/repos/thehorseofcourse45/hoofstorm/releases?per_page=10";

const char* INSTALL_SCRIPT = R"PS(param([int]$ViewerPid, [string]$Zip, [string]$Dest, [string]$Exe)
$Dest = $Dest.TrimEnd('\')
$dir = Split-Path $Zip
$log = Join-Path $dir 'install.log'
Start-Transcript -Path $log -Force | Out-Null
try {
    Wait-Process -Id $ViewerPid -Timeout 300 -ErrorAction SilentlyContinue
    if (Get-Process -Id $ViewerPid -ErrorAction SilentlyContinue) { throw 'The viewer did not exit.' }
    $work = Join-Path $dir 'extract'
    if (Test-Path $work) { Remove-Item $work -Recurse -Force }
    New-Item -ItemType Directory $work | Out-Null
    & "$env:SystemRoot\System32\tar.exe" -xf $Zip -C $work
    if ($LASTEXITCODE -ne 0) { throw "tar failed with exit code $LASTEXITCODE" }
    $src = @(Get-ChildItem $work -Directory)
    if ($src.Count -ne 1) { throw 'Unexpected zip layout: expected one top folder.' }
    & "$env:SystemRoot\System32\robocopy.exe" $src[0].FullName $Dest /E /R:10 /W:2 /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy failed with exit code $LASTEXITCODE" }
    Remove-Item $work -Recurse -Force
    Remove-Item $Zip -Force
    $target = Join-Path $Dest $Exe
    if (-not (Test-Path $target)) { $target = Join-Path $Dest 'Hoofstorm.exe' }
    Start-Process -FilePath $target -WorkingDirectory $Dest
} catch {
    (New-Object -ComObject WScript.Shell).Popup("Hoofstorm update failed: $_`nLog: $log", 0, 'Hoofstorm update', 16) | Out-Null
}
Stop-Transcript | Out-Null
)PS";

using Version = std::array<U64, 4>;

bool parse_version(const std::string& text, Version& out)
{
    static const boost::regex re("(\\d+)\\.(\\d+)\\.(\\d+)(?:\\.(\\d+))?");
    boost::smatch m;
    if (!boost::regex_search(text, m, re))
    {
        return false;
    }
    for (size_t i = 0; i < out.size(); ++i)
    {
        out[i] = m[i + 1].matched ? std::stoull(m[i + 1].str()) : 0;
    }
    return true;
}

std::string update_dir()
{
    return gDirUtilp->getTempDir() + gDirUtilp->getDirDelimiter() + "hoofstorm-update";
}

std::string system32(const std::string& file)
{
    return LLStringUtil::getenv("SystemRoot", "C:\\Windows") + "\\System32\\" + file;
}

void launch_installer(const std::string& zip)
{
    std::string script = update_dir() + gDirUtilp->getDirDelimiter() + "install.ps1";
    {
        llofstream out(script.c_str());
        out << INSTALL_SCRIPT;
        if (!out)
        {
            LL_WARNS("Updater") << "Could not write " << script << LL_ENDL;
            return;
        }
    }

    LLProcess::Params params;
    params.desc = "Hoofstorm installer";
    params.executable = system32("WindowsPowerShell\\v1.0\\powershell.exe");
    for (const std::string& arg : { std::string("-NoProfile"), std::string("-ExecutionPolicy"), std::string("Bypass"),
                                    std::string("-WindowStyle"), std::string("Hidden"), std::string("-File"), script,
                                    std::string("-ViewerPid"), std::to_string(LLApp::getPid()),
                                    std::string("-Zip"), zip,
                                    std::string("-Dest"), gDirUtilp->getExecutableDir(),
                                    std::string("-Exe"), gDirUtilp->getExecutableFilename() })
    {
        params.args.add(arg);
    }
    params.autokill = false; // must outlive the viewer: it waits for our exit
    params.attached = false;

    if (LLProcess::create(params))
    {
        LLAppViewer::instance()->requestQuit();
    }
    else
    {
        LL_WARNS("Updater") << "Could not start the installer" << LL_ENDL;
    }
}

void check_coro()
{
    LLCore::HttpRequest::policy_t policy(LLCore::HttpRequest::DEFAULT_POLICY_ID);
    auto adapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("HoofstormUpdateCheck", policy);
    auto request = std::make_shared<LLCore::HttpRequest>();
    auto headers = std::make_shared<LLCore::HttpHeaders>();
    headers->append(HTTP_OUT_HEADER_ACCEPT, "application/vnd.github+json");

    // Raw GET and our own parse: getJsonAndSuspend gave an empty release list for
    // GitHub's (valid) response, so 0.1.4 never saw 0.1.5 (2026-12-08).
    LLSD result = adapter->getRawAndSuspend(request, RELEASES_URL, std::make_shared<LLCore::HttpOptions>(), headers);
    LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(
        result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS]);
    if (!status)
    {
        LL_WARNS("Updater") << "GitHub release check failed: " << status.toString() << LL_ENDL;
        return;
    }

    const LLSD::Binary& raw = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS_RAW].asBinary();
    const std::string body(raw.begin(), raw.end());
    boost::system::error_code ec;
    const boost::json::value json = boost::json::parse(body, ec);
    if (ec.failed())
    {
        LL_WARNS("Updater") << "Could not parse the release list (" << body.size() << " bytes): " << ec.message()
                            << "; starts with: " << body.substr(0, 200) << LL_ENDL;
        return;
    }
    const LLSD releases = LlsdFromJson(json);
    LL_INFOS("Updater") << "Release list: " << releases.size() << " entries, " << body.size() << " bytes" << LL_ENDL;

    // Releases come newest first; take the first published one and its win64 zip.
    LLSD asset;
    for (const LLSD& release : llsd::inArray(releases))
    {
        if (release["draft"].asBoolean())
        {
            continue;
        }
        for (const LLSD& a : llsd::inArray(release["assets"]))
        {
            const std::string name = a["name"].asString();
            if (name.size() > 10 && name.compare(name.size() - 10, 10, "-win64.zip") == 0)
            {
                asset = a;
            }
        }
        break;
    }

    const std::string name = asset["name"].asString();
    const std::string current = LLVersionInfo::instance().getVersion();
    if (name.empty() || !fs_github_updater_is_newer(name, current))
    {
        LL_INFOS("Updater") << "No newer release than " << current << LL_ENDL;
        return;
    }

    const std::string dir = update_dir();
    LLFile::mkdir(dir);
    const std::string zip = dir + gDirUtilp->getDirDelimiter() + name;
    const S64 expected = asset["size"].asInteger();

    if (LLFile::size(zip) != expected) // already downloaded in an earlier session otherwise
    {
        const std::string part = zip + ".part";
        LLFile::remove(part);

        LLProcess::Params params;
        params.desc = "Hoofstorm update download";
        params.executable = system32("curl.exe");
        for (const std::string& arg : { std::string("-L"), std::string("-f"), std::string("-s"),
                                        std::string("-o"), part, asset["browser_download_url"].asString() })
        {
            params.args.add(arg);
        }
        LLProcessPtr curl = LLProcess::create(params); // autokill: stops with the viewer
        if (!curl)
        {
            LL_WARNS("Updater") << "Could not start curl.exe" << LL_ENDL;
            return;
        }
        LL_INFOS("Updater") << "Downloading " << name << LL_ENDL;
        while (LLProcess::isRunning(curl))
        {
            llcoro::suspendUntilTimeout(1.f);
            if (LLApp::isExiting())
            {
                return;
            }
        }
        LLProcess::Status done = curl->getStatus();
        if (done.mState != LLProcess::EXITED || done.mData != 0 || LLFile::size(part) != expected)
        {
            LL_WARNS("Updater") << "Download failed: " << curl->getStatusString() << LL_ENDL;
            LLFile::remove(part);
            return;
        }
        LLFile::rename(part, zip);
    }

    Version v{};
    parse_version(name, v);
    LLSD args;
    args["VERSION"] = llformat("%llu.%llu.%llu.%llu", v[0], v[1], v[2], v[3]);
    LLNotificationsUtil::add("HoofstormUpdateReady", args, LLSD(), [zip](const LLSD& notif, const LLSD& resp)
    {
        if (LLNotificationsUtil::getSelectedOption(notif, resp) == 0)
        {
            launch_installer(zip);
        }
    });
}
} // namespace

bool fs_github_updater_is_newer(const std::string& a, const std::string& b)
{
    Version va, vb;
    return parse_version(a, va) && parse_version(b, vb) && va > vb;
}

void fs_github_updater_start()
{
#if LL_WINDOWS
    static bool started = false;
    static LLCachedControl<bool> enabled(gSavedSettings, "FSHoofstormAutoUpdate", true);
    if (started || !enabled)
    {
        return;
    }
    started = true;
    LLCoros::instance().launch("HoofstormUpdateCheck", check_coro);
#endif
}
