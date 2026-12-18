#!/usr/bin/env python3
"""Generates kit/fonts.h, fonts_shop.h and icons.h: the anti-aliased fonts and icons of Duma
(the same renderer as Pusk's, with Duma's icons added).

Text is Noto Sans, icons are Material Symbols Rounded; both are rendered here into the VLW
format that LovyanGFX draws (one byte of coverage per pixel). Run it again after changing the
sizes or the icon list below; it needs Pillow with raqm (icons are looked up by ligature name).
"""
import os
import struct
import sys

from PIL import ImageFont

NOTO = "/usr/share/fonts/noto/NotoSans-%s.ttf"
SYMBOLS = "/usr/share/fonts/ttf-material-symbols-variable/MaterialSymbolsRounded[FILL,GRAD,opsz,wght].ttf"
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "kit", "fonts.h")

ASCII = "".join(chr(c) for c in range(0x20, 0x7F))
CYR = "".join(chr(c) for c in range(0x410, 0x450)) + "Ёё"
PUNCT = "«»–—…·•№×"
TEXT = ASCII + CYR + PUNCT

# name, weight, pixel size, characters
FONTS = [
    ("small", "Medium", 12, TEXT),
    ("body", "Medium", 14, TEXT),
    ("title", "Bold", 16, TEXT),
    ("big", "Bold", 30, "0123456789%"),
]

# Icons: C++ name, Material Symbols name. Each icon font maps them to 'A', 'B', ...
ICONS = [
    ("BOLT", "bolt"),
    ("SD", "sd_card"),
    ("PIN", "keep"),
    ("WARN", "warning"),
    ("ERROR", "error"),
    ("INFO", "info"),
    ("PLAY", "play_arrow"),
    ("DELETE", "delete"),
    ("REMOVE", "do_not_disturb_on"),
    ("DOWNLOAD", "download"),
    ("SETTINGS", "settings"),
    ("HELP", "help"),
    ("CHECK", "check_circle"),
    ("UP", "keyboard_arrow_up"),
    ("DOWN", "keyboard_arrow_down"),
    ("LEFT", "chevron_left"),
    ("RIGHT", "chevron_right"),
    ("BRIGHT", "light_mode"),
    ("SORT", "sort"),
    ("TIMER", "timer"),
    ("SLEEP", "bedtime"),
    ("PALETTE", "palette"),
    ("USB", "usb"),
    ("REFRESH", "refresh"),
    ("MEMORY", "memory"),
    ("NO_SD", "sd_card_alert"),
    ("ROCKET", "rocket_launch"),
    ("UNPIN", "keep_off"),
    ("SHOP", "storefront"),
]

# A second pair of icon fonts (fonts_shop.h, from Pusk's shop), mapped to 'a', 'b', ...
ICONS2 = [
    ("WIFI", "wifi"),
    ("WIFI2", "wifi_2_bar"),
    ("WIFI1", "wifi_1_bar"),
    ("WIFI_OFF", "wifi_off"),
    ("LOCK", "lock"),
    ("SEARCH", "search"),
    ("PERSON", "person"),
    ("UPDATE", "arrow_circle_up"),
    ("EYE", "visibility"),
    ("EYE_OFF", "visibility_off"),
    ("SHIFT", "shift"),
    ("CAPS", "shift_lock"),
    ("HISTORY", "history"),
    ("FILTER", "filter_list"),
    ("CLOUD_OFF", "cloud_off"),
    ("EXIT", "logout"),
    ("SYNC", "sync"),
    ("DONE", "check"),
    ("STORE", "storefront"),
    ("KEY", "key"),
    # Duma's own (after the shop's, so the codes above stay)
    ("VOLUME", "volume_up"),
    ("VOICE", "record_voice_over"),
    ("SPEED", "speed"),
    ("NEW_CHAT", "add_comment"),
    ("KEYBOARD", "keyboard"),
    ("MIC", "mic"),
    ("STOP", "stop_circle"),
    ("PHONE", "smartphone"),
    ("CLOUD", "cloud"),
    ("TRANSLATE", "translate"),
]
# name, pixel size, icons to include (None: all)
ICON_FONTS = [
    ("icon", 16, None),
    ("iconbig", 30, ["WARN", "ERROR", "INFO", "DELETE", "REMOVE", "CHECK", "USB", "NO_SD", "ROCKET", "SD"]),
]
ICON_FONTS2 = [
    ("icon2", 16, None),
    ("iconbig2", 30, ["WIFI", "WIFI_OFF", "SEARCH", "CLOUD_OFF", "STORE", "LOCK", "SYNC", "PHONE", "KEY"]),
]


def vlw(glyphs, size, ascent, descent):
    """glyphs: list of (codepoint, width, height, advance, top above baseline, left, bytes)."""
    glyphs = sorted(glyphs)
    out = struct.pack(">6i", len(glyphs), 11, size, 0, ascent, descent)
    for cp, w, h, adv, dy, dx, _ in glyphs:
        out += struct.pack(">7i", cp, h, w, adv, dy, dx, 0)
    for g in glyphs:
        out += g[6]
    return out


