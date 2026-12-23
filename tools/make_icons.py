#!/usr/bin/env python3
"""The icons and the overview's flow lines as alpha masks -> firmware/src/icons.h
   Drawn with cairo from the same SVG as the design, so they look the same.
   pip install cairosvg pillow ; python3 tools/make_icons.py"""
import io, math, os
import cairosvg
from PIL import Image
D = os.path.dirname(os.path.abspath(__file__))

def alpha(svg, w, h):
    png = cairosvg.svg2png(bytestring=svg.encode(), output_width=w, output_height=h)
    im = Image.open(io.BytesIO(png)).convert("RGBA")
    return bytes(im.getchannel("A").tobytes())

def icon(body, px, view=24, cap="round"):
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{px}" height="{px}" viewBox="0 0 {view} {view}" '
           f'fill="none" stroke="#000" stroke-width="2" stroke-linecap="{cap}" stroke-linejoin="round">{body}</svg>')
    return px, px, alpha(svg, px, px)

BOLT = '<path d="M13 3L5 14h6l-1 7 8-11h-6z"/>'
SUN = '<circle cx="12" cy="12" r="4"/><path d="M12 2v3M12 19v3M2 12h3M19 12h3M5 5l2 2M17 17l2 2M5 19l2-2M17 7l2-2"/>'
BATT = '<rect x="7" y="4" width="10" height="17" rx="1.5"/><path d="M10 2h4"/>'
BULB = ('<path d="M9 18h6M10 21h4"/><path d="M12 3a6 6 0 0 0-3.5 10.9c.6.5 1 1.2 1 2.1h5c0-.9.4-1.6 '
        '1-2.1A6 6 0 0 0 12 3z"/>')
FLOW = '<path d="M4 6h5v5H4zM15 13h5v5h-5zM4 15h5v3H4z"/><path d="M9 8.5c3 0 3 7 6 7"/>'
CHART = '<path d="M3 20h18M6 16v-5M11 16V7M16 16v-8M21 16v-3"/>'
MENU = '<path d="M4 7h16M4 12h16M4 17h16"/>'
UP = '<path d="M2 8l4-4 4 4"/>'
DOWN = '<path d="M2 4l4 4 4-4"/>'
GEAR = ('<circle cx="12" cy="12" r="3"/><path d="M12 2v3M12 19v3M2 12h3M19 12h3M4.9 4.9l2.1 2.1M17 17l2.1 2.1'
        'M4.9 19.1L7 17M17 7l2.1-2.1"/>')
WIFI = '<path d="M2 9a15 15 0 0 1 20 0M5.5 12.5a10 10 0 0 1 13 0M9 16a5 5 0 0 1 6 0"/><circle cx="12" cy="19.5" r="1" fill="#000"/>'
SPEAKER = '<path d="M4 9h4l5-4v14l-5-4H4z"/><path d="M16.5 9a4.5 4.5 0 0 1 0 6M19 6.5a8 8 0 0 1 0 11"/>'
PLUG = '<path d="M9 2v5M15 2v5M6 7h12v4a6 6 0 0 1-12 0zM12 17v5"/>'
LOGO = ('<svg xmlns="http://www.w3.org/2000/svg" width="52" height="52" viewBox="0 0 52 52">'
        '<rect x="4" y="10" width="40" height="34" rx="7" fill="none" stroke="#000" stroke-width="4"/>'
        '<rect x="44" y="20" width="5" height="14" rx="2" fill="#000"/>'
        '<path d="M26 16l-8 13h7l-2 10 9-14h-7z" fill="#000"/></svg>')

ICONS = [  # name, (w, h, alpha)
    ("BOLT14", icon(BOLT, 14, cap="butt")), ("SUN14", icon(SUN, 14, cap="butt")), ("BATT14", icon(BATT, 14, cap="butt")),
    ("BULB14", icon(BULB, 14)), ("FLOW15", icon(FLOW, 15)), ("SUN15", icon(SUN, 15)), ("CHART15", icon(CHART, 15)),
    ("MENU15", icon(MENU, 15)), ("UP12", icon(UP, 12, 12, "butt")), ("DOWN12", icon(DOWN, 12, 12, "butt")),
    ("WIFI14", icon(WIFI, 14)), ("SPEAKER16", icon(SPEAKER, 16)), ("PLUG14", icon(PLUG, 14)), ("LOGO52", (52, 52, alpha(LOGO, 52, 52))),
]

