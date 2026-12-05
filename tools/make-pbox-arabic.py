#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# PBOX-NOW, 2026-12-05. Build-time shaping of fixed Arabic UI labels.
# Glyph/font notices: assets/licenses/pbox-branding/DejaVu-COPYRIGHT.txt.
"""Generate fixed, correctly-shaped Arabic coverage masks for the native UI.

This is partial static-label support, not dynamic Arabic input/search or full RTL.
The PS4 renderer consumes coverage masks and needs no shaping library at runtime.
Requires Pillow built with RAQM. The unmodified source font and notices are kept
in the source tree to make the generated file reproducible.
"""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont, features

ROOT = Path(__file__).resolve().parents[1]
LABELS = [
    ("pboxArabicSlogan", "العب بلا حدود", 30),
    ("pboxArabicLibrary", "مكتبتي", 28),
    ("pboxArabicRecent", "ألعابك الأخيرة", 28),
    ("pboxArabicGames", "الألعاب", 28),
    ("pboxArabicDetails", "تفاصيل اللعبة", 25),
]


def main():
    if not features.check("raqm"):
        raise SystemExit("Pillow requires RAQM to shape Arabic correctly; do not export disconnected glyphs.")
    font_path = ROOT / "assets/branding-fonts/DejaVuSans-Bold.ttf"
    lines = ["// Generated PBOX-NOW fixed Arabic labels, 2026-12-05.",
             "// Font license: assets/licenses/pbox-branding/DejaVu-COPYRIGHT.txt.",
             "// Generator code GPL-3.0-or-later; font retains its own permission notice.",
             "struct PboxArabicMask { unsigned width, height; const std::uint8_t* data; };"]
    for name, text, size in LABELS:
        font = ImageFont.truetype(str(font_path), size, layout_engine=ImageFont.Layout.RAQM)
        box = ImageDraw.Draw(Image.new("L", (1, 1))).textbbox((0, 0), text, font=font,
                                                           direction="rtl", language="ar")
        width, height = box[2] - box[0] + 4, box[3] - box[1] + 4
        image = Image.new("L", (width, height), 0)
        ImageDraw.Draw(image).text((2 - box[0], 2 - box[1]), text, font=font, fill=255,
                                   direction="rtl", language="ar")
        raw = image.tobytes()
        lines.append(f"// {text}")
        lines.append(f"static constexpr std::uint8_t {name}Pixels[] = {{")
        for offset in range(0, len(raw), 32):
            lines.append("    " + ",".join(str(x) for x in raw[offset:offset + 32]) + ",")
        lines.append("};")
        lines.append(f"static constexpr PboxArabicMask {name}{{{width},{height},{name}Pixels}};")
    (ROOT / "src/ui/pbox_arabic.inc").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("Five fixed Arabic labels shaped with RAQM; no dynamic RTL support is claimed.")


if __name__ == "__main__":
    main()
