#!/usr/bin/env python3
"""Split a Windows .ico into the PNGs inside it, and raw RGBA beside them.

Usage: ico_to_png.py <icon.ico> <out-dir> [size ...]

Writes <out-dir>/<size>.png for each image the icon holds (the desktop
entry, the AppImage and the tray use these) and <out-dir>/<size>.rgba,
width * height * 4 bytes, top row first: what glfwSetWindowIcon takes, so
the application needs no PNG decoder (spec 026 T029). With sizes given,
only those are written, and each must be in the icon.

Standard library only: it runs in the bare CI container. The icons in the
tree hold PNG images (Vista-style); a BMP entry is refused, not guessed at.
"""

import struct
import sys
import zlib
from pathlib import Path


def entries(data):
    reserved, kind, count = struct.unpack_from("<HHH", data, 0)
    if reserved != 0 or kind != 1:
        raise SystemExit("not an .ico file")
    for i in range(count):
        width, height, _, _, _, _, size, offset = struct.unpack_from("<BBBBHHII", data, 6 + 16 * i)
        yield (width or 256), (height or 256), data[offset:offset + size]


def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    return b if pb <= pc else c


def png_to_rgba(png):
    """Decode an 8-bit, non-interlaced RGB or RGBA PNG to RGBA bytes."""
    if png[:8] != b"\x89PNG\r\n\x1a\n":
        raise SystemExit("icon entry is not a PNG (BMP entries are not supported)")
    pos = 8
    idat = b""
    width = height = None
    while pos < len(png):
        length, tag = struct.unpack_from(">I4s", png, pos)
        body = png[pos + 8:pos + 8 + length]
        pos += 12 + length
        if tag == b"IHDR":
            width, height, depth, color, _, _, interlace = struct.unpack(">IIBBBBB", body)
            if depth != 8 or color not in (2, 6) or interlace != 0:
                raise SystemExit(f"unsupported PNG: depth {depth}, color type {color}, interlace {interlace}")
            channels = 4 if color == 6 else 3
        elif tag == b"IDAT":
            idat += body
        elif tag == b"IEND":
            break
    raw = zlib.decompress(idat)
    stride = width * channels
    rows = []
    prev = bytearray(stride)
    at = 0
    for _ in range(height):
        kind = raw[at]
        line = bytearray(raw[at + 1:at + 1 + stride])
        at += 1 + stride
        for x in range(stride):
            left = line[x - channels] if x >= channels else 0
            up = prev[x]
            upleft = prev[x - channels] if x >= channels else 0
            if kind == 1:
                line[x] = (line[x] + left) & 0xFF
            elif kind == 2:
                line[x] = (line[x] + up) & 0xFF
            elif kind == 3:
                line[x] = (line[x] + ((left + up) >> 1)) & 0xFF
            elif kind == 4:
                line[x] = (line[x] + paeth(left, up, upleft)) & 0xFF
            elif kind != 0:
                raise SystemExit(f"bad PNG filter {kind}")
        rows.append(bytes(line))
        prev = line
    if channels == 4:
        return width, height, b"".join(rows)
    out = bytearray()
    for row in rows:
        for x in range(0, len(row), 3):
            out += row[x:x + 3] + b"\xff"
    return width, height, bytes(out)


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    ico, out = Path(sys.argv[1]), Path(sys.argv[2])
    wanted = {int(s) for s in sys.argv[3:]}
    out.mkdir(parents=True, exist_ok=True)
    found = set()
    for width, height, image in entries(ico.read_bytes()):
        if width != height or (wanted and width not in wanted):
            continue
        w, h, rgba = png_to_rgba(image)
        if (w, h) != (width, height):
            raise SystemExit(f"{ico}: entry says {width}x{height}, its PNG is {w}x{h}")
        (out / f"{width}.png").write_bytes(image)
        (out / f"{width}.rgba").write_bytes(rgba)
        found.add(width)
    missing = wanted - found
    if missing:
        raise SystemExit(f"{ico}: no image of size {sorted(missing)}")


if __name__ == "__main__":
    main()
