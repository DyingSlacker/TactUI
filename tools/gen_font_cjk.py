# -*- coding: utf-8 -*-
"""从 BoutiqueBitmap9x9（精品點陣體9×9）的 BDF 生成 lib/TactUI/src/font_cjk.h。

用法:
    python gen_font_cjk.py <BDF 路径，支持 .gz> [-o 输出头文件]

规则（与 text()/width() 的 9×9 补字格约定一致）:
  - 只取非 ASCII 的 BMP 码点（U+0080..U+FFFF），ASCII 继续用 font5x7.h。
  - 能完整落进 CELL_W×CELL_H（9×9）屏幕格才收：屏幕基线在第 BASE_ROW 行
    （y=0），screen_row = BASE_ROW - y；放不下的变音符/超宽符号跳过（运行时
    按缺字占一个全角格）。
  - rows[CELL_H] 每行 1 个 uint16_t，bit c = 第 c 列（c=0 最左）；adv 取 BDF DWIDTH。
  - 按码点严格递增存入，运行时二分查找（带 RAM 小缓存）。
"""
import gzip
import hashlib
import os
import re
import sys

# 与 lib/TactUI/src/tact_config.h 的 TACT_CJK_CELL_W / CELL_H / FULL_ADV 一致，
# 生成前会校验；换字体格尺寸时两处一起改。
CELL_W = 9
CELL_H = 9
BASE_ROW = 6
FULL_ADV = 10


def read_text(path):
    if path.lower().endswith(".gz"):
        with gzip.open(path, "rb") as f:
            return f.read()
    with open(path, "rb") as f:
        return f.read()


def parse_glyphs(text):
    glyphs = []
    for b in text.split("STARTCHAR ")[1:]:
        enc = re.search(r"^ENCODING (-?\d+)", b, re.M)
        dw = re.search(r"^DWIDTH (-?\d+) (-?\d+)", b, re.M)
        bbx = re.search(r"^BBX (-?\d+) (-?\d+) (-?\d+) (-?\d+)", b, re.M)
        bm = re.search(r"^BITMAP\n(.*?)\nENDCHAR", b, re.S | re.M)
        if not (enc and dw and bbx and bm):
            continue
        cp = int(enc.group(1))
        if cp < 0:
            continue
        adv = int(dw.group(1))
        w, h, xo, yo = map(int, bbx.groups())
        rows = [int(x, 16) for x in bm.group(1).splitlines()]
        glyphs.append((cp, adv, w, h, xo, yo, rows))
    return glyphs


def normalize(glyph):
    """返回 (adv, rows[CELL_H])；装不进 CELL_W×CELL_H 格返回 None。"""
    cp, adv, w, h, xo, yo, bm = glyph
    if not (1 <= adv <= 255):
        return None
    if w <= 0 or w > CELL_W or h <= 0 or h > CELL_H:
        return None
    if xo < 0 or xo + w > CELL_W:
        return None
    # 屏幕基线在第 BASE_ROW 行：最上像素 y = yo + h - 1 映射到 row = BASE_ROW - y
    top = BASE_ROW - (yo + h - 1)
    bot = BASE_ROW - yo
    if top < 0 or bot > CELL_H - 1:
        return None
    out = [0] * CELL_H
    # BDF 位图每行按字节补齐：宽度 w 用 nbytes=(w+7)//8 字节，最左列是最高位。
    nbytes = (w + 7) // 8
    for ri, row in enumerate(bm):
        y = yo + h - 1 - ri
        r = BASE_ROW - y
        for c in range(w):
            if (row >> (8 * nbytes - 1 - c)) & 1:
                out[r] |= 1 << (xo + c)
    return adv, out


