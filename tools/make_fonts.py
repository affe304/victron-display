#!/usr/bin/env python3
"""Inter (SIL OFL) -> VLW smooth fonts for LovyanGFX -> firmware/src/fonts.h
   pip install freetype-py ; python3 tools/make_fonts.py"""
import os, struct, freetype
D = os.path.dirname(os.path.abspath(__file__))
INTER = os.environ.get("INTER_DIR", "/usr/share/fonts/opentype/inter")
TEXT = "".join(chr(c) for c in range(0x20, 0x7F)) + "ÅÄÖåäöéÉüÜ°–−·→←↑↓‹›…"
NUM = "0123456789,.−-–%"
FONTS = [  # name, file, pixel size, characters. Light figures and calm weights, as in the design
    ("FONT_T", "Inter-Regular.otf", 13, TEXT),        # labels and small lines in the cards
    ("FONT_TB", "Inter-SemiBold.otf", 13, TEXT),      # charging, discharging
    ("FONT_S", "Inter-Regular.otf", 15, TEXT),        # rows, tabs
    ("FONT_SM", "Inter-Medium.otf", 15, TEXT),        # buttons, device names
    ("FONT_SB", "Inter-SemiBold.otf", 15, TEXT),      # the tab that is open
    ("FONT_H2", "Inter-SemiBold.otf", 18, TEXT),      # page titles
    ("FONT_R", "Inter-Regular.otf", 20, TEXT),        # the values on a device's page
    ("FONT_M", "Inter-Medium.otf", 21, TEXT),         # messages, keys
    ("FONT_L", "InterDisplay-Regular.otf", 34, TEXT), # the hex keys, the update's title
    ("FONT_V", "InterDisplay-Light.otf", 32, TEXT),   # values in the cards: 42,1 A, Off
    ("FONT_B", "InterDisplay-Light.otf", 44, NUM + "WAVkh"),  # the state of charge, solar power
    ("FONT_X", "Inter-Bold.otf", 30, "Spruce Hill"),           # the start screen
]

def vlw(path, px, chars):
    f = freetype.Face(path)
    f.set_pixel_sizes(0, px)
    asc, desc = f.size.ascender >> 6, -(f.size.descender >> 6)
    recs, bms = [], []
    for ch in sorted(set(chars), key=ord):
        if f.get_char_index(ch) == 0 and ch != " ":
            raise SystemExit(f"{path} saknar {ch!r}")
        f.load_char(ch, freetype.FT_LOAD_RENDER | freetype.FT_LOAD_TARGET_NORMAL)
        g = f.glyph; b = g.bitmap
        w, h = b.width, b.rows
        data = bytes(b.buffer[r * b.pitch + c] for r in range(h) for c in range(w))
        adv = (g.advance.x + 32) >> 6
        assert w < 256 and adv < 256, ch
        recs.append(struct.pack(">7i", ord(ch), h, w, adv, g.bitmap_top, g.bitmap_left, 0))
        bms.append(data)
    head = struct.pack(">6i", len(recs), 11, px, 0, asc, desc)
    return head + b"".join(recs) + b"".join(bms)

out = ["// Gjord av tools/make_fonts.py av Inter (SIL Open Font License). Ändra inte för hand.",
       "#pragma once", "#include <Arduino.h>"]
for name, file, px, chars in FONTS:
    d = vlw(os.path.join(INTER, file), px, chars)
    rows = ",\n".join("  " + ",".join(str(x) for x in d[i:i + 32]) for i in range(0, len(d), 32))
    out += [f"static const uint8_t {name}[] PROGMEM = {{\n{rows}}};", f"static const uint32_t {name}_LEN = {len(d)};"]
    print(name, px, len(d), "byte")
open(os.path.join(D, "../firmware/src/fonts.h"), "w").write("\n".join(out) + "\n")
