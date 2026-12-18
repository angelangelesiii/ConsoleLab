#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Export the original desk mark as SVG, Windows ICO and macOS ICNS icons."""

from pathlib import Path
import math
import re
import struct
import xml.etree.ElementTree as ET
import zlib


HERE = Path(__file__).resolve().parent
SOURCE = HERE.parents[1] / "studio" / "AM2442.svg"
SVG = "http://www.w3.org/2000/svg"
FIELD = 120
SAMPLES = 4


def read_rails():
    group = ET.parse(SOURCE).getroot().find(f"{{{SVG}}}g")
    paths = list(group)
    transform = group.attrib["transform"]
    a, b, shear, d, shift, f = map(float, transform.removeprefix("matrix(")[:-1].split())
    if (a, b, d, f) != (1, 0, 1, 0) or len(paths) != 4:
        raise ValueError("Expected four sheared rails in the first wordmark group")

    rails = []
    for path in paths:
        rgb = bytes.fromhex(path.attrib["fill"][1:])
        # The original rail segments are rectangular before the group shear.
        rect = r"M(\d+) (\d+)H(\d+)V(\d+)H(\d+)Z"
        commands = path.attrib["d"]
        if not re.fullmatch(f"{rect} {rect}", commands):
            raise ValueError(f"Unexpected rail geometry: {commands}")
        for fields in re.findall(rect, commands):
            x1, y1, x2, y2, start = map(int, fields)
            if start != x1 or len(rgb) != 3:
                raise ValueError(f"Unexpected rail geometry or color: {path.attrib}")
            rails.append((x1, y1, x2, y2, rgb))
    edges = [x + shear * y + shift for x1, y1, x2, y2, _ in rails
             for x in (x1, x2) for y in (y1, y2)]
    left = (min(edges) + max(edges) - FIELD) / 2
    top = (min(rail[1] for rail in rails) + max(rail[3] for rail in rails) - FIELD) / 2
    return group, rails, shear, shift, left, top


def rasterize(geometry, size):
    _, rails, shear, shift, left, top = geometry
    stride = FIELD / (size * SAMPLES)
    image = bytearray()
    for row in range(size):
        red, green, blue, coverage = ([0] * size for _ in range(4))
        for subrow in range(SAMPLES):
            y = top + (row * SAMPLES + subrow + 0.5) * stride
            offset = shear * y + shift - left
            for x1, y1, x2, y2, rgb in rails:
                if not y1 <= y < y2:
                    continue
                start = math.ceil((x1 + offset) / stride - 0.5)
                end = math.ceil((x2 + offset) / stride - 0.5)
                for pixel in range(start // SAMPLES, (end - 1) // SAMPLES + 1):
                    span = min(end, (pixel + 1) * SAMPLES) - max(start, pixel * SAMPLES)
                    red[pixel] += span * rgb[0]
                    green[pixel] += span * rgb[1]
                    blue[pixel] += span * rgb[2]
                    coverage[pixel] += span
        for r, g, b, alpha in zip(red, green, blue, coverage):
            rgba = (round(r / alpha), round(g / alpha), round(b / alpha),
                    round(alpha * 255 / SAMPLES ** 2)) if alpha else (0, 0, 0, 0)
            image.extend(rgba)
    return bytes(image)


def png_chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def png(size, rgba):
    stride = size * 4
    rows = b"".join(b"\0" + rgba[i:i + stride] for i in range(0, len(rgba), stride))
    return (b"\x89PNG\r\n\x1a\n"
            + png_chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
            + png_chunk(b"IDAT", zlib.compress(rows, 9)) + png_chunk(b"IEND", b""))


def dib(size, rgba):
    """Build a traditional ICO image with BGRA and a padded 1-bit fallback mask."""
    stride = size * 4
    colors = bytearray()
    mask = bytearray()
    for row in reversed(range(size)):
        pixels = rgba[row * stride:(row + 1) * stride]
        mask_row = bytearray(((size + 31) // 32) * 4)
        for x, (r, g, b, a) in enumerate(struct.iter_unpack("4B", pixels)):
            colors.extend((b, g, r, a))
            if a == 0:
                mask_row[x // 8] |= 0x80 >> (x % 8)
        mask.extend(mask_row)
    header = struct.pack("<IiiHHIIiiII", 40, size, size * 2, 1, 32, 0, len(colors), 0, 0, 0, 0)
    return header + colors + mask


def export_icons():
    geometry = read_rails()
    group, _, _, _, left, top = geometry
    ET.register_namespace("", SVG)
    svg = ET.Element(f"{{{SVG}}}svg", width=str(FIELD), height=str(FIELD),
                     viewBox=f"{left:g} {top:g} {FIELD} {FIELD}")
    svg.append(ET.Comment(" SPDX-License-Identifier: GPL-3.0-or-later "))
    svg.append(ET.Comment(" Generated from studio/AM2442.svg by tools/icons/generate.py. "))
    svg.append(group)
    ET.indent(svg, space="  ")
    (SOURCE.parent / "consolelab.svg").write_bytes(ET.tostring(svg, encoding="utf-8") + b"\n")

    ico_sizes = (16, 20, 24, 32, 40, 48, 64, 96, 128, 256)
    mac_sizes = {16: b"icp4", 32: b"icp5", 64: b"icp6", 128: b"ic07",
                 256: b"ic08", 512: b"ic09", 1024: b"ic10"}
    ico = bytearray(struct.pack("<HHH", 0, 1, len(ico_sizes)))
    ico_images = bytearray()
    icns_images = bytearray()
    for size in sorted(set(ico_sizes) | set(mac_sizes)):
        rgba = rasterize(geometry, size)
        encoded = png(size, rgba) if size in mac_sizes else b""
        if size in ico_sizes:
            data = dib(size, rgba) if size < 256 else encoded
            offset = 6 + 16 * len(ico_sizes) + len(ico_images)
            dim = size % 256
            ico.extend(struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(data), offset))
            ico_images.extend(data)
        if size in mac_sizes:
            icns_images.extend(struct.pack(">4sI", mac_sizes[size], len(encoded) + 8) + encoded)
    (HERE / "consolelab.ico").write_bytes(ico + ico_images)
    (HERE / "consolelab.icns").write_bytes(struct.pack(">4sI", b"icns", len(icns_images) + 8) + icns_images)


if __name__ == "__main__":
    export_icons()
