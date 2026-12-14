#pragma once

//
// 自检探针：demo_app 与自检脚本之间的那一层。
//
// 正式固件里这里全是编译期常量与内联空实现，一个字节都不生成；自检固件里转到
// src/demo_probe.cpp（回调计数器、只建不上屏的测试项、脚本要用的 tact_demo_* 导出面）。
// 目的：demo_app.cpp 只写内容，不再出现 #if TACT_SELFTEST。
//

#include "tact_model.h"

namespace demo_probe {

// 自检固件的菜单树必须是**冻结**的：加一行就改像素，冻结段的哈希基线就不能用了。
// 正式固件不受这条限制（树末尾追加 TOAST / DIALOG / BEEP / GAMMA / OFFSET）。
#if TACT_SELFTEST
constexpr bool kFrozenTree = true;
// 自检固件不弹 toast：卡片会盖住后续几帧，送屏的像素就不再是纯绘制结果。
constexpr bool kSuppressToasts = true;
#else
constexpr bool kFrozenTree = false;
constexpr bool kSuppressToasts = false;
#endif

// 小组件屏数：正式固件恒 4 屏（内联常量，不占内存）；自检固件默认 1 屏保持
// 冻结前缀，脚本要测多屏时用 setWidgetPages() / tact_demo_widgets() 临时改。
#if TACT_SELFTEST
int widgetPages();
void setWidgetPages(int n);
#else
inline int widgetPages() { return 4; }
inline void setWidgetPages(int) {}
#endif

// ---- 回调计数与测试项装配 ----
// 自检固件：实现在 demo_probe.cpp。正式固件：内联空实现 —— 编译后连调用都不生成，
// 所以 demo_app 里可以无条件写 demo_probe::noteChanged()，不用包 #if。
#if TACT_SELFTEST
void resetCounters();               // 冷启动归零，与引擎的 g_changeCalls 同步
void noteChanged();                 // TactApp.changed 被调一次
void noteRestored();                // TactApp.restored（批量恢复只应报一次）
void noteGroupClosed(bool changed); // TactApp.groupClosed，附带“这趟真的改过”
void noteAct(const tact::Item *it); // 动作行被触发（空项不计数）
// 只建不上屏的测试项（action / num / fnum）：挂在自检树里会改池下标与像素，
// 所以建完不挂，由脚本直接对着句柄验机制。act = demo 的动作回调（PING 行用它）。
void buildExtraItems(void (*act)(tact::Item *));
#else
inline void resetCounters() {}
inline void noteChanged() {}
inline void noteRestored() {}
inline void noteGroupClosed(bool) {}
inline void noteAct(const tact::Item *) {}
inline void buildExtraItems(void (*)(tact::Item *)) {}
#endif

} // namespace demo_probe

#if TACT_SELFTEST
namespace tacti {
// ---- 内容侧探针：demo_app.cpp 提供给自检脚本的句柄与文案函数 ----
// 正式固件里没人从外部引用它们（等于文件内可见）；只有自检固件在这里声明出来，
// 让 demo_probe.cpp 能读计数器、换屏数、取文案。代价是这几个指针在正式固件里
// 不再被当成“未引用的 static”优化掉，RAM +8 B（见 CHANGELOG）。
extern tact::Item *g_theme;      // 单选组（THEME → DARK/LIGHT/AUTO）
extern tact::Item *g_invert;     // INVERT 开关
extern tact::Item *g_bright;     // BRIGHTNESS 数值行
extern tact::Item *g_alerts;     // 复选组（ALERTS → 5 个勾选项）
extern tact::Item *g_dlgSub[4];  // 对话框变体（脚本直接打开指定变体）
const char *groupText(const tact::Item *g);   // 组关闭文案（“组名 选中项/勾总数”）
const char *changeText(const tact::Item *it); // 提交提示文案
} // namespace tacti
#endif
