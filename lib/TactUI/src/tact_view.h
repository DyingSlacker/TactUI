#pragma once

//
// 只读视图门面（公共 API）：文本测宽、当前页面、空闲计时复位。
// 只依赖 tact_ui.h 的 C 级接口，不引入内核内部头（tact_internal.h）。
// 函数体见 tact_canvas.cpp / tact_api.cpp；只是几个内联包装，固件开销可忽略。
//

#include "tact_ui.h"

namespace tact {

// 文本像素宽，与 text() 同口径：ASCII 6·k、补字按 BDF DWIDTH、末尾减 1 格；
// 空串/NULL 返回 0；k 可为小数（1.5f/2.f 等）。
inline float textWidth(const char *s, float k = 1.f) { return tact_text_width(s, k); }

// 当前底层页面（toast/加载框等覆盖层不改变结果；对话框/面板/时间页各算一页）。
inline TactPage page() { return tact_page(); }

// 清零空闲计时：应用侧活动（如长按 PTT）期间调用，避免被自动睡眠误判。
inline void idleReset() { tact_idle_reset(); }

} // namespace tact
