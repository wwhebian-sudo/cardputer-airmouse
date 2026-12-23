# -*- coding: utf-8 -*-
"""生成 M5Burner 封面图（1200x675）。
右侧是按真机界面重排的产品渲染（2 倍尺寸），文字尺寸用 bbox 自适应，保证不压字。
用法: python tools/make_cover.py
"""
import os
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "dist", "cover.png")

W, H = 1200, 675
BOLD = "C:/Windows/Fonts/msyhbd.ttc"
REG = "C:/Windows/Fonts/msyh.ttc"

img = Image.new("RGB", (W, H), (9, 13, 22))
d = ImageDraw.Draw(img)

for y in range(H):
    t = y / H
    d.line([(0, y), (W, y)], fill=(int(9 + 7 * t), int(13 + 11 * t), int(22 + 17 * t)))


def fit(path, text, target_h):
    """二分找字号，让这串字的墨迹高度≈target_h。"""
    lo, hi = 8, 400
    best = lo
    while lo <= hi:
        mid = (lo + hi) // 2
        fnt = ImageFont.truetype(path, mid)
        bb = d.textbbox((0, 0), text, font=fnt)
        h = bb[3] - bb[1]
        if h <= target_h:
            best, lo = mid, mid + 1
        else:
            hi = mid - 1
    return ImageFont.truetype(path, best)


def put(xy, text, path, target_h, fill, anchor="lt"):
    fnt = fit(path, text, target_h)
    d.text(xy, text, font=fnt, fill=fill, anchor=anchor)
    return fnt


# ---------------- 左侧文案 ----------------
put((72, 92), "M5STACK  CARDPUTER  ADV", BOLD, 24, (90, 122, 168))
put((72, 140), "空中飞鼠翻页笔", BOLD, 76, (240, 246, 255))
put((74, 246), "老师上课，一只手就够", REG, 34, (158, 182, 216))

y = 322
for b in ["空格 = 下一页，del = 上一页",
          "按住 Opt 转动机身 = 空中飞鼠",
          "屏幕实时看 计时 / 页码 / 电量",
          "BLE 直连，Windows、macOS 免驱"]:
    d.ellipse([76, y + 12, 92, y + 28], fill=(70, 220, 160))
    put((108, y), b, REG, 27, (200, 214, 234))
    y += 56

put((74, 596), "v1.0.0  ·  BLE 复合 HID（键盘 / 鼠标 / 多媒体）  ·  NimBLE", REG, 20, (78, 106, 146))

# ---------------- 右侧：界面 2 倍渲染 ----------------
SX, SY, SC = 686, 168, 2


def px(v):
    return SX + v * SC


def py(v):
    return SY + v * SC


def box(x, y, w, h, fill=None, outline=None, radius=0, width=1):
    d.rounded_rectangle([px(x), py(y), px(x + w), py(y + h)], radius=radius * SC,
                        fill=fill, outline=outline, width=width)


d.rounded_rectangle([SX - 16, SY - 16, SX + 240 * SC + 16, SY + 135 * SC + 16],
                    radius=18, fill=(16, 20, 30), outline=(38, 60, 88), width=2)
box(0, 0, 240, 135, fill=(9, 13, 22), radius=3)

# 顶栏
box(0, 0, 240, 21, fill=(15, 21, 34))
d.line([px(0), py(21), px(240), py(21)], fill=(34, 78, 112), width=2)
box(6, 4, 48, 14, fill=(0, 96, 84), radius=7)
put((px(30), py(11)), "遥控", REG, 13, (160, 255, 228), "mm")
put((px(62), py(11)), "Alt 切层", REG, 12, (126, 142, 170), "lm")
d.ellipse([px(131), py(8), px(137), py(14)], fill=(70, 220, 130))
put((px(190), py(11)), "88%", REG, 12, (150, 168, 194), "rm")
box(196, 5, 24, 11, outline=(110, 130, 158), radius=2)
d.rectangle([px(220), py(8), px(222), py(13)], fill=(110, 130, 158))
d.rectangle([px(198), py(7), px(216), py(14)], fill=(70, 220, 130))

# 左卡片：计时
box(6, 25, 133, 78, fill=(22, 30, 47), outline=(42, 58, 84), radius=8)
put((px(14), py(28)), "计时", REG, 13, (118, 138, 168))
put((px(15), py(46)), "08:42", BOLD, 30, (232, 240, 250))
d.ellipse([px(15), py(91), px(23), py(99)], fill=(70, 230, 140))
put((px(28), py(95)), "运行中", REG, 13, (70, 230, 140), "lm")

# 右卡片：页码
box(145, 25, 89, 78, fill=(22, 30, 47), outline=(42, 58, 84), radius=8)
put((px(152), py(28)), "页码", REG, 13, (118, 138, 168))
put((px(189), py(44)), "12", BOLD, 38, (90, 205, 255), "mt")
put((px(189), py(96)), "S3 黑白", REG, 12, (118, 138, 168), "mm")

# 底部两颗键帽
for i, (act, key, acc) in enumerate([("上页", "DEL", False), ("下页", "SPACE", True)]):
    x0 = i * 123
    box(x0, 104, 117, 28, fill=(25, 34, 52), radius=8,
        outline=(0, 110, 100) if acc else None, width=2)
    put((px(x0 + 57), py(112)), act, REG, 14,
        (120, 230, 220) if acc else (190, 204, 226), "mm")
    put((px(x0 + 57), py(125)), key, BOLD, 9,
        (70, 150, 140) if acc else (112, 128, 154), "mm")

put((SX, SY + 135 * SC + 34), "240×135 横屏仪表盘 · 真机效果 2×", REG, 18, (96, 124, 160))

os.makedirs(os.path.dirname(OUT), exist_ok=True)
img.save(OUT)
print("saved", OUT, img.size)
