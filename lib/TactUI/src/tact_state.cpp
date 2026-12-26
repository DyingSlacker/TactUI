//
// 共享状态定义：原 tact_ui.cpp 匿名 namespace 里的全部跨模块静态数据，
// 初值与原声明逐字一致。手感常量也在这里定义（extern 声明见 tact_config.h）。
// 所有初值只依赖字面量/编译期常量，跨编译单元静态初始化顺序无关。
//

#include "tact_internal.h"

namespace tacti {

const float FAST = .18f, MOVE = .26f, SLOW = .40f;
const float POP = .55f, BOUNCY = .68f, SOFT = .76f;
const float SCROLL_RESP = .28f, SCROLL_DAMP = .55f;
const float GLIDE_RESP = .36f, GLIDE_DAMP = .76f;
const int SHADOW = 2;
const float BOUNCE = TACT_BOUNCE;

const int SEG[2] = {18, 72};
const float CARD_DRAW_MIN = .02f;
const float CARD_H = 19.f, CARD_H_ERR = 35.f;
const float TOAST_HOLD = 1.2f;
const R LOAD_BOX = {36.f, 14.5f, 56.f, 35.f};
const R LOAD_BOX_DONE = {36.f, 15.f, 56.f, 35.f};

CardActor card;
Spring fill(1, MOVE, 1), page(0, SLOW, SOFT), expand(0, .34f, .60f), show(0, SLOW, 1);
Spring press(0, FAST, POP), toast(0, .32f, .68f), tick(0, SLOW, 1), nudge(0, FAST, POP);
Spring dlgTick(0, SLOW, 1);
Spring toastMix(0, .32f, .9f, 1.3f);
Spring bar(0, MOVE, BOUNCY), grip(0, MOVE, POP), thumb(0, MOVE, BOUNCY), thumbShow(0, MOVE, 1);
Spring pageRows[4];
Spring wheel(0, .30f, .62f), dlg(0, .32f, .68f);
Spring zoom(0, .32f, .9f), rowS[4], pageA(0, .20f, .7f);
Spring ld(0, .32f, .68f), menu(0, .38f, .76f);
Spring chartPos(0, .38f, .76f), shake(0, .20f, .25f);
// 小组件屏间滑动：与 chartPos 同款归一化弹簧（0=旧屏，1=新屏就位）。
Spring widgetPos(0, .38f, .76f);
Spring segX(SEG[0], .28f, .7f), hop(0, .28f, .45f);
Spring timeDigit(0, .22f, .42f);
// 展开组：子项高度弹簧的 response/damping 由 updateFeedback 逐帧写入
// （展开 .32 + j*.04 / .76，收起 .17 / 1），这里只管初值。
Spring accRows[CAP_ACC_KIDS];
Spring dimS(0, .30f, 1.f);
// 子窗滚动（单位：行）：组内子项超过 3 个时窗口跟着光标走，与参考稿的 ks 一致。
Spring accScroll(0, .30f, .76f);
// 相机滑行标志（见 tact_internal.h）：布局跳变期间临时换成近临界阻尼。
bool camGlide = false;
Item *g_accOpen = 0;
Item *g_accAnim = 0;
// 待汇报的收起组 + 本次进组以来的“脏”标记（见 tact_internal.h）。两个都是标量，
// 没有指针悬挂问题：g_accLeaving 指向的 Item 在静态池里，换层不会让它失效。
Item *g_accLeaving = 0;
uint8_t g_accDirty = 0;

Slot slots[CAP_NUM_SLOTS];
Slot hslots[HSLOTS];
Spring numSlide; // 数值面板的水平滑移（见 tact_internal.h）

Spring *g_springs[CAP_SPRINGS];
int g_nsprings = 0;
#if TACT_SELFTEST
// 提交回调的累计次数（冷启动清零）：自检用它证明“一次变化只回调一次”。
int g_changeCalls = 0;
#endif
uint16_t g_modelFault = 0;

uint8_t fb[128 * 64];
int clipL = 0, clipR = 128, clipTop = 0, clipBottom = 64;
int DX = 0, DY = 0, SINK = 0;
int SLIDE_Y = 0;

const TactGlyph *g_glyphMap[128];

Item *g_root[ROOT_COUNT];
Item *g_leaves[CAP_LEAVES];
int g_nleaves = 0;
Spring g_switchSprings[CAP_SWITCH_SPRINGS];
int g_nswsprings = 0;
// 备用开关弹簧（溢出项共用、裸项也挂）：见 tact_internal.h。放在这里而不是
// tact_menu.cpp 的 static，是为了让 tact_ui_init 能把它们注册进积分表。
Spring g_faultA, g_faultB;

Level g_levels[LEVEL_MAX];
int g_depth = 0;
#if TACT_SELFTEST
int g_dbgSelSwitch = 0, g_dbgSelDrawn = 0;
#endif

// 逐项拖尾：响应每行 +.03，下面的行比上面的晚一点到，形成一条尾部；
// 阻尼 .74 让每行越过终点约 3~4px 再收回（上一版 .62 是 10px，过冲太大）。
// 行间最大错开约 26px（上一版 35px），但过冲只有三分之一左右。
Spring nestRows[4] = {Spring(1, .24f, .74f), Spring(1, .27f, .74f), Spring(1, .30f, .74f),
                      Spring(1, .33f, .74f)};
int nestDir = 1;
int nestOther = -1;
bool nestFlying = false;

Screen screen = SC_BOOT;

float clockT = 0.f, idle = 0.f, charge = 0.f;
// 屏幕节能阈值（运行期可变，初值取编译期默认；<=0 表示关闭该行为）。
float dimSec = TACT_DIM_SEC, sleepSec = TACT_SLEEP_SEC, dimLum = TACT_DIM_LUM;
bool holding = false;
char g_toastBuf[TOAST_TEXT_MAX] = {0};
bool g_toastMorph = false;
const char *toastText = g_toastBuf;
float toastLeft = 0.f, scrollLeft = 0.f;
uint8_t toastIcon = 0;
R dlgFrom = {63, 31, 2, 2};
const Item *dlgItem = 0; // 当前（或刚关闭）的对话框项：收尾动画期间 cur() 已回落，仍需它
int choice = 0, seg = 0;
float loading = 0.f;
const Item *loadItem = 0; // 当前加载框对应的 K_SYNC 项：标题取 labelOf（rowLabel 可覆盖）
bool g_shownLoad = false;
bool errLook = false;
float spin = 0.f;
bool chartFromMenu = false, snapFocus = false;
int g_widget = 0, g_widgetFrom = 0;
bool widgetFlying = false;
int zoomPage = 0;
R subRect = {1, 1, 2, 2};
bool g_hasLastTarget = false;
float lastTarget[4] = {0, 0, 0, 0};
int pick = 0;
float since = 1.f;
bool g_Zactive = false;
float Zx = 0.f, Zy = 0.f;
float g_lastZoomT = 0.f;
float g_pageE = 0.f;
bool g_pageSub = false;

ToastMsg g_tq[TOAST_Q];
int g_tqH = 0, g_tqN = 0;
float g_toastW = 0.f;

KeyState g_keys[TACT_KEY_COUNT];

// 动态行文案/右值钩子的统一入口：null 或返回 nullptr 都回退静态字段。
// 绘制相位每帧每可见行一次；焦点卡片测宽（update）与输入相位的提示文案也会
// 调一次。指针用完即弃、不保留。
const char *labelOf(const Item *it)
{
  if (!it)
    return "";
  if (TACT_APP.rowLabel)
  {
    const char *s = TACT_APP.rowLabel(it);
    if (s)
      return s;
  }
  return it->n ? it->n : "";
}

const char *rowValueOf(const Item *it)
{
  if (!it || !TACT_APP.rowValue)
    return 0;
  if (it->kind != K_ACT && it->kind != K_INFO)
    return 0;
  return TACT_APP.rowValue(it);
}

// SYNC 加载框：标题取 K_SYNC 项文案，窗口宽度按文字自适应（见 tact_load_width）。
const char *loadTitle() { return labelOf(loadItem); }

float loadBoxWidth()
{
  // 标题左右各留 5px，外加 textWidth 末尾让掉的那 1px 格宽：总和正好是各字推进之和 + 10，
  // 取偶数后居中 x = 64 - w/2 落在整数像素上（弹簧收尾不会停在 .5 来回跳）。
  // 最小沿用旧加载框 56；标题再长也夹到屏宽 128，超出部分由卡片内裁剪兜住。
  int w = (int)(width(loadTitle()) + 11.f);
  if (w & 1)
    ++w;
  if (w < 56)
    w = 56;
  if (w > 128)
    w = 128;
  return (float)w;
}

R loadBoxRect(bool done)
{
  const float w = loadBoxWidth();
  return makeR(64.f - w / 2.f, done ? LOAD_BOX_DONE.y : LOAD_BOX.y, w, LOAD_BOX.h);
}

float g_powPos[257], g_powSize[257];

} // namespace tacti