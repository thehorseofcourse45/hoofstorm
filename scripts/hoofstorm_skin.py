#!/usr/bin/env python3
"""Draws the Hoofstorm skin (indra/newview/skins/hoofstorm). Design: doc/vulkan/hoofstorm-skin-design.md.

    python scripts/hoofstorm_skin.py            write colors.xml and the images, then check them
    python scripts/hoofstorm_skin.py check      only check
    python scripts/hoofstorm_skin.py overview <file.png>   picture of the controls at real size

Needs Pillow. Images keep the path and size of the ones in skins/default, which they replace by path.
Edit the colours here, not in the generated files.
"""
import colorsys
import fnmatch
import os
import re
import sys
import xml.etree.ElementTree as ET

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'indra', 'newview')
SKINS = os.path.join(ROOT, 'skins')
STD = os.path.join(SKINS, 'default', 'textures')
OUT = os.path.join(SKINS, 'hoofstorm')
TEX = os.path.join(OUT, 'textures')

FIELD = '080A0C'
WINDOW = '0F1216'
RAISED = '171B21'       # title bars, menus, lists that drop down
CONTROL = '20252C'
CONTROL_OVER = '2B323B'
LINE = '343941'
EDGE = '6B7280'
TEXT = 'F2F3F5'
QUIET = 'B4B8BF'
FAINT = '8A9099'
PURPLE = 'A78BFA'
PURPLE_OVER = 'C4B0FF'
PURPLE_DOWN = '8B6BEF'
FLASH = '7250DB'
SELECTED = '4A3486'
SELECTED_DIM = '2A2246'
INK = '0B0D10'
THUMB = '4D5561'


def rgb(h):
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def rgba(h, a=255):
    return rgb(h) + (a,)


# ---------------------------------------------------------------- colours

# (colour, opacity) or '@name' for a reference. On top of the Firestorm skin and its Dark theme.
COLORS = {
    # greys used by name in the standard windows
    'DkGray': WINDOW, 'DkGray_66': (WINDOW, .8), 'DkGray_86': (WINDOW, .9), 'DkGray2': RAISED, 'DkGray0': CONTROL,
    'DkGrayLogin': WINDOW, 'MouseGray': RAISED, 'PanelGray': CONTROL, 'PanelDark': FIELD,
    'ltgrey123': CONTROL, 'drkgrey123': WINDOW, 'OldGray_63': (FIELD, .75),
    'LtGray': TEXT, 'LtGray_50': (QUIET, .85), 'LtGray_75': (TEXT, .8),
    'SL-Background': WINDOW, 'SL-Background_Light': WINDOW, 'SL-Background_50': (WINDOW, .5),
    'SL-Background_66': (WINDOW, .8), 'SL-Titanium': CONTROL, 'SL-Titanium_25': (CONTROL, .25),
    'SL-DkTitanium': RAISED, 'SL-TitaniumGray': LINE,
    'ResizebarBorderLight': LINE, 'ResizebarBorderDark': FIELD, 'ResizebarBody': RAISED,
    # purple
    'EmphasisColor': PURPLE, 'EmphasisColorLight': PURPLE_OVER, 'EmphasisColor_13': (PURPLE, .13),
    'EmphasisColor_35': (SELECTED, 1), 'AccentColor': PURPLE_OVER,
    'SchemeLightest': PURPLE_OVER, 'SchemeLightest_35': (SELECTED, 1), 'SchemeDark': PURPLE_DOWN,
    'BadgeImageColor': PURPLE, 'BadgeBorderColor': INK, 'BadgeLabelColor': INK,
    'ButtonFlashBgColor': FLASH, 'MenuItemFlashBgColor': FLASH, 'ToolbarDropZoneColor': (PURPLE, .4),
    'ModelUploaderLabels': PURPLE, 'GroupHiddenInProfile': PURPLE_OVER,
    # behind light text
    'HighlightPanelBackground': SELECTED, 'SelectedBgReadOnlyColor': SELECTED, 'TextBgHighlightColor': SELECTED,
    'simpleeditor_bg_selected': SELECTED, 'ScriptSelectedColor': SELECTED, 'NotecardSelectionColor': SELECTED,
    'OutfitGalleryItemSelected': SELECTED, 'OutfitGalleryItemWorn': SELECTED, 'OutfitGalleryItemUnselected': CONTROL,
    'PieMenuSelectedColorOverride': SELECTED, 'SysWellItemSelected': SELECTED, 'ChatMentionHighlight': SELECTED,
    'ChatMentionFont': PURPLE_OVER, 'ScrollHoveredColor': (PURPLE, .16), 'ScrollBGStripeColor': ('FFFFFF', .03),
    'PieMenuBgColor': (WINDOW, .85), 'PieMenuBgColorOverride': WINDOW,
    # a selection in a line editor shows the text in the inverted colour, so this one is light
    'lineeditor_highlight': PURPLE,
    # text fields
    'TextFgColor': TEXT, 'TextDefaultColor': TEXT, 'TextFgReadOnlyColor': QUIET, 'TextFgTentativeColor': FAINT,
    'TextCursorColor': PURPLE_OVER, 'TextBgWriteableColor': FIELD, 'TextBgFocusColor': FIELD,
    'TextBgReadOnlyColor': WINDOW, 'TextEmbeddedItemColor': PURPLE_OVER, 'TextEmbeddedItemReadOnlyColor': PURPLE_OVER,
    'FSChatHistoryBackground': FIELD, 'BackgroundChatColor': WINDOW, 'ChatHistoryBgColor': FIELD,
    'ComboListBgColor': RAISED, 'MenuDefaultBgColor': RAISED, 'MenuPopupBgColor': RAISED,
    'MenuNonProductionBgColor': WINDOW, 'FilterBackgroundColor': FIELD, 'ColorSwatchBorderColor': EDGE,
    'ScrollbarTrackColor': FIELD, 'ScrollbarThumbColor': 'FFFFFF', 'BottomTrayAlphaColor': WINDOW,
    'ScriptBgReadOnlyColor': RAISED, 'NotifyBoxColor': RAISED,
    # these had the accent colour and mean something, so they keep the Firestorm green
    'ChatNameColor': 'BFEB7D', 'ChatNameObjectColor': 'BFEB7D', 'AvatarListItemChatRange': 'BFEB7D',
    'ObjectChatColor': 'B2E5B2',
    # light alert text: quiet, the alert itself says enough
    'AlertTextColor': TEXT,
    # name tags: the first three switch on the plate design, see LLHUDNameTag::hasPlate()
    'NameTagLine': PURPLE, 'NameTagTitle': PURPLE_OVER, 'NameTagQuiet': QUIET, 'NameTagBackground': WINDOW,
    'NameTagFriend': 'BFEB7D',
    # script editor on a dark background
    'ScriptBackground': FIELD, 'ScriptText': TEXT, 'ScriptCursorColor': PURPLE_OVER,
    'ScriptEditorTextRColor': TEXT,
    'SyntaxLslComment': '8FA08A', 'SyntaxLslConstant': '5FD1D1', 'SyntaxLslControlFlow': 'C4B0FF',
    'SyntaxLslControlLabel': 'C4B0FF', 'SyntaxLslDataType': '7FD48A', 'SyntaxLslDeprecated': 'FF7AD0',
    'SyntaxLslEvent': '6FB7FF', 'SyntaxLslFunction': 'FF9DAA', 'SyntaxLslGodMode': 'FF8FA3',
    'SyntaxLslStringLiteral': 'E6C98A', 'SyntaxLslSection': 'E29AC0', 'SyntaxLslIntegerConstant': '9DB2FF',
    'SyntaxLslStringConstant': '8FC7E8', 'SyntaxLslFloatConstant': 'B7A2FF', 'SyntaxLslCompoundConstant': 'D7A6D7',
    'SyntaxLslPreprocessor': '8AA8FF',
}

