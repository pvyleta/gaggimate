#!/usr/bin/env python3
"""Generates the drinks screens' font and icons into fork/ui-wide/drinks/assets/ (#384). Run it after changing an icon.

    python fork/ui-wide/drinks/tools/gen_assets.py

Needs Node (npx), Python with Playwright and Pillow, clang-format 20.1.8, and network access to GitHub and npm. The icons are the mocks' line
drawings (project files wide-display/drinks/src/gen_v2.py), drawn white and kept as 8-bit alpha so LVGL can recolour them.
The fonts are Montserrat (SIL Open Font License 1.1, assets/OFL-Montserrat.txt).
"""

import io
import os
import subprocess
import sys
import tempfile
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "assets")
FONT_BASE = "https://raw.githubusercontent.com/JulietaUla/Montserrat/555facfb2a18c72c3c0380f0d9c0f060453a9058/fonts/ttf/"
# (name, weight, size, ranges): the warm-up number has digits and the degree sign, the shot's weight digits and the
# decimal point; the text fonts add the degree sign and
# the middle dot to ASCII, which LVGL's built-in Montserrat lacks; the value font has what a temperature or weight needs.
FONTS = [
    ("drinks_font_number_190", "Bold", 190, "0x30-0x39,0xB0"),
    ("drinks_font_number_96", "Bold", 96, "0x20,0x2E,0x30-0x3A,0x41,0x4D,0x50"),
    ("drinks_font_clock_140", "SemiBold", 140, "0x20,0x30-0x3A,0x41,0x4D,0x50"),
    ("drinks_font_value_34", "SemiBold", 34, "0x20,0x2E,0x30-0x3A,0x43,0x67,0xB0"),
    ("drinks_font_value_28", "SemiBold", 28, "0x20,0x2E,0x30-0x3A,0x43,0x67,0x73,0xB0"),
    ("drinks_font_title_34", "Bold", 34, "0x20-0x7E"),  # a fault's name on standby
    ("drinks_font_text_24", "SemiBold", 24, "0x20-0x7E,0xB0,0xB7"),
    ("drinks_font_text_21", "SemiBold", 21, "0x20-0x7E,0xB0,0xB7"),
    ("drinks_font_text_20", "SemiBold", 20, "0x20-0x7E,0xB0,0xB7"),
    ("drinks_font_text_16", "SemiBold", 16, "0x20-0x7E,0xB0,0xB7"),
    ("drinks_font_text_14", "Medium", 14, "0x20-0x7E,0xB0,0xB7"),
]

ICON_PX = 62
ICONS = {
    "espresso": '<path d="M14 20 h18 v6 a9 9 0 0 1 -18 0 Z"/><path d="M32 22 h2.5 a3.5 3.5 0 0 1 0 7 h-3"/>'
                '<path d="M12 39 h22"/>',
    "cup": '<path d="M12 15 h22 v12 a11 11 0 0 1 -22 0 Z"/><path d="M34 19 h2.5 a4.5 4.5 0 0 1 0 9 h-3.5"/>',
    "lungo": '<path d="M15 9 h18 l-2 30 h-14 Z"/><path d="M16 20 h16"/>',
    "latte": '<path d="M14 7 h20 l-2.5 34 h-15 Z"/><path d="M15 17 h18 M16 27 h16"/>',
    "cappuccino": '<path d="M9 22 h28 a14 14 0 0 1 -28 0 Z"/><path d="M13 22 a10 7 0 0 1 20 0"/>',
    "cortado": '<path d="M15 16 h18 l-2 22 h-14 Z"/><path d="M16 26 h16"/>',
    "mug": '<rect x="11" y="12" width="22" height="26" rx="4"/><path d="M33 18 h3 a5 5 0 0 1 0 10 h-3"/>',
    "takeaway": '<path d="M14 14 h20 l-2.5 27 h-15 Z"/><path d="M12 14 h24 M16 14 l1 -6 h14 l1 6"/>',
    "americano": '<path d="M12 18 h22 v9 a11 11 0 0 1 -22 0 Z"/><path d="M23 4 c-3 4 -3 6 0 8 c3 -2 3 -4 0 -8 Z"/>',
    "bean": '<ellipse cx="24" cy="24" rx="11" ry="16" transform="rotate(30 24 24)"/><path d="M19 12 c8 6 2 18 10 24"/>',
}
# Steam: a cloud over three jets, thick enough to read on the badge.
PUFF_PX = 26
PUFF_BUTTON_PX = 52  # the Steam button's; LVGL 8 cannot zoom an alpha-only image
SNOW_PX = 40  # cooling the boiler (#470): on Cool, black on cream, and on the cooling screen


