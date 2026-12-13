//
// TactUI - ESP32-C3 / Arduino 演示入口
//
// UI 内核在 lib/TactUI（硬件无关），平台适配在 lib/TactUI_Arduino
// （SSD1306 raw Wire 驱动 + 异步刷屏流水线 + 按键消抖）。
// 本文件只剩 Arduino 入口和确定性自检脚本。
//

#include <Arduino.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "tact_ui.h"
#include "tact_port.h"

// ---------------------------------------------------------------------------
// 确定性自检（仅 -DTACT_SELFTEST=1 时编译，正常固件完全不含这段代码）
// 用固定 dt + 脚本化按键跑一遍全部界面，把真正送屏的打包缓冲做 FNV-1a 哈希
// 逐帧打印。UI 内核不读墙上时钟，因此同一源码在硬件上的哈希完全一致，
// 可用于“重构前后像素/动画等价”的自动比对。
// ---------------------------------------------------------------------------
#if TACT_SELFTEST
#include "tact_model.h" // 写入门面（tact::setIndex/setOn/...）只在自检里用到

int tact_level_selftest(); // 定义在 lib/TactUI/src/tact_api.cpp，仅自检固件提供
void tact_selftest_state(int *o);
void tact_selftest_widget(int *o);
void tact_selftest_toast(int *o); // o[3]=卡片宽度、o[4]=目标宽度（十分之一像素）
void tact_selftest_dialog(int *o);
void tact_selftest_acc(int *o);
void tact_selftest_radio(int *o);
int tact_selftest_model();
// 定义在 src/demo_app.cpp，仅自检固件提供
namespace tacti {
void tact_demo_widgets(int n);
void tact_demo_toast(int icon);
void tact_demo_dialog(int kind);
int tact_demo_changes();
int tact_demo_restores();
tact::Item *tact_demo_theme();
tact::Item *tact_demo_invert();
tact::Item *tact_demo_bright();
const char *tact_demo_change_text(const tact::Item *it);
int tact_demo_groups();
int tact_demo_group_changes();
const char *tact_demo_group_text(const tact::Item *g);
const char *tact_demo_alerts_text();
void runAct(tact::Item *it); // 引擎侧动作行分派（tact_menu.cpp）
tact::Item *tact_demo_act(int which);
int tact_demo_acts();
tact::Item *tact_demo_rng();
tact::Item *tact_demo_fnum();
const char *numStr(int v, int dec); // tact_menu.cpp：dec=0 时与 intStr 相同
tact::Item *tact_demo_alerts();
}
namespace {
struct SelftestEv { int f; TactKey k; bool down; };
static SelftestEv s_ev[320];
static int s_nev = 0;
// 事件表写入保护：脚本扩充超出容量时丢弃而非越界踩坏相邻静态数据。
static void evPush(int f, TactKey k, bool down)
{
  if (s_nev < (int)(sizeof(s_ev) / sizeof(s_ev[0])))
    s_ev[s_nev++] = {f, k, down};
}
// 分段边界：按脚本阶段记录帧号和名字，循环里到边界就输出上一段的哈希。
// ALL 只覆盖 [0, kAllFrames)，保持冻结不变；之后的帧单独累计为 TAIL。
// 这样以后扩充脚本或新增功能时，旧 ALL 仍然是可对照的回归门。
struct SelftestSeg { int f; const char *name; };
static SelftestSeg s_seg[24];
static int s_nseg = 0;
static const int kAllFrames = 1800;
static uint32_t fnv1a(const uint8_t *p, int n, uint32_t h)
{
  for (int i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
  return h;
}
// 新功能脚本：与冻结脚本完全独立（自己的事件表、段名与聚合哈希）。
// 覆盖 SYSTEM -> DIAGNOSTICS 的层间滑动、嵌套层里开数值面板、再逐层返回。
// 输出 FSEG/FALL，不进 ALL/TAIL，所以旧基线不受影响。
static void runFeatureScript()
{
  tact_ui_init();
  s_nev = 0;
  s_nseg = 0;
  int t = 20;
  auto tap = [&](TactKey k) { evPush(t, k, true); evPush(t + 2, k, false); t += 14; };
  auto wait = [&](int n) { t += n; };
  auto seg = [&](const char *name) { if (s_nseg < 24) s_seg[s_nseg++] = {t, name}; };

  wait(30);                                                  // BOOT -> HOME
  seg("F_HOME");
  tap(TACT_OK); wait(45);                                    // HOME -> ICONS
  seg("F_ICONS");
  for (int i = 0; i < 3; i++) { tap(TACT_DOWN); wait(8); }   // DISPLAY -> SYSTEM
  tap(TACT_OK); wait(60);                                    // 缩放进入 SYSTEM
  seg("F_SYSTEM");
  // 面板收起过程中把光标移到开关行：此时选中行由展开卡片绘制，
  // 卡片必须自己把右侧开关画出来，否则会缺几百毫秒。
  tap(TACT_OK); wait(24);                                    // MOTION -> 数值面板
  tap(TACT_BACK); wait(4);                                   // 回列表，expand 还接近 1
  tap(TACT_DOWN); wait(40);                                  // 立刻移到 AUTO SLEEP（SWITCH）
  seg("F_SWITCH_ROW");
  tap(TACT_UP); wait(10);
  for (int i = 0; i < 5; i++) { tap(TACT_DOWN); wait(8); }   // 走到 DIAGNOSTICS
  wait(20);
  seg("F_NEST_PUSH");
  tap(TACT_OK); wait(10);                                    // 子层从右滑入
  seg("F_NEST_ROWS");
  wait(35);
  tap(TACT_DOWN); wait(25);                                  // SAMPLES
  tap(TACT_OK); wait(40);                                    // 嵌套层里的数值面板
  seg("F_PANEL");
  tap(TACT_UP); wait(10); tap(TACT_DOWN); wait(10);
  tap(TACT_BACK); wait(40);                                  // 面板 -> 列表
  seg("F_PANEL_BACK");
  tap(TACT_BACK); wait(10);                                  // 父层从左滑回
  seg("F_NEST_POP");
  wait(40);
  seg("F_POPPED");
  tap(TACT_BACK); wait(50);                                  // 列表 -> 图标页
  seg("F_END");
  wait(20);

  static uint8_t pbuf[1024];
  uint32_t fall = 2166136261u, segH = 2166136261u;
  const float dt = 1.0f / 60.0f;
  int ei = 0, si = 0;
  int maxDepth = 0, nestFrames = 0, selSwitchFrames = 0, badSwitchFrames = 0, firstBad = -1;
  const char *segName = "F_BOOT";
  const int frames = (s_nev ? s_ev[s_nev - 1].f : 0) + 120;
  for (int f = 0; f < frames; f++)
  {
    while (si < s_nseg && s_seg[si].f <= f)
    {
      Serial.printf("FSEG:%s:%08X\r\n", segName, (unsigned int)segH);
      segName = s_seg[si].name;
      segH = 2166136261u;
      si++;
    }
    while (ei < s_nev && s_ev[ei].f == f)
    {
      if (s_ev[ei].down) tact_key_down(s_ev[ei].k);
      else tact_key_up(s_ev[ei].k);
      ei++;
    }
    tact_update(dt);
    tact_draw();
    {
      int st[6];
      tact_selftest_state(st);
      if (st[0] > maxDepth) maxDepth = st[0];
      if (st[1] >= 0) nestFrames++;
      // st[4]=选中的是开关行，st[5]=这一帧确实画了它
      if (st[4]) { selSwitchFrames++; if (!st[5]) { badSwitchFrames++; if (firstBad < 0) firstBad = f; } }
    }
    int contrast = -1;
    tact_present(pbuf, &contrast);
    uint32_t h = fnv1a(pbuf, sizeof(pbuf), 2166136261u);
    h = fnv1a((const uint8_t *)&contrast, sizeof(contrast), h);
    segH = fnv1a((const uint8_t *)&h, 4, segH);
    fall = fnv1a((const uint8_t *)&h, 4, fall);
  }
  Serial.printf("FSEG:%s:%08X\r\n", segName, (unsigned int)segH);
  Serial.printf("FALL:%08X\r\n", (unsigned int)fall);
  // 路径证据：进入过第二层，且层间滑动确实跑了若干帧。
  const bool nestOk = (maxDepth >= 2) && (nestFrames > 8);
  Serial.printf("NEST:%s(depth=%d,slideFrames=%d)\r\n", nestOk ? "OK" : "FAIL", maxDepth, nestFrames);
  Serial.printf("SWITCH:%s(selFrames=%d,missing=%d,first=%d)\r\n",
                badSwitchFrames == 0 ? "OK" : "FAIL", selSwitchFrames, badSwitchFrames, firstBad);
}

// 小组件脚本：第三段独立脚本（WSEG/WALL），临时切到 5 屏纯显示小组件，
// 覆盖逐屏翻页滑动、最后一屏夹住轻推、焦点卡片跨屏飞行、第一屏回主页。
// 冻结 ALL/TAIL 与特征 FALL 都不受影响；跑完把屏数还原为 1。
static void runWidgetScript()
{
  tacti::tact_demo_widgets(4);
  tact_ui_init();
  s_nev = 0;
  s_nseg = 0;
  int t = 20;
  auto tap = [&](TactKey k) { evPush(t, k, true); evPush(t + 2, k, false); t += 14; };
  auto wait = [&](int n) { t += n; };
  auto seg = [&](const char *name) { if (s_nseg < 24) s_seg[s_nseg++] = {t, name}; };

  wait(30);                       // BOOT -> HOME
  seg("W_HOME");
  tap(TACT_DOWN); wait(50);       // HOME -> 小组件 0（chartPos 整页滑动）
  seg("W_CHART");
  tap(TACT_DOWN); wait(10);       // 0 -> 1，屏间滑动开始
  seg("W_SLIDE12");
  wait(55);                       // 等弹簧真正落位（.38 响应 + 回弹尾段）
  seg("W_TEMP");
  tap(TACT_DOWN); wait(10); seg("W_SLIDE23"); wait(55); seg("W_SPLIT");
  tap(TACT_DOWN); wait(10); seg("W_SLIDE34"); wait(55); seg("W_WAVE");
  tap(TACT_DOWN); wait(20);       // 最后一屏 DOWN：夹住 + 边缘轻推
  seg("W_EDGE");
  tap(TACT_UP); wait(10); seg("W_BACK43"); wait(55);
  tap(TACT_UP); wait(10); seg("W_BACK32"); wait(55);
  tap(TACT_UP); wait(10); seg("W_BACK21"); wait(55);
  tap(TACT_UP); wait(50);         // 第一屏 UP -> HOME
  seg("W_HOME2");
  tap(TACT_DOWN); wait(50);       // 再进小组件 0
  tap(TACT_OK); wait(40);         // OK 回主页
  seg("W_OK");
  wait(20);

  static uint8_t pbuf[1024];
  uint32_t wall = 2166136261u, segH = 2166136261u;
  const float dt = 1.0f / 60.0f;
  int ei = 0, si = 0;
  int maxWidget = 0, slideFrames = 0;
  const char *segName = "W_BOOT";
  const int frames = (s_nev ? s_ev[s_nev - 1].f : 0) + 120;
  for (int f = 0; f < frames; f++)
  {
    while (si < s_nseg && s_seg[si].f <= f)
    {
      Serial.printf("WSEG:%s:%08X\r\n", segName, (unsigned int)segH);
      segName = s_seg[si].name;
      segH = 2166136261u;
      si++;
    }
    while (ei < s_nev && s_ev[ei].f == f)
    {
      if (s_ev[ei].down) tact_key_down(s_ev[ei].k);
      else tact_key_up(s_ev[ei].k);
      ei++;
    }
    tact_update(dt);
    tact_draw();
    {
      int st[3];
      tact_selftest_widget(st);
      if (st[0] > maxWidget) maxWidget = st[0];
      if (st[1]) slideFrames++;
    }
    int contrast = -1;
    tact_present(pbuf, &contrast);
    uint32_t h = fnv1a(pbuf, sizeof(pbuf), 2166136261u);
    h = fnv1a((const uint8_t *)&contrast, sizeof(contrast), h);
    segH = fnv1a((const uint8_t *)&h, 4, segH);
    wall = fnv1a((const uint8_t *)&h, 4, wall);
  }
  Serial.printf("WSEG:%s:%08X\r\n", segName, (unsigned int)segH);
  Serial.printf("WALL:%08X\r\n", (unsigned int)wall);
  // 路径证据：真的翻到过第 3 屏，且屏间滑动跑了若干帧。
  const bool ok = (maxWidget >= 3) && (slideFrames > 8);
  Serial.printf("WIDGET:%s(maxPage=%d,slideFrames=%d)\r\n", ok ? "OK" : "FAIL", maxWidget, slideFrames);
  tacti::tact_demo_widgets(1);
}

// toast 图标脚本：第四段独立脚本（TSEG/TALL），覆盖四种图标动画
// （对勾/叉/警告/烟花）的笔划中段与落位，以及外部通知路径。
// 冻结 ALL/TAIL 与 F/W 段都不受影响。
static void runToastIconScript()
{
  tact_ui_init();
  s_nev = 0;
  s_nseg = 0;
  int t = 20;
  auto wait = [&](int n) { t += n; };
  auto seg = [&](const char *name) { if (s_nseg < 24) s_seg[s_nseg++] = {t, name}; };
  // 图标事件表：与按键事件表独立，到帧直接调 say/tact_notify。
  struct IconEv { int f, icon; bool ext; };
  IconEv iev[8];
  int niev = 0;
  auto fire = [&](int icon, bool ext) { if (niev < 8) iev[niev++] = {t, icon, ext}; };

  wait(30); // BOOT -> HOME
  seg("T_HOME");
  static const char *midName[4] = {"T_CHECK_M", "T_CROSS_M", "T_WARN_M", "T_PARTY_M"};
  static const char *setName[4] = {"T_CHECK_S", "T_CROSS_S", "T_WARN_S", "T_PARTY_S"};
  for (int i = 0; i < 4; i++)
  {
    fire(i + 1, false);
    wait(25); seg(midName[i]); // 笔划中段：卡片已成形、图标正在划
    wait(30); seg(setName[i]); // 落位：笔划完成、仍在读秒（72 帧）内
    wait(75);                  // 等读秒结束 + 关闭动画收完，下一条才冷起弹
  }
  fire(2, true);               // 外部通知路径：叉，从中点小卡片展开
  wait(25); seg("T_EXT");
  wait(90);
  seg("T_DONE");
  wait(20);

  static uint8_t pbuf[1024];
  uint32_t tall = 2166136261u, segH = 2166136261u;
  const float dt = 1.0f / 60.0f;
  int ii = 0, si = 0;
  int seenIcons = 0, tickFrames = 0;
  const char *segName = "T_BOOT";
  const int frames = t + 30;
  for (int f = 0; f < frames; f++)
  {
    while (si < s_nseg && s_seg[si].f <= f)
    {
      Serial.printf("TSEG:%s:%08X\r\n", segName, (unsigned int)segH);
      segName = s_seg[si].name;
      segH = 2166136261u;
      si++;
    }
    while (ii < niev && iev[ii].f == f)
    {
      if (iev[ii].ext) tact_notify("EXT CROSS", iev[ii].icon);
      else tacti::tact_demo_toast(iev[ii].icon);
      ii++;
    }
    tact_update(dt);
    tact_draw();
    {
      int st[5] = {0, 0, 0, 0, 0}; // 探针填 o[0..4]，少一格就是栈越界
      tact_selftest_toast(st);
      if (st[2]) seenIcons |= 1 << st[0];
      if (st[1] > 50) tickFrames++;
    }
    int contrast = -1;
    tact_present(pbuf, &contrast);
    uint32_t h = fnv1a(pbuf, sizeof(pbuf), 2166136261u);
    h = fnv1a((const uint8_t *)&contrast, sizeof(contrast), h);
    segH = fnv1a((const uint8_t *)&h, 4, segH);
    tall = fnv1a((const uint8_t *)&h, 4, tall);
  }
  Serial.printf("TSEG:%s:%08X\r\n", segName, (unsigned int)segH);
  Serial.printf("TALL:%08X\r\n", (unsigned int)tall);
  // 路径证据：四种图标都真的显示过，且笔划动画跑了足够帧数。
  const bool ok = (seenIcons & 0x1E) == 0x1E && tickFrames > 20;
  Serial.printf("TOAST:%s(icons=0x%02X,tickFrames=%d)\r\n", ok ? "OK" : "FAIL", seenIcons, tickFrames);
}

// 对话框变体脚本：第五段独立脚本（DSEG/DALL），经 tact_demo_dialog 逐个打开
// 完成/询问/警告/错误四种对话框，覆盖卡片展开、变体图标笔划与 OK 关闭。
// 冻结 ALL/TAIL 与 F/W/T 段都不受影响。
static void runDialogScript()
{
  tact_ui_init();
  s_nev = 0;
  s_nseg = 0;
  int t = 10;
  auto wait = [&](int n) { t += n; };
  auto seg = [&](const char *name) { if (s_nseg < 24) s_seg[s_nseg++] = {t, name}; };
  static const char *midName[4] = {"D_DONE_M", "D_ASK_M", "D_WARN_M", "D_ERR_M"};
  static const char *setName[4] = {"D_DONE_S", "D_ASK_S", "D_WARN_S", "D_ERR_S"};
  struct DlgOpen { int f, kind; };
  DlgOpen dov[4];
  for (int i = 0; i < 4; i++)
  {
    dov[i] = {t, i};
    wait(25); seg(midName[i]); // 笔划中段：卡片已展开、图标正在划
    wait(35); seg(setName[i]); // 落位：图标笔划完成、对话框完全展开
    evPush(t + 2, TACT_OK, true);
    evPush(t + 4, TACT_OK, false); // 右栏/单键 OK 关闭（choice=0 → 演示回调无事）
    wait(20);
  }
  wait(10);

  static uint8_t pbuf[1024];
  uint32_t dall = 2166136261u, segH = 2166136261u;
  const float dt = 1.0f / 60.0f;
  int di = 0, si = 0, ei = 0;
  int seen = 0, strokeFrames = 0;
  const char *segName = "D_BOOT";
  const int frames = t + 20;
  for (int f = 0; f < frames; f++)
  {
    while (si < s_nseg && s_seg[si].f <= f)
    {
      Serial.printf("DSEG:%s:%08X\r\n", segName, (unsigned int)segH);
      segName = s_seg[si].name;
      segH = 2166136261u;
      si++;
    }
    while (ei < s_nev && s_ev[ei].f == f)
    {
      if (s_ev[ei].down) tact_key_down(s_ev[ei].k);
      else tact_key_up(s_ev[ei].k);
      ei++;
    }
    while (di < 4 && dov[di].f == f)
    {
      tact_ui_init(); // 每个变体独立冷启动，互不携带上次的收尾状态
      tacti::tact_demo_dialog(dov[di].kind);
      di++;
    }
    tact_update(dt);
    tact_draw();
    {
      int st[3];
      tact_selftest_dialog(st);
      if (st[1])
        seen |= 1 << st[2];
      if (st[0] > 500)
        strokeFrames++;
    }
    int contrast = -1;
    tact_present(pbuf, &contrast);
    uint32_t h = fnv1a(pbuf, sizeof(pbuf), 2166136261u);
    h = fnv1a((const uint8_t *)&contrast, sizeof(contrast), h);
    segH = fnv1a((const uint8_t *)&h, 4, segH);
    dall = fnv1a((const uint8_t *)&h, 4, dall);
  }
  Serial.printf("DSEG:%s:%08X\r\n", segName, (unsigned int)segH);
  Serial.printf("DALL:%08X\r\n", (unsigned int)dall);
  // 路径证据：四种变体都真的显示过，且图标笔划完成了足够帧数。
  const bool ok = (seen & 0xF) == 0xF && strokeFrames > 40;
  Serial.printf("DIALOG:%s(kinds=0x%X,strokeFrames=%d)\r\n", ok ? "OK" : "FAIL", seen, strokeFrames);
}

// 展开组脚本：第六段独立脚本（ASEG/AALL），覆盖 SOUND → ALERTS 的复选组：
// 展开时子项逐行从父行下方长出、组外行压暗、光标落进第一个子项、复选安静切换、
// BACK 收起回父行。冻结 ALL/TAIL 与 F/W/T/D 段都不受影响。
static void runAccScript()
{
  tact_ui_init();
  s_nev = 0;
  s_nseg = 0;
  int t = 20;
  auto tap = [&](TactKey k) { evPush(t, k, true); evPush(t + 2, k, false); t += 14; };
  auto wait = [&](int n) { t += n; };
  auto seg = [&](const char *name) { if (s_nseg < 24) s_seg[s_nseg++] = {t, name}; };

  wait(30);                 // BOOT -> HOME
  seg("A_HOME");
  tap(TACT_OK); wait(50);   // HOME -> ICONS（pick=0 DISPLAY）
  tap(TACT_DOWN); wait(10); // pick=1 SOUND
  tap(TACT_OK); wait(60);   // 缩放进入 SOUND 列表（3 行可见：VOLUME/KEY TONE/ALERTS）
  seg("A_LIST");
  tap(TACT_DOWN); wait(8);
  tap(TACT_DOWN); wait(12); // -> ALERTS
  seg("A_PARENT");
  tap(TACT_OK); wait(6);    // 展开，光标落到 TEMP
  seg("A_OPEN");
  tap(TACT_UP); wait(8);    // 展开期间 UP 到不了标题行：只做边缘轻推，光标仍在 TEMP
  seg("A_NOTITLE");
  wait(30);                 // 5 根高度弹簧（统一 .34）整块落位
  tap(TACT_DOWN); wait(8);
  tap(TACT_DOWN); wait(10); // TEMP -> BATTERY -> WIFI（默认勾选）
  seg("A_KID");
  tap(TACT_OK); wait(30);   // 复选切换：不弹 toast，计数 2/5 -> 1/5
  seg("A_TOGGLE");
  tap(TACT_BACK);           // 收起：光标回父行，子项行高缩回 0，再滚回原位
  seg("A_COLLAPSE");
  wait(46);
  seg("A_CLOSE");
  tap(TACT_BACK); wait(40); // 退出列表
  seg("A_OUT");
  wait(20);

  static uint8_t pbuf[1024];
  uint32_t aall = 2166136261u, segH = 2166136261u;
  const float dt = 1.0f / 60.0f;
  int ei = 0, si = 0;
  int openSeen = 0, kidFrames = 0, maxProg = 0, onsAtOpen = -1, onsAfter = -1;
  // 收起动画的证据：g_accOpen 已清零、但子项行高还在途中。只有真在缩才会 >0；
  // 旧版“BACK 一帧闪没”这里是 0。
  int closeFrames = 0;
  // 参考稿的两条硬规则：展开期间光标进不了标题行；页面滚动与子项展开同帧开始
  // （旧的两段式里子项长到七成才开始滚，这里会数出十几帧）。
  int parentHits = 0, lagFrames = 0;
  // 五根行高的最大散布：同步驱动下必须恒为 0（逐行错开时会涨到几十）。
  int spreadMax = 0;
  const char *segName = "A_BOOT";
  const int frames = t + 40;
  for (int f = 0; f < frames; f++)
  {
    while (si < s_nseg && s_seg[si].f <= f)
    {
      Serial.printf("ASEG:%s:%08X\r\n", segName, (unsigned int)segH);
      segName = s_seg[si].name;
      segH = 2166136261u;
      si++;
    }
    while (ei < s_nev && s_ev[ei].f == f)
    {
      if (s_ev[ei].down) tact_key_down(s_ev[ei].k);
      else tact_key_up(s_ev[ei].k);
      ei++;
    }
    tact_update(dt);
    tact_draw();
    {
      int st[16];
      tact_selftest_acc(st);
      if (st[0])
      {
        openSeen = 1;
        if (onsAtOpen < 0)
          onsAtOpen = st[4];
        onsAfter = st[4];
        if (st[5])
          parentHits++;
        if (st[7] > spreadMax)
          spreadMax = st[7];
        // 子项已经长出一成、相机还一像素没动 = 两段式。
        if (st[1] > 100 && st[6] == 0)
          lagFrames++;
      }
      if (!st[0] && st[1] > 20)
        closeFrames++;
      if (st[2])
        kidFrames++;
      if (st[1] > maxProg)
        maxProg = st[1];
    }
    int contrast = -1;
    tact_present(pbuf, &contrast);
    uint32_t h = fnv1a(pbuf, sizeof(pbuf), 2166136261u);
    h = fnv1a((const uint8_t *)&contrast, sizeof(contrast), h);
    segH = fnv1a((const uint8_t *)&h, 4, segH);
    aall = fnv1a((const uint8_t *)&h, 4, aall);
  }
  Serial.printf("ASEG:%s:%08X\r\n", segName, (unsigned int)segH);
  Serial.printf("AALL:%08X\r\n", (unsigned int)aall);
  // 路径证据：组真的展开过、子项长到满行、光标进过子项、切换把 2/5 变成 1/5、
  // 收起是缩回去的（子项行高有中间过程，不是一帧消失）、展开期间光标没上过标题行、
  // 页面滚动没有落在子项长高之后。
  const bool ok = openSeen && maxProg > 900 && kidFrames > 20 && onsAtOpen == 2 &&
                  onsAfter == 1 && closeFrames >= 4 && parentHits == 0 && lagFrames == 0 &&
                  spreadMax == 0;
  Serial.printf("ACC_SPREAD:%d\r\n", spreadMax);
  Serial.printf("ACC:%s(open=%d,maxProg=%d,kidFrames=%d,ons=%d->%d,closeFrames=%d,parentHits=%d,lag=%d,spread=%d)\r\n",
                ok ? "OK" : "FAIL", openSeen, maxProg, kidFrames, onsAtOpen, onsAfter, closeFrames,
                parentHits, lagFrames, spreadMax);
}

// 动作行 / 取值域 / 复选组恢复：纯模型段（布局、按键、像素都不碰）。
//
// 为什么不上屏：自检固件的菜单树是冻结的，往任何一层挂一行就改像素基线。
// 所以 buildModel 在自检固件里“只建不挂”了三个项（g_actFn / g_actNull / g_rng），
// 这里直接调引擎的 runAct() 验分派与兜底两条路径；按键路由（列表与图标页按 OK
// 落到 K_ACT）由 PC 端 native-check/entry_act.exe 覆盖——那边是正常固件的树，
// SYSTEM 末尾真的挂着 BEEP 行。
static void runActScript()
{
  tact_ui_init();
  tact::Item *a1 = tacti::tact_demo_act(0); // 自带 act 函数
  tact::Item *a2 = tacti::tact_demo_act(1); // 没有函数 → 落到 TactApp.onAct
  const int actBase = tacti::tact_demo_acts();
  tacti::runAct(a1);
  tacti::runAct(a2);
  tacti::runAct(0); // 空项：什么都不发生（防御路径）
  const int actDone = tacti::tact_demo_acts();
  // 动作行没有“值”：读恒 0、写恒 false（它不参与存档，也不该参与）
  const bool actOk = actBase == 0 && actDone == 2 && tact::value(a1) == 0 &&
                     !tact::setValue(a1, 1);

  // 数值行的取值域：0..999 步进 10、构造值 500。setNum 按同一个域夹取，
  // 越界不报错而是夹到边界（与面板在同一行上的行为一致）。
  tact::Item *rg = tacti::tact_demo_rng();
  const bool n0 = tact::setNum(rg, 500);  // 同值：不回调、返回 false
  const bool n1 = tact::setNum(rg, 505);  // 域内：接受（5 不是 10 的倍数也照样接受）
  const bool n2 = tact::setNum(rg, 1500); // 超上界：夹到 999
  const bool n3 = tact::setNum(rg, -40);  // 超下界：夹到 0
  const int vEnd = tact::value(rg);
  tact::setNumQuiet(rg, 500);             // 复原（静默批）
  const bool rangeOk = !n0 && n1 && n2 && n3 && vEnd == 0 && tact::value(rg) == 500;

  // 复选组：value() 只给“勾了几项”，bits() 给的是完整组合。
  // demo 的 ALERTS 默认 TEMP + WIFI = 0b101（2 项），两个数量相同的不同组合
  // （0b101 与 0b110）value() 一样、bits() 不一样——这正是位图存在的理由。
  tact::Item *al = tacti::tact_demo_alerts();
  const int b0 = tact::bits(al);
  const bool s1 = tact::setValue(al, 3);   // 复选组不支持“按数量写”：拒绝
  const bool s2 = tact::setBits(al, 0x06); // 换成 BATTERY + WIFI（数量仍是 2）
  const int b1 = tact::bits(al);
  const int c1 = tact::value(al);
  tact::setBitsQuiet(al, b0); // 复原
  tact::restoreDone();
  const bool bitsOk = b0 == 5 && !s1 && s2 && b1 == 6 && c1 == 2 && tact::bits(al) == 5 &&
                      tact::bitsOf(al, 2) == 1 && tact::bitsOf(al, 1) == 0 &&
                      !tact::setBits(al, b0); // 同值：不回调
  const int fault = tact_selftest_model();
  const bool ok = actOk && rangeOk && bitsOk && fault == 0;
  Serial.printf("ACT:%s(act=%d->%d,n=%d,%d,%d,%d,v=%d,bits=%d->%d,c=%d,set=%d,%d,rest=%d,fault=%d)\r\n",
                ok ? "OK" : "FAIL", actBase, actDone, n0, n1, n2, n3, vEnd, b0, b1, c1, s1, s2,
                tact::bits(al), fault);
}

// 单选组脚本：第七段独立脚本（RSEG/RALL），覆盖 DISPLAY → THEME 的圆环单选组：
// 组内恒有且只有一项选中（互斥）、父行计数报“第几项/总数”、光标落在非选中项上
// 按 OK 会搬走选中态、重复按同一项不回调（单选不允许空）、收起同 ALERTS。
// 回调由引擎的 commit() 记数：整段只应发生两次真正的变化（DARK、LIGHT）。
static void runRadioScript()
{
  tact_ui_init();
  s_nev = 0;
  s_nseg = 0;
  int t = 20;
  auto tap = [&](TactKey k) { evPush(t, k, true); evPush(t + 2, k, false); t += 14; };
  auto wait = [&](int n) { t += n; };
  auto seg = [&](const char *name) { if (s_nseg < 24) s_seg[s_nseg++] = {t, name}; };

  wait(30);                 // BOOT -> HOME
  seg("R_HOME");
  tap(TACT_OK); wait(50);   // HOME -> ICONS（pick=0 DISPLAY）
  tap(TACT_OK); wait(60);   // 进入 DISPLAY 列表：BRIGHTNESS/INVERT/MODE/THEME
  seg("R_LIST");
  for (int i = 0; i < 3; i++)
  {
    tap(TACT_DOWN);
    wait(8);
  }                         // -> THEME（单选组父行）
  seg("R_PARENT");
  tap(TACT_OK); wait(40);   // 展开，光标落到第一项 DARK（默认选中的是 LIGHT）
  seg("R_OPEN");
  tap(TACT_OK); wait(20);   // 选 DARK：选中态从 LIGHT 搬过来（1/3 -> 0/3）
  seg("R_PICK1");
  const int fPick1 = t;
  tap(TACT_DOWN); wait(10);
  tap(TACT_OK); wait(20);   // 选 LIGHT：再搬一次（0/3 -> 1/3）
  seg("R_PICK2");
  const int fPick2 = t;
  tap(TACT_OK); wait(20);   // 已选中的项再按一次：不取消、不回调
  seg("R_SAME");
  const int fSame = t;
  tap(TACT_BACK);           // 收起
  seg("R_COLLAPSE");
  wait(46);
  seg("R_CLOSE");
  tap(TACT_BACK); wait(40); // 退出列表
  seg("R_OUT");
  wait(20);

  static uint8_t pbuf[1024];
  uint32_t rall = 2166136261u, segH = 2166136261u;
  const float dt = 1.0f / 60.0f;
  int ei = 0, si = 0;
  int openSeen = 0, maxProg = 0;
  // 组内选中项数量：展开期间必须恒为 1（0 = 单选被按没了，2 = 互斥没生效）。
  int onsBad = 0;
  // 三个时刻的快照：变化后回调次数、选中下标。f = -1 表示还没到。
  int cb1 = -1, sel1 = -1, cb2 = -1, sel2 = -1, cb3 = -1;
  const char *segName = "R_BOOT";
  const int frames = t + 40;
  for (int f = 0; f < frames; f++)
  {
    while (si < s_nseg && s_seg[si].f <= f)
    {
      Serial.printf("RSEG:%s:%08X\r\n", segName, (unsigned int)segH);
      segName = s_seg[si].name;
      segH = 2166136261u;
      si++;
    }
    while (ei < s_nev && s_ev[ei].f == f)
    {
      if (s_ev[ei].down) tact_key_down(s_ev[ei].k);
      else tact_key_up(s_ev[ei].k);
      ei++;
    }
    tact_update(dt);
    tact_draw();
    {
      int st[4];
      tact_selftest_radio(st);
      if (st[0] > 0)
      {
        openSeen = 1;
        if (st[0] != 1)
          onsBad++;
      }
      if (f == fPick1) { cb1 = st[2]; sel1 = st[1]; }
      if (f == fPick2) { cb2 = st[2]; sel2 = st[1]; }
      if (f == fSame) { cb3 = st[2]; }
    }
    int contrast = -1;
    tact_present(pbuf, &contrast);
    uint32_t h = fnv1a(pbuf, sizeof(pbuf), 2166136261u);
    h = fnv1a((const uint8_t *)&contrast, sizeof(contrast), h);
    segH = fnv1a((const uint8_t *)&h, 4, segH);
    rall = fnv1a((const uint8_t *)&h, 4, rall);
  }
  (void)maxProg;
  Serial.printf("RSEG:%s:%08X\r\n", segName, (unsigned int)segH);
  Serial.printf("RALL:%08X\r\n", (unsigned int)rall);
  // 路径证据：组展开过、组内始终只有一个选中项、两次真实变化各回调一次、
  // 第三次重复按没有回调、选中项按 DARK → LIGHT 搬动、应用侧收到了同样次数的回调。
  const bool ok = openSeen && onsBad == 0 && cb1 == 1 && sel1 == 0 && cb2 == 2 && sel2 == 1 &&
                  cb3 == 2 && tacti::tact_demo_changes() == 2;
  Serial.printf("RADIO:%s(open=%d,onsBad=%d,cb=%d,%d,%d,sel=%d,%d,app=%d)\r\n",
                ok ? "OK" : "FAIL", openSeen, onsBad, cb1, cb2, cb3, sel1, sel2,
                tacti::tact_demo_changes());

  // -------------------------------------------------------------------------
  // 写入门面：程序改值必须和用户按键走同一条路——同一份互斥、同一套判重、
  // 同一个 commit 出口。这一段跑在像素循环之后，不参与 RALL 哈希，只验证
  // 返回值、引擎回调计数、以及“静默批 + 一次收尾”的语义。
  // -------------------------------------------------------------------------
  tact::Item *th = tacti::tact_demo_theme();
  tact::Item *inv = tacti::tact_demo_invert();
  tact::Item *br = tacti::tact_demo_bright();
  int st2[4];
  tact_selftest_radio(st2);
  const int cbBase = st2[2]; // 前面脚本的两次真实选择

  // 单选组按“语义值”选（DARK=10 / LIGHT=20 / AUTO=30），不是下标。
  const bool w1 = tact::setValue(th, 30); // LIGHT -> AUTO：真变化，回调一次
  const bool w2 = tact::setValue(th, 30); // 同一个值：返回 0、不回调
  const bool w3 = tact::setOn(inv, true); // 开关置真，回调一次
  const bool w4 = tact::setNum(br, 55);   // 数值面板同一条路（80 -> 55），回调一次
  // 静默批：只改模型，不回调（冷启动从 NVS 恢复就长这样）
  const bool q1 = tact::setIndexQuiet(th, 0); // AUTO -> DARK
  const bool q2 = tact::setOnQuiet(inv, false);
  tact_selftest_radio(st2);
  const int cbQuiet = st2[2]; // 必须仍是 cbBase + 3
  tact::restoreDone();        // 整批恢复收尾：走 restored() 钩子，不是 changed(0)
  tact_selftest_radio(st2);
  const int cbDone = st2[2]; // 必须 = cbQuiet：恢复不该再产生一次“变化”
  const int selEnd = tact::getIndex(th);
  const int fault = tact_selftest_model();

  // 统一值访问器的两条不变量：组和子项读同一个数；读出来再写回去不算变化。
  const int vSel = tact::value(th);              // 当前选中项的值：DARK -> 10
  const int vKid = tact::value(th->sub[selEnd]); // 子项读到同一个数
  const int vInv = tact::value(inv);             // false -> 0
  const int vBr = tact::value(br);               // 55
  const bool w5 = !tact::setValue(th, vSel) && !tact::setValue(br, vBr) &&
                  !tact::setValue(inv, vInv); // 自反：一个都不许变
  const bool w6 = !tact::setValue(th, 99); // 值不在表里：拒绝，且不回调

  // restored() 必须恰好一次：批量恢复的收尾是独立信号，不能混进 changed 计数。
  const int rDone = tacti::tact_demo_restores();
  // app 侧计数：2（脚本）+ w1 + w3 + w4 = 5；restoreDone 不再进 changed。
  const bool wok = w1 && !w2 && w3 && w4 && q1 && q2 &&
                   cbQuiet == cbBase + 3 && cbDone == cbQuiet && rDone == 1 &&
                   selEnd == 0 && fault == 0 &&
                   vSel == 10 && vKid == 10 && vInv == 0 && vBr == 55 && w5 && w6 &&
                   tacti::tact_demo_changes() == 5;
  Serial.printf("SET:%s(w=%d,%d,%d,%d,q=%d,%d,cb=%d,%d,%d,r=%d,sel=%d,v=%d,%d,%d,%d,fault=%d,app=%d)\r\n",
                wok ? "OK" : "FAIL", w1, w2, w3, w4, q1, q2, cbBase, cbQuiet, cbDone, rDone,
                selEnd, vSel, vKid, vInv, vBr, fault, tacti::tact_demo_changes());
}

// 兜底路径：几处容量溢出从前是“静默踩坏已有项”，这里直接证明它们只留下故障位。
// 跑在全部像素脚本之后，不影响任何哈希；跑完就进 for(;;)，没人再读这些临时项。
static void runFaultScript()
{
  tact::Item *th = tacti::tact_demo_theme();
  tact::Item *br = tacti::tact_demo_bright();
  const int brightBefore = br->v;
  const int themeOn = tact::getIndex(th);

  // 1) put 放不下：THEME + 3 子项要 4 格，只给 2 格。必须一个都不写 + 置 MF_PUT。
  tact::Item *tiny[2] = {0, 0};
  const int ntiny = tact::put(tiny, 0, th);
  const bool putBlocked = ntiny == 0 && tiny[0] == 0 && (tact::modelFault() & 64) != 0;

  // 2) 菜单项池溢出：一路建到池满再继续。从前第 57 项会拿到池内最后一槽，
  //    把第 56 项的值改成自己的 —— 也就是“某个设置自己变了”。现在必须不碰它。
  tact::Item *lastLegit = 0;
  int lastLegitV = 0;
  for (int i = 0; i < 60; i++)
  {
    tact::Item *it = tact::num("OVERFLOW", 7 + i);
    if (!(tact::modelFault() & 1))
    {
      lastLegit = it;
      lastLegitV = 7 + i;
    }
  }
  const bool itemsFlag = (tact::modelFault() & 1) != 0;
  const bool keptLast = lastLegit && lastLegit->v == lastLegitV;
  const bool keptLive = br->v == brightBefore && tact::getIndex(th) == themeOn;

  // 3) 开关弹簧池溢出：再建 4 个开关（池 32、已用 30）→ 后两个落备用弹簧。
  //    a/b 必须仍是两根不同的弹簧，否则前导/跟随的相位差没了，动画变硬切。
  tact::Item *sw[4];
  for (int i = 0; i < 4; i++)
    sw[i] = tact::sw("SW", false);
  const bool springFlag = (tact::modelFault() & 4) != 0;
  const bool twoSprings = sw[0]->a != sw[0]->b && sw[3]->a != sw[3]->b;

  // 4) 回调提示文案：单选子项带“组名:语义值 序号/总数”，普通项只有“key:值”。
  //    只格式化不上屏，所以不产生任何像素；toast 本身在自检固件里是关掉的。
  char msgR[24];
  const char *mr = tacti::tact_demo_change_text(th->sub[0]);
  snprintf(msgR, sizeof msgR, "%s", mr ? mr : "");
  const char *mn = tacti::tact_demo_change_text(br);
  const bool msgOk = strstr(msgR, "THEME:10 1/3") != 0 && strstr(mn, "BRIGHT:") != 0;
  Serial.printf("MSG:%s(%s|%s)\r\n", msgOk ? "OK" : "FAIL", msgR, mn);

  const bool ok = putBlocked && itemsFlag && keptLast && keptLive && springFlag && twoSprings &&
                  msgOk;
  Serial.printf("FAULT:%s(put=%d,items=%d,spring=%d,keep=%d,keepAll=%d,two=%d,msg=%d,fault=%d)\r\n",
                ok ? "OK" : "FAIL", putBlocked, itemsFlag, springFlag, keptLast, keptLive,
                twoSprings, msgOk, tact::modelFault());
}

// 定点小数行：同一个 kind、多一个显示位，所以样式/面板/步进/夹取全复用整数那套。
// 这里只验“字符串对不对、域夹取对不对、统一值访问器认不认它”；像素留给 PC 端的
// fnum.exe —— 自检树的每一行都在冻结基线上，塞不进新控件。
// 跑在 runFaultScript 之后：那时项池已被故意撑满，所以本段一个项都不建。
static void runFnumScript()
{
  tact::Item *fx = tacti::tact_demo_fnum();
  const int f0 = tact::modelFault();

  char s0[12], sHi[12], sLo[12];
  if (fx)
    snprintf(s0, sizeof s0, "%s", tacti::numStr(fx->v, fx->dec));
  const bool fmt = fx && !strcmp(s0, "24.6");

  // 步进/夹取走模型侧同一份实现：面板按键最终也落到 setNum，所以这里等价。
  if (fx)
    tact::setNum(fx, 246 + 500); // 越过上界 300
  const bool hi = fx && fx->v == 300;
  if (fx)
    snprintf(sHi, sizeof sHi, "%s", tacti::numStr(fx->v, fx->dec));
  if (fx)
    tact::setNum(fx, 0); // 越过下界 200
  const bool lo = fx && fx->v == 200;
  if (fx)
    snprintf(sLo, sizeof sLo, "%s", tacti::numStr(fx->v, fx->dec));
  const bool loStr = fx && !strcmp(sLo, "20.0");
  const bool valOk = fx && tact::hasValue(fx) && tact::value(fx) == 200;

  if (fx)
    tact::setNum(fx, 246); // 复原（不上屏，只是让状态回到初值）
  const int df = tact::modelFault() - f0; // 本段不该新增故障位
  const bool ok = fmt && hi && lo && loStr && valOk && df == 0 && fx && fx->dec == 1;
  Serial.printf("FNUM:%s(fmt=%d '%s' hi=%d '%s' lo=%d '%s' val=%d dec=%d dfault=%d)\r\n",
                ok ? "OK" : "FAIL", fmt, s0, hi, sHi, lo, sLo, valOk, fx ? fx->dec : -1, df);
}

// toast 宽度首帧到位：卡片四边的水平目标就是 g_toastW 算出来的
// （updateFocusTarget 里的 64-tw/2 与 tw），所以“弹出时宽度还在缓动”等于让目标
// 自己从中心往外长，卡片会先缩到中间再向两边张开、横向明显慢于纵向。只有本节
// 第一条（g_toastW 还是初值）或前后宽度差很大时才看得出来，所以单独压一段：
// 等卡片完全收完、再弹一条明显更宽的，弹出那一帧的宽度必须已等于目标。
static void runToastWidthScript()
{
  tact_notify("W", TACT_TOAST_NONE);
  for (int i = 0; i < 130; i++) // 1.2s 读秒 + 收起动画跑完
  {
    tact_update(1.f / 60.f);
    tact_draw();
  }
  tact_notify("BATTERY 12", TACT_TOAST_NONE);
  tact_update(1.f / 60.f);
  int st[5];
  tact_selftest_toast(st);
  const bool popped = st[2] != 0;      // 已在读秒 = 这一帧刚 pop
  const bool snapped = st[3] == st[4]; // 宽度已等于目标（十分之一像素）
  Serial.printf("TOASTW:%s(w=%d,tw=%d)\r\n", (popped && snapped) ? "OK" : "FAIL", st[3], st[4]);
}

// 退出组时汇报：单选/复选的结果本质是“这个组最终是什么”，逐项弹提示等于把中间
// 状态当成结果，而且 toast 是模态的（1.2s 内按键全被吞），连续调参会被打断。
// 这一段验证三件事：
//   1) 收起那一刻**不许**回调 —— 要等整组缩回父行（行高弹簧落定）；
//   2) 改过 → changed=1，文案是“组名 选中项名字”（用户要的结果本身）；
//   3) 进去看一眼、什么都不选就退出 → changed=0，不打扰用户。
static void runGroupScript()
{
  tact_ui_init();
  s_nev = 0;
  int t = 20;
  auto tap = [&](TactKey k) { evPush(t, k, true); evPush(t + 2, k, false); t += 14; };
  auto wait = [&](int n) { t += n; };

  wait(30);                 // BOOT -> HOME
  tap(TACT_OK); wait(50);   // HOME -> ICONS
  tap(TACT_OK); wait(60);   // -> DISPLAY 列表（BRIGHTNESS/INVERT/MODE/THEME）
  for (int i = 0; i < 3; i++) { tap(TACT_DOWN); wait(8); } // -> THEME
  tap(TACT_OK); wait(40);   // 展开，光标落到第一项 DARK（默认选中的是 LIGHT）
  tap(TACT_OK); wait(20);   // 选 DARK：LIGHT -> DARK，这是一次真实变化
  const int fBack = t;
  tap(TACT_BACK);           // 收起：只清逻辑态，汇报要等落定
  wait(50);
  const int fAfter1 = t;    // 落定应已发生：groups=1、changed=1
  tap(TACT_OK); wait(40);   // 再展开（选区仍是 DARK）
  tap(TACT_BACK);           // 什么都不选就退出
  wait(50);
  const int fAfter2 = t;    // groups=2，但 changed 仍是 1

  const float dt = 1.0f / 60.0f;
  int ei = 0;
  int atBack = -1, atAfter1 = -1, ch1 = -1, atAfter2 = -1;
  const int frames = t + 20;
  for (int f = 0; f < frames; f++)
  {
    while (ei < s_nev && s_ev[ei].f == f)
    {
      if (s_ev[ei].down) tact_key_down(s_ev[ei].k);
      else tact_key_up(s_ev[ei].k);
      ei++;
    }
    tact_update(dt);
    tact_draw();
    if (f == fBack) atBack = tacti::tact_demo_groups();
    if (f == fAfter1) { atAfter1 = tacti::tact_demo_groups(); ch1 = tacti::tact_demo_group_changes(); }
    if (f == fAfter2) atAfter2 = tacti::tact_demo_groups();
  }
  const int ch2 = tacti::tact_demo_group_changes();
  // 两种组走同一份比较（accOnBits），但文案分支不同：单选报“组名 选中项名字”，
  // 复选报“组名 已勾/总数”。两个都要压。
  char gt[24], at[24];
  const char *gp = tacti::tact_demo_group_text(tacti::tact_demo_theme());
  snprintf(gt, sizeof gt, "%s", gp ? gp : "");
  const char *ap = tacti::tact_demo_alerts_text();
  snprintf(at, sizeof at, "%s", ap ? ap : "");
  const bool textOk = strstr(gt, "THEME DARK") != 0 && strstr(at, "ALERTS 2/5") != 0;
  // atBack 必须是 0：按键那一帧就报的话，toast 会盖住收起动画。
  const bool ok = atBack == 0 && atAfter1 == 1 && ch1 == 1 && atAfter2 == 2 && ch2 == 1 && textOk;
  Serial.printf("GROUP:%s(atBack=%d,n=%d,%d,ch=%d,%d,txt=%s|%s)\r\n", ok ? "OK" : "FAIL", atBack,
                atAfter1, atAfter2, ch1, ch2, gt, at);
}

static void runSelftest()
{
  int t = 40;
  auto tap = [&](TactKey k) { evPush(t, k, true); evPush(t + 2, k, false); t += 14; };
  auto hold = [&](TactKey k, int dur) { evPush(t, k, true); evPush(t + dur, k, false); t += dur + 14; };
  auto wait = [&](int n) { t += n; };
  // 只在脚本里打标记，不影响事件时间线；t=0..39 归入隐式的 BOOT 段。
  auto seg = [&](const char *name) { if (s_nseg < 24) s_seg[s_nseg++] = {t, name}; };

  seg("HOME");
  tap(TACT_OK); wait(40);                 // HOME -> ICONS
  seg("ICONS");
  tap(TACT_DOWN); wait(6); tap(TACT_DOWN); wait(6); tap(TACT_OK); wait(70); // WIRELESS toast
  seg("TOAST");
  tap(TACT_BACK); wait(20); tap(TACT_OK); wait(6);                          // 回主页再进(菜单归零)
  seg("PAGING");
  for (int i = 0; i < 4; i++) { tap(TACT_DOWN); wait(4); }                  // 翻到第二屏
  wait(30); tap(TACT_BACK); wait(16); tap(TACT_OK); wait(40);               // 返回再进菜单
  tap(TACT_OK); wait(60);                                                   // -> LIST (缩放转场)
  seg("LIST");
  tap(TACT_OK); wait(30); tap(TACT_UP); wait(6); tap(TACT_DOWN); wait(6); tap(TACT_OK); wait(14); // 数值面板
  seg("PANEL");
  tap(TACT_DOWN); wait(6); tap(TACT_OK); wait(60);                          // INVERT toast
  tap(TACT_BACK); wait(12); tap(TACT_BACK); wait(12); tap(TACT_OK); wait(6);
  seg("LIST2");
  tap(TACT_DOWN); wait(6); tap(TACT_OK); wait(50);                          // SOUND -> LIST -> PANEL
  tap(TACT_OK); wait(8); tap(TACT_OK); wait(8); tap(TACT_BACK); wait(8); tap(TACT_BACK); wait(8);
  tap(TACT_DOWN); wait(4); tap(TACT_DOWN); wait(4); tap(TACT_OK); wait(50); // SYSTEM -> LIST
  seg("SYSTEM");
  for (int i = 0; i < 4; i++) { tap(TACT_DOWN); wait(4); }                  // 走到 ERASE
  tap(TACT_OK); wait(40); tap(TACT_DOWN); wait(6); tap(TACT_OK); wait(60);  // 对话框 + ERASED toast
  seg("DIALOG");
  tap(TACT_BACK); wait(8); for (int i = 0; i < 3; i++) { tap(TACT_DOWN); wait(4); }
  seg("ABOUT");
  tap(TACT_OK); wait(60); tap(TACT_DOWN); wait(6); tap(TACT_OK); wait(50);  // ABOUT toast -> POWER -> SLEEP
  seg("SLEEP");
  tap(TACT_OK); wait(40); tap(TACT_DOWN); wait(40); tap(TACT_DOWN); wait(10); // 唤醒 -> CHART -> HOME
  seg("CHART");
  tap(TACT_OK); wait(6); for (int i = 0; i < 5; i++) { tap(TACT_DOWN); wait(4); }
  tap(TACT_OK); wait(50); tap(TACT_OK); wait(30); tap(TACT_OK); wait(14);
  seg("SYNC");                                                              // 以下这段原来超出 1800 帧，从未执行
  tap(TACT_DOWN); wait(6); tap(TACT_OK); wait(130);                          // SYNC loading -> toast
  tap(TACT_BACK); wait(10); tap(TACT_BACK); wait(10);
  for (int i = 0; i < 5; i++) { tap(TACT_UP); wait(4); }
  tap(TACT_OK); wait(50); for (int i = 0; i < 2; i++) { tap(TACT_DOWN); wait(4); }
  seg("MODE");
  tap(TACT_OK); wait(30); tap(TACT_DOWN); wait(6); tap(TACT_OK); wait(20);   // MODE 选项面板
  hold(TACT_OK, 60); wait(40);                                               // 长按 RESET 之类覆盖
  wait(60);

  tact_ui_init();
  static uint8_t packed[1024];
  uint32_t all = 2166136261u;
  uint32_t tail = 2166136261u;
  const float dt = 1.0f / 60.0f;
  int ei = 0, si = 0;
  uint32_t segH = 2166136261u;
  const char *segName = "BOOT";
  // 覆盖到脚本最后一个事件之后，避免后半段脚本永远不执行。
  int frames = kAllFrames;
  if (s_nev > 0 && s_ev[s_nev - 1].f + 180 > frames)
    frames = s_ev[s_nev - 1].f + 180;
  for (int f = 0; f < frames; f++)
  {
    while (si < s_nseg && s_seg[si].f <= f)
    {
      Serial.printf("SEG:%s:%08X\r\n", segName, (unsigned int)segH);
      segName = s_seg[si].name;
      segH = 2166136261u;
      si++;
    }
    while (ei < s_nev && s_ev[ei].f == f)
    {
      if (s_ev[ei].down) tact_key_down(s_ev[ei].k);
      else tact_key_up(s_ev[ei].k);
      ei++;
    }
    tact_update(dt);
    tact_draw();
    int contrast = -1;
    tact_present(packed, &contrast);
    uint32_t h = fnv1a(packed, sizeof(packed), 2166136261u);
    h = fnv1a((const uint8_t *)&contrast, sizeof(contrast), h);
    segH = fnv1a((const uint8_t *)&h, 4, segH);
    if ((f % 6) == 0)
      Serial.printf("F%04d:%08X\r\n", f, (unsigned int)h);
    // ALL 只覆盖前 1800 帧，和旧基线逐位可比；之后的新覆盖单独累计。
    if (f < kAllFrames)
      all = fnv1a((const uint8_t *)&h, 4, all);
    else
      tail = fnv1a((const uint8_t *)&h, 4, tail);
  }
  Serial.printf("SEG:%s:%08X\r\n", segName, (unsigned int)segH);
  Serial.printf("ALL:%08X\r\n", (unsigned int)all);
  Serial.printf("TAIL:%08X\r\n", (unsigned int)tail);
  const int lv = tact_level_selftest();
  Serial.printf("LEVELS:%s(%d)\r\n", lv == 0 ? "OK" : "FAIL", lv);
  runFeatureScript();
  runWidgetScript();
  runToastIconScript();
  runDialogScript();
  runAccScript();
  runRadioScript();
  runFaultScript();
  runToastWidthScript();
  runGroupScript();
  runActScript();
  runFnumScript();
  for (;;) vTaskDelay(1);
}
} // namespace
#endif

void setup()
{
  Serial.begin(115200);
  Serial.println("\r\n[TactUI] setup start");
#if TACT_SELFTEST
  runSelftest();
  return;
#endif

  tact_port_begin();
  tact_ui_init();
  Serial.println("[TactUI] ready");
}

void loop()
{
  tact_port_tick();
}