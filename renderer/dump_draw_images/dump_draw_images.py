import os
import re
import struct
import zlib

HEADER_PATH = r"../tr_draw_images.h"
OUT_DIR = os.path.join(os.path.dirname(__file__), "imgs")

IMAGES = [
    ("GIMP_IMAGE_rle_pixel_data", 128, 128, "logo_128x128.png"),
    ("EN_LOADING_rle_pixel_data", 256, 32, "loading_en_256x32.png"),
    ("FR_LOADING_rle_pixel_data", 256, 32, "loading_fr_256x32.png"),
    ("ES_LOADING_rle_pixel_data", 256, 32, "loading_es_256x32.png"),
    ("DE_LOADING_rle_pixel_data", 256, 32, "loading_de_256x32.png"),
]


def parse_arrays(path: str) -> dict[str, bytes]:
    with open(path, "r", encoding="utf-8") as f:
        text = f.read()
    arrays = {}
    pattern = re.compile(
        r"static\s+const\s+unsigned\s+char\s+(\w+)\s*\[\d+\]\s*=\s*\{(.*?)\};",
        re.S,
    )
    for name, body in pattern.findall(text):
        vals = [int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", body)]
        arrays[name] = bytes(vals)
    return arrays


def decode_rle(src: bytes, size: int) -> bytes:
    dst = bytearray()
    i = 0
    while len(dst) < size and i < len(src):
        length = src[i]
        i += 1
        if length & 128:
            count = (length - 128) or 256
            px = src[i : i + 4]
            i += 4
            dst.extend(px * count)
        else:
            nbytes = length * 4
            dst.extend(src[i : i + nbytes])
            i += nbytes
    return bytes(dst[:size])


def write_png_rgba(path: str, width: int, height: int, rgba: bytes) -> None:
    def chunk(tag: bytes, data: bytes) -> bytes:
        return (
            struct.pack(">I", len(data))
            + tag
            + data
            + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
        )

    stride = width * 4
    raw = b"".join(b"\x00" + rgba[y * stride : (y + 1) * stride] for y in range(height))
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    png = (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", ihdr)
        + chunk(b"IDAT", zlib.compress(raw, 9))
        + chunk(b"IEND", b"")
    )
    with open(path, "wb") as f:
        f.write(png)


def main() -> None:
    os.makedirs(OUT_DIR, exist_ok=True)
    arrays = parse_arrays(HEADER_PATH)
    for sym, w, h, filename in IMAGES:
        rgba = decode_rle(arrays[sym], w * h * 4)
        out_path = os.path.join(OUT_DIR, filename)
        write_png_rgba(out_path, w, h, rgba)
        print(f"Wrote {out_path} ({w}x{h})")


if __name__ == "__main__":
    main()
