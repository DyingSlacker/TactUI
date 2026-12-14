//
// 自检探针的实现（仅 -DTACT_SELFTEST=1 编译；正式固件里这个 TU 是空的）。
//
// 装三样东西，都是“测试要用的、但不属于应用内容”的：
//   1. 回调计数：appChanged/appRestored/appGroupClosed/appAct 里各记一笔，
//      脚本拿它和引擎自己的计数字段交叉验证（只调一次、空项不触发、批量恢复不回声）。
//   2. 只建不上屏的测试项：自检树是冻结的，加一行就改像素，所以 RNG/FIX/PING/PONG
//      建出来但不挂进树，脚本直接对着句柄验机制。
//   3. tact_demo_* 导出面：脚本要用的句柄、文案函数与临时开关。
//
// 相关内容（菜单树、页面、图标）仍在 src/demo_app.cpp；两边通过 demo_probe.h 接头：
// demo_app 只在回调里调 demo_probe::noteXxx()，正式固件里那些是内联空函数。
//

#include "tact_internal.h" // say / pushLevel / lvl / dlgFrom / 屏幕状态

#include "demo_probe.h"

#if TACT_SELFTEST

namespace {

// 回调计数：只服务自检，正式固件里连变量都不存在。
int s_changes = 0;
int s_restores = 0;    // restored() 被调了几次：批量恢复只应报一次
int s_groups = 0;      // groupClosed() 被调了几次
int s_groupChanges = 0; // 其中“这一趟真的改过”的次数
int s_acts = 0;        // 动作行被触发的次数（含集中兜底）
int s_widgetPages = 1; // 小组件屏数：自检默认 1 屏（冻结前缀），脚本可临时改

// 只建不挂的项（见文件头第 2 条）：buildExtraItems() 装配，脚本经 tact_demo_* 取用。
tact::Item *s_actFn = 0;   // 自带 act 函数
tact::Item *s_actNull = 0; // 没有 act 函数 → 落到 TactApp.onAct 兜底
tact::Item *s_rng = 0;     // 自定义取值域的数值行（0..999 步进 10）
tact::Item *s_fnum = 0;    // 定点小数行（值 246 = 24.6）

} // namespace

namespace demo_probe {

void resetCounters()
{
  s_changes = 0;
  s_restores = 0;
  s_groups = s_groupChanges = 0;
  s_acts = 0;
}

void noteChanged() { s_changes++; }
void noteRestored() { s_restores++; }

void noteGroupClosed(bool changed)
{
  s_groups++;
  if (changed)
    s_groupChanges++;
}

int widgetPages() { return s_widgetPages; }
void setWidgetPages(int n) { s_widgetPages = n; }

void noteAct(const tact::Item *it)
{
  if (it) // 空项不该计数：脚本用“3 次调用只涨 2”验证这一点
    s_acts++;
}

void buildExtraItems(void (*act)(tact::Item *))
{
  // 必须在所有可见项之后建：池下标不挪，冻结段的像素与探针因此完全不受影响。
  s_actFn = tact::action("PING", act);
  s_actNull = tact::action("PONG", 0);
  s_rng = tact::num("RNG", 500, 0, 999, 10);
  // 定点小数行：与整数行同一个 kind，只是显示多一个小数点。246 表示 24.6，
  // 域 20.0..30.0、每次 ±1.0。
  s_fnum = tact::fnum("FIX", 246, 200, 300, 10, 1);
}

} // namespace demo_probe

namespace tacti {

// ---- 脚本导出面：只有自检固件编这一块（句柄声明见 demo_probe.h）----

// 提交回调的累计次数（runRadioScript 交叉验证引擎计数器）。
int tact_demo_changes() { return s_changes; }
// restored() 的次数（SET 段验证批量恢复只报一次、且不回写）。
int tact_demo_restores() { return s_restores; }
// groupClosed() 的调用次数与其中 changed=true 的次数。
int tact_demo_groups() { return s_groups; }
int tact_demo_group_changes() { return s_groupChanges; }
// 组关闭文案（GROUP 段校验，只格式化不上屏）。
const char *tact_demo_group_text(const Item *g) { return groupText(g); }
// 复选组的同一份文案（单选报“组名 选中项”，复选报“组名 勾/总”）。
const char *tact_demo_alerts_text() { return groupText(g_alerts); }
// 动作行（ACT 段验证分派与兜底两条路径）。
Item *tact_demo_act(int which) { return which ? s_actNull : s_actFn; }
int tact_demo_acts() { return s_acts; }
// 自定义取值域的数值行（ACT 段验证 setNum 按域夹取）。
Item *tact_demo_rng() { return s_rng; }
Item *tact_demo_fnum() { return s_fnum; }
// 复选组（ACT 段验证 bits/setBits）。
Item *tact_demo_alerts() { return g_alerts; }
// 把几个设置项交给脚本，验证写入门面（tact::setIndex/setOn/setNum）。
Item *tact_demo_theme() { return g_theme; }
Item *tact_demo_invert() { return g_invert; }
Item *tact_demo_bright() { return g_bright; }
// 回调提示文案（FAULT 段校验 toast 内容，只格式化、不上屏）。
const char *tact_demo_change_text(const Item *it) { return changeText(it); }
// 临时切换小组件屏数（runWidgetScript 用）。
void tact_demo_widgets(int n) { demo_probe::setWidgetPages(n); }
// 弹一条指定图标的 toast（runToastIconScript 用）。
void tact_demo_toast(int icon) { say("ICON TEST", icon); }
// 直接打开指定变体的对话框（runDialogScript 用）。不依赖菜单导航：压入一个临时
// 层级，让 cur() 指向对应变体项，并把卡片起始点设回屏幕中心。
void tact_demo_dialog(int kind)
{
  if (!pushLevel(g_dlgSub, 4))
    return;
  lvl().sel = clampi(kind, 0, 3);
  dlgFrom = makeR(63, 31, 2, 2);
  dlgItem = cur();
  dlgTick.x = dlgTick.v = 0.f;
  choice = 0;
  screen = SC_DIALOG;
}

} // namespace tacti

#endif
