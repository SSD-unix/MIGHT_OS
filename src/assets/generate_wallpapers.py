#!/usr/bin/env python3
import math
import os
import random
import struct
import sys

WIDTH = 1024
HEIGHT = 768
HORIZON = 520

SCENES = {
    "NEWYORK": {
        "top": (5, 12, 32),
        "horizon": (40, 63, 105),
        "water": (7, 24, 48),
        "building": ((11, 20, 38), (31, 43, 61)),
        "lights": ((255, 190, 91), (89, 205, 255)),
        "waterfront": True,
    },
    "YEREVAN": {
        "top": (77, 52, 104),
        "horizon": (248, 145, 91),
        "water": (78, 42, 63),
        "building": ((54, 35, 44), (105, 53, 47)),
        "lights": ((255, 207, 123), (255, 119, 77)),
        "waterfront": False,
    },
    "SHANGHAI": {
        "top": (4, 10, 34),
        "horizon": (54, 30, 101),
        "water": (9, 20, 48),
        "building": ((11, 17, 44), (32, 29, 75)),
        "lights": ((53, 236, 255), (255, 76, 195)),
        "waterfront": True,
    },
    "MOSCOW": {
        "top": (10, 25, 62),
        "horizon": (208, 112, 82),
        "water": (12, 30, 58),
        "building": ((19, 32, 51), (45, 50, 61)),
        "lights": ((255, 195, 106), (255, 133, 87)),
        "waterfront": True,
    },
}


def blend(a, b, amount):
    return tuple(int(a[i] + (b[i] - a[i]) * amount) for i in range(3))


def set_pixel(pixels, x, y, color):
    if 0 <= x < WIDTH and 0 <= y < HEIGHT:
        offset = (y * WIDTH + x) * 3
        pixels[offset:offset + 3] = bytes(color)


def rectangle(pixels, x, y, width, height, color):
    x0 = max(0, x)
    x1 = min(WIDTH, x + width)
    y0 = max(0, y)
    y1 = min(HEIGHT, y + height)
    row = bytes(color) * max(0, x1 - x0)
    for py in range(y0, y1):
        offset = (py * WIDTH + x0) * 3
        pixels[offset:offset + len(row)] = row


def circle(pixels, cx, cy, radius, color):
    radius_squared = radius * radius
    for y in range(max(0, cy - radius), min(HEIGHT, cy + radius + 1)):
        dy = y - cy
        extent = int(math.sqrt(max(0, radius_squared - dy * dy)))
        rectangle(pixels, cx - extent, y, extent * 2 + 1, 1, color)


