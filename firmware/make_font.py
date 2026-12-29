"""Bake Noto Sans KR, JP and SC glyphs for the P4. See docs/DEVELOPMENT.md."""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess

from PIL import ImageFont

ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "firmware/main"
REVISION = "d50d12f162efc7bde4ce60f64b03949c56c9f317"
SHA256 = {
    "KR": "194018e6b2b293a7964f037b25c0249ce1418bc9ab3c971060a03aa57861e252",
    "JP": "c2f3b4d463500a2ddcd3849cded1fceeb9fd6d1c32e6cbecd568453ba50fc68f",
    "SC": "a3041811a78c361b1de50f953c805e0244951c21c5bd412f7232ef0d899af0da",
}
FACES = [(17, 520), (20, 550), (22, 650), (24, 540), (27, 730), (30, 710)]
CAPTION_SIZE = 24
MAX_BYTES = 4608 * 1024  # includes the 16-byte glyph_t table in ui.c


def font_path(region, fetch):
    path = ROOT / ".tools" / f"NotoSans{region}.ttf"
    if path.exists():
        data = path.read_bytes()
    elif fetch:
        url = (f"https://raw.githubusercontent.com/google/fonts/{REVISION}/ofl/"
               f"notosans{region.lower()}/NotoSans{region}%5Bwght%5D.ttf")
        data = subprocess.check_output(["curl", "-q", "-fsS", "--retry", "2", "--max-time", "120", url])
    else:
        raise SystemExit(f"Missing {path.name}. Run with --fetch to download the fonts.")
    if hashlib.sha256(data).hexdigest() != SHA256[region]:
        raise SystemExit(f"Unexpected SHA-256 for {path.name}")
    if not path.exists():
        path.parent.mkdir(exist_ok=True)
        path.write_bytes(data)
    return path


def characters(first, last):
    return set(map(chr, range(first, last + 1)))


def ideographs(codec, last_row, count):
    # Both standards store level 1 and 2 ideographs from row 16 onwards.
    chars = {bytes((row, col)).decode(codec, errors="ignore")
             for row in range(0xB0, last_row + 1) for col in range(0xA1, 0xFF)}
    chars.discard("")  # unassigned cells
    if len(chars) != count:
        raise SystemExit(f"Incomplete {codec} mapping, expected {count} ideographs")
    return chars


def pack(mask, caption):
    # Match label() in ui.c. Rows are contiguous, MSB first. Only the end
    # of each glyph is padded to a byte boundary.
    pixels = bytes(mask)
    if caption:
        levels = pixels.translate(COVERAGE) + bytes(-len(pixels) % 4)
        return bytes((a << 6) | (b << 4) | (c << 2) | d
                     for a, b, c, d in zip(*[iter(levels)] * 4))
    pixels += bytes(len(pixels) % 2)
    return bytes((a & 0xF0) | (b >> 4) for a, b in zip(pixels[::2], pixels[1::2]))


# Round to the nearest of 0, 85, 170 and 255.
COVERAGE = bytes((v + 42) // 85 for v in range(256))


def generate(paths):
    labels = characters(32, 126) | set("□한국어English日本語简体中文Español")
    # Include the localized labels at every UI size. Voice prompts and note
    # extraction terms never appear as controls and need no extra UI faces.
    sources = [MAIN / name for name in ("ui.c", "ui_setup.inc", "ui_controls.inc")]
    for source in sources:
        labels.update("".join(re.findall(r'"((?:\\.|[^"\\\n])*)"', source.read_text(encoding="utf-8"))))

    korean = characters(0xAC00, 0xD7A3) | characters(0x3131, 0x318E)
    japanese = ideographs("euc_jp", 0xF4, 6355) | set("剝塡頰﨑髙")
    japanese |= characters(0x3041, 0x3096) | characters(0x3099, 0x30FF)
    japanese |= characters(0x31F0, 0x31FF) | characters(0xFF61, 0xFF9F)
    chinese = ideographs("gb2312", 0xF7, 6763)
    captions = labels | korean | japanese | chinese | characters(0xA0, 0xFF)
    captions |= characters(0x3000, 0x301F) | characters(0xFF01, 0xFF60)
    captions.update("‘’“”…‐‑–—―•‥‰′″※℃℉₩€￥￦←↑→↓↔≤≥≠≈∞★☆♪✓")
    captions.update("ĀāĒēĚěĪīŌōŪūǍǎǏǐǑǒǓǔǕǖǗǘǙǚǛǜŃńŇňǸǹḾḿ")

    rows = []
    data = bytearray()
    for size, weight in FACES:
        fonts = {key: ImageFont.truetype(str(path), size, layout_engine=ImageFont.Layout.BASIC)
                 for key, path in paths.items()}
        for font in fonts.values():
            font.set_variation_by_axes([weight])
        # Pillow draws .notdef for unsupported characters. Reject that shape
        # even when the character appears in the requested Unicode range.
        missing = {key: bytes(font.getmask("\uffff", mode="L")) for key, font in fonts.items()}
        caption = size == CAPTION_SIZE
        for char in sorted(captions if caption else labels):
            # Each Unicode scalar has one bitmap. Use Japanese forms for
            # shared kanji and SC forms for the remaining GB2312 characters.
            key = "JP" if char in japanese else "SC" if char in chinese else "KR"
            for region in dict.fromkeys((key, *fonts)):
                font = fonts[region]
                mask, (left, top) = font.getmask2(char, mode="L", anchor="ls")
                if bytes(mask) != missing[region]:
                    break
            else:
                raise SystemExit(f"No glyph for U+{ord(char):04X} {char!r}")
            w, h = mask.size
            advance = round(font.getlength(char))
            rows.append(f"    {{{ord(char)}, {size}, {w}, {h}, {left}, {top}, {advance}, {len(data)}}},")
            data.extend(pack(mask, caption))
    total = len(data) + 16 * len(rows)
    print(f"{len(rows)} glyphs, {len(data)} bitmap bytes, {total} bytes with glyph table")
    if total > MAX_BYTES:
        raise SystemExit(f"Font exceeds {MAX_BYTES} byte budget")
    header = "// Generated by firmware/make_font.py, Noto Sans KR, JP and SC (SIL OFL 1.1)\n"
    return {"font.bin": data, "font.inc": (header + "\n".join(rows) + "\n").encode("ascii")}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fetch", action="store_true", help="download missing pinned TTFs to .tools")
    parser.add_argument("--check", action="store_true", help="compare with checked-in assets without writing")
    args = parser.parse_args()
    paths = {key: font_path(key, args.fetch) for key in SHA256}
    for filename, contents in generate(paths).items():
        path = MAIN / filename
        if args.check:
            if contents != path.read_bytes():
                raise SystemExit(f"{filename} is out of date. Run python firmware/make_font.py")
        else:
            path.write_bytes(contents)


if __name__ == "__main__":
    main()
