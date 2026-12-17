#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
gen_hzk10_and_pinyin.py
1. Packs all 8,178 GB2312 glyphs (0xA1A1..0xF7FE, 87x94) from
   fusion-pixel-10px-monospaced-zh_hans.bdf into 8 ROM banks (Banks 32..39,
   hzk10_0.bin .. hzk10_7.bin, 16 bytes/glyph = 1,024 glyphs/bank, 16,384 B/bank).
   16-byte glyph format (10x10 px in top-left of 16x10 box):
     bytes[0..9]  = high 8 bits (cols 0..7) of scanlines 0..9
     bytes[10..14]= packed low 2 bits (cols 8..9) of pairs of scanlines:
                    byte[10 + k] = ((row[2k]_lo2 & 0xC0) >> 0) | ((row[2k+1]_lo2 & 0xC0) >> 2)
                    Then in C/ASM:
                      dst[4k + 1] = b & 0xC0;
                      dst[4k + 3] = (b << 4) & 0xC0;
     byte[15]     = 0x00 (padding to exact 16-byte power-of-two stride!)

2. Builds exact 6,768-entry GB2312 Pinyin Initial lookup table (0xB0A1..0xF7FE,
   72x94 = 6,768 bytes) from Perl's Unicode::Collate::CJK::Pinyin CLDR data
   with standard Mainland Mandarin polyphonic primary-reading overrides!
