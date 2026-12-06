import os
import re
import struct
import zlib

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
HEADER_PATH = os.path.normpath(os.path.join(BASE_DIR, "..", "tr_draw_images.h"))
IMGS_DIR = os.path.join(BASE_DIR, "imgs")

IMAGES = [
    ("GIMP_IMAGE_rle_pixel_data", 128, 128, "logo_128x128.png"),
    ("EN_LOADING_rle_pixel_data", 256, 32, "loading_en_256x32.png"),
    ("FR_LOADING_rle_pixel_data", 256, 32, "loading_fr_256x32.png"),
    ("ES_LOADING_rle_pixel_data", 256, 32, "loading_es_256x32.png"),
    ("DE_LOADING_rle_pixel_data", 256, 32, "loading_de_256x32.png"),
]


def paeth_predictor(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def read_png_rgba(path: str) -> tuple[int, int, bytes]:
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a valid PNG file")

    pos = 8
    width = height = bit_depth = color_type = interlace = 0
    idat = bytearray()
    while pos < len(data):
        length = struct.unpack(">I", data[pos : pos + 4])[0]
        tag = data[pos + 4 : pos + 8]
        payload = data[pos + 8 : pos + 8 + length]
        pos += 12 + length
        if tag == b"IHDR":
            width, height, bit_depth, color_type, comp, filt, interlace = struct.unpack(
                ">IIBBBBB", payload
            )
        elif tag == b"IDAT":
            idat.extend(payload)
        elif tag == b"IEND":
            break

    if bit_depth != 8 or color_type not in (2, 6) or interlace != 0:
        raise ValueError(
            f"{path}: unsupported PNG format (bit_depth={bit_depth}, color_type={color_type}, interlace={interlace}); expected 8-bit non-interlaced RGB/RGBA"
        )

    bpp = 4 if color_type == 6 else 3
    stride = width * bpp
    raw = zlib.decompress(bytes(idat))
    out = bytearray()
    prev_row = bytes(stride)
    idx = 0

    for _ in range(height):
        ftype = raw[idx]
        idx += 1
        row = bytearray(raw[idx : idx + stride])
        idx += stride
        if ftype == 1:  # Sub
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 0xFF
        elif ftype == 2:  # Up
            for i in range(stride):
                row[i] = (row[i] + prev_row[i]) & 0xFF
        elif ftype == 3:  # Average
            for i in range(stride):
                left = row[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + ((left + prev_row[i]) >> 1)) & 0xFF
        elif ftype == 4:  # Paeth
            for i in range(stride):
                left = row[i - bpp] if i >= bpp else 0
                up_left = prev_row[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + paeth_predictor(left, prev_row[i], up_left)) & 0xFF
        elif ftype != 0:
            raise ValueError(f"{path}: unsupported PNG filter type {ftype}")

        prev_row = bytes(row)
        if bpp == 4:
            out.extend(row)
        else:
            for i in range(0, stride, 3):
                out.extend((row[i], row[i + 1], row[i + 2], 255))

    return width, height, bytes(out)


def encode_rle(rgba: bytes) -> bytes:
    """Encode RGBA bytes into GIMP RLE format compatible with DecodeRle in tr_draw.c."""
    pixels = [rgba[i : i + 4] for i in range(0, len(rgba), 4)]
    n = len(pixels)
    out = bytearray()
    i = 0
    while i < n:
        # Check for a repeat run of at least 2 identical pixels (max 127 so length != 128)
        run = 1
        while i + run < n and run < 127 and pixels[i + run] == pixels[i]:
            run += 1
        if run >= 2:
            out.append(128 + run)
            out.extend(pixels[i])
            i += run
            continue

        # Literal run (max 127 pixels, stopping before a repeat run of >= 2)
        lit_start = i
        lit_len = 1
        i += 1
        while i < n and lit_len < 127:
            if i + 1 < n and pixels[i] == pixels[i + 1]:
                break
            lit_len += 1
            i += 1
        out.append(lit_len)
        for p in pixels[lit_start : lit_start + lit_len]:
            out.extend(p)

    return bytes(out)


def format_c_array(name: str, data: bytes) -> str:
    lines = [f"static const unsigned char {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 16):
        chunk = data[i : i + 16]
        hex_vals = ",".join(f"0x{b:02x}" for b in chunk)
        comma = "," if i + 16 < len(data) else ""
        lines.append(f"    {hex_vals}{comma}")
    lines.append("};")
    return "\n".join(lines)


def main() -> None:
    with open(HEADER_PATH, "r", encoding="utf-8") as f:
        header_text = f.read()

    for sym, expected_w, expected_h, filename in IMAGES:
        img_path = os.path.join(IMGS_DIR, filename)
        w, h, rgba = read_png_rgba(img_path)
        if (w, h) != (expected_w, expected_h):
            raise ValueError(
                f"{img_path}: expected {expected_w}x{expected_h}, got {w}x{h}"
            )
        rle = encode_rle(rgba)
        new_block = format_c_array(sym, rle)
        pattern = re.compile(
            rf"static\s+const\s+unsigned\s+char\s+{re.escape(sym)}\s*\[\d+\]\s*=\s*\{{.*?\}};",
            re.S,
        )
        header_text, count = pattern.subn(new_block, header_text, count=1)
        if count != 1:
            raise RuntimeError(f"Could not find array {sym} in {HEADER_PATH}")
        print(f"Packed {filename} ({w}x{h}) -> {sym}[{len(rle)}]")

    with open(HEADER_PATH, "w", encoding="utf-8", newline="\n") as f:
        f.write(header_text)
    print(f"Updated {HEADER_PATH}")


if __name__ == "__main__":
    main()
