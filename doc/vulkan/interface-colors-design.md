# Design: adjustable interface colours

Status: approved 2026-12-26. Goes in before release 0.1.11.

## Goal

The user changes the colours of the Hoofstorm skin with sliders inside the viewer, for nine parts of the interface. The user chose these nine parts.

Done means: a colour changes in open windows while the slider moves, it is still there after a restart, one click brings the original back, and with no colours changed the skin looks exactly as it does today.

## The nine parts

| Part | Base colour | Shades that follow it |
| --- | --- | --- |
| Windows | `#0F1216` | menu bar, toolbars, switched-off buttons |
| Title bars and menus | `#171B21` | opened lists, tooltips, pop-ups |
| Buttons and tabs | `#20252C` | under the mouse; tabs that are not selected |
| Text fields and lists | `#080A0C` | chat background, slider tracks |
| Borders | `#343941` | borders of fields and checkboxes, scroll bars |
| Main text | `#F2F3F5` | |
| Quieter text | `#B4B8BF` | hints in empty fields, arrows on buttons |
| Accent | `#A78BFA` | hover, pressed, flashing, links |
| Selected rows | `#4A3486` | the dimmed version |

A following shade keeps its distance from the base colour: if hover is a little lighter than the accent today, it stays a little lighter than the new accent. Marks on top of the accent, such as the tick in a checkbox, become dark or light, whichever is easier to see.

Unselected tabs are drawn in the title bar colour today. Their images are treated as buttons, so they follow the right slider.

Colours that carry a meaning stay: errors, warnings, friends, the map, who is speaking, script syntax.

## The window

"Interface colors", opened by a button in Preferences, on the Skins page. The button is greyed out when another skin is running.

- Left: the nine parts, each with a small patch of its colour. Click one to select it.
- Right: sliders for red, green and blue, 0 to 255, and the existing colour patch, which opens the normal colour picker.
- "Reset this part" and "Reset all".
- A line that warns when text is hard to read: main text against windows, title bars, buttons and fields, below a contrast of 4.5.

**Protection against an unreadable viewer:** colours that leave main text below a contrast of 2 on any of these four are shown but not saved. The window says so. A restart then brings back the last readable colours.

## How it works

1. **One rule for everything.** A new small class holds the 17 base colours of the skin and turns an old colour into the new one. A colour equal to a base colour is replaced. A colour in between, as on a smoothed edge, is blended from the nearest ones. White and other foreign colours are left alone.
2. **Named colours.** After `colors.xml` is loaded, each entry equal to a base colour is replaced in the colour table, keeping its opacity. That covers about 150 names. Some text names are pure white today; a fixed list of these follows "Main text".
3. **Images.** About 200 images in `skins/hoofstorm/textures` have their colours drawn in. The viewer reads the file, recolours a copy and puts it into the existing texture. Measured: 98.4% of their visible pixels are base colours. Only images from this folder are touched, so icons from the standard skin and web images are not.
4. **Live.** While a slider moves, named colours change at once. The images follow a few times a second. Start-up uses the same code.
5. **Saving.** One new setting holds only the changed parts. It is not in `user_settings/colors.xml`, because the viewer deletes that file when the skin is changed.

Colours the user set by hand in "Show Color settings" win over the sliders.

With nothing changed, none of this runs.

## Limits

- **Light windows will not be fully readable.** About 350 places in the standard windows ask for pure white text directly and will not follow "Main text". Dark and medium backgrounds work. A light skin would be separate work.
- Some controls copy their colour when they are created. They change when their window is opened again, or after a restart. Which ones shows in the test.
- The login page is a web page and stays purple.
- Only the Hoofstorm skin. The images of other skins have gradients and no fixed set of colours.
- The base colours are then in two places, the Python script and the viewer. The script's check mode compares them.

## Order of work

On branch `interface-colors`, small commits.

1. The colour rule with its test, and the check in the script.
2. Named colours and images, at start-up and live.
3. The window, the button in Preferences and the setting.
4. One viewer build, with the viewer closed. The user tries it.
5. Then release 0.1.11.

Step 2 starts with replacing the content of one texture on Vulkan. If that does not work live, images change after a restart and named colours still change at once; the user is told before the rest is built.

## Checks

- Test of the rule: nothing changed gives the same colour back, base colours are exact, opacity is kept, following shades keep their distance, white stays white, marks on a light and a dark accent.
- All existing suites as before.
- In-world, by the user: each slider once with Preferences, inventory, chat and a menu open; reset one and all; restart; an unreadable colour, then restart; another skin and back.

## Left out

- Saved colour themes, and sharing them.
- More than nine parts. The user chose nine.
- Opacity. The viewer has its own settings for that.