# foreground, background: text that has to be readable (4.5)
READABLE = [
    ('TextFgColor', 'TextBgWriteableColor'), ('TextFgReadOnlyColor', 'TextBgReadOnlyColor'),
    ('TextFgTentativeColor', 'TextBgWriteableColor'), ('LabelTextColor', 'floater_bg_color'),
    ('ButtonLabelColor', 'SL-Titanium'), ('MenuItemEnabledColor', 'MenuPopupBgColor'),
    ('MenuItemDisabledColor', 'MenuPopupBgColor'), ('MenuItemHighlightFgColor', 'MenuItemHighlightBgColor'),
    ('MenuItemHighlightFgColor', 'MenuItemFlashBgColor'), ('ScrollSelectedFGColor', 'ScrollSelectedBGColor'),
    ('ScrollUnselectedColor', 'floater_bg_color'), ('InventoryItemHighlightFgColor', 'InventoryItemHighlightBgColor'),
    ('EmphasisColor', 'floater_bg_color'), ('EmphasisColor', 'DkGray2'), ('HTMLLinkColor', 'floater_bg_color'),
    ('AlertTextColor', 'AlertBoxColor'), ('White', 'HighlightPanelBackground'), ('White', 'simpleeditor_bg_selected'),
    ('ChatHistoryTextColor', 'FSChatHistoryBackground'), ('ChatNameColor', 'FSChatHistoryBackground'),
    ('ObjectChatColor', 'FSChatHistoryBackground'), ('ObjectIMColor', 'FSChatHistoryBackground'),
    ('BadgeLabelColor', 'BadgeImageColor'), ('ScriptEditorTextRColor', 'ScriptEditorTextBgRColor'),
    ('NotecardTextColor', 'NotecardBackgroundColor'), ('ToolTipTextColor', 'DkGray2'),
    ('ChatMentionFont', 'ChatMentionHighlight'),
    ('NameTagTitle', 'NameTagBackground'), ('NameTagQuiet', 'NameTagBackground'), ('NameTagFriend', 'NameTagBackground'),
] + [(n, 'ScriptBackground') for n in COLORS if n.startswith('SyntaxLsl') or n == 'ScriptText']


def read_colors(path):
    return {c.get('name'): c.get('value') or '@' + c.get('reference')
            for c in ET.parse(path).getroot() if c.tag == 'color'}