def check_config():
    cfg = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "lib", "TactUI", "src", "tact_config.h")
    if not os.path.exists(cfg):
        return
    with open(cfg, "r", encoding="utf-8") as f:
        s = f.read()
    for name, want in (("TACT_CJK_CELL_W", CELL_W), ("TACT_CJK_CELL_H", CELL_H), ("TACT_CJK_FULL_ADV", FULL_ADV)):
        m = re.search(r"#define\s+%s\s+(\d+)" % name, s)
        if not m or int(m.group(1)) != want:
            raise SystemExit("gen_font_cjk.py: %s=%d 与 tact_config.h 不一致（%s）" %
                             (name, want, m.group(1) if m else "未定义"))


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        return 2
    src = args[0]
    out_path = "lib/TactUI/src/font_cjk.h"
    if len(args) >= 3 and args[1] == "-o":
        out_path = args[2]
    check_config()

    raw = read_text(src)
    text = raw.decode("utf-8")
    sha = hashlib.sha256(raw).hexdigest()
    glyphs = parse_glyphs(text)

    chosen = []
    skipped = 0
    seen = set()
    for g in sorted(glyphs, key=lambda x: x[0]):
        cp = g[0]
        if cp < 0x80 or cp > 0xFFFF or cp in seen:
            continue
        seen.add(cp)
        norm = normalize(g)
        if norm is None:
            skipped += 1
            continue
        adv, rows = norm
        chosen.append((cp, adv, rows))

    for i in range(1, len(chosen)):
        assert chosen[i - 1][0] < chosen[i][0], "码点未严格递增"

    cjk = sum(1 for cp, _, _ in chosen if 0x4E00 <= cp <= 0x9FFF)
    exta = sum(1 for cp, _, _ in chosen if 0x3400 <= cp <= 0x4DBF)
    pun = sum(1 for cp, _, _ in chosen if 0x3000 <= cp <= 0x303F)
    full = sum(1 for cp, _, _ in chosen if 0xFF00 <= cp <= 0xFFEF)

    lines = []
    lines.append("#pragma once")
    lines.append("")
    lines.append("// 自动生成，请勿手改：tools/gen_font_cjk.py")
    lines.append("// 来源：精品點陣體9×9（BoutiqueBitmap9x9 v1.92，10px BDF），非 ASCII 的 9×9 补充字形。")
    lines.append("// 版权：2020-2022《字言字語》Cen-cyun, Liu. Luke Liu.；源字体含 M+ BITMAP FONTS")
    lines.append("//       (© 2002-2004 COZ) 与 ベストテン（BestTen-DOT）。")
    lines.append("// 许可：SIL Open Font License 1.1（保留字体名 BoutiqueBitmap / 精品點陣體 / 精品点阵体），")
    lines.append("//       全文见仓库根目录 OFL.txt。")
    lines.append("// 说明：ASCII 仍由 font5x7.h 提供；本表仅在 TACT_CJK_FONT=1 时编进固件。")
    lines.append("// 实测：BMP 内可落入 %d×%d 格的字形 %d 个（CJK 统一 %d / 扩展A %d / 标点 %d / 全半角 %d）。" %
                 (CELL_W, CELL_H, len(chosen), cjk, exta, pun, full))
    lines.append("// 源文件 SHA-256: %s" % sha)
    lines.append("//")
    lines.append("// 结构：cp 为 Unicode 码点（严格递增，供二分查找）；adv 为推进宽度（BDF DWIDTH）；")
    lines.append("// rows[%d] 为 %d 行点阵，每行 uint16_t 的 bit c 对应第 c 列（bit0 最左）。" % (CELL_H, CELL_H))
    lines.append("#include <stdint.h>")
    lines.append("")
    lines.append("struct TactWideGlyph")
    lines.append("{")
    lines.append("  uint16_t cp;")
    lines.append("  uint8_t adv;")
    lines.append("  uint16_t rows[%d];" % CELL_H)
    lines.append("};")
    lines.append('static_assert(sizeof(TactWideGlyph) == 22, "TactWideGlyph 布局必须紧凑为 22 字节");')
    lines.append("")
    lines.append("static const TactWideGlyph TACT_CJK_FONT_GLYPHS[] = {")
    for cp, adv, rows in chosen:
        rs = ",".join("0x%03X" % x for x in rows)
        lines.append("    {0x%04X,%d,{%s}}," % (cp, adv, rs))
    lines.append("};")
    lines.append("static const int TACT_CJK_FONT_N = (int)(sizeof(TACT_CJK_FONT_GLYPHS) / sizeof(TACT_CJK_FONT_GLYPHS[0]));")
    lines.append("")

    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    print("wrote %s: %d glyphs (cjk=%d extA=%d punct=%d fullwidth=%d), skipped %d non-ASCII BMP glyphs" %
          (out_path, len(chosen), cjk, exta, pun, full, skipped))
    return 0


if __name__ == "__main__":
    sys.exit(main())
