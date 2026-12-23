#!/usr/bin/env python3
"""Draws the Android launcher icon: a red drop on cold blue for In Cold Blood
beside a golden sun on green for El Dorado. Our own art, nothing of the
games'. Writes platforms/android/res/mipmap-*/ic_launcher.png."""

import math
import os
import struct
import zlib

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "platforms", "android", "res")
SIZES = {"mdpi": 48, "hdpi": 72, "xhdpi": 96, "xxhdpi": 144, "xxxhdpi": 192}
SS = 4   # samples a side


def mix(a, b, t):
    t = max(0.0, min(1.0, t))
    return tuple(p + (q - p) * t for p, q in zip(a, b))


def drop(x, y):
    """Inside a drop with its round end at (0.29, 0.58)."""
    dx, dy = x - 0.29, y - 0.58
    if math.hypot(dx, dy) < 0.145:
        return True
    return 0.24 < y <= 0.58 and abs(dx) < 0.145 * ((y - 0.24) / 0.34) ** 1.35


def sun(x, y):
    dx, dy = x - 0.70, y - 0.52
    r, a = math.hypot(dx, dy), math.atan2(dy, dx)
    if r < 0.115:
        return 1
    return 2 if 0.135 < r < 0.135 + 0.085 * (0.5 + 0.5 * math.cos(a * 12)) else 0


def colour(x, y):
    """RGBA at (x, y) in the unit square."""
    e = 0.04, 0.96, 0.16
    cx, cy = min(max(x, e[0] + e[2]), e[1] - e[2]), min(max(y, e[0] + e[2]), e[1] - e[2])
    if math.hypot(x - cx, y - cy) > e[2]:
        return (0, 0, 0, 0)
    edge = 0.54 - (y - 0.5) * 0.16
    if abs(x - edge) < 0.008:
        return (12, 12, 14, 255)
    if x < edge:
        c = mix((58, 82, 104), (14, 22, 34), y)
        if drop(x, y):
            c = mix((214, 32, 34), (112, 8, 14), (y - 0.3) / 0.45)
            if math.hypot(x - 0.245, y - 0.60) < 0.03:
                c = (246, 150, 144)
    else:
        c = mix((26, 92, 62), (8, 36, 28), y)
        s = sun(x, y)
        if s:
            c = mix((255, 224, 110), (214, 142, 30), (y - 0.3) / 0.45)
            if s == 1 and math.hypot(x - 0.70, y - 0.52) > 0.095:
                c = (150, 92, 16)
    return tuple(c) + (255,)


def png(size):
    rows = bytearray()
    for j in range(size):
        rows.append(0)
        for i in range(size):
            total = [0.0] * 4
            for k in range(SS * SS):
                p = colour((i + (k % SS + 0.5) / SS) / size, (j + (k // SS + 0.5) / SS) / size)
                for n in range(3):
                    total[n] += p[n] * p[3]
                total[3] += p[3]
            rows += bytes(int(total[n] / total[3] + 0.5) if total[3] else 0 for n in range(3))
            rows.append(int(total[3] / (SS * SS) + 0.5))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b""))


for name, size in SIZES.items():
    folder = os.path.join(ROOT, "mipmap-" + name)
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, "ic_launcher.png"), "wb") as f:
        f.write(png(size))