def skin_colors():
    colors = read_colors(os.path.join(SKINS, 'firestorm', 'colors.xml'))
    # The Dark theme lists what has to flip when text fields are dark.
    colors.update(read_colors(os.path.join(SKINS, 'firestorm', 'themes', 'dark', 'colors.xml')))
    for name, c in COLORS.items():
        h, a = c if isinstance(c, tuple) else (c, 1)
        colors[name] = ' '.join('%.3f' % (v / 255) for v in rgb(h)) + ' %g' % a
    return colors


def write_colors():
    lines = ['<?xml version="1.0" encoding="utf-8" standalone="yes" ?>',
             '<!-- Generated by scripts/hoofstorm_skin.py. Change the colours there. -->', '<colors>']
    for name, v in skin_colors().items():
        lines.append('  <color name="%s" %s />' % (name, 'reference="%s"' % v[1:] if v[0] == '@' else 'value="%s"' % v))
    with open(os.path.join(OUT, 'colors.xml'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines + ['</colors>', '']))


# ---------------------------------------------------------------- images

class Style:
    def __init__(self, fill, edge=None, alpha=255, radius=3, mark=None, top=None):
        self.fill, self.edge, self.alpha, self.radius, self.mark, self.top = fill, edge, alpha, radius, mark, top


OFF = dict(fill=CONTROL, edge=LINE, mark=QUIET)
OVER = dict(fill=CONTROL_OVER, edge=EDGE, mark=TEXT)
DOWN = dict(fill=RAISED, edge=PURPLE, mark=PURPLE)
ON = dict(fill=SELECTED, edge=PURPLE, mark=TEXT)
DISABLED = dict(fill=WINDOW, edge=CONTROL, mark=EDGE)
ON_DISABLED = dict(fill=SELECTED_DIM, edge=LINE, mark=EDGE)

