#pragma once

//
// 基础工具（JS: clamp / lerp / Math.round）—— header-only，热点保持内联。
//

#include <stdint.h>

namespace tacti {

inline float clampf(float v, float a = 0.f, float b = 1.f) { return v < a ? a : (v > b ? b : v); }
inline float clamp01(float v) { return clampf(v, 0.f, 1.f); }
inline int clampi(int v, int a, int b) { return v < a ? a : (v > b ? b : v); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
// Math.round(v)：避免每次调用 floorf()（C3 没有 FPU，软浮点函数调用很贵）。
inline int JR(float v)
{
  const float t = v + 0.5f;
  const int i = (int)t; // 截断向零
  return (t < 0.f && (float)i != t) ? i - 1 : i;
}
// 16.16 定点的向下取整：正数与 (int32_t) 截断逐位一致，负数修正向零截断的偏差。
inline int32_t floor32(float v)
{
  const int32_t i = (int32_t)v;
  return (v < 0.f && (float)i != v) ? i - 1 : i;
}

struct R
{
  float x, y, w, h;
};

inline R makeR(float x, float y, float w, float h)
{
  R r = {x, y, w, h};
  return r;
}

} // namespace tacti