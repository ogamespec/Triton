#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Одноразовый конвертер: assets/images/*.bmp (BI_RGB, 24/32bpp) -> PNG для
браузерной версии. Только stdlib, запускается вручную на хосте с репозиторием."""
import struct
import sys
import zlib
from pathlib import Path


def png_chunk(tag: bytes, payload: bytes) -> bytes:
    return (struct.pack(">I", len(payload)) + tag + payload
            + struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF))


def bmp_to_png(src: Path, dst: Path) -> None:
    data = src.read_bytes()
    off = struct.unpack("<I", data[10:14])[0]
    w, h = struct.unpack("<ii", data[18:26])
    bpp = struct.unpack("<H", data[28:30])[0]
    comp = struct.unpack("<I", data[30:34])[0]
    if comp != 0:
        raise SystemExit(f"{src}: сжатый BMP не поддержан ({comp})")
    w, h = abs(w), abs(h)
    row_size = ((w * bpp // 8) + 3) & ~3
    rows = [data[off + y * row_size: off + y * row_size + w * bpp // 8] for y in range(h)]
    if h == abs(h):  # bottom-up bitmap
        rows.reverse()

    raw = bytearray()
    stride_out = w * (4 if bpp == 32 else 3)
    for row in rows:
        px = bytearray(stride_out)
        if bpp == 32:  # BGRA -> RGBA
            px[0::4], px[1::4], px[2::4], px[3::4] = row[2::4], row[1::4], row[0::4], row[3::4]
            color_type = 6
        else:          # BGR -> RGB
            px[0::3], px[1::3], px[2::3] = row[2::3], row[1::3], row[0::3]
            color_type = 2
        raw += b"\x00" + px  # фильтр 0 на каждую строку

    ihdr = struct.pack(">IIBBBBB", w, h, 8, color_type, 0, 0, 0)
    png = (b"\x89PNG\r\n\x1a\n"
           + png_chunk(b"IHDR", ihdr)
           + png_chunk(b"IDAT", zlib.compress(bytes(raw), 9))
           + png_chunk(b"IEND", b""))
    dst.write_bytes(png)
    print(f"{src.name} {w}x{h} {bpp}bpp -> {dst.name} ({dst.stat().st_size // 1024} KB)")


def main() -> None:
    here = Path(__file__).parent
    out = here.parent / "frontend" / "assets"
    out.mkdir(parents=True, exist_ok=True)
    for name in ("title_bg", "station_bg"):
        bmp_to_png(here.parent.parent / "assets" / "images" / f"{name}.bmp", out / f"{name}.png")
    # мотив иконки — кристалл трития из игры (та же иконка, что у SDL-версии)
    bmp_to_png(here.parent.parent / "assets" / "icon.bmp", out / "favicon.png")


if __name__ == "__main__":
    sys.exit(main())
