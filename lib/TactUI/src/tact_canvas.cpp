//
// 帧缓冲绘制原语（与 HTML 同名同行为；内部每像素 1 字节，present 打包成 1bpp）。
// px/rect/text/shadow/dim 是每帧上万次调用的热点，保持在同一编译单元内，
// 让 text→rect 等调用链仍可被 -O2 内联。
//

#include "tact_internal.h"
#include "font5x7.h"
#if TACT_CJK_FONT
#include "font_cjk.h"
#endif

namespace tacti {

static const uint8_t BAYER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

void px(int x, int y, int mode)
{
  x += DX;
  y += DY + SLIDE_Y;
  if (x < clipL || x >= clipR || x < 0 || y < clipTop || x > 127 || y >= clipBottom || y < 0 || y > 63)
    return;
  const int i = y * 128 + x;
  fb[i] = mode == 2 ? (uint8_t)(fb[i] ^ 1) : (uint8_t)mode;
}

void rect(float x, float y, float w, float h, int mode, float density)
{
  // 与逐像素 px() 完全等价，但把边界判断提到循环外、直接写 fb。
  // 缩放转场时全屏抖动填充 + 图标重绘每帧上万次调用，这里省掉的是主要热点。
  int ix = JR(x) + DX, iy = JR(y) + DY + SLIDE_Y;
  const int iw = JR(w), ih = JR(h);
  if (iw <= 0 || ih <= 0)
    return;
  int x0 = ix, x1 = ix + iw, y0 = iy, y1 = iy + ih;
  if (x0 < clipL)
    x0 = clipL;
  if (x1 > clipR)
    x1 = clipR;
  if (y0 < clipTop)
    y0 = clipTop;
  if (y1 > clipBottom)
    y1 = clipBottom;
  if (x1 <= x0 || y1 <= y0)
    return;

  // density<=0 时 threshold<=0，BAYER 值全 >=0，逐像素比较恒假、一个点都不画，
  // 提前返回与跑完整个 Bayer 循环逐位等价（zoom 末段 density=0 走这里）。
  if (density <= 0.f)
    return;

  if (density >= 1.f)
  {
    for (int j = y0; j < y1; j++)
    {
      uint8_t *p = fb + j * 128 + x0;
      for (int i = x0; i < x1; i++)
      {
        *p = mode == 2 ? (uint8_t)(*p ^ 1) : (uint8_t)mode;
        ++p;
      }
    }
  }
  else
  {
    // 必须与 JS 的 `BAYER[...] >= density*16` 完全一致：保留小数阈值，
    // 不能先 (int) 截断，否则缩放填充阶段会少画/多画像素。
    // 16 个 BAYER 值的浮点比较与像素坐标无关，提到循环外算一次成位掩码，
    // 内层只做整数位测试——比较式逐字不变，求值从每像素降到每次调用 16 次。
    // 掩码按 BAYER 值（0..15 的置换）置位，内层也按值查，下标/值不可混用。
    const float threshold = density * 16.f;
    uint16_t mask = 0;
    for (int k = 0; k < 16; k++)
      if ((float)BAYER[k] < threshold)
        mask |= (uint16_t)(1u << BAYER[k]);
    for (int j = y0; j < y1; j++)
    {
      uint8_t *p = fb + j * 128 + x0;
      const int bayerRow = (j & 3) * 4;
      for (int i = x0; i < x1; i++)
      {
        if (mask & (1u << BAYER[bayerRow + (i & 3)]))
          *p = mode == 2 ? (uint8_t)(*p ^ 1) : (uint8_t)mode;
        ++p;
      }
    }
  }
}

void frameRect(float x, float y, float w, float h, float density)
{
  const int ix = JR(x), iy = JR(y), iw = JR(w), ih = JR(h);
  rect(ix, iy, iw, 1, 1, density);
  rect(ix, iy + ih - 1, iw, 1, 1, density);
  rect(ix, iy, 1, ih, 1, density);
  rect(ix + iw - 1, iy, 1, ih, 1, density);
}

void shadow(float x, float y, float w, float h, int o)
{
  const int ix = JR(x), iy = JR(y), iw = JR(w), ih = JR(h);
  if (iw <= 0 || ih <= 0)
    return;
  const int d = o - SHADOW; // 跳过区域相对阴影原点的偏移：i,j ∈ [d-1, d+w/h]
  const int bx = ix + SHADOW, by = iy + SHADOW;
  // 把 px() 里的 clip/DX/DY/SLIDE_Y 折叠到循环边界内，内层直接写 fb。
  const int x0 = max(0, clipL - DX - bx), x1 = min(iw, clipR - DX - bx);
  const int y0 = max(0, clipTop - DY - SLIDE_Y - by);
  const int y1 = min(ih, clipBottom - DY - SLIDE_Y - by);
  if (x1 <= x0 || y1 <= y0)
    return;
  for (int j = y0; j < y1; j++)
  {
    const bool skipRow = (j >= d - 1 && j <= d + ih);
    uint8_t *row = fb + (by + j + DY + SLIDE_Y) * 128 + bx + DX;
    for (int i = x0; i < x1; i++)
    {
      if (skipRow && i >= d - 1 && i <= d + iw)
        continue;
      row[i] = 1;
    }
  }
}

static const TactGlyph *glyph(char c)
{
  const uint8_t i = (uint8_t)c;
  return i < 128 ? g_glyphMap[i] : 0;
}

// UTF-8 解码：返回码点与占用字节数。非法/截断序列按 1 字节的 U+FFFD 处理，
// 保证逐字节前进、不读出字符串末尾的 NUL。
struct Utf8Cp
{
  uint32_t cp;
  uint8_t len;
};

static bool utf8Cont(uint8_t b) { return (b & 0xC0) == 0x80; }

static Utf8Cp utf8Next(const char *s)
{
  const uint8_t b0 = (uint8_t)s[0];
  if (b0 < 0x80)
    return {b0, 1};
  if ((b0 & 0xE0) == 0xC0 && utf8Cont((uint8_t)s[1]))
  {
    const uint32_t cp = ((uint32_t)(b0 & 0x1F) << 6) | ((uint8_t)s[1] & 0x3F);
    if (cp >= 0x80)
      return {cp, 2};
  }
  else if ((b0 & 0xF0) == 0xE0 && utf8Cont((uint8_t)s[1]) && utf8Cont((uint8_t)s[2]))
  {
    const uint32_t cp = ((uint32_t)(b0 & 0x0F) << 12) | (((uint32_t)s[1] & 0x3F) << 6) |
                        ((uint8_t)s[2] & 0x3F);
    if (cp >= 0x800)
      return {cp, 3};
  }
  else if ((b0 & 0xF8) == 0xF0 && utf8Cont((uint8_t)s[1]) && utf8Cont((uint8_t)s[2]) &&
           utf8Cont((uint8_t)s[3]))
  {
    const uint32_t cp = ((uint32_t)(b0 & 0x07) << 18) | (((uint32_t)s[1] & 0x3F) << 12) |
                        (((uint32_t)s[2] & 0x3F) << 6) | ((uint8_t)s[3] & 0x3F);
    if (cp >= 0x10000 && cp <= 0x10FFFF)
      return {cp, 4};
  }
  return {0xFFFD, 1};
}

#if TACT_CJK_FONT
// 按码点二分查补充字形表（12129 项，已按 cp 严格递增）。
// 进中文页时每帧几十个汉字都要查；表在 flash（XIP），二分查找 14 次互相依赖的
// 随机读在 C3 上很贵（实测 4 行列表 draw 5.5 ms、进页缩放 ~18 ms/帧）。
// 加一层 128 槽直接映射 RAM 缓存：命中时零 flash 探测，未找到的字形也缓存，
// 同一屏文字跨帧复用后基本全命中。命中结果只取决于 const 字形表，像素不变。
#ifndef TACT_CJK_CACHE_N
#define TACT_CJK_CACHE_N 128
#endif
static const TactWideGlyph *g_cjkCachePtr[TACT_CJK_CACHE_N];
static uint16_t g_cjkCacheCp[TACT_CJK_CACHE_N]; // 0 = 空槽（表里没有 U+0000）
static const TactWideGlyph *wideGlyph(uint32_t cp)
{
  if (cp == 0 || cp > 0xFFFF)
    return 0;
  const uint16_t key = (uint16_t)cp;
  const int slot = (key ^ (key >> 6)) & (TACT_CJK_CACHE_N - 1);
  if (g_cjkCacheCp[slot] == key)
    return g_cjkCachePtr[slot];
  int lo = 0, hi = TACT_CJK_FONT_N - 1;
  const TactWideGlyph *found = 0;
  while (lo <= hi)
  {
    const int mid = (lo + hi) >> 1;
    const uint16_t c = TACT_CJK_FONT_GLYPHS[mid].cp;
    if (c == key)
    {
      found = &TACT_CJK_FONT_GLYPHS[mid];
      break;
    }
    if (c < key)
      lo = mid + 1;
    else
      hi = mid - 1;
  }
  g_cjkCacheCp[slot] = key;
  g_cjkCachePtr[slot] = found;
  return found;
}
#endif

float width(const char *s, float k)
{
  if (!s || !*s)
    return 0.f;
  int total = 0; // 各字符推进格之和（ASCII 6、补充字形取 adv、非 ASCII 缺字取全角推进）
  for (const char *p = s; *p;)
  {
    const Utf8Cp u = utf8Next(p);
    p += u.len;
    if (u.cp < 0x80)
    {
#if TACT_CJK_FONT
      // 启用补字库时空格收紧到 3px（混合中英文的行里 6px 空格太松），
      // 与 text() 的推进一致；关闭时保持旧版 6·k，冻结基线不变。
      total += u.cp == ' ' ? 3 : 6;
#else
      total += 6; // 与旧版逐字节 6·k 完全一致
#endif
      continue;
    }
#if TACT_CJK_FONT
    const TactWideGlyph *g = wideGlyph(u.cp);
    total += g ? (int)g->adv : TACT_CJK_FULL_ADV;
#else
    total += TACT_CJK_FULL_ADV; // 关闭补字库：多字节字符仍占一个全角占位格
#endif
  }
  return (float)(total - 1) * k;
}

// 文本的像素直写器：字形亮点的坐标本来就是整数格，直接写 fb，不再逐点调
// rect()。rect() 每次要 4 次软浮点取整（JR），单次约 5.7µs；9×9 汉字每字 30+
// 个亮点，一屏 14 个字就把一帧拖到 6.5ms（进页缩放时屏外 10 行全画 -> 12ms+，
// 直接掉帧）。这里一次 text() 只取一次裁剪/位移/密度，逐点只做整数比较。
struct TextCtx
{
  int x0, x1, y0, y1; // 内容坐标下的裁剪区（DX/DY/SLIDE_Y 已扣除）
  uint16_t mask;      // density<1 时的 Bayer 掩码（按 BAYER 值 0..15 置位）
  int mode;
  bool solid;         // density>=1
};
static inline void textSpan(const TextCtx &c, int x, int y, int w, int h)
{
  const int ax0 = x < c.x0 ? c.x0 : x;
  const int ax1 = x + w > c.x1 ? c.x1 : x + w;
  const int ay0 = y < c.y0 ? c.y0 : y;
  const int ay1 = y + h > c.y1 ? c.y1 : y + h;
  if (ax1 <= ax0 || ay1 <= ay0)
    return;
  const int sx = DX, sy = DY + SLIDE_Y;
  if (c.solid)
  {
    for (int j = ay0; j < ay1; j++)
    {
      uint8_t *p = fb + (j + sy) * 128 + ax0 + sx;
      for (int i = ax0; i < ax1; i++)
      {
        *p = c.mode == 2 ? (uint8_t)(*p ^ 1) : (uint8_t)c.mode;
        ++p;
      }
    }
  }
  else
  {
    for (int j = ay0; j < ay1; j++)
    {
      uint8_t *p = fb + (j + sy) * 128 + ax0 + sx;
      const int by = ((j + sy) & 3) * 4;
      for (int i = ax0; i < ax1; i++)
      {
        if (c.mask & (1u << BAYER[by + ((i + sx) & 3)]))
          *p = c.mode == 2 ? (uint8_t)(*p ^ 1) : (uint8_t)c.mode;
        ++p;
      }
    }
  }
}

// k 允许是小数（面板展开时字从 1 倍放大到 2/3 倍），必须逐列取整，不能先取整 k。
void text(const char *s, float x, float y, float k, int mode, float density)
{
  if (!s || density <= 0.f)
    return;
  // 16.16 定点累加代替逐列 floorf()：每帧文字量很大，C3 软浮点下这是主要热点。
  // 与 JS 的 Math.round(x+i*k) 逐像素等价（误差 < 1/65536 像素）。
  const int32_t step = (int32_t)(k * 65536.f);
  int32_t accX = floor32((x + 0.5f) * 65536.f);
  const int32_t accY0 = floor32((y + 0.5f) * 65536.f);
  // 整段文字在垂直方向完全落进裁剪区外时直接返回：缩放转场里 10 行列表都会
  // 调 text()，屏外行原先仍逐字解码、逐像素调 rect()（进中文页掉帧的主因之一）。
  // 取 ASCII 7 行与补字格高度的大者；提前返回与逐像素裁剪后的空结果等价。
#if TACT_CJK_FONT
  const int textRows = TACT_CJK_CELL_H > 7 ? TACT_CJK_CELL_H : 7;
  // 9×9 补字比 5×7 ASCII 高 2 行，底边与 ASCII 对齐时视觉偏低 1px：补字分支
  // 统一上移 1px（随缩放 k，即 -step）。早退范围按上移后的实际行范围取。
  const int32_t cjkY0 = accY0 - step;
  const int yTop = (cjkY0 >> 16) + DY + SLIDE_Y;
  const int yBot = ((cjkY0 + textRows * step) >> 16) + DY + SLIDE_Y;
#else
  const int yTop = (accY0 >> 16) + DY + SLIDE_Y;
  const int yBot = ((accY0 + 7 * step) >> 16) + DY + SLIDE_Y;
#endif
  if (yBot <= clipTop || yTop >= clipBottom)
    return;
  TextCtx ctx;
  ctx.x0 = clipL - DX;
  ctx.x1 = clipR - DX;
  ctx.y0 = clipTop - DY - SLIDE_Y;
  ctx.y1 = clipBottom - DY - SLIDE_Y;
  ctx.mode = mode;
  ctx.solid = density >= 1.f;
  ctx.mask = 0;
  if (!ctx.solid)
  {
    // 与 rect() 的密度判定逐字一致：threshold = density*16，按 BAYER 值置位。
    const float threshold = density * 16.f;
    for (int q = 0; q < 16; q++)
      if ((float)BAYER[q] < threshold)
        ctx.mask |= (uint16_t)(1u << BAYER[q]);
  }
  for (const char *p = s; *p;)
  {
    const Utf8Cp u = utf8Next(p);
    p += u.len;
    if (u.cp < 0x80)
    {
      // ASCII 路径逐字不变：仍走 font5x7.h 的 5 列 × 7 行、6·k 推进。
      const TactGlyph *g = glyph((char)u.cp);
#if TACT_CJK_FONT
      // 中英混排文案常写成 "WiFi 无线" 这类小写缩写：旧字库只有 A-Z，缺字会
      // 留出空档（图上是 "W F  无线"）。启用补字库时小写退到大写字形；关闭时
      // 仍保持旧行为，冻结基线逐帧不变。
      if (!g && u.cp >= 'a' && u.cp <= 'z')
        g = glyph((char)(u.cp - 'a' + 'A'));
#endif
      if (g)
        for (int i = 0; i < 5; i++)
        {
          const int X = accX >> 16;
          const int w = (int)((accX + step) >> 16) - X;
          int32_t accY = accY0;
          const uint8_t col = g->col[i];
          for (int j = 0; j < 7; j++)
          {
            if ((col >> j) & 1)
            {
              const int Y = accY >> 16;
              const int h = (int)((accY + step) >> 16) - Y;
              textSpan(ctx, X, Y, w, h);
            }
            accY += step;
          }
          accX += step;
        }
      else
#if TACT_CJK_FONT
        accX += (u.cp == ' ' ? 2 : 5) * step; // 空格收紧到 3·k，其余缺字仍占 6*k
#else
        accX += 5 * step; // 缺字/空格不落墨，但仍占一个字符格（共 6*k）
#endif
      accX += step; // 每字符前进 6*k（空格启用补字库时为 3*k）
      continue;
    }
#if TACT_CJK_FONT
    const TactWideGlyph *wg = wideGlyph(u.cp);
    if (wg)
    {
      // 补充字形：TACT_CJK_CELL_W 列 × TACT_CJK_CELL_H 行，固定点取整与 ASCII
      // 同式；行坐标每列重置到 cjkY0（accY0 上移 1px·k）。行位图是 uint16_t。
      int32_t cx = accX;
      for (int i = 0; i < TACT_CJK_CELL_W; i++)
      {
        const int X = cx >> 16;
        const int w = (int)((cx + step) >> 16) - X;
        const uint16_t colBit = (uint16_t)(1u << i);
        int32_t cy = cjkY0;
        for (int j = 0; j < TACT_CJK_CELL_H; j++)
        {
          if (wg->rows[j] & colBit)
          {
            const int Y = cy >> 16;
            const int h = (int)((cy + step) >> 16) - Y;
            textSpan(ctx, X, Y, w, h);
          }
          cy += step;
        }
        cx += step;
      }
      accX += (int32_t)wg->adv * step; // 推进按 BDF DWIDTH（全角 10，半角 5 等）
      continue;
    }
#endif
    accX += TACT_CJK_FULL_ADV * step; // 非 ASCII 缺字：占一个全角格，不落墨
  }
}

void dim()
{
  // 与逐像素 px(i,j,0) 等价：先把 clip/DX/DY 折叠成源坐标范围，
  // 再按 (i+j)&1 的奇偶从首个命中列起步进 2，省掉每列的裁剪与奇偶判断。
  const int x0 = max(0, clipL - DX);
  const int x1 = min(128, clipR - DX);
  if (x1 <= x0)
    return;
  const int y0 = max(0, clipTop - DY - SLIDE_Y);
  const int y1 = min(64, clipBottom - DY - SLIDE_Y);
  for (int j = y0; j < y1; j++)
  {
    uint8_t *row = fb + (j + DY + SLIDE_Y) * 128 + DX;
    int i = x0;
    if (((i + (j & 1)) & 1) == 0)
      ++i;
    for (; i < x1; i += 2)
      row[i] = 0;
  }
}

} // namespace tacti

// 公共只读视图 API（声明见 tact_ui.h，tact:: 门面见 tact_view.h）。
float tact_text_width(const char *s, float k)
{
  return tacti::width(s, k);
}