"""

import os
import re

FDIR = os.environ.get("FUSION_PIXEL_FONT_DIR", os.path.expanduser("~/tools/fusion-pixel-font"))
BDF_10 = os.path.join(FDIR, "fusion-pixel-10px-monospaced-zh_hans.bdf")
PINYIN_PM = os.environ.get("PERL_PINYIN_PM", "/usr/share/perl/5.36.0/Unicode/Collate/CJK/Pinyin.pm")

HERE = os.path.dirname(os.path.abspath(__file__))
SRC_DIR = os.path.join(HERE, "..", "source")
FONT_DIR = os.path.join(SRC_DIR, "font")


def load_bdf_all(path):
    ascent = 9
    glyphs = {}
    with open(path, "r", encoding="utf-8") as f:
        enc, dw, bbx, in_bmp, rows = None, 0, (0, 0, 0, 0), False, []
        for raw in f:
            line = raw.strip()
            if line.startswith("FONT_ASCENT "):
                ascent = int(line.split()[1])
            elif line.startswith("ENCODING "):
                enc = int(line.split()[1])
            elif line.startswith("DWIDTH "):
                dw = int(line.split()[1])
            elif line.startswith("BBX "):
                p = line.split()
                bbx = (int(p[1]), int(p[2]), int(p[3]), int(p[4]))
            elif line == "BITMAP":
                in_bmp, rows = True, []
            elif line == "ENDCHAR":
                if in_bmp and enc is not None and enc >= 0:
                    glyphs[enc] = (dw, bbx[0], bbx[1], bbx[2], bbx[3], rows)
                in_bmp, enc = False, None
            elif in_bmp:
                rows.append((int(line, 16), len(line) * 4))
    return ascent, glyphs


def render_16x10(ascent, g):
    out = [0] * 10
    if not g:
        return out
    dw, bw, bh, bx, by, rows = g
    top_y = ascent - (by + bh)
    for r_idx, (val, bit_w) in enumerate(rows):
        py = top_y + r_idx
        if 0 <= py < 10:
            for c_idx in range(bw):
                if (val >> (bit_w - 1 - c_idx)) & 1:
                    px = bx + c_idx
                    if 0 <= px < 10:
                        out[py] |= (1 << (15 - px))
    return out


def pack_glyph16(rows16):
    b = [0] * 16
    for r in range(10):
        b[r] = (rows16[r] >> 8) & 0xFF
    for k in range(5):
        lo_even = rows16[2 * k] & 0xC0      # bits 7..6
        lo_odd  = rows16[2 * k + 1] & 0xC0  # bits 7..6
        b[10 + k] = lo_even | (lo_odd >> 4)
    b[15] = 0
    return bytes(b)


def load_unicode_pinyin_initials():
    u2init = {}
    cur_letter = None
    in_data = False
    with open(PINYIN_PM, "r", encoding="utf-8") as f:
        for raw in f:
            line = raw.strip()
            if line == "__DATA__":
                in_data = True
                continue
            if not in_data:
                continue
            if line == "__END__":
                break
            m = re.match(r"^FDD0-([0-9A-Fa-f]{4})$", line)
            if m:
                cur_letter = chr(int(m.group(1), 16)).upper()
                continue
            if cur_letter:
                for tok in line.split():
                    if re.match(r"^[0-9A-Fa-f]{4,5}$", tok):
                        cp = int(tok, 16)
                        if cp not in u2init:
                            u2init[cp] = cur_letter

    # Standard Mandarin / Game-title polyphonic primary overrides
    overrides = {
        "恶": "E",   # 标准普通话主读音 e4
        "卡": "K",   # 云端弹球 / 卡牌 (ka, not qia)
        "重": "Z",   # 重(zhong4) 标准主读音首字母 Z
        "长": "C",   # 长城 / 队长
        "藏": "C",   # 收藏 / 宝藏 (cang/zang)
        "传": "C",   # 传(chuan2/zhuan4) 首字母 C/Z，取常用主音 C
        "弹": "D",   # 炸弹人 (dan)
        "斗": "D",   # 地牢探险记 / 格斗
        "行": "X",   # 飞行 / 行动
        "奇": "Q",   # 神奇宝贝 / 传奇
        "塞": "S",   # 星夜传传说
        "调": "T",   # 调整
        "乐": "L",   # 快乐 / 音乐(Y) -> L
        "瓦": "W",   # 瓦力欧
        "萨": "S",   # 萨姆斯
    }
    for ch, let in overrides.items():
        u2init[ord(ch)] = let
    return u2init


def gb2312_level1_initial(c1, c2):
    """Fallback exact GB2312 Level-1 Pinyin boundary table."""
    code = (c1 << 8) | c2
    bounds = [
        (0xB0A1, 0xB0C4, 'A'), (0xB0C5, 0xB2C0, 'B'), (0xB2C1, 0xB4ED, 'C'),
        (0xB4EE, 0xB6E9, 'D'), (0xB6EA, 0xB7A1, 'E'), (0xB7A2, 0xB8C0, 'F'),
        (0xB8C1, 0xB9FD, 'G'), (0xB9FE, 0xBBF6, 'H'), (0xBBF7, 0xBFA5, 'J'),
        (0xBFA6, 0xC0AB, 'K'), (0xC0AC, 0xC2E7, 'L'), (0xC2E8, 0xC4C2, 'M'),
        (0xC4C3, 0xC5B5, 'N'), (0xC5B6, 0xC5BD, 'O'), (0xC5BE, 0xC6D9, 'P'),
        (0xC6DA, 0xC8BA, 'Q'), (0xC8BB, 0xC8F5, 'R'), (0xC8F6, 0xCBF9, 'S'),
        (0xCBFA, 0xCDD9, 'T'), (0xCDDA, 0xCEF3, 'W'), (0xCEF4, 0xD188, 'X'),  # 0xD1B8!
    ]
    # Exact standard GB2312 Level-1 boundaries:
    std = [
        (0xB0A1, 'A'), (0xB0C5, 'B'), (0xB2C1, 'C'), (0xB4EE, 'D'),
        (0xB6EA, 'E'), (0xB7A2, 'F'), (0xB8C1, 'G'), (0xB9FE, 'H'),
        (0xBBF7, 'J'), (0xBFA6, 'K'), (0xC0AC, 'L'), (0xC2E8, 'M'),
        (0xC4C3, 'N'), (0xC5B6, 'O'), (0xC5BE, 'P'), (0xC6DA, 'Q'),
        (0xC8BB, 'R'), (0xC8F6, 'S'), (0xCBFA, 'T'), (0xCDDA, 'W'),
        (0xCEF4, 'X'), (0xD1B9, 'Y'), (0xD4D1, 'Z'),
    ]
    if code < 0xB0A1 or code > 0xD7F9:
        return None
    res = 'A'
    for start, ch in std:
        if code >= start:
            res = ch
    return res


def main():
    os.makedirs(FONT_DIR, exist_ok=True)
    asc10, g10 = load_bdf_all(BDF_10)

    # 1. Build 8,178-glyph 10px GB2312 blob (8 * 16,384 = 131,072 B -> Banks 32..39)
    full_blob = bytearray()
    valid_glyphs = 0
    for c1 in range(0xA1, 0xF8):      # 87 rows
        for c2 in range(0xA1, 0xFF):  # 94 cols -> 8,178 glyphs
            raw = bytes([c1, c2])
            try:
                ch = raw.decode("gbk")
                g = g10.get(ord(ch))
            except Exception:
                g = None
            if g is not None:
                valid_glyphs += 1
            rows16 = render_16x10(asc10, g)
            full_blob.extend(pack_glyph16(rows16))

    assert len(full_blob) == 8178 * 16  # 130,848 B
    # Pad to exact 8 * 16,384 = 131,072 B
    full_blob.extend(b"\x00" * (8 * 16384 - len(full_blob)))

    for bi in range(8):
        bank_no = 32 + bi
        bin_path = os.path.join(FONT_DIR, f"hzk10_{bi}.bin")
        with open(bin_path, "wb") as f:
            f.write(full_blob[bi * 16384 : (bi + 1) * 16384])

        s_path = os.path.join(SRC_DIR, f"hzk10_{bi}.s")
        s_txt = (
            f"; Auto-generated GB2312 10x10 font slice {bi} (ROM bank {bank_no})\n"
            f"\t.module hzk10_{bi}\n"
            f"\t.area _CODE_{bank_no}\n"
            f"\t.globl _hzk10_{bi}\n"
            f"_hzk10_{bi}::\n"
            f'\t.incbin "source/font/hzk10_{bi}.bin"\n'
        )
        with open(s_path, "w", encoding="utf-8") as f:
            f.write(s_txt)

    # 2. Build 6,768-byte GB2312 Pinyin Initial table (0xB0A1..0xF7FE) -> source/pinyin_table.inc
    u2init = load_unicode_pinyin_initials()
    py_bytes = []
    mapped_cnt = 0
    for c1 in range(0xB0, 0xF8):      # 72 rows (Level 1 + Level 2)
        for c2 in range(0xA1, 0xFF):  # 94 cols = 6,768 slots
            let = None
            try:
                ch = bytes([c1, c2]).decode("gbk")
                # For Level-1 (except 0xD7FA..0xD7FE), GB2312 standard order is authoritative,
                # with explicit overrides taking priority, else u2init for Level-2!
                if 0xB0 <= c1 <= 0xD7 and not (c1 == 0xD7 and c2 > 0xF9):
                    let = gb2312_level1_initial(c1, c2)
                    # Check if u2init has one of our explicit game-title overrides
                    if ch in "恶卡重长藏传弹斗行奇塞调乐瓦萨":
                        let = u2init[ord(ch)]
                else:
                    let = u2init.get(ord(ch))
            except Exception:
                let = None
            bval = ord(let) if let else 0
            if bval:
                mapped_cnt += 1
            py_bytes.append(bval)

    assert len(py_bytes) == 6768
    lines = [
        "/* Auto-generated 6,768-entry GB2312 (Level-1 & Level-2) Pinyin Initial Table */",
        "static const UINT8 S6_PY_GB2312[6768] = {",
    ]
    for i in range(0, len(py_bytes), 24):
        chunk = ",".join(f"0x{b:02X}" for b in py_bytes[i : i + 24])
        lines.append(f"  {chunk},")
    lines.append("};")
    with open(os.path.join(SRC_DIR, "pinyin_table.inc"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")

    # Sanity-check common game names!
    for sample in ["动作冒险", "影音书屋", "星夜冒险", "方块消消乐", "跳跳乐加强版", "云端弹球", "地牢探险记"]:
        inits = []
        for ch in sample:
            if ord(ch) < 0x80:
                if ch.isalnum():
                    inits.append(ch.upper())
            else:
                gb = ch.encode("gbk")
                idx = (gb[0] - 0xB0) * 94 + (gb[1] - 0xA1)
                inits.append(chr(py_bytes[idx]))
        print(f"  [Pinyin Check] {sample:16s} -> {''.join(inits)}")

    print(f"[gen_hzk10_and_pinyin] OK: {valid_glyphs}/8178 10px glyphs packed into hzk10_0..7, {mapped_cnt}/6768 Pinyin initials!")


if __name__ == "__main__":
    main()