def polygon(pixels, points, color):
    ymin = max(0, min(point[1] for point in points))
    ymax = min(HEIGHT - 1, max(point[1] for point in points))
    for y in range(ymin, ymax + 1):
        intersections = []
        for index, (x1, y1) in enumerate(points):
            x2, y2 = points[(index + 1) % len(points)]
            if (y1 <= y < y2) or (y2 <= y < y1):
                intersections.append(x1 + (y - y1) * (x2 - x1) // (y2 - y1))
        intersections.sort()
        for index in range(0, len(intersections) - 1, 2):
            rectangle(pixels, intersections[index], y,
                      intersections[index + 1] - intersections[index] + 1, 1, color)


def background(scene, pixels):
    for y in range(HEIGHT):
        if y < HORIZON:
            amount = y / HORIZON
            color = blend(scene["top"], scene["horizon"], amount)
        else:
            amount = (y - HORIZON) / (HEIGHT - HORIZON)
            color = blend(scene["water"], tuple(max(0, c - 12) for c in scene["water"]), amount)
        rectangle(pixels, 0, y, WIDTH, 1, color)


def draw_stars(pixels, rng, color):
    for _ in range(160):
        x = rng.randrange(WIDTH)
        y = rng.randrange(26, 390)
        if rng.randrange(5):
            set_pixel(pixels, x, y, color)
        else:
            rectangle(pixels, x, y, 2, 2, color)


def draw_buildings(pixels, scene, rng):
    dark, light = scene["building"]
    lamp_a, lamp_b = scene["lights"]
    x = -8
    while x < WIDTH:
        width = rng.randrange(24, 59)
        height = rng.randrange(95, 305)
        top = HORIZON - height
        shade = blend(dark, light, rng.random() * 0.38)
        rectangle(pixels, x, top, width, height, shade)
        rectangle(pixels, x + 3, top + 5, max(1, width - 6), 2,
                  blend(shade, (170, 190, 220), 0.2))
        if rng.randrange(3) == 0:
            rectangle(pixels, x + width // 3, top - 8, max(2, width // 3), 8, shade)
        for wy in range(top + 13, HORIZON - 8, 15):
            for wx in range(x + 5, x + width - 4, 10):
                if rng.randrange(100) < 62:
                    color = lamp_a if rng.randrange(2) else lamp_b
                    rectangle(pixels, wx, wy, 4, 6, blend(shade, color, 0.82))
        x += width + rng.randrange(3, 10)


def draw_reflections(pixels, scene, rng):
    colors = scene["lights"]
    for _ in range(310):
        x = rng.randrange(WIDTH)
        y = rng.randrange(HORIZON + 5, HEIGHT)
        width = rng.randrange(2, 27)
        color = colors[rng.randrange(2)]
        fade = max(0.1, 1 - (y - HORIZON) / (HEIGHT - HORIZON))
        dim = tuple(int(c * fade * rng.uniform(0.22, 0.62)) for c in color)
        rectangle(pixels, x, y, width, rng.randrange(1, 3), dim)


def draw_new_york(pixels, rng):
    draw_stars(pixels, rng, (165, 190, 230))
    circle(pixels, 810, 137, 34, (239, 218, 183))
    circle(pixels, 824, 126, 34, (14, 25, 51))
    draw_buildings(pixels, SCENES["NEWYORK"], rng)
    tower = (19, 28, 44)
    polygon(pixels, [(654, HORIZON), (654, 281), (676, 245), (676, 206),
                     (683, 206), (683, 171), (687, 171), (687, 130),
                     (691, 130), (691, 171), (695, 171), (695, 206),
                     (702, 206), (702, 245), (724, 281), (724, HORIZON)], tower)
    rectangle(pixels, 688, 95, 3, 37, (208, 184, 142))
    for y in range(300, HORIZON - 20, 26):
        for x in range(663, 718, 12):
            rectangle(pixels, x, y, 5, 9, (240, 180, 91))
    draw_reflections(pixels, SCENES["NEWYORK"], rng)


def draw_yerevan(pixels, rng):
    draw_stars(pixels, rng, (255, 215, 173))
    circle(pixels, 790, 211, 59, (255, 194, 129))
    circle(pixels, 790, 211, 43, (255, 207, 143))
    polygon(pixels, [(60, HORIZON + 16), (173, 384), (253, 445), (338, 348),
                     (423, 435), (523, 382), (644, HORIZON + 16)], (91, 73, 91))
    polygon(pixels, [(338, 348), (375, 392), (355, 385), (338, 405),
                     (319, 385), (301, 394)], (223, 199, 183))
    polygon(pixels, [(606, HORIZON + 12), (745, 402), (836, 463),
                     (922, 419), (1024, HORIZON + 12)], (105, 69, 73))
    for _ in range(22):
        x = rng.randrange(WIDTH)
        width = rng.randrange(18, 53)
        height = rng.randrange(35, 145)
        top = HORIZON - height
        color = blend((52, 35, 44), (124, 66, 49), rng.random() * 0.55)
        rectangle(pixels, x, top, width, height, color)
        for wy in range(top + 10, HORIZON - 5, 14):
            for wx in range(x + 5, x + width - 4, 11):
                if rng.randrange(100) < 57:
                    rectangle(pixels, wx, wy, 4, 5, (255, 191, 105))
    for _ in range(130):
        x = rng.randrange(WIDTH)
        y = rng.randrange(HORIZON + 8, HEIGHT)
        rectangle(pixels, x, y, rng.randrange(2, 10), 2, (144, 82, 66))


def draw_shanghai(pixels, rng):
    draw_stars(pixels, rng, (105, 177, 235))
    draw_buildings(pixels, SCENES["SHANGHAI"], rng)
    tower = (20, 35, 81)
    polygon(pixels, [(501, HORIZON), (516, 231), (529, 196), (539, 231),
                     (557, HORIZON)], tower)
    for y in range(261, 500, 35):
        rectangle(pixels, 522, y, 17, 4, (58, 232, 247))
    rectangle(pixels, 529, 182, 3, 17, (96, 235, 255))
    rectangle(pixels, 524, 161, 13, 4, (255, 81, 199))
    polygon(pixels, [(735, HORIZON), (758, 303), (779, 258), (793, 303),
                     (817, HORIZON)], (19, 29, 71))
    circle(pixels, 707, 329, 15, (244, 83, 200))
    circle(pixels, 707, 329, 10, (88, 59, 152))
    circle(pixels, 707, 411, 12, (53, 223, 250))
    circle(pixels, 707, 411, 7, (23, 55, 112))
    rectangle(pixels, 704, 344, 6, 55, (211, 76, 181))
    for y in range(250, HORIZON - 8, 29):
        for x in range(770, 807, 10):
            rectangle(pixels, x, y, 4, 8, (255, 76, 192))
    draw_reflections(pixels, SCENES["SHANGHAI"], rng)


def draw_moscow(pixels, rng):
    draw_stars(pixels, rng, (170, 196, 232))
    circle(pixels, 827, 166, 31, (255, 218, 164))
    draw_buildings(pixels, SCENES["MOSCOW"], rng)
    for x, height, color in ((340, 180, (112, 45, 42)), (419, 218, (121, 51, 43)),
                             (498, 165, (105, 43, 42))):
        top = HORIZON - height
        rectangle(pixels, x, top + 30, 48, height - 30, color)
        polygon(pixels, [(x - 3, top + 31), (x + 24, top), (x + 51, top + 31)], color)
        circle(pixels, x + 24, top + 1, 8, (232, 178, 83))
        rectangle(pixels, x + 22, top - 20, 4, 21, (229, 184, 94))
        for y in range(top + 47, HORIZON - 10, 27):
            rectangle(pixels, x + 11, y, 5, 11, (255, 192, 98))
            rectangle(pixels, x + 31, y, 5, 11, (255, 192, 98))
    draw_reflections(pixels, SCENES["MOSCOW"], rng)


def write_bmp(path, pixels):
    row_bytes = WIDTH * 3
    image_size = row_bytes * HEIGHT
    header = struct.pack("<2sIHHI", b"BM", image_size + 54, 0, 0, 54)
    dib = struct.pack("<IiiHHIIiiII", 40, WIDTH, HEIGHT, 1, 24, 0,
                      image_size, 2835, 2835, 0, 0)
    with open(path, "wb") as output:
        output.write(header)
        output.write(dib)
        for y in range(HEIGHT - 1, -1, -1):
            row = pixels[y * row_bytes:(y + 1) * row_bytes]
            bgr = bytearray(len(row))
            bgr[0::3] = row[2::3]
            bgr[1::3] = row[1::3]
            bgr[2::3] = row[0::3]
            output.write(bgr)


def main(output_directory):
    os.makedirs(output_directory, exist_ok=True)
    painters = {
        "NEWYORK": draw_new_york,
        "YEREVAN": draw_yerevan,
        "SHANGHAI": draw_shanghai,
        "MOSCOW": draw_moscow,
    }
    for index, (name, painter) in enumerate(painters.items()):
        pixels = bytearray(WIDTH * HEIGHT * 3)
        scene = SCENES[name]
        background(scene, pixels)
        painter(pixels, random.Random(0x4D494748 + index))
        path = os.path.join(output_directory, name + ".BMP")
        write_bmp(path, pixels)
        print(f"[wallpapers] Generated {path} ({WIDTH}x{HEIGHT}, RGB24 BMP)")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("Usage: generate_wallpapers.py <output-directory>")
    main(sys.argv[1])
