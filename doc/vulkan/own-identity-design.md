# Design: Hoofstorm's own identity

Status: approved 2026-12-27.

## Goal

Hoofstorm and Firestorm can be installed and used side by side without touching each other's data, and nobody using Hoofstorm is sent to Firestorm's support.

Done means: Hoofstorm has its own folders, the first start brings over all existing settings, Firestorm's folder is never changed, and the interface says Hoofstorm wherever it means this viewer.

## Today

| What | Now |
| --- | --- |
| Settings, saved logins, chat logs | `%APPDATA%\Firestorm_x64`, shared with 64-bit Firestorm |
| Cache | `%LOCALAPPDATA%\Firestorm_x64`, shared |
| Log and crash files | `Firestorm.log`, `Firestorm.old`, shared: whichever viewer starts next overwrites them |
| Window title, name sent to web servers | Firestorm |
| Name sent to Second Life at login | already Hoofstorm |
| Program icon, login page, skin, updates | already Hoofstorm's own |
| Help menu, error messages | Firestorm's website, support group, social media and download page |

Most of this comes from one constant, `APP_NAME` in `llcommon/indra_constants.h`. Two places in the Vulkan code have the folder name written out: `llrenderbackendselection.cpp` and `llrenderbackend_vulkan.cpp`.

## Part 1: own folders

`APP_NAME` becomes `Hoofstorm`. Folders, cache, log names, crash files, window title and the name sent to web servers follow. The two places in the Vulkan code use the constant. Logs are then `Hoofstorm.log` and `Hoofstorm.old`.

### First start: import

If `%APPDATA%\Hoofstorm_x64` does not exist and `%APPDATA%\Firestorm_x64` does:

1. Copy everything except `logs` to `Hoofstorm_x64.import`. This is settings, saved logins, chat logs, toolbars, presets, poses and contact sets.
2. When all of it is there, rename the folder to `Hoofstorm_x64`. An import that is cut off is therefore never taken for a complete one; the next start deletes the remains and begins again.
3. In the copied settings files, paths that point into the old folders are changed to the new ones, for every account. This matters: the sound cache location is often saved as a full path. Custom folders elsewhere, for example for chat logs, stay.
4. After the start, one message says that the settings were copied and that the two viewers are separate from now on.

A portable install (only in builds with `USE_VELOPACK`, which Hoofstorm does not use) imports nothing: it always had its own folder, and saved logins must not be copied beside the program.

It happens before the viewer opens any log or settings file. It only reads from Firestorm's folder. If copying fails, for example because the disk is full, a Windows message offers two choices: close and try again at the next start, or start with default settings. Without that question the viewer would create the new folder and never import again.

Saved logins: the file is encrypted for this computer, so the copy works. It means the saved passwords then exist in both folders, on the same Windows account as before.

### What the user notices

- The cache starts empty. The first visit to each place loads everything again, and both caches together can take up to twice the space (the user's limit is about 10 GB each).
- Changes made in one viewer no longer show up in the other.
- Hoofstorm 0.1.11 and older keep using Firestorm's folder. After going back to an old version, settings changed since the split are missing there.
- Both viewers can run at the same time, because the check for a second copy uses a file in the settings folder.

## Part 2: names and links

- `APP_NAME` in `strings.xml` becomes Hoofstorm, in all languages. About 40 English texts that say Firestorm and mean this viewer are changed, most of them to `[APP_NAME]`, so later merges from Firestorm stay easy.
- The Preferences page "Firestorm" becomes "Hoofstorm". Internal names stay.
- Help menu: Hoofstorm website, "Report a problem" (the GitHub form) and release notes. Firestorm's blog, Primfeed, Flickr, YouTube, Twitter, Plurk, support group, classes and events go away.
- The Firestorm wiki stays in the menu under its own name, and as the target of the help buttons. It describes most of the same features, and Hoofstorm has no manual of its own.
- Error messages point to Hoofstorm's download page and problem form.
- About window: a short Hoofstorm part on top. All credits and licences of Firestorm, Linden Lab and the others stay complete.
- On other grids the client tag says Hoofstorm. Second Life does not show such tags.
- Website, problem form, project notes and tools: the new log path.

## What stays, and why

| Stays | Reason |
| --- | --- |
| Inventory folder `#Firestorm` | It is on the server and belongs to the account. The animation overrider and the bridge live in it, for both viewers |
| LSL bridge name | Same reason: two names would make the viewers replace each other's bridge |
| Skins named Firestorm | They are Firestorm's skins |
| File names `fs*`, setting names `FS*` | Renaming them brings nothing to users and makes every merge from Firestorm harder |
| Data from phoenixviewer.com | List of grids, known harmful items, Firestorm's team members. Tested: the server also answers a viewer that calls itself Hoofstorm |
| Window class "Second Life" | Links from the web browser find a running viewer by it |

The data from phoenixviewer.com means Hoofstorm still depends on Firestorm's server at every start. Asking the Firestorm team whether that is fine is a matter for the user. An own copy would be separate work.

## Order of work

On branch `own-identity`, small commits.

1. The import as a small file without viewer code, with its test. Then the constant and the two places in the Vulkan code.
2. The message after the start.
3. Texts, menus, About window, website and problem form.
4. One viewer build, with the viewer closed. The user tries it.
5. Release 0.1.12. The release notes explain the split first.

## Checks

- Test of the import, in a temporary folder: complete copy, `logs` left out, source unchanged byte for byte, no import when the new folder exists, an import that was cut off, no Firestorm folder at all, a file that cannot be read (nothing is left behind, the next start tries again), names with accents and Japanese characters.
- `selection_test` for the Vulkan crash flag, with the new folder.
- A search over the code: no `Firestorm_x64` left except in the import.
- All suites as before.
- By the user: before the first start, note the date of Firestorm's `settings.xml`. Then start Hoofstorm: login name, toolbars, contact sets, poses and chat history are there, the message appears once, the interface colours are kept. Change a setting, start Firestorm: it is unchanged there. Look through the Help menu.

## Left out

- Importing again later, or choosing what to import.
- Moving the cache. It is only a cache, and Firestorm still needs its own.
- An installer. Hoofstorm is a zip.
- An own manual and support group.
- Not checked: whether Linden Lab's policy on third-party viewers asks for more, for example for a listing in its viewer directory.
