# -*- coding: utf-8 -*-
"""解析 u8g2 点阵字体二进制(lgfx_efont_cn_*.c)，离线算字符串宽度/高度。
用法: python tools/efont_metrics.py [字体名] "字符串1" "字符串2" ...
"""
import re, sys, os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
C_FILE = os.path.join(ROOT, ".pio/libdeps/cardputer-adv/M5GFX/src/lgfx/Fonts/efont/lgfx_efont_cn.c")


def load_array(name):
    txt = open(C_FILE, "rb").read().decode("utf-8", "replace")
    m = re.search(r"const uint8_t %s\[\]\s*=\s*\{" % name, txt)
    if not m:
        raise SystemExit("not found: " + name)
    start = txt.index("{", m.start()) + 1
    depth = 1
    i = start
    while depth:
        c = txt[i]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
        i += 1
    body = txt[start:i - 1]
    return bytearray(int(v) for v in re.findall(r"0x([0-9a-fA-F]{2})", body))


class U8g2:
    def __init__(self, data):
        self.d = data
        p = 0
        (self.glyph_cnt, self.b0, self.b1, self.bcw, self.bch,
         self.bcx, self.bcy, self.bdx) = data[p:p + 8]
        p = 8
        (self.max_w, self.max_h, self.x_off, self.y_off,
         self.ascent_A, self.descent_g, self.ascent_para, self.descent_para) = data[p:p + 8]
        p = 16
        # 跳过 unicode 区间表 (ranges: 0x00..0xFFFF 每项 4 字节, 以 0,0 结束)
        while True:
            a, b = data[p], data[p + 1]
            if a == 0 and b == 0:
                p += 2
                break
            p += 3 if data[p + 2] < 0x80 else 4
            if data[p - 1] == 0xFF:
                pass
        # 简化: 用已知结构重新扫描 ranges
        p = 16
        while True:
            a = data[p]
            b = data[p + 1]
            if a == 0 and b == 0:
                p += 2
                break
            if a == 0xFF and b == 0xFF:
                p += 2 + 2 + 2
            else:
                p += 2 + 2
        self.p_map = p
        self.enc = self._read_enc()

    def _read_enc(self):
        d = self.d
        p = self.p_map
        out = []
        while True:
            if d[p] == 0:
                p += 1
                break
            if d[p] == 0xFF and d[p + 1] == 0xFF:
                p += 2
                cnt = d[p] + 1
                p += 1
                l = [d[p + i] for i in range(cnt)]
                p += cnt
                out.extend(l)
            else:
                out.extend([d[p], d[p + 1]])
                p += 2
        return out, p


def bits(data, p, n, signed=False):
    v = 0
    for i in range(n):
        v = (v << 1) | ((data[p >> 3] >> (7 - (p & 7))) & 1)
        p += 1
    if signed and n and (v >> (n - 1)) & 1:
        v -= 1 << n
    return v, p


def glyph(f, uni):
    enc, p = f.enc
    idx = enc.index(uni) if uni in enc else None
    if idx is None:
        return None
    # 顺序解码每个字形，累积位偏移
    bp = 0
    cnt = len(enc)
    for i in range(cnt):
        w, bp = bits(f.d, bp, f.bcw)
        h, bp = bits(f.d, bp, f.bch)
        xo, bp = bits(f.d, bp, f.bcx)
        yo, bp = bits(f.d, bp, f.bcy)
        dx, bp = bits(f.d, bp, f.bdx)
        bpc = max(1, w) * max(1, h) * f.b0 + (max(1, w) * max(1, h)) * f.b1
        bp += bpc
        if i == idx:
            return dict(w=w, h=h, xo=xo, yo=yo, dx=dx)


def measure(f, s):
    total = 0
    for ch in s:
        g = glyph(f, ord(ch))
        if g is None:
            total += f.max_w if ord(ch) > 127 else 8
        else:
            total += g["dx"] if g["dx"] > 0 else g["w"]
    return total


if __name__ == "__main__":
    name = "lgfx_efont_cn_16"
    args = sys.argv[1:]
    if args and args[0].startswith("lgfx_"):
        name = args.pop(0)
    f = U8g2(load_array(name))
    print("%s: glyphs=%d max_w=%d max_h=%d ascent=%d descent=%d y_off=%d" %
          (name, f.glyph_cnt, f.max_w, f.max_h, f.ascent_A, f.descent_g, f.y_off))
    for ch in "计页码上下放眏停止遥控键盘运行中已暂停黑白空退回车左键右键滚轮敏感演"::
        pass
    samples = args or ["计时", "页码", "运行中", "已暂停", "上页", "下页", "放映", "停止",
                       "遥控", "键盘", "黑白", "空中飞鼠", "空格左键", "退格右键", "S3 黑白"]
    for s in samples:
        print("%-14s w=%3d  h=%2d" % (s, measure(f, s), f.max_h))
