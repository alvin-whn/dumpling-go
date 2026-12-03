#!/usr/bin/env python3
"""Regenerate the panel-ready logo and static fonts for the round display."""

from argparse import ArgumentParser
from pathlib import Path
import re
from subprocess import run

from fontTools.ttLib import TTFont
from PIL import Image, ImageOps

from make_brand import render_panel_mark, save_rgb565


COMPONENT = Path(__file__).resolve().parents[1]
ROOT = COMPONENT.parents[2]
ASSETS = COMPONENT / "assets"
MARK_SIZE = 168
PRODUCER_SIZE = 88
ASCII = set(range(0x20, 0x7F))
UI_SYMBOLS = "©·—…□"
HEADING_SYMBOLS = "饺子游中英日韩对话设备自检蓝牙配对给孙砺远置时间熄屏延"
PUNCTUATION = "·—‘’“”…、。・ー！？（）「」『』【】《》□，：；％￥＄＋−×"


def characters_from_rows(encoding, rows):
    characters = set()
    for high in rows:
        for low in range(0xA1, 0xFF):
            try:
                character = bytes((high, low)).decode(encoding)
            except UnicodeDecodeError:
                continue
            if len(character) == 1:
                characters.add(ord(character))
    return characters


def make_mark():
    save_rgb565(render_panel_mark(MARK_SIZE), ASSETS / "jz_mark.rgb565")
    with Image.open(ASSETS / "jz_producer-icon.png") as source:
        producer = ImageOps.fit(source.convert("RGB"), (PRODUCER_SIZE, PRODUCER_SIZE), Image.Resampling.LANCZOS)
    save_rgb565(producer, ASSETS / "jz_producer.rgb565")
    for stem, size in (("jz_publisher_banner", (219, 38)), ("jz_dedication_scene", (326, 138))):
        with Image.open(ASSETS / f"{stem}.png") as source:
            save_rgb565(source.convert("RGB").resize(size, Image.Resampling.LANCZOS), ASSETS / f"{stem}.rgb565")


def interface_codepoints():
    sources = (COMPONENT / "jz_ui.c", ROOT / "firmware" / "main" / "main.c")
    codepoints = ASCII | set(map(ord, UI_SYMBOLS))
    for source in sources:
        text = source.read_text(encoding="utf-8")
        codepoints.update(map(ord, re.findall(r"[\u3000-\u303F\u3400-\u9FFF\uFF00-\uFFEF]", text)))
    return codepoints


def embed_body_bitmap(source):
    declaration = "static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {"
    before, bitmap_and_tail = source.split(declaration, 1)
    bitmap, tail = bitmap_and_tail.split("};", 1)
    bitmap = re.sub(r"/\*.*?\*/", "", bitmap, flags=re.DOTALL)
    pixel_data = bytes(int(value, 16) for value in re.findall(r"0x[0-9a-fA-F]+", bitmap))
    (ASSETS / "jz_font_body_glyphs.bin").write_bytes(pixel_data)
    symbol = 'extern const uint8_t glyph_bitmap[] asm("_binary_jz_font_body_glyphs_bin_start");'
    return before + symbol + tail


def convert_font(converter, source, name, size, bpp, codepoints):
    filename = ASSETS / f"{name}.c"
    symbols = "".join(map(chr, sorted(codepoints)))
    run(
        ["node", str(converter), "--font", str(source), f"--symbols={symbols}",
         "--size", str(size), "--bpp", str(bpp), "--format", "lvgl", "--no-compress",
         "--no-kerning", "--lv-include", "lvgl.h", "-o", str(filename)],
        check=True,
    )
    generated = filename.read_text(encoding="utf-8")
    if name == "jz_font_body":
        generated = embed_body_bitmap(generated)
    lines = []
    for line in generated.splitlines():
        if "Opts:" in line:
            lines.append(" * Source: Noto Sans CJK SC, version 2.004 (OFL-1.1). See OFL.txt.")
        else:
            lines.append(line)
    filename.write_text("\n".join(lines).rstrip() + "\n", encoding="utf-8", newline="\n")
    print(f"{name}: {len(codepoints)} codepoints")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("font", type=Path, help="Path to upstream NotoSansCJKsc-Regular.otf")
    parser.add_argument("converter", type=Path, help="Path to lv_font_conv.js from npm lv_font_conv 1.5.3")
    args = parser.parse_args()
    ASSETS.mkdir(exist_ok=True)
    make_mark()

    common_chinese = characters_from_rows("gb2312", range(0xB0, 0xD8))
    common_japanese = characters_from_rows("euc_jp", range(0xB0, 0xD0))
    common_korean = characters_from_rows("euc_kr", range(0xB0, 0xC9))
    kana = set(range(0x3041, 0x3100))
    latin = ASCII | set(range(0xA0, 0x100))
    ui = interface_codepoints()
    heading = ASCII | set(map(ord, HEADING_SYMBOLS))
    body = latin | ui | heading | common_chinese | common_japanese | common_korean | kana | set(map(ord, PUNCTUATION))

    with TTFont(args.font) as font:
        supported = set(font.getBestCmap())
    if ui - supported or heading - supported:
        raise ValueError("The input font lacks one or more UI characters")
    convert_font(args.converter, args.font, "jz_font_ui", 19, 4, ui)
    convert_font(args.converter, args.font, "jz_font_heading", 30, 4, heading)
    convert_font(args.converter, args.font, "jz_font_pairing", 54, 4, set(map(ord, "-:0123456789")))
    convert_font(args.converter, args.font, "jz_font_body", 23, 2, body & supported)


if __name__ == "__main__":
    main()