# First match wins. Kinds: box, combo, step, check, radio, dot, track, arrow, window, bar
DRAW = [
    ('widgets/PushButton_Login*', None), ('widgets/PushButton_Sign*', None),
    ('widgets/*Btn_*Selected_Disabled', 'box', ON_DISABLED), ('widgets/PushButton_*On_Disabled', 'box', ON_DISABLED),
    ('widgets/PushButton_Selected_Disabled', 'box', ON_DISABLED),
    ('widgets/SegmentedBtn_*Selected*', 'box', ON), ('widgets/SegmentedBtn_*On*', 'box', ON),
    ('widgets/SpeakBtn_*Selected*', 'box', ON), ('widgets/SpeakBtn_*', 'box', OFF),
    ('widgets/PushButton_*Selected*', 'box', ON), ('widgets/PushButton_On', 'box', ON),
    ('widgets/PushButton_Off', 'box', OFF), ('widgets/SegmentedBtn_*_Off', 'box', OFF),
    ('widgets/PushButton_Over', 'box', OVER), ('widgets/SegmentedBtn_*_Over', 'box', OVER),
    ('widgets/PushButton_Press', 'box', DOWN), ('widgets/SegmentedBtn_*_Press', 'box', DOWN),
    ('widgets/PushButton_Disabled', 'box', DISABLED), ('widgets/SegmentedBtn_*_Disabled', 'box', DISABLED),
    ('widgets/ComboButton_Transparent', None), ('widgets/ComboButton_Arrow', None),
    ('widgets/ComboButton_Up*', 'combo', dict(OFF, mark='up')), ('widgets/ComboButton_Disabled', 'combo', DISABLED),
    ('widgets/ComboButton_O[nN]', 'combo', ON), ('widgets/ComboButton_Off', 'combo', OFF),
    ('widgets/ComboButton_*ver', 'combo', OVER), ('widgets/ComboButton_*', 'combo', DOWN),
    ('widgets/DropDown_Disabled', 'combo', DISABLED), ('widgets/DropDown_Off', 'combo', OFF),
    ('widgets/DropDown_Over', 'combo', OVER), ('widgets/DropDown_On', 'combo', ON), ('widgets/DropDown_*', 'combo', DOWN),
    ('widgets/Stepper_*_Disabled', 'step', DISABLED), ('widgets/Stepper_*_Press', 'step', DOWN),
    ('widgets/Stepper_*', 'step', OFF),
    ('widgets/Checkbox_*', 'check', {}), ('widgets/RadioButton_*', 'radio', {}),
    ('widgets/SliderThumb_*', 'dot', {}), ('widgets/SliderTrack_*', 'track', {}),
    ('widgets/ScrollArrow_*', 'arrow', {}),
    ('widgets/ScrollThumb_*', 'box', dict(fill=THUMB, radius=0)), ('widgets/ScrollTrack_*', 'full', dict(fill='FFFFFF')),
    ('widgets/TextField_Transparent', None),
    ('widgets/TextField_*Highlight', 'box', dict(fill=SELECTED_DIM, edge=PURPLE)),
    ('widgets/TextField_*Active', 'box', dict(fill=FIELD, edge=PURPLE)),
    ('widgets/TextField_*Disabled', 'box', dict(fill=WINDOW, edge=LINE)),
    ('widgets/TextField_*Off', 'box', dict(fill=FIELD, edge=EDGE)),
    ('widgets/ListItem_Select', 'full', dict(fill=SELECTED)), ('widgets/ListItem_Over', 'full', dict(fill=SELECTED, alpha=110)),
    ('widgets/ProgressBar', 'box', dict(fill=PURPLE, radius=0)), ('widgets/ProgressTrack', 'box', dict(fill=FIELD, edge=EDGE, radius=0)),
    ('widgets/Badge_Background', 'box', dict(fill='FFFFFF', radius=8)),
    ('widgets/Tooltip', 'full', dict(fill=RAISED, edge=EDGE)), ('widgets/bevel_background', 'full', dict(fill=WINDOW)),
    ('widgets/buy_off', 'box', dict(fill=CONTROL, edge=LINE)), ('widgets/buy_over', 'box', dict(fill=CONTROL_OVER, edge=PURPLE)),
    ('widgets/buy_press', 'box', dict(fill=SELECTED, edge=PURPLE)),
    ('containers/Accordion_Arrow*', None), ('containers/Accordion_Off', 'full', dict(fill=RAISED)),
    ('containers/Accordion_*', 'full', dict(fill=CONTROL)),
    ('containers/TabLeft_Flat_Off', 'full', dict(fill=RAISED)), ('containers/TabLeft_Flat_Selected', 'full', dict(fill=SELECTED)),
    ('containers/TabTop_Divider', None), ('containers/TabTop_*Flashing', 'tab', dict(fill=FLASH, edge=PURPLE)),
    ('containers/TabTop_*Selected', 'tab', dict(fill=CONTROL_OVER, edge=LINE, top=PURPLE)),
    ('containers/[Tt]ab[Tt]op_*Press', 'tab', dict(fill=CONTROL, edge=LINE)),
    ('containers/TabTop_*', 'tab', dict(fill=RAISED, edge=LINE)),
    ('containers/Toolbar_Divider', None), ('containers/Toolbar_*Off', 'full', dict(fill='FFFFFF', alpha=0)),
    ('containers/Toolbar_*Over', 'full', dict(fill=CONTROL_OVER)), ('containers/Toolbar_*Press', 'full', dict(fill=CONTROL)),
    ('containers/Toolbar_*_Selected', 'full', dict(fill=SELECTED)), ('containers/Toolbar_*Flash', 'full', dict(fill=FLASH)),
    ('containers/Toolbar_*', 'full', dict(fill=CONTROL)),
    ('windows/Window_NoTitle_*', 'full', dict(fill=WINDOW, edge=LINE)),
    ('windows/Window_Foreground', 'window', dict(fill=WINDOW, edge=LINE, top=RAISED)),
    ('windows/Window_Background', 'window', dict(fill=WINDOW, edge=LINE, top=WINDOW)),
    ('windows/Inspector_Background', 'box', dict(fill=RAISED, edge=LINE)),
    ('windows/Inspector_Hover', 'box', dict(fill=RAISED, edge=LINE, alpha=235)),
    ('windows/Toast_Background', 'box', dict(fill=RAISED, edge=LINE, alpha=235)),
    ('windows/Toast_Over', 'box', dict(fill=CONTROL, edge=PURPLE, alpha=245)),
    ('windows/Volume_Background', 'box', dict(fill=RAISED, edge=LINE)),
    ('windows/TimeBasedMediaBackground', 'box', dict(fill=RAISED, edge=LINE)),
    ('windows/WebBasedMediaBackground', 'box', dict(fill=RAISED, edge=LINE)),
    ('windows/hint_background', 'box', dict(fill=RAISED, edge=PURPLE)),
    ('windows/hint_arrow_*', 'tint', dict(fill=RAISED)), ('windows/Flyout_*', 'tint', dict(fill=RAISED)),
    ('navbar/NavBar_BG*', 'bar', dict(fill=WINDOW, edge=LINE)), ('bottomtray/BottomTray_BG', 'bar', dict(fill=WINDOW, edge=LINE)),
    ('navbar/Row_Selection', 'full', dict(fill=SELECTED)), ('navbar/FileMenu_BarSelect', 'full', dict(fill=SELECTED)),
    ('navbar/FileMenu_BG', 'full', dict(fill=RAISED, edge=LINE)),
    ('bottomtray/WellButton_Lit', 'box', dict(fill=FLASH, edge=PURPLE)), ('bottomtray/WellButton_Lit_Selected', 'box', ON),
    ('bottomtray/Cam_Preset_*', None), ('bottomtray/*Voice*', None), ('widgets/Error_Tag*', None),
    ('widgets/track_control*', None), ('widgets/Linden_Dollar*', None), ('windows/login_*', None),
    ('windows/startup_logo', None), ('windows/Login_Pod', None), ('windows/add_payment*', None), ('windows/yellow_gradient', None),
    # everything else in these folders: orange and brown become purple, the rest is left to the standard skin
    ('*', 'hue', {}),
]
FOLDERS = ('widgets', 'containers', 'windows', 'navbar', 'bottomtray')


def insets():
    out = {}
    for t in ET.parse(os.path.join(STD, 'textures.xml')).getroot():
        if t.get('scale.left') is not None:
            out.setdefault(t.get('file_name'), tuple(int(t.get('scale.' + s, 0)) for s in ('left', 'top', 'right', 'bottom')))
    return out


def extent(im):
    """Where the standard image is really visible, so a new one sits in the same place."""
    a = im.getchannel('A')
    top = a.getextrema()[1]
    return a.point(lambda v: 255 if v > top * .45 else 0).getbbox() if top else (0, 0) + im.size


