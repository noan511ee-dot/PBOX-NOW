#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# PBOX-NOW, 2026-12-05. Source artwork supplied by PBOX-NOW.
"""Re-encode supplied artwork without redrawing, cropping or adding lettering.

Requires Pillow and ispc_texcomp. All content is contained at its original
aspect ratio. Background exports reuse the same pixels with a dark matte.
Run: python3 tools/make-pbox-assets.py [source-image]
"""
from pathlib import Path
import argparse
import shutil
import struct
from PIL import Image, ImageOps
import ispc_texcomp

ROOT = Path(__file__).resolve().parents[1]


def contain(image, size):
    canvas = Image.new("RGB", size, (5, 8, 12))
    scaled = ImageOps.contain(image.convert("RGB"), size, Image.Resampling.LANCZOS)
    canvas.paste(scaled, ((size[0] - scaled.width) // 2, (size[1] - scaled.height) // 2))
    return canvas


def write_bc7(image, destination):
    image = image.convert("RGBA")
    w, h = image.size
    surface = ispc_texcomp.RGBASurface(image.tobytes(), w, h, w * 4)
    settings = ispc_texcomp.BC7EncSettings.from_profile("fast")
    blocks = ispc_texcomp.compress_blocks_bc7(surface, settings)
    expected = (w // 4) * (h // 4) * 16
    if len(blocks) != expected:
        raise ValueError("Unexpected BC7 payload size")
    # DDS_HEADER + DDS_PIXELFORMAT (DX10) + DDS_HEADER_DXT10, BC7_UNORM.
    header = struct.pack("<7I11I", 124, 0x81007, h, w, expected, 0, 1, *([0] * 11))
    pixel_format = struct.pack("<II4s5I", 32, 4, b"DX10", 0, 0, 0, 0, 0)
    caps = struct.pack("<5I", 0x1000, 0, 0, 0, 0)
    dx10 = struct.pack("<5I", 98, 3, 0, 1, 0)
    destination.write_bytes(b"DDS " + header + pixel_format + caps + dx10 + blocks)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", nargs="?", type=Path,
                        default=ROOT / "docs/branding/pbox-now-source.jpg")
    args = parser.parse_args()
    source = args.source.resolve()
    if not source.is_file():
        parser.error(f"Source image not found: {source}")
    saved_source = ROOT / "docs/branding/pbox-now-source.jpg"
    saved_source.parent.mkdir(parents=True, exist_ok=True)
    if source != saved_source.resolve():
        # Keep the user's preferred modification source, not only derived textures.
        if source.suffix.lower() in (".jpg", ".jpeg"):
            shutil.copyfile(source, saved_source)
        else:
            Image.open(source).convert("RGB").save(saved_source, quality=100)
    with Image.open(source) as original:
        image = ImageOps.exif_transpose(original).convert("RGB")
        contain(image, (512, 512)).save(ROOT / "sce_sys/icon0.png", optimize=True)
        runtime = contain(image, (180, 180)).convert("RGBA")
        raw = runtime.tobytes()
        (ROOT / "assets/logo.rgba").write_bytes(raw)
        values = struct.unpack("<" + "I" * (180 * 180), raw)
        lines = ["// PBOX-NOW logo supplied by PBOX-NOW. Generated 2026-12-05.",
                 "// SPDX-License-Identifier: GPL-3.0-or-later",
                 "static constexpr std::uint32_t pboxLogoPixels[180 * 180] = {"]
        for start in range(0, len(values), 12):
            lines.append("    " + ",".join(f"0x{x:08x}U" for x in values[start:start + 12]) + ",")
        lines.append("};")
        (ROOT / "src/ui/pbox_logo.inc").write_text("\n".join(lines) + "\n")
        background = contain(image, (3840, 2160))
        write_bc7(background, ROOT / "sce_sys/pic0.dds")
        shutil.copyfile(ROOT / "sce_sys/pic0.dds", ROOT / "sce_sys/pic1.dds")
        docs = ROOT / "docs/images"
        docs.mkdir(parents=True, exist_ok=True)
        contain(image, (1600, 500)).save(docs / "banner.png", optimize=True)
    print("PBOX-NOW icon, BC7 backgrounds, runtime logo and README banner exported.")


if __name__ == "__main__":
    main()