def text_font(weight, size, chars):
    f = ImageFont.truetype(NOTO % weight, size, layout_engine=ImageFont.Layout.BASIC)
    ascent, _ = f.getmetrics()
    glyphs = []
    for ch in chars:
        mask, (ox, oy) = f.getmask2(ch, mode="L")
        w, h = mask.size
        adv = int(round(f.getlength(ch)))
        if w == 0 or h == 0:
            glyphs.append((ord(ch), 0, 0, adv, 0, 0, b""))
            continue
        glyphs.append((ord(ch), w, h, adv, ascent - oy, ox, bytes(mask)))
    cap = max(g[4] for g in glyphs if chr(g[0]) in "HEX0")
    desc = max([g[2] - g[4] for g in glyphs if chr(g[0]) in "pqgу"], default=0)
    top = max(g[4] for g in glyphs)
    return vlw(glyphs, size, cap, desc), {"cap": cap, "top": top}


def icon_font(size, only, icons=None, first="A"):
    icons = icons or ICONS
    f = ImageFont.truetype(SYMBOLS, size, layout_engine=ImageFont.Layout.RAQM)
    vals = []
    for a in f.get_variation_axes():
        name = a["name"].decode() if isinstance(a["name"], bytes) else a["name"]
        low = name.lower()
        if low.startswith("fill"):
            vals.append(1)
        elif low.startswith("weight"):
            vals.append(500 if size < 24 else 400)
        elif low.startswith("optical"):
            vals.append(max(a["minimum"], min(a["maximum"], size)))
        else:
            vals.append(a["default"])
    f.set_variation_by_axes(vals)
    glyphs = []
    for i, (cname, name) in enumerate(icons):
        if only and cname not in only:
            continue
        mask, (ox, oy) = f.getmask2(name, mode="L", features=["liga"])
        w, h = mask.size
        if w > size * 1.3 or w == 0:
            sys.exit(f"icon '{name}' did not resolve to one glyph (width {w})")
        # An icon sits in a size x size cell; the cell hangs below the font's ascender line.
        top = oy - (f.getmetrics()[0] - size)
        glyphs.append((ord(first) + i, w, h, size, size - top, ox, bytes(mask)))
    return vlw(glyphs, size, size, 0)


def c_array(name, data):
    lines = [f"static const uint8_t font_{name}[] PROGMEM = {{"]
    for i in range(0, len(data), 24):
        lines.append("  " + ",".join(str(b) for b in data[i:i + 24]) + ",")
    lines.append("};")
    return "\n".join(lines)


def main():
    parts = [
        "// Generated by tools/mkfonts.py (Noto Sans, Material Symbols Rounded; both SIL OFL). Do not edit.",
        "#pragma once",
        "#include <stdint.h>",
        "#ifndef PROGMEM",
        "#define PROGMEM",
        "#endif",
        "",
    ]
    total = 0
    for name, weight, size, chars in FONTS:
        data, m = text_font(weight, size, chars)
        total += len(data)
        parts.append(f"// {name}: Noto Sans {weight} {size} px, {len(data)} bytes")
        parts.append(f"static const int FONT_{name.upper()}_CAP = {m['cap']};  // height of capital letters")
        parts.append(f"static const int FONT_{name.upper()}_TOP = {m['top']};  // tallest glyph above the baseline")
        parts.append(c_array(name, data))
        parts.append("")
    for name, size, only in ICON_FONTS:
        data = icon_font(size, only)
        total += len(data)
        parts.append(f"// {name}: Material Symbols Rounded {size} px, {len(data)} bytes")
        parts.append(c_array(name, data))
        parts.append("")
    open(OUT, "w").write("\n".join(parts) + "\n")

    shop = parts[:7]
    for name, size, only in ICON_FONTS2:
        data = icon_font(size, only, ICONS2, "a")
        total += len(data)
        shop.append(f"// {name}: Material Symbols Rounded {size} px, {len(data)} bytes")
        shop.append(c_array(name, data))
        shop.append("")
    open(os.path.join(os.path.dirname(OUT), "fonts_shop.h"), "w").write("\n".join(shop) + "\n")

    icons = [
        "// Generated by tools/mkfonts.py. Icons of the icon fonts: one character each.",
        "#pragma once",
        "namespace kit {",
    ]
    for i, (cname, name) in enumerate(ICONS):
        icons.append(f"static const char IC_{cname} = {ord('A') + i};  // {name}")
    for i, (cname, name) in enumerate(ICONS2):
        icons.append(f"static const char IC_{cname} = {ord('a') + i};  // {name} (shop)")
    icons.append("}  // namespace kit")
    open(os.path.join(os.path.dirname(OUT), "icons.h"), "w").write("\n".join(icons) + "\n")
    print(f"{os.path.normpath(OUT)}: {total} bytes of font data")


if __name__ == "__main__":
    main()