def box(size, rect, s, radius=None):
    k = 8
    im = Image.new('RGBA', (size[0] * k, size[1] * k), rgba(s.edge or s.fill, 0))
    d = ImageDraw.Draw(im)
    r = (s.radius if radius is None else radius) * k
    x0, y0, x1, y1 = (v * k for v in rect)
    d.rounded_rectangle((x0, y0, x1 - 1, y1 - 1), r, fill=rgba(s.edge or s.fill, s.alpha))
    if s.edge:
        d.rounded_rectangle((x0 + k, y0 + k, x1 - 1 - k, y1 - 1 - k), max(r - k, 0), fill=rgba(s.fill, s.alpha))
    return im.resize(size, Image.BOX)


def chevron(im, cx, cy, direction, color, r=3):
    k = 8
    layer = Image.new('RGBA', (im.width * k, im.height * k), rgba(color, 0))
    turn = {'down': lambda x, y: (x, y), 'up': lambda x, y: (x, -y), 'right': lambda x, y: (y, x), 'left': lambda x, y: (-y, x)}[direction]
    pts = [((cx + a) * k, (cy + b) * k) for a, b in (turn(-r, -r / 2), turn(0, r / 2), turn(r, -r / 2))]
    ImageDraw.Draw(layer).line(pts, fill=rgba(color), width=int(1.5 * k), joint='curve')
    im.alpha_composite(layer.resize(im.size, Image.BOX))


def purple_for_orange(im):
    changed = False
    px = im.load()
    for y in range(im.height):
        for x in range(im.width):
            r, g, b, a = px[x, y]
            h, s, v = colorsys.rgb_to_hsv(r / 255, g / 255, b / 255)
            if a and s > .25 and .01 < h < .14:
                changed = True
                p = [int(c * v / .98) for c in rgb(PURPLE)]
                w = min(1, s * 1.4)
                px[x, y] = tuple(min(255, int(c * w + v * 255 * (1 - w))) for c in p) + (a,)
    return changed


