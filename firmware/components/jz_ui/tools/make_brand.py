#!/usr/bin/env python3
"""Render the original Dumpling Go seal and its panel and iOS variants."""

from math import hypot
from pathlib import Path
from struct import pack

from PIL import Image, ImageDraw, ImageOps


ROOT = Path(__file__).resolve().parents[4]
UI_ASSETS = Path(__file__).resolve().parents[1] / "assets"
BRAND = ROOT / "assets" / "brand"
IOS_ASSETS = ROOT / "ios" / "DumplingGo" / "Assets.xcassets"
APP_ICON = IOS_ASSETS / "AppIcon.appiconset" / "AppIcon.png"
APP_MARK = IOS_ASSETS / "BrandMark.imageset" / "BrandMark.png"
REFERENCE_SIZE = 1024
PANEL_SIZE = 168
JADE = "#39CEAD"
PALE_JADE = "#8CE9D7"
GOLD = "#FFCD85"
INK = "#14382F"


def bezier(start, a, b, end, steps=28):
    """Return an open cubic segment without duplicating its start point."""
    result = []
    for index in range(1, steps + 1):
        t = index / steps
        inverse = 1 - t
        result.append(tuple(inverse**3 * p0 + 3 * inverse**2 * t * p1
                            + 3 * inverse * t**2 * p2 + t**3 * p3
                            for p0, p1, p2, p3 in zip(start, a, b, end)))
    return result


def path(start, *segments):
    points = [start]
    for segment in segments:
        points.extend(bezier(points[-1], *segment))
    return points


class Canvas:
    def __init__(self, pixels):
        self.pixels = pixels
        self.scale = pixels / REFERENCE_SIZE
        self.image = Image.new("RGBA", (pixels, pixels))
        self.draw = ImageDraw.Draw(self.image)

    def point(self, value):
        return tuple(round(coordinate * self.scale) for coordinate in value)

    def disc(self, x, y, radius, fill, *, outline=None, width=1):
        box = self.point((x - radius, y - radius, x + radius, y + radius))
        self.draw.ellipse(box, fill=fill, outline=outline, width=max(1, round(width * self.scale)))

    def line(self, points, color, width):
        points = [self.point(point) for point in points]
        stroke = max(1, round(width * self.scale))
        self.draw.line(points, fill=color, width=stroke, joint="curve")
        radius = stroke / 2
        for x, y in (points[0], points[-1]):
            self.draw.ellipse((x - radius, y - radius, x + radius, y + radius), fill=color)

    def brush(self, points, color, widths):
        """Vary the width along a hand-drawn stroke with rounded ends."""
        first, mid, last = widths
        count = len(points) - 1
        outer, inner = [], []
        for index, (x, y) in enumerate(points):
            t = index / count
            if t <= 0.5:
                width = first + (mid - first) * t * 2
            else:
                width = mid + (last - mid) * (t - 0.5) * 2
            before = points[max(0, index - 1)]
            after = points[min(index + 1, count)]
            dx, dy = after[0] - before[0], after[1] - before[1]
            scale = width / (2 * hypot(dx, dy))
            nx, ny = -dy * scale, dx * scale
            outer.append(self.point((x + nx, y + ny)))
            inner.append(self.point((x - nx, y - ny)))
        self.draw.polygon(outer + inner[::-1], fill=color)
        self.disc(*points[0], first / 2, color)
        self.disc(*points[-1], last / 2, color)

    def gradient_shape(self, points, top, bottom):
        mask = Image.new("L", self.image.size)
        ImageDraw.Draw(mask).polygon([self.point(point) for point in points], fill=255)
        shader = Image.linear_gradient("L").resize(self.image.size, Image.Resampling.BICUBIC)
        self.image.paste(ImageOps.colorize(shader, top, bottom), (0, 0), mask)


def draw_rope(canvas):
    loop = path((511, 334), ((473, 297), (427, 232), (461, 191)),
                ((482, 165), (533, 163), (560, 192)), ((593, 231), (557, 286), (517, 330)))
    canvas.line(loop, "#071B17", 48)
    canvas.line(loop, "#CD955D", 32)
    canvas.line(path((467, 252), ((441, 199), (473, 172), (516, 176)),
                     ((557, 177), (574, 211), (562, 240))), GOLD, 16)
    for start, end in (((456, 208), (478, 221)), ((492, 172), (504, 190)),
                       ((548, 189), (533, 205)), ((568, 233), (547, 236))):
        canvas.line([start, end], "#815641", 7)

    knot = path((481, 308), ((481, 288), (508, 285), (520, 301)),
                ((531, 319), (548, 320), (544, 302)), ((539, 286), (511, 296), (501, 315)),
                ((491, 331), (477, 322), (481, 308)))
    canvas.line(knot, "#10251D", 35)
    canvas.line(knot, GOLD, 20)


DUMPLING = path((214, 590), ((207, 563), (224, 547), (244, 532)),
                ((271, 513), (269, 475), (289, 455)), ((307, 431), (334, 441), (352, 425)),
                ((371, 408), (373, 381), (397, 368)), ((421, 356), (437, 369), (458, 353)),
                ((475, 340), (489, 322), (515, 322)), ((541, 322), (550, 342), (572, 355)),
                ((593, 370), (607, 359), (632, 371)), ((656, 384), (661, 412), (681, 426)),
                ((701, 440), (726, 436), (741, 459)), ((759, 481), (755, 512), (782, 535)),
                ((802, 552), (815, 578), (810, 604)), ((791, 710), (691, 788), (514, 791)),
                ((342, 790), (237, 714), (214, 590)))


