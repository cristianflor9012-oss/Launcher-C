#!/usr/bin/env python3
"""
Generate crisp pixel-art icons (PNG, Windows .ico, macOS .icns) for C Launcher
using only the Python standard library (zero external packages needed).
"""

from __future__ import annotations

import struct
import zlib
from pathlib import Path


def render_voxel_c_rgba(size: int) -> bytes:
    """Render a crisp Minecraft-inspired grass/emerald block icon with a white 'C' emblem."""
    pixels = bytearray(size * size * 4)
    grid = 16
    for py in range(size):
        gy = (py * grid) // size
        for px in range(size):
            gx = (px * grid) // size
            idx = (py * size + px) * 4

            border = gx == 0 or gx == grid - 1 or gy == 0 or gy == grid - 1
            if border:
                r, g, b = 18, 24, 20
            else:
                # Subtle pixel texture variation
                n = ((gx * 73 + gy * 37) ^ (gx * gy)) & 3
                if gy <= 4 or (gy == 5 and ((gx + n) % 3 != 0)):
                    # Top emerald grass band
                    r, g, b = (56 + n * 7, 166 + n * 8, 62 + n * 6)
                    if gy == 1:
                        r, g, b = (88 + n * 6, 208 + n * 6, 92 + n * 6)
                else:
                    # Soil block base
                    r, g, b = (92 + n * 7, 64 + n * 5, 42 + n * 4)

                # Bold pixel 'C' glyph across center (gx 4..11, gy 4..12)
                in_c = (4 <= gx <= 11 and 4 <= gy <= 12) and not (7 <= gx <= 11 and 7 <= gy <= 9)
                shadow_c = (5 <= gx <= 12 and 5 <= gy <= 13) and not (8 <= gx <= 12 and 8 <= gy <= 10)
                if in_c:
                    r, g, b = 242, 252, 244
                elif shadow_c:
                    r, g, b = int(r * 0.45), int(g * 0.45), int(b * 0.45)

            pixels[idx + 0] = min(255, r)
            pixels[idx + 1] = min(255, g)
            pixels[idx + 2] = min(255, b)
            pixels[idx + 3] = 255
    return bytes(pixels)


def encode_png(rgba: bytes, width: int, height: int) -> bytes:
    def chunk(tag: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    raw_rows = bytearray()
    stride = width * 4
    for y in range(height):
        raw_rows.append(0)
        raw_rows.extend(rgba[y * stride : (y + 1) * stride])

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", ihdr)
        + chunk(b"IDAT", zlib.compress(bytes(raw_rows), 9))
        + chunk(b"IEND", b"")
    )


def encode_ico(sizes: list[int]) -> bytes:
    """Encode modern PNG-compressed multi-resolution Windows .ico."""
    pngs = [encode_png(render_voxel_c_rgba(s), s, s) for s in sizes]
    header = struct.pack("<HHH", 0, 1, len(sizes))
    dir_entries = bytearray()
    offset = 6 + 16 * len(sizes)
    for sz, png_data in zip(sizes, pngs):
        w = 0 if sz >= 256 else sz
        h = 0 if sz >= 256 else sz
        dir_entries.extend(struct.pack("<BBBBHHII", w, h, 0, 0, 1, 32, len(png_data), offset))
        offset += len(png_data)
    return header + bytes(dir_entries) + b"".join(pngs)


def encode_icns(size_tags: list[tuple[bytes, int]]) -> bytes:
    """Encode modern PNG-backed macOS .icns archive."""
    chunks = bytearray()
    for tag, sz in size_tags:
        png_data = encode_png(render_voxel_c_rgba(sz), sz, sz)
        chunks.extend(tag + struct.pack(">I", 8 + len(png_data)) + png_data)
    return b"icns" + struct.pack(">I", 8 + len(chunks)) + bytes(chunks)


def main() -> None:
    root = Path(__file__).resolve().parent
    out_dir = root / "assets"
    out_dir.mkdir(parents=True, exist_ok=True)

    (out_dir / "C_Launcher.png").write_bytes(encode_png(render_voxel_c_rgba(256), 256, 256))
    (out_dir / "C_Launcher.ico").write_bytes(encode_ico([16, 32, 48, 64, 128, 256]))
    (out_dir / "C_Launcher.icns").write_bytes(
        encode_icns([
            (b"ic07", 128),
            (b"ic08", 256),
            (b"ic09", 512),
            (b"ic10", 1024),
        ])
    )
    print(f"[icons] Generated PNG, ICO, and ICNS in {out_dir}")


if __name__ == "__main__":
    main()