def draw(name, std, kind, opts, inset):
    size, rect, s = std.size, extent(std), Style(**dict(dict(fill=CONTROL), **opts))
    w, h = size
    if kind == 'hue':
        im = std.copy()
        return im if purple_for_orange(im) else None
    if kind == 'tint':
        im = Image.new('RGBA', size, rgba(s.fill))
        im.putalpha(std.getchannel('A'))
        return im
    r = s.radius
    if inset:   # a corner must fit in the part that is not stretched
        margins = [m for m in (inset[0], inset[3], w - inset[2], h - inset[1]) if m >= 0]
        r = min([r] + margins)
    if kind == 'full':
        return box(size, (0, 0, w, h), s, 0)
    if kind == 'box':
        return box(size, rect, s, r)
    if kind == 'combo':
        up = s.mark == 'up'
        im = box(size, rect, s, r)
        chevron(im, rect[2] - 11, (rect[1] + rect[3]) / 2, 'up' if up else 'down', QUIET if up else s.mark)
        return im
    if kind == 'step':
        im = box(size, rect, s, 1)
        chevron(im, (rect[0] + rect[2]) / 2, (rect[1] + rect[3]) / 2, 'up' if '_Up_' in name else 'down', s.mark, 2.5)
        return im
    if kind in ('check', 'radio'):
        on, off = '_On' in name, 'Disabled' in name
        if on:
            st = Style(LINE if off else PURPLE_DOWN if 'Press' in name else PURPLE)
        else:
            st = Style(WINDOW if off else CONTROL if 'Press' in name else FIELD, LINE if off else PURPLE if 'Press' in name else EDGE)
        side = min(rect[2] - rect[0], rect[3] - rect[1])
        x0, y0 = rect[0], rect[1]
        im = box(size, (x0, y0, x0 + side, y0 + side), st, side / 2 if kind == 'radio' else 2)
        if on:
            k = 8
            layer = Image.new('RGBA', (w * k, h * k), rgba(INK, 0))
            d, ink = ImageDraw.Draw(layer), rgba(FAINT if off else INK)
            if kind == 'radio':
                c, q = side / 2, side / 5.5
                d.ellipse([(x0 + c - q) * k, (y0 + c - q) * k, (x0 + c + q) * k, (y0 + c + q) * k], fill=ink)
            else:
                pts = [(x0 + side * a) * k if i == 0 else (y0 + side * a) * k
                       for p in ((.22, .52), (.42, .72), (.78, .28)) for i, a in enumerate(p)]
                d.line(pts, fill=ink, width=int(1.8 * k), joint='curve')
            im.alpha_composite(layer.resize(size, Image.BOX))
        return im
    if kind == 'dot':
        st = Style(LINE if 'Disabled' in name else PURPLE_OVER if 'Press' in name else PURPLE, INK)
        return box(size, (1, 1, w - 1, h - 1), st, (w - 2) / 2)
    if kind == 'track':
        vertical = h > w
        c = (w if vertical else h) // 2
        return box(size, (c - 2, 1, c + 2, h - 1) if vertical else (1, c - 2, w - 1, c + 2), Style(FIELD, LINE), 0)
    if kind == 'arrow':
        opaque, over = 'Opaque' in name, 'Over' in name
        im = box(size, (0, 0, w, h), Style(CONTROL if over else RAISED), 0) if opaque else Image.new('RGBA', size, rgba(QUIET, 0))
        chevron(im, w / 2, h / 2, next(x for x in ('down', 'up', 'left', 'right') if '_' + x in name.lower()), TEXT if over else QUIET, 3.5)
        return im
    if kind == 'tab':
        im = box(size, (0, 0, w, h + 4), s, 3)
        if s.top:
            ImageDraw.Draw(im).rectangle((3, 0, w - 4, 2), fill=rgba(s.top))
        return im
    if kind == 'window':
        im = box(size, (0, 0, w, h), s, r)
        d = ImageDraw.Draw(im)
        d.rectangle((1, 3, w - 2, 24), fill=rgba(s.top))
        d.rectangle((3, 1, w - 4, 2), fill=rgba(s.top))
        d.line((1, 25, w - 2, 25), fill=rgba(s.edge))
        return im
    if kind == 'bar':
        im = Image.new('RGBA', size, rgba(s.fill))
        px = std.load()
        for y in range(h):      # dividing lines stay where they were
            if px[w // 2, y][0] > 45 and px[w // 2, y][3] > 100:
                ImageDraw.Draw(im).line((0, y, w, y), fill=rgba(s.edge))
        ImageDraw.Draw(im).line((0, h - 1, w, h - 1), fill=rgba(s.edge))
        return im
    raise ValueError(kind)


def standard_images():
    for folder in FOLDERS:
        for f in sorted(os.listdir(os.path.join(STD, folder))):
            if f.lower().endswith('.png'):
                yield folder + '/' + f


def write_images():
    scale, count = insets(), 0
    for f in standard_images():
        rule = next(r for r in DRAW if fnmatch.fnmatchcase(f[:-4], r[0]))
        im = rule[1] and draw(f[:-4], Image.open(os.path.join(STD, f)).convert('RGBA'), rule[1], rule[2], scale.get(f))
        if im:
            os.makedirs(os.path.join(TEX, os.path.dirname(f)), exist_ok=True)
            im.save(os.path.join(TEX, f), optimize=True)
            count += 1
    # filled part of a slider, a new name used by xui/en/widgets/slider_bar.xml
    box((104, 6), (1, 1, 103, 5), Style(PURPLE), 0).save(os.path.join(TEX, 'widgets', 'Hoofstorm_SliderFill.png'))
    # name tag: tinted by the viewer, top corners rounded, the line covers the bottom
    box((32, 32), (0, 0, 32, 36), Style('FFFFFF'), 3).save(os.path.join(TEX, 'Hoofstorm_NameTag.png'))
    Image.new('RGBA', (8, 8), rgba('FFFFFF')).save(os.path.join(TEX, 'Hoofstorm_NameTagLine.png'))
    print('%d images' % (count + 3))


# ---------------------------------------------------------------- check

def resolve(colors, name):
    v, seen = colors.get(name), 0
    while v and v[0] == '@' and seen < 10:
        v, seen = colors.get(v[1:]), seen + 1
    try:
        return [float(x) for x in v.replace(',', ' ').split()]
    except (AttributeError, ValueError):
        return None


def contrast(fg, bg):
    def lum(c):
        c = [x / 12.92 if x <= .03928 else ((x + .055) / 1.055) ** 2.4 for x in c]
        return .2126 * c[0] + .7152 * c[1] + .0722 * c[2]
    mixed = [f * fg[3] + b * (1 - fg[3]) for f, b in zip(fg[:3], bg[:3])]
    a, b = sorted((lum(mixed), lum(bg[:3])))
    return (b + .05) / (a + .05)


def check():
    bad = []
    std = read_colors(os.path.join(SKINS, 'default', 'colors.xml'))
    fs = dict(std, **read_colors(os.path.join(SKINS, 'firestorm', 'colors.xml')))
    mine = dict(std, **read_colors(os.path.join(OUT, 'colors.xml')))
    for n in mine:
        if resolve(mine, n) is None and resolve(fs, n) is not None:
            bad.append('colour %s does not resolve' % n)
    for name in COLORS:
        if name not in fs and name not in skin_colors():
            bad.append('unknown colour %s' % name)
    for fg, bg in READABLE:
        c = contrast(resolve(mine, fg), resolve(mine, bg))
        if c < 4.5:
            bad.append('%s on %s: contrast %.1f' % (fg, bg, c))
    for n in sorted(mine):
        c = resolve(mine, n)
        if c and len(c) > 3 and c[3] > 0 and not n.startswith(('ColorPalette', 'Syntax')):
            h, s, _ = colorsys.rgb_to_hsv(*c[:3])
            if s > .3 and .02 < h < .13:
                print('  still orange or brown: %s' % n)
    # the viewer recolours the skin and needs the same base colours
    with open(os.path.join(ROOT, '..', 'llui', 'llskinpalette.cpp'), encoding='utf-8') as f:
        bases = dict(re.findall(r'\{ "(\w+)", 0x(\w{6}),', f.read()))
    if not bases or any(globals().get(n) != c for n, c in bases.items()):
        bad.append('base colours differ from llskinpalette.cpp')
    known = {}
    for skin in ('default', 'hoofstorm'):
        for t in ET.parse(os.path.join(SKINS, skin, 'textures', 'textures.xml')).getroot():
            known[t.get('name')] = t.get('file_name') or t.get('name')
    for n, f in known.items():
        if n.startswith('Hoofstorm') and not os.path.exists(os.path.join(TEX, f)):
            bad.append('missing image %s' % f)
    count = 0
    for folder, _, files in os.walk(TEX):
        for f in files:
            if f.endswith('.png'):
                count += 1
                p = os.path.relpath(os.path.join(folder, f), TEX)
                if os.path.exists(os.path.join(STD, p)):
                    if Image.open(os.path.join(TEX, p)).size != Image.open(os.path.join(STD, p)).size:
                        bad.append('%s: size differs from the standard image' % p)
                elif not f.startswith('Hoofstorm'):
                    bad.append('%s replaces nothing' % p)
    for folder, _, files in os.walk(OUT):
        for f in files:
            if f.endswith('.xml'):
                ET.parse(os.path.join(folder, f))
    print('\n'.join(bad) if bad else 'check: %d colours, %d images, all fine' % (len(mine), count))
    return bool(bad)


# ---------------------------------------------------------------- overview

def overview(path):
    scale = insets()
    mine = dict(read_colors(os.path.join(SKINS, 'default', 'colors.xml')), **read_colors(os.path.join(OUT, 'colors.xml')))

    def col(n):
        return tuple(int(round(v * 255)) for v in resolve(mine, n))

    font = ImageFont.truetype(os.path.join(ROOT, 'fonts', 'DejaVuSans.ttf') if os.path.exists(os.path.join(ROOT, 'fonts', 'DejaVuSans.ttf'))
                              else os.path.join(ROOT, 'fonts', 'LiberationSans-Regular.ttf'), 11)
    page = Image.new('RGBA', (900, 520), rgba('5B6E7A'))

    def put(f, x, y, w=None, h=None):
        p = os.path.join(TEX, f + '.png')
        im = Image.open(p if os.path.exists(p) else os.path.join(STD, f + '.png')).convert('RGBA')
        w, h = w or im.width, h or im.height
        l, t, r, b = scale.get(f + '.png') or (0, im.height, im.width, 0)
        if not (0 <= l < r <= im.width and 0 <= b < t <= im.height):
            l, t, r, b = min(l, im.width // 2), im.height - min(9, im.height // 2), im.width - min(8, im.width // 2), min(b, im.height // 2)
        sx, sy = (0, l, r, im.width), (0, im.height - t, im.height - b, im.height)
        fx = min(1, w / max(1, l + im.width - r))
        fy = min(1, h / max(1, sy[1] + b))
        dx, dy = (0, l * fx, w - (im.width - r) * fx, w), (0, sy[1] * fy, h - b * fy, h)
        for i in range(3):
            for j in range(3):
                src = (sx[i], sy[j], sx[i + 1], sy[j + 1])
                dst = [int(round(v)) for v in (dx[i], dy[j], dx[i + 1], dy[j + 1])]
                if src[2] > src[0] and src[3] > src[1] and dst[2] > dst[0] and dst[3] > dst[1]:
                    page.alpha_composite(im.crop(src).resize((dst[2] - dst[0], dst[3] - dst[1]), Image.BILINEAR), (x + dst[0], y + dst[1]))

    def text(x, y, s, c='LabelTextColor'):
        ImageDraw.Draw(page).text((x, y), s, fill=col(c)[:3], font=font)

    def fill(x, y, w, h, c):
        layer = Image.new('RGBA', (w, h), (col(c) + (255,))[:4])
        page.alpha_composite(layer, (x, y))

    fill(0, 0, 900, 19, 'MenuBarBgColor')
    for i, s in enumerate(('Avatar', 'Comm', 'World', 'Build', 'Content', 'Help')):
        if i == 1:
            fill(54, 0, 46, 19, 'MenuItemHighlightBgColor')
        text(10 + i * 50, 3, s, 'MenuItemEnabledColor')
    put('navbar/NavBar_BG_NoFav_Bevel', 0, 19, 900, 34)
    put('widgets/TextField_Off', 90, 25, 420, 22)
    text(98, 30, 'Hoofstorm Landing (128, 128, 24)', 'TextFgColor')
    put('widgets/TextField_Search_Off', 520, 25, 180, 22)
    text(530, 30, 'Search', 'TextFgTentativeColor')
    for i, n in enumerate(('navbar/Arrow_Left_Off', 'navbar/Arrow_Right_Off', 'navbar/Home_Off')):
        put(n, 10 + i * 24, 28)

    put('windows/Window_Foreground', 20, 70, 270, 330)
    text(30, 76, 'Inventory')
    put('windows/Icon_Minimize_Foreground', 246, 74)
    put('windows/Icon_Close_Foreground', 266, 74)
    put('widgets/TextField_Search_Active', 30, 104, 250, 23)
    text(38, 109, 'boots', 'TextFgColor')
    for i, s in enumerate(('Inventory', 'Recent', 'Worn')):
        put('containers/TabTop_%s_%s' % (('Left', 'Middle', 'Right')[i], 'Off' if i else 'Selected'), 30 + i * 80, 134, 80, 21)
        text(48 + i * 80, 139, s)
    for i, s in enumerate(('Animations', 'Body parts', 'Clothing', 'Landmarks', 'Lost and found', 'Objects')):
        if i == 2:
            fill(30, 162 + i * 20, 235, 19, 'ScrollSelectedBGColor')
        put('widgets/DisclosureArrow_Closed_Off', 32, 163 + i * 20)
        text(52, 165 + i * 20, s, 'ScrollSelectedFGColor' if i == 2 else 'InventoryItemEnabledColor')
    fill(265, 158, 15, 200, 'ScrollbarTrackColor')
    put('widgets/ScrollArrow_Up', 265, 158)
    put('widgets/ScrollThumb_Vert', 265, 175, 14, 90)
    put('widgets/ScrollArrow_Down', 265, 343)
    put('widgets/PushButton_Off', 30, 366, 90, 23)
    text(50, 371, 'New item', 'ButtonLabelColor')

    put('windows/Window_Foreground', 310, 70, 330, 330)
    text(320, 76, 'Preferences')
    put('windows/Icon_Close_Foreground', 616, 74)
    for i, s in enumerate(('General', 'Chat', 'Graphics', 'Sound')):
        put('widgets/SegmentedBtn_Left_' + ('Selected_Over' if i == 2 else 'Disabled'), 320, 106 + i * 24, 90, 23)
        text(328, 111 + i * 24, s)
    y = 106
    for n, s in (('Checkbox_On', 'Shadows'), ('Checkbox_Off', 'Sun rays'), ('Checkbox_On_Disabled', 'Not available'),
                 ('RadioButton_On', 'Vulkan'), ('RadioButton_Off', 'OpenGL')):
        put('widgets/' + n, 424, y)
        text(444, y, s, 'LabelDisabledColor' if 'Disabled' in n else 'LabelTextColor')
        y += 20
    put('widgets/SliderTrack_Horiz', 424, 214, 150, 6)
    put('widgets/Hoofstorm_SliderFill', 424, 214, 90, 6)
    put('widgets/SliderThumb_Off', 507, 210)
    put('widgets/TextField_Off', 582, 206, 34, 22)
    text(588, 211, '0.60', 'TextFgColor')
    put('widgets/Stepper_Up_Off', 616, 206)
    put('widgets/Stepper_Down_Off', 616, 217)
    put('widgets/DropDown_Off', 424, 236, 150, 23)
    text(432, 241, 'High', 'ButtonLabelColor')
    put('widgets/ComboButton_Off', 580, 236)
    put('widgets/ProgressTrack', 424, 268, 192, 14)
    put('widgets/ProgressBar', 424, 268, 120, 14)
    text(424, 290, 'A link in text', 'HTMLLinkColor')
    text(520, 290, 'Highlighted label', 'EmphasisColor')
    put('widgets/TextField_Disabled', 424, 308, 192, 22)
    text(432, 313, 'Read only', 'TextFgReadOnlyColor')
    for i, (n, s) in enumerate((('Off', 'Normal'), ('Over', 'Hover'), ('Press', 'Pressed'), ('Selected', 'On'), ('Disabled', 'Disabled'))):
        put('widgets/PushButton_' + n, 320 + i * 62, 366, 60, 23)
        text(328 + i * 62, 371, s, 'ButtonLabelDisabledColor' if n == 'Disabled' else 'ButtonLabelColor')

    put('windows/Window_Background', 660, 70, 220, 180)
    text(670, 76, 'Nearby chat (not in front)')
    fill(668, 100, 204, 110, 'FSChatHistoryBackground')
    text(674, 106, 'Rowan:', 'ChatNameColor')
    text(716, 106, 'set starts in five', 'UserChatColor')
    text(674, 124, 'Sign: welcome', 'ObjectChatColor')
    text(674, 142, 'System message', 'SystemChatColor')
    put('widgets/TextField_Off', 668, 218, 204, 23)
    text(676, 223, 'To nearby chat', 'TextFgTentativeColor')
    fill(660, 266, 130, 84, 'MenuPopupBgColor')
    fill(660, 288, 130, 20, 'MenuItemHighlightBgColor')
    for i, (s, c) in enumerate((('Wear', 'MenuItemEnabledColor'), ('Edit', 'MenuItemHighlightFgColor'), ('Detach', 'MenuItemDisabledColor'), ('Properties', 'MenuItemEnabledColor'))):
        text(670, 271 + i * 20, s, c)
    put('widgets/Tooltip', 800, 266, 80, 20)
    text(806, 270, 'A tooltip', 'ToolTipTextColor')
    put('windows/Toast_Background', 660, 360, 220, 44)
    text(670, 374, 'Juniper is online', 'NotifyTextColor')
    fill(0, 490, 900, 30, 'DkGray')
    for i, n in enumerate(('chat', 'avatars', 'build', 'appearance', 'compass', 'destinations')):
        if i == 1:
            put('containers/Toolbar_Middle_Selected', 300 + i * 40, 493, 36, 25)
        put('toolbar_icons/' + n, 309 + i * 40, 496)
    page.convert('RGB').save(path)


if __name__ == '__main__':
    mode = sys.argv[1] if len(sys.argv) > 1 else 'build'
    if mode == 'overview':
        overview(sys.argv[2])
    else:
        if mode == 'build':
            write_colors()
            write_images()
        sys.exit(check())
