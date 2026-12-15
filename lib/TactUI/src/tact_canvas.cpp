//
// 帧缓冲绘制原语（与 HTML 同名同行为；内部每像素 1 字节，present 打包成 1bpp）。
// px/rect/text/shadow/dim 是每帧上万次调用的热点，保持在同一编译单元内，
// 让 text→rect 等调用链仍可被 -O2 内联。
//

#include "tact_internal.h"
#include "font5x7.h"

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

float width(const char *s, float k)
{
  const int n = s ? (int)strlen(s) : 0;
  return n > 0 ? (float)(n * 6 - 1) * k : 0.f;
}

// k 允许是小数（面板展开时字从 1 倍放大到 2/3 倍），必须逐列取整，不能先取整 k。
void text(const char *s, float x, float y, float k, int mode, float density)
{
  if (!s)
    return;
  // 16.16 定点累加代替逐列 floorf()：每帧文字量很大，C3 软浮点下这是主要热点。
  // 与 JS 的 Math.round(x+i*k) 逐像素等价（误差 < 1/65536 像素）。
  const int32_t step = (int32_t)(k * 65536.f);
  int32_t accX = floor32((x + 0.5f) * 65536.f);
  const int32_t accY0 = floor32((y + 0.5f) * 65536.f);
  for (const char *p = s; *p; ++p)
  {
    const TactGlyph *g = glyph(*p);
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
            rect(X, Y, w, h, mode, density);
          }
          accY += step;
        }
        accX += step;
      }
    else
      accX += 5 * step; // 缺字/空格不落墨，但仍占一个字符格（共 6*k）
    accX += step; // 每字符前进 6*k（上面 5 列已加 5*k）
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