def snow_svg(px):
    # Three bars through the middle, a small V near each end.
    import math
    paths = []
    for k in range(3):
        a = math.radians(90 + 60 * k)
        dx, dy = math.cos(a), math.sin(a)
        paths.append(f"M{12 - 9.5 * dx:.2f} {12 - 9.5 * dy:.2f} L{12 + 9.5 * dx:.2f} {12 + 9.5 * dy:.2f}")
        for sgn in (1, -1):
            ex, ey = 12 + sgn * 5 * dx, 12 + sgn * 5 * dy  # where the V meets the bar, opening outwards
            for side in (1, -1):
                b = a + (0 if sgn > 0 else math.pi) + side * math.radians(45)
                paths.append(f"M{ex:.2f} {ey:.2f} L{ex + 4 * math.cos(b):.2f} {ey + 4 * math.sin(b):.2f}")
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{px}" height="{px}" viewBox="0 0 24 24" fill="none" '
            f'stroke="#fff" stroke-width="2.2" stroke-linecap="round"><path d="{" ".join(paths)}"/></svg>')


def puff_svg(px):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{px}" height="{px}" viewBox="0 0 24 24" fill="none" '
            'stroke="#fff" stroke-linecap="round" stroke-linejoin="round"><path stroke-width="2.5" d="M5.2 12.6 '
            'a3.4 3.4 0 0 1 1.2-6.2 a5.2 5.2 0 0 1 9.8-1.2 a3.7 3.7 0 0 1 2.8 7.4"/><path stroke-width="2.3" '
            'd="M8.6 16 l-0.9 3.6 M12 16 v4 M15.4 16 l0.9 3.6"/></svg>')


def icon_svg(body, px):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{px}" height="{px}" viewBox="0 0 48 48" fill="none" '
            f'stroke="#fff" stroke-width="3" stroke-linecap="round" stroke-linejoin="round">{body}</svg>')


def alpha_of(page, svg, w, h):
    page.set_content(f'<html><body style="margin:0;background:transparent"><div id="i" style="width:{w}px;height:{h}px">'
                     f'{svg}</div></body></html>')
    png = page.locator("#i").screenshot(omit_background=True)
    from PIL import Image
    return Image.open(io.BytesIO(png)).convert("RGBA").split()[3]


def c_image(name, alpha):
    w, h = alpha.size
    data = alpha.tobytes()
    rows = ",\n".join("    " + ", ".join(f"0x{b:02x}" for b in data[i:i + 24]) for i in range(0, len(data), 24))
    return (f"static const uint8_t {name}_map[] = {{\n{rows}\n}};\n"
            f"const lv_img_dsc_t {name} = {{\n    .header = {{.cf = LV_IMG_CF_ALPHA_8BIT, .always_zero = 0, .reserved = 0, "
            f".w = {w}, .h = {h}}},\n    .data_size = {len(data)},\n    .data = {name}_map,\n}};\n")


def icons():
    from playwright.sync_api import sync_playwright
    chrome = os.environ.get("CHROME")
    out = ["// Generated by fork/ui-wide/drinks/tools/gen_assets.py: the drinks' icons, white, as 8-bit alpha.",
           "#include <lvgl.h>", ""]
    with sync_playwright() as p:
        browser = p.chromium.launch(**({"executable_path": chrome} if chrome else {}))
        page = browser.new_page(device_scale_factor=1)
        for name, body in ICONS.items():
            out.append(c_image(f"drinks_icon_{name}", alpha_of(page, icon_svg(body, ICON_PX), ICON_PX, ICON_PX)))
        out.append(c_image("drinks_icon_puff", alpha_of(page, puff_svg(PUFF_PX), PUFF_PX, PUFF_PX)))
        out.append(c_image("drinks_icon_puff_button", alpha_of(page, puff_svg(PUFF_BUTTON_PX), PUFF_BUTTON_PX,
                                                               PUFF_BUTTON_PX)))
        out.append(c_image("drinks_icon_snow", alpha_of(page, snow_svg(SNOW_PX), SNOW_PX, SNOW_PX)))
        browser.close()
    with open(os.path.join(ASSETS, "drinks_icons.c"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out))


def fonts():
    with tempfile.TemporaryDirectory() as tmp:
        for name, weight, size, ranges in FONTS:
            ttf = f"Montserrat-{weight}.ttf"
            if not os.path.exists(os.path.join(tmp, ttf)):
                urllib.request.urlretrieve(FONT_BASE + ttf, os.path.join(tmp, ttf))
            subprocess.run(["npx", "-y", "lv_font_conv@1.5.3", "--font", ttf, "-r", ranges, "--size", str(size), "--bpp",
                            "4", "--format", "lvgl", "--no-compress", "--lv-include", "lvgl.h", "--lv-font-name", name,
                            "-o", f"{name}.c"], cwd=tmp, check=True, shell=sys.platform == "win32")
            with open(os.path.join(tmp, f"{name}.c"), encoding="utf-8") as src:
                text = src.read()
            with open(os.path.join(ASSETS, f"{name}.c"), "w", encoding="utf-8", newline="\n") as dst:
                dst.write(text)


if __name__ == "__main__":
    os.makedirs(ASSETS, exist_ok=True)
    fonts()
    icons()
    # Formatted like the rest, so that the CI's check of changed lines passes (AGENTS.md, hard rule 8).
    subprocess.run(["clang-format", "-i"] + [os.path.join(ASSETS, f) for f in os.listdir(ASSETS) if f.endswith(".c")],
                   check=True)
    print("gen_assets.py: wrote", ASSETS)
