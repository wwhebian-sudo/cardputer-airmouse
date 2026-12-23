"""从 M5GFX 源码里解析 GFX 字体的 xAdvance，离线算出字符串像素宽度。
用途：改 UI 前先量一下，避免文字溢出 240×135 的小屏。
"""
import re
import sys
from pathlib import Path

FONT_DIR = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(".pio/libdeps/cardputer-adv/M5GFX/src/lgfx/Fonts/GFXFF")


def load_glyphs(name: str):
    path = FONT_DIR / f"{name}.h"
    src = path.read_text(encoding="utf-8", errors="ignore")
    m = re.search(rf"{name}Glyphs\[\]\s*PROGMEM\s*=\s*\{{(.*?)\}};", src, re.S)
    if not m:
        raise SystemExit(f"glyph array not found: {name}")
    body = re.sub(r"//.*", "", m.group(1))
    nums = [int(x) for x in re.findall(r"-?\d+", body)]
    glyphs = [tuple(nums[i:i + 6]) for i in range(0, len(nums) - 5, 6)]
    # 每个字形: bitmapOffset, width, height, xAdvance, xOffset, yOffset
    return glyphs


def width_of(font: str, text: str, first_char: int = 0x20) -> int:
    glyphs = load_glyphs(font)
    total = 0
    for ch in text:
        o = ord(ch)
        i = o - first_char
        if 0 <= i < len(glyphs):
            total += glyphs[i][3]
        else:
            total += 8
    return total


if __name__ == "__main__":
    tests = {
        "FreeSansBold9pt7b": ["NEXT", "PREV", "F5", "STOP", "NEXT >", "< PREV", "RUN", "PAUSE",
                              "REMOTE", "TYPING", "BT", "100%", "88%"],
        "FreeSans9pt7b": ["NEXT", "PREV", "F5", "STOP", "REMOTE", "TYPING", "BT", "100%", "88%",
                          "PRESENTER", "TIME", "SLIDE", "S3 B/W"],
        "FreeSansBold18pt7b": ["00:00", "100:00", "AIR MOUSE"],
        "FreeSansBold24pt7b": ["99", "999"],
        "FreeSansBold12pt7b": ["AIR MOUSE", "00:00"],
    }
    for font, strs in tests.items():
        for s in strs:
            print(f"{font:22s} {width_of(font, s):4d}px  {s!r}")
