# Design: the Hoofstorm skin

Status: approved and built 2026-12-23, and the default skin. The skin itself was seen in-world by the user; the name tags, chat bubbles and startup fix were not yet. A real preview picture is open.

## Goal

A complete skin of Hoofstorm's own, used by default. Near-black surfaces like the website, with purple in place of the website's amber. The user chose this look from three drawings.

Done means: a new user sees the skin at first start, every window is readable in it, the other skins are still in Preferences, and nobody who picked a different Firestorm theme loses it.

## Look

Flat surfaces, thin borders, 3 pixel corners. No gradients or bevels. Purple marks only what is active: selection, checked boxes, slider fill, focus and links.

| Use | Colour |
| --- | --- |
| Text fields, lists, chat background | `#080A0C` |
| Windows, menu bar, toolbars | `#0F1216` |
| Title bars, opened menus and lists | `#171B21` |
| Buttons, unselected tabs | `#20252C` |
| Dividers and window borders | `#343941` |
| Borders of fields and checkboxes | `#6B7280` |
| Text, quieter text | `#F2F3F5`, `#B4B8BF` |
| Purple: active, hover, pressed | `#A78BFA`, `#C4B0FF`, `#8B6BEF` |
| Selected rows, behind light text | `#4A3486` |

Measured contrast: text on buttons 13.9, quieter text on windows 9.4, text on selected rows 8.9, purple on windows 6.9, dark text on purple 7.2. All are above the usual minimum of 4.5. White text on this purple reaches only 2.7, so text on purple is always near-black.

Colours that carry a meaning stay as they are: errors, warnings, friends on the map, and who is speaking in chat.

## Parts

1. **Colours**, `skins/hoofstorm/colors.xml`. Based on the Firestorm skin's 285 entries.
2. **Window and control art**, `skins/hoofstorm/textures/`. Window frames, buttons, tabs, checkboxes, radio buttons, sliders, scroll bars, text fields, drop-downs, tooltips, pop-ups, toolbar and navigation bar backgrounds. About 200 small images, drawn by one script (`scripts/hoofstorm_skin.py`, needs Pillow), so a colour can be changed everywhere at once. Images keep the size of the standard ones, so nothing shifts.
3. **Icons** keep their current shapes. Toolbar icons are already white. The Firestorm skin's choice of inventory icons is copied, or they would change to a different set.
4. **Layouts** stay the same. A skin falls back to `skins/default`, not to the Firestorm skin, so the Firestorm skin's layout files (about 20) are copied where they place things differently.
5. **Login screen.** It already has Hoofstorm's own design. Its amber becomes purple: three button images and the colours in `skins/default/html/common/hoofstorm/index.html`. The login page is shared by all skins, so it turns purple in all of them.
6. **Preferences.** An entry in `skins/skins.xml`: skin "Hoofstorm", theme "Purple", plus a preview picture.

Packaging needs no change: `viewer_manifest.py` includes every skin folder.

## Making it the default

The default is set in two places, `settings.xml` and `settings_firestorm.xml`. Both change to `hoofstorm`, with an empty theme.

The viewer saves a setting only when it differs from the default. What that means for people who already have settings:

| They use now | After the change |
| --- | --- |
| The standard Firestorm Grey, never changed | Hoofstorm skin |
| Another skin, such as StarLight | No change |
| Another Firestorm theme, such as Dark | Needs a fix, see below |

For the third group only the theme name is saved, so they would get the Hoofstorm skin with a theme it does not have. Fix: at startup, if a theme is saved but no skin, and the Hoofstorm skin has no such theme, set the skin back to `firestorm`. This is a few lines in `LLAppViewer::initConfiguration()`.

Hoofstorm appears to share its settings folder with Firestorm. Normal Firestorm keeps its own default skin, because Hoofstorm does not save its default. The same goes the other way.

Two small side effects: the skin letter in Firestorm's support group chat becomes `h`, and the browser identification sent to web pages contains `hoofstorm skin` instead of `firestorm skin`.

## Order of work

On a new branch, `hoofstorm-skin`, from the end of `slipstream-batch-3`.

1. Colours, script and art. Selectable in Preferences, not the default yet. Needs no viewer build: the files are copied next to the installed viewer.
2. The user tries it in-world and says what to change. Repeat until it looks right.
3. Login screen in purple, preview picture from the user's own screenshot.
4. Make it the default, with the startup fix. Needs one viewer build, when the user says so.

## Checks

- A check mode in the script: every colour name resolves, every image exists with the standard size, stretch areas lie inside their image, and the main text colours reach a contrast of 4.5.
- The script also writes one overview picture of all controls, to look at before the viewer is started.
- In-world, by the user: Preferences, inventory, chat, people, build, map, profile, Phototools, a script window, pop-ups, menus, and the interface at 100% and 150% size.
- Startup fix, by the user, with a copy of the settings: never changed, Dark theme, StarLight.

About 90 colours are written directly into standard window layouts and ignore every skin. Those that clash are fixed when seen, not up front.

## Name tags

Added 2026-12-23. The user chose "Plate" from three drawings: a squarer dark box with a 2 pixel purple line underneath. Group title and status in light purple, the name in bold, the username in grey. A name that has a colour (friend, contact set, distance) gives that colour to the line.

Only skins with the colours `NameTagLine`, `NameTagTitle` and `NameTagQuiet` use it, so the other skins keep their tags. Chat bubbles use the same box; there the line is between the names and the chat (added at the user's request). The box opacity is still the user's own setting (`ChatBubbleOpacity`). The drawing also had a thin border around the box; it is left out, as it would be one more draw per avatar.

Code: `LLHUDNameTag` and `LLVOAvatar::idleUpdateNameTagText`. Seen in-world by the user, who found the boxes too big; made smaller the same day.

## Found while building

- The viewer has no separate image for the main button of a dialog, so OK looks like the other buttons. The drawing showed it in purple. It would need a change per dialog.
- Sliders and progress bars needed their own files in `xui/en/widgets`: the standard slider has no filled part, and the standard progress bar tints its background blue-grey.
- The script editor gets a dark background with lighter syntax colours. Firestorm's Dark theme leaves it white.
- The preview picture is drawn by the script until there is a real screenshot.
- Changing the skin in Preferences makes the viewer delete interface colours the user changed by hand (`user_settings/colors.xml`), except the colour palette. This is existing behaviour for every skin.

## Left out

- New icon shapes. A later step if wanted.
- A light version or more colour themes. The script makes them cheap to add.
- Moving windows, buttons or menus.
- Changing the website to purple. It stays amber unless the user asks.
