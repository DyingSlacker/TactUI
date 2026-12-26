#pragma once

//
// 公共 API 门面：文本测宽、当前页面、空闲计时复位、屏幕节能阈值（只读 + 运行期设置），
// 以及 SYNC 加载框标题/宽度（供自定义 loadContent 排版）。
// 只依赖 tact_ui.h 的 C 级接口，不引入内核内部头（tact_internal.h）。
// 函数体见 tact_canvas.cpp / tact_api.cpp；只是几个内联包装，固件开销可忽略。
//

#include "tact_ui.h"

namespace tact {

// 文本像素宽，与 text() 同口径：ASCII 6·k、补字按 BDF DWIDTH、末尾减 1 格；
// 空串/NULL 返回 0；k 可为小数（1.5f/2.f 等）。
inline float textWidth(const char *s, float k = 1.f) { return tact_text_width(s, k); }

// SYNC 加载框：当前标题（K_SYNC 项文案，rowLabel 可覆盖）与按文字自适应的宽度
// （56..128，居中 x=64）；在 loadContent(x,y) 里据此画标题/分隔线即可随标题伸缩。
inline const char *loadTitle() { return tact_load_title(); }
inline float loadWidth() { return tact_load_width(); }

// 当前底层页面（toast/加载框等覆盖层不改变结果；对话框/面板/时间页各算一页）。
inline TactPage page() { return tact_page(); }

// 清零空闲计时：应用侧活动（如长按 PTT）期间调用，避免被自动睡眠误判。
inline void idleReset() { tact_idle_reset(); }

// 屏幕节能阈值（运行期可调，下一帧生效）：
//   dimSec  空闲超过多少秒变暗（<=0 关闭）；lum 变暗亮度倍率 0..1；
//   sleepSec 空闲超过多少秒询问 autoSleep() 熄屏（<=0 关闭）。
//   tact::setSleepTiming(15.f, 60.f, 0.35f);   恢复成宏默认用 TACT_DIM_SEC 等。
inline void setSleepTiming(float dimAfterSec, float sleepAfterSec, float lum)
{
  tact_set_sleep_timing(dimAfterSec, sleepAfterSec, lum);
}
inline float dimSec() { return tact_dim_sec(); }
inline float sleepSec() { return tact_sleep_sec(); }
inline float dimLum() { return tact_dim_lum(); }

} // namespace tact
