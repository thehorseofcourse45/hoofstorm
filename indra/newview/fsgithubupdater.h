/**
 * @file fsgithubupdater.h
 * @brief Hoofstorm auto-update from GitHub releases
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * $/LicenseInfo$
 */

#ifndef FS_GITHUBUPDATER_H
#define FS_GITHUBUPDATER_H

#include <string>

// Checks the latest GitHub release once per session, downloads a newer win64 zip in the
// background and offers to restart and install it. Safe to call repeatedly.
void fs_github_updater_start();

// Exposed for the self-check: true when release version a is newer than b
// (both "major.minor.patch[.build]", leading text ignored).
bool fs_github_updater_is_newer(const std::string& a, const std::string& b);

#endif // FS_GITHUBUPDATER_H
