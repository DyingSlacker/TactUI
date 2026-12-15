//
// 弹簧注册表与积分（固定 8 子步）+ 静止吸附。
//

#include "tact_internal.h"

namespace tacti {

void addSpring(Spring *s)
{
  // 满了不能静默丢掉：被丢的那根从此不被积分，模型值照改、屏上不动（点了没反应），
  // 而且只在“应用多加了一行”时才出现，最难查。置位让 modelFault() 查得出来。
  if (g_nsprings >= CAP_SPRINGS)
  {
    g_modelFault |= MF_SPRINGS;
    return;
  }
  g_springs[g_nsprings++] = s;
}

// 相位 7：弹簧积分（固定 8 子步）与静止吸附。
void integrateSprings(float dt, bool plain)
{
  // 读值钩子缺省：50 = 库的默认手感（与 demo 的 MOTION 出厂值一致）
  const int motion = clampi(TACT_APP.motion ? TACT_APP.motion() : 50, 0, 100);
  const float scale = 1.5f - motion / 100.f; // MOTION，默认 50；非法返回值夹取避免 NaN
  const float bounce = plain ? 0.f : BOUNCE;      // CALM 时关闭回弹
  const float h = dt / 8.f;
  for (int n = 0; n < g_nsprings; n++)
  {
    Spring *s = g_springs[n];
    // 静止弹簧直接跳过：省掉一次软浮点除法（C3 没有 FPU）。
    if (s->x == s->t && s->v == 0.f)
      continue;
    const float effResp = s->response * s->speed;
    if (s->cachedResp != effResp || s->cachedDamp != s->damping ||
        s->cachedScale != scale || s->cachedBounce != bounce)
    {
      const float invR = 1.f / (effResp * scale);
      s->cachedK = (6.2831853f * invR) * (6.2831853f * invR);
      s->cachedC = 12.566371f * clampf(1.f - (1.f - s->damping) * bounce, .35f, 1.f) * invR;
      s->cachedResp = effResp;
      s->cachedDamp = s->damping;
      s->cachedScale = scale;
      s->cachedBounce = bounce;
    }
    const float k = s->cachedK, c = s->cachedC;
    for (int i = 0; i < 8; i++)
    {
      s->v += ((s->t - s->x) * k - s->v * c) * h;
      s->x += s->v * h;
    }
    // snapMul 只对放大绘制的弹簧放宽：普通弹簧仍用原阈值，别的动效不变。
    const float snap = .002f * s->snapMul;
    if (fabsf(s->t - s->x) < snap && fabsf(s->v) < .02f * s->snapMul)
    {
      s->x = s->t;
      s->v = 0;
    }
  }
  // toast 现在是光标形变进度，不必钳负值：绘制端 clamp01，弹簧自然归位。
  // dlg/ld/toastMix 仍钳到 0，避免闪白。
  if (toastMix.t == 0.f && toastMix.x < 0.f)
    toastMix.x = toastMix.v = 0;
  if (dlg.t == 0.f && dlg.x < 0.f)
    dlg.x = dlg.v = 0;
  if (ld.t == 0.f && ld.x < 0.f)
    ld.x = ld.v = 0;

  if (toast.t == 0.f && toast.x <= 0.f)
    g_toastMorph = false;
}

} // namespace tacti