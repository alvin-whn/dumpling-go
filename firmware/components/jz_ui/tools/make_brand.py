#!/usr/bin/env python3
"""Render Dumpling Go's SVG mark and its panel and iOS variants."""

import argparse
from io import BytesIO
from pathlib import Path
from struct import pack
from subprocess import PIPE, run

from PIL import Image, ImageOps


ROOT = Path(__file__).resolve().parents[4]
UI_ASSETS = Path(__file__).resolve().parents[1] / "assets"
BRAND = ROOT / "assets" / "brand"
MARK = BRAND / "jiaoziyou-mark.svg"
IOS_ASSETS = ROOT / "ios" / "DumplingGo" / "Assets.xcassets"
APP_ICON = IOS_ASSETS / "AppIcon.appiconset" / "AppIcon.png"
APP_MARK = IOS_ASSETS / "BrandMark.imageset" / "BrandMark.png"
PANEL_SIZE = 168

RENDER_SVG = """
const { readFileSync } = require('node:fs');
const { Resvg } = require('@resvg/resvg-js');
const rasterizer = new Resvg(readFileSync(process.argv[1]), {
  fitTo: { mode: 'width', value: Number(process.argv[2]) },
  font: { loadSystemFonts: false },
});
process.stdout.write(rasterizer.render().asPng());
"""


def render_seal(size=1024):
    result = run(["node", "-e", RENDER_SVG, str(MARK), str(size)], check=True, stdout=PIPE)
    with Image.open(BytesIO(result.stdout)) as raster:
        return raster.convert("RGBA")


def render_panel_mark(size=PANEL_SIZE):
    seal = render_seal(size)
    image = Image.new("RGB", seal.size)
    image.paste(seal, (0, 0), seal)
    return image


def render_app_icon(size=1024):
    shader = Image.radial_gradient("L").resize((size, size), Image.Resampling.BICUBIC)
    image = ImageOps.colorize(shader, "#1E3B31", "#071411")
    seal = render_seal(size)
    image.paste(seal, (0, 0), seal)
    return image


def rgb565_pixels(image):
    pixels = bytearray()
    for red, green, blue in image.get_flattened_data():
        pixels.extend(pack("<H", ((red >> 3) << 11) | ((green >> 2) << 5) | (blue >> 3)))
    return pixels


def save_rgb565(image, destination):
    destination.write_bytes(rgb565_pixels(image))


def save_boot_mark(image, destination):
    pixels = rgb565_pixels(image.convert("RGB"))
    # LVGL RGB565A8 stores the alpha plane after the complete RGB565 plane.
    pixels.extend(image.getchannel("A").tobytes())
    destination.write_bytes(pixels)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--skip-ios", action="store_true", help="Generate the shared PNG and panel image only")
    options = parser.parse_args()

    render_seal().save(BRAND / "jiaoziyou-mark.png", optimize=True)
    save_rgb565(render_panel_mark(), UI_ASSETS / "jz_mark.rgb565")
    save_boot_mark(render_seal(PANEL_SIZE), UI_ASSETS / "jz_boot_mark.rgb565a8")
    if not options.skip_ios:
        APP_ICON.parent.mkdir(parents=True, exist_ok=True)
        APP_MARK.parent.mkdir(parents=True, exist_ok=True)
        render_app_icon().save(APP_ICON, optimize=True)
        render_seal(512).save(APP_MARK, optimize=True)


if __name__ == "__main__":
    main()