# The overview's lines between the cards (480 x 268, as in the design). Each one is drawn only in
# its gap between two cards, so it is a mask for that gap, with its end dots; the dot running along
# it takes its places from a table, evenly spaced along the line.
PATHS = [  # name, rect x, y, w, h (the gap), the line as SVG, its cubic or straight points
    ("ENGINE", (140, 62, 52, 146), "M140 70 C168 70 162 104 192 104", [(140, 70), (168, 70), (162, 104), (192, 104)]),
    ("SOLAR", (140, 62, 52, 146), "M140 198 C168 198 162 170 192 170", [(140, 198), (168, 198), (162, 170), (192, 170)]),
    ("MID", (140, 128, 52, 13), "M140 134 H192", [(140, 134), (157, 134), (175, 134), (192, 134)]),  # one source
    # three sources (engine, sun, shore power): smaller cards centred at y 46, 134 and 222
    ("T3A", (140, 38, 52, 194), "M140 46 C168 46 162 100 192 100", [(140, 46), (168, 46), (162, 100), (192, 100)]),
    ("T3B", (140, 38, 52, 194), "M140 134 H192", [(140, 134), (157, 134), (175, 134), (192, 134)]),
    ("T3C", (140, 38, 52, 194), "M140 222 C168 222 162 168 192 168", [(140, 222), (168, 222), (162, 168), (192, 168)]),
    ("LOADS", (324, 128, 42, 13), "M324 134 H366", [(324, 134), (338, 134), (352, 134), (366, 134)]),
]
STEPS = 48

def flow_mask(rect, d, pts):
    x, y, w, h = rect
    (x0, y0), _, _, (x3, y3) = pts
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="480" height="268" viewBox="0 0 480 268">'
           f'<path d="{d}" fill="none" stroke="#000" stroke-width="2"/>'
           f'<circle cx="{x0}" cy="{y0}" r="3.5" fill="#000"/><circle cx="{x3}" cy="{y3}" r="3.5" fill="#000"/></svg>')
    a = alpha(svg, 480, 268)
    return bytes(a[(y + r) * 480 + x + c] for r in range(h) for c in range(w))

def along(pts):
    def at(t):
        (ax, ay), (bx, by), (cx, cy), (dx, dy) = pts
        u = 1 - t
        return (u**3 * ax + 3 * u * u * t * bx + 3 * u * t * t * cx + t**3 * dx,
                u**3 * ay + 3 * u * u * t * by + 3 * u * t * t * cy + t**3 * dy)
    fine = [at(i / 2000) for i in range(2001)]
    acc = [0.0]
    for p, q in zip(fine, fine[1:]):
        acc.append(acc[-1] + math.dist(p, q))
    out, k = [], 0
    for i in range(STEPS):
        s = acc[-1] * i / STEPS
        while acc[k + 1] < s: k += 1
        out.append(fine[k])
    return out

def arr(name, data):
    rows = ",\n".join("  " + ",".join(str(b) for b in data[i:i + 32]) for i in range(0, len(data), 32))
    return f"static const uint8_t {name}[] = {{\n{rows}}};"

out = ["// Made by tools/make_icons.py from the design's SVG. Do not edit by hand.", "#pragma once",
       "#include <stdint.h>", "", "struct Mask { uint16_t w, h; const uint8_t* a; };  // 0..255: how much is covered", ""]
for name, (w, h, a) in ICONS:
    out += [arr(f"ICON_{name}_A", a), f"static const Mask ICON_{name}{{{w}, {h}, ICON_{name}_A}};"]
out += ["", f"constexpr int FLOW_STEPS = {STEPS};",
        "struct Flow { int16_t x, y, w, h; const uint8_t* a; int16_t p[FLOW_STEPS][2]; };  // p: x, y in 1/16 px"]
for name, rect, d, pts in PATHS:
    out.append(arr(f"FLOW_{name}_A", flow_mask(rect, d, pts)))
    ps = ", ".join(f"{{{round(px * 16)}, {round(py * 16)}}}" for px, py in along(pts))
    out.append(f"static const Flow FLOW_{name}{{{rect[0]}, {rect[1]}, {rect[2]}, {rect[3]}, FLOW_{name}_A, {{{ps}}}}};")
open(os.path.join(D, "../firmware/src/icons.h"), "w").write("\n".join(out) + "\n")
print("icons.h:", sum(len(a) for _, (_, _, a) in ICONS) + 2 * 52 * 146 + 42 * 13, "byte")