def draw_dumpling(canvas):
    canvas.gradient_shape(DUMPLING, "#FFFAEB", "#F4CEA0")
    canvas.line(DUMPLING, "#142E25", 13)
    warm_shadow = path((227, 601), ((248, 707), (351, 776), (513, 777)),
                       ((681, 776), (775, 705), (797, 606)))
    canvas.brush(warm_shadow, "#DCA771", (4, 21, 4))
    soft_light = path((266, 583), ((267, 514), (351, 464), (426, 449)),
                      ((490, 438), (582, 440), (645, 450)), ((723, 467), (758, 521), (767, 575)))
    canvas.brush(soft_light, "#FFF8E5", (2, 9, 3))

    folds = (
        ((260, 522), ((289, 522), (309, 515), (324, 487))),
        ((344, 432), ((360, 438), (374, 451), (381, 480))),
        ((416, 368), ((435, 379), (450, 400), (453, 437))),
        ((510, 330), ((526, 338), (537, 372), (533, 410))),
        ((608, 370), ((611, 390), (603, 413), (586, 439))),
        ((690, 432), ((689, 450), (678, 469), (657, 480))),
        ((769, 520), ((751, 522), (730, 512), (711, 490))),
    )
    for start, curve in folds:
        canvas.brush(path(start, curve), "#C08C63", (9, 12, 2))
    for start, curve in (folds[2], folds[3], folds[4]):
        offset = [(x - 9, y + 1) for x, y in path(start, curve)]
        canvas.brush(offset, "#FFF9E8", (3, 10, 2))


def draw_letter(canvas):
    """Draw 餃 as the separate 飠 and 交 radicals using original paths."""
    strokes = (
        ((83, 8), ((68, 38), (43, 62), (12, 76)), (22, 20, 11)),
        ((79, 21), ((104, 31), (132, 53), (146, 70)), (15, 20, 13)),
        ((74, 63), ((82, 73), (88, 84), (91, 99)), (10, 15, 14)),
        ((49, 107), ((50, 146), (48, 191), (48, 224)), (15, 17, 19)),
        ((54, 106), ((76, 104), (106, 105), (125, 107)), (15, 18, 17)),
        ((125, 107), ((128, 124), (127, 146), (127, 162)), (15, 19, 16)),
        ((53, 134), ((76, 133), (104, 133), (125, 135)), (13, 15, 13)),
        ((52, 160), ((79, 159), (104, 159), (125, 161)), (13, 16, 13)),
        ((43, 225), ((67, 216), (100, 206), (117, 198)), (18, 21, 11)),
        ((110, 181), ((123, 195), (133, 215), (138, 225)), (13, 18, 12)),
        ((233, 9), ((240, 19), (250, 32), (254, 43)), (11, 18, 13)),
        ((172, 62), ((212, 60), (280, 57), (327, 60)), (14, 20, 17)),
        ((216, 87), ((207, 101), (190, 120), (170, 134)), (17, 19, 10)),
        ((280, 87), ((299, 101), (314, 116), (331, 132)), (11, 18, 14)),
        ((279, 125), ((262, 170), (223, 208), (157, 231)), (19, 21, 11)),
        ((214, 125), ((234, 168), (280, 211), (337, 230)), (14, 19, 17)),
    )
    scale = 1.19
    for start, end, widths in strokes:
        curve = [(299 + x * scale, 460 + y * scale) for x, y in path(start, end)]
        canvas.brush(curve, INK, tuple(width * scale for width in widths))


def render_seal(size=1024):
    canvas = Canvas(size * 2)
    disc = Image.new("L", canvas.image.size)
    bounds = canvas.point((90, 90, 934, 934))
    ImageDraw.Draw(disc).ellipse(bounds, fill=255)
    shader = Image.radial_gradient("L").resize(canvas.image.size, Image.Resampling.BICUBIC)
    canvas.image.paste(ImageOps.colorize(shader, "#224539", "#081714"), (0, 0), disc)

    canvas.disc(512, 512, 422, fill=None, outline=JADE, width=19)
    canvas.disc(512, 512, 398, fill=None, outline="#356857", width=3)
    for x in (172, 852):
        canvas.disc(x, 512, 10, PALE_JADE)

    draw_rope(canvas)
    draw_dumpling(canvas)
    draw_letter(canvas)
    return canvas.image.resize((size, size), Image.Resampling.LANCZOS)


def render_panel_mark(size=PANEL_SIZE):
    mask = render_seal(size)
    image = Image.new("RGB", mask.size, "#000000")
    image.paste(mask, (0, 0), mask)
    return image


def render_app_icon(size=1024):
    shader = Image.radial_gradient("L").resize((size, size), Image.Resampling.BICUBIC)
    image = ImageOps.colorize(shader, "#1E3B31", "#071411")
    seal = render_seal(size)
    image.paste(seal, (0, 0), seal)
    return image


def save_rgb565(image, destination):
    pixels = bytearray()
    for red, green, blue in image.get_flattened_data():
        pixels.extend(pack("<H", ((red >> 3) << 11) | ((green >> 2) << 5) | (blue >> 3)))
    destination.write_bytes(pixels)


def main():
    BRAND.mkdir(parents=True, exist_ok=True)
    render_seal().save(BRAND / "jiaoziyou-mark.png", optimize=True)
    APP_ICON.parent.mkdir(parents=True, exist_ok=True)
    render_app_icon().save(APP_ICON, optimize=True)
    APP_MARK.parent.mkdir(parents=True, exist_ok=True)
    render_seal(512).save(APP_MARK, optimize=True)
    save_rgb565(render_panel_mark(), UI_ASSETS / "jz_mark.rgb565")


if __name__ == "__main__":
    main()
