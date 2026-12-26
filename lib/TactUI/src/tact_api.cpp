//
// 对外接口：冷启动初始化、送屏打包，以及自检固件的导航栈/状态探针。
//

#include "tact_internal.h"
#include "font5x7.h"

using namespace tacti;

void tact_ui_init()
{
  memset(g_glyphMap, 0, sizeof(g_glyphMap));
  for (int i = 0; i < TACT_FONT_N; i++)
    g_glyphMap[(uint8_t)TACT_FONT[i].ch] = &TACT_FONT[i];
  for (int i = 0; i <= 256; i++)
  {
    const float p = 1.15f * (float)i / 256.f;
    g_powPos[i] = powf(p, .65f);
    g_powSize[i] = powf(p, 1.35f);
  }
  SLIDE_Y = 0;
  for (int r = 0; r < 4; r++)
  {
    pageRows[r] = Spring(0, .32f + r * .04f, SOFT);
    rowS[r] = Spring(1, .24f, .6f);
  }
  for (int p = 0; p < CAP_NUM_SLOTS; p++)
  {
    // 只给前三位加速度差（低位更快、高位慢半拍）。末位单独处理：负号**只**出现在
    // 这一位，而它出现/消失的那一帧个位必然也在滚（跨过 0 一定经过 x.00/x.05），
    // 两条轨迹是并排摆给眼睛比较的 —— 用第三档的 .34 比个位的 .24 慢 40%，看到的
    // 就是“负号比数字掉得慢”。负号不是数位，没有“高位慢半拍”的道理，所以它跟个位
    // 同档 .24：同帧起滚、同帧到位、同样 14% 回弹。
    // （代价：dec=2 且值跨到 10 以上时，最高位数字也用 .24，波形不再严格由低到高；
    //  那个场景比“负号慢半拍”罕见得多，取舍放这。）
    const int k = (p == CAP_NUM_SLOTS - 1) ? 0 : (p < 3 ? p : 2);
    slots[p].s = Spring(0, .24f + k * .05f, .52f); // 阻尼更低，数字滚动尾段可见回弹
    slots[p].s.snapMul = 5.f; // 数字绘制乘 25px，残余 0.02 就是半像素的自己挪动
    slots[p].now = slots[p].old = ' ';
    slots[p].dir = 1;
  }
  for (int i = 0; i < HSLOTS; i++)
  {
    hslots[i].s = Spring(0, .20f + i * .02f, .58f); // 主页大数字：快、轻、微弹，高位慢半拍
    hslots[i].s.snapMul = 5.f;
    hslots[i].now = hslots[i].old = ' ';
    hslots[i].dir = 1;
  }
  // 面板整串的水平滑移（位数变化时整串重新居中）。参数照着数字滚动槽选：
  // 数字槽是 .24/.52（约 5 帧到位、过冲 14%），这里稍软一点 —— .32/.58 约 8 帧
  // 到位、过冲 10%（9px 行程上约 0.9px），看起来是“和数字一起动”，而不是两段
  // 各自为政的动画。再软会显得滞后，再硬会和数字的滚动叠加成抖动。
  numSlide = Spring(0, .32f, .58f);
  numSlide.snapMul = 5.f;

  // 复位卡片四边与主弹簧的运动状态到冷启动值（配置项保留）。否则重复调用 init
  // 会带着上一次运行收尾时的 x/v 开场，违反头文件“重复调用等价于冷启动”的契约。
  // 首次上电时这些弹簧本就处于该初值，故此复位对第一段自检脚本是 no-op（ALL/TAIL 不变）。
  card.lo.reset(63.f); card.hi.reset(65.f); card.tp.reset(31.f); card.bt.reset(33.f);
  fill.reset(1.f);
  segX.reset((float)SEG[0]);
  Spring *zeroSprings[] = {&page, &expand, &show, &press, &toast, &toastMix, &tick, &dlgTick, &nudge,
                           &bar, &grip, &thumb, &thumbShow, &wheel, &dlg, &zoom,
                           &pageA, &ld, &menu, &chartPos, &widgetPos, &shake, &hop, &timeDigit, &dimS,
                           &accScroll};
  for (int i = 0; i < (int)(sizeof(zeroSprings) / sizeof(zeroSprings[0])); i++)
    zeroSprings[i]->reset(0.f);
  for (int i = 0; i < CAP_ACC_KIDS; i++)
    accRows[i].reset(0.f);
  for (int d = 1; d < LEVEL_MAX; d++)
    g_levels[d].cam.reset(0.f);

#if TACT_SELFTEST
  g_changeCalls = 0;
#endif
  g_modelFault = MF_NONE; // 每次冷启动重新统计本轮模型构建的问题
  // 模型池的计数器由引擎清零。这是 tact_ui_init “重复调用等价于冷启动”的一部分：
  // 以前只有 demo 的 buildModel 顺手清，第三方漏了那一行，第二次 init 就会接着
  // 上一次的数量往下建——若干次之后项池撑满，后续项全落到同一个故障槽（屏上
  // 是一整棵树变成同一行），而且故障位只在那一刻才亮。
  g_nitems = g_nleaves = g_nswsprings = 0;
  // 备用开关弹簧在建树**之前**归零：newSw 的溢出路径会直接往它们上面写初值
  // （和池内弹簧同一个规矩），建模之后再归零会把那些项的初始 on 状态抹掉。
  g_faultA.reset(0.f);
  g_faultB.reset(0.f);
  if (TACT_APP.buildModel)
    TACT_APP.buildModel();
  else
    g_modelFault |= MF_HOOK; // 必填钩子缺失：树是空的，记一笔让 modelFault() 查得出
  // 空槽兜底：必须在 normalizeRadios/verifyAdjacency 之前——它们都要遍历列表，
  // 而应用少填一格时那些位置还是 nullptr。
  fillNulls();
  // 单选组不变式：默认值写错（两项 true / 全 false）在这里兜住。demo 的 THEME
  // 恰好一项选中 → 本次调用不改任何字段，冻结哈希不受影响。
  normalizeRadios();
  // 展开组布局校验：子项没紧跟父项的话展开会错位（没有崩溃，只是“看着不对”）。
  // 这一步只读不写，摆对了就是空转，摆错了置 MF_ADJACENT 让调用方查得出来。
  verifyAdjacency();
  g_accOpen = 0;
  g_accAnim = 0;
  g_accLeaving = 0;
  g_accDirty = 0;
  accScroll.reset(0.f);
  camGlide = false;
  g_depth = 0;
  lvl().items = g_root;
  lvl().count = ROOT_COUNT;
  lvl().sel = 0;
  lvl().cam = Spring(0, SCROLL_RESP, SCROLL_DAMP);

  // toast 是形变进度，绘制端按像素取整；放宽吸附避免收尾时自己挪像素。
  toast.snapMul = 5.f;
  // 弹窗里文字位置直接由这几个弹簧的尾段驱动（shift / 行距 / 数字段），
  // 残差乘上几十像素就会逐帧取整抖动。只放宽这几个，其它动效保持原样。
  expand.snapMul = 3.f;
  wheel.snapMul = 3.f;
  timeDigit.snapMul = 3.f;
  segX.snapMul = 3.f;
  g_nsprings = 0;
  Spring *focusEdges[4] = {&card.lo, &card.hi, &card.tp, &card.bt};
  for (int i = 0; i < 4; i++)
    addSpring(focusEdges[i]);
  Spring *mainSprings[] = {&fill, &page, &expand, &show, &press, &toast, &toastMix, &tick, &dlgTick, &nudge,
                           &bar, &grip, &thumb, &thumbShow, &wheel, &dlg, &zoom,
                           &pageA, &ld, &menu, &chartPos, &widgetPos, &shake, &segX, &hop, &timeDigit, &dimS, &accScroll};
  for (int i = 0; i < (int)(sizeof(mainSprings) / sizeof(mainSprings[0])); i++)
    addSpring(mainSprings[i]);
  for (int i = 0; i < LEVEL_MAX; i++)
    addSpring(&g_levels[i].cam);
  for (int i = 0; i < CAP_ACC_KIDS; i++)
    addSpring(&accRows[i]);
  for (int r = 0; r < 4; r++)
  {
    addSpring(&pageRows[r]);
    addSpring(&rowS[r]);
    addSpring(&nestRows[r]);
  }
  for (int p = 0; p < CAP_NUM_SLOTS; p++)
    addSpring(&slots[p].s);
  for (int i = 0; i < HSLOTS; i++)
    addSpring(&hslots[i].s);
  addSpring(&numSlide); // 面板水平滑移
  for (int i = 0; i < g_nswsprings; i++)
    addSpring(&g_switchSprings[i]);
  // 备用弹簧也必须进积分表：开关弹簧池溢出时那些项共用它们，裸项也挂它们。
  // 不进表的话它们的 a->t 照旧被写，但 x 永远不动——屏上就是“按了没反应”。
  addSpring(&g_faultA);
  addSpring(&g_faultB);

  // 应用侧数据冷启动：填充采样缓冲、初始化主页大数字槽位、复位采样计数。
  if (TACT_APP.init) // 可选：应用的一次性初始化（时钟/外设/采样缓冲）
    TACT_APP.init();

  screen = SC_BOOT;
  clockT = idle = charge = 0;
  holding = false;
  g_toastBuf[0] = 0;
  toastText = g_toastBuf;
  toastLeft = scrollLeft = 0;
  toastIcon = TACT_TOAST_NONE;
  choice = seg = 0;
  loading = 0;
  loadItem = 0;
  errLook = false;
  spin = 0;
  chartFromMenu = snapFocus = false;
  g_widget = g_widgetFrom = 0;
  widgetFlying = false;
  zoomPage = 0;
  subRect = makeR(1, 1, 2, 2);
  // 层间滑动的状态不属于“页面内容”，重新初始化时必须一起复位；
  // 否则上一次运行停在回弹中间时，下一次会带着位移开场。
  for (int r = 0; r < 4; r++)
  {
    nestRows[r].x = 1.f;
    nestRows[r].v = 0.f;
    nestRows[r].t = 1.f;
  }
  nestDir = 1;
  nestOther = -1;
  nestFlying = false;
  g_hasLastTarget = false;
  pick = 0;
  since = 1;
  g_Zactive = false;
  g_lastZoomT = 0;
  g_shownLoad = false;
  dlgFrom = makeR(63, 31, 2, 2);
  dlgItem = 0;
  g_pageE = 0.f;
  g_pageSub = false;
  g_tqH = g_tqN = 0;
  g_toastW = 0;
  for (int i = 0; i < TACT_KEY_COUNT; i++)
    g_keys[i] = KeyState();
}

void tact_present(uint8_t *out, int *contrast)
{
  if (out)
  {
    // 直接按 U8g2 的 page 布局生成字节：每字节 8 行，LSB 在上。
    // 一次写入 1024 字节，省掉先 memset 再逐位 OR 的额外一遍扫描。
    // 读值钩子缺省：反相关、亮度满格（黑底 OLED 上就是正常对比度）
    const int invertOn = (TACT_APP.invert && TACT_APP.invert()) ? 1 : 0; // INVERT
    for (int page = 0; page < 8; page++)
    {
      // U8g2 全缓冲的 page 步长 = pixel_buf_width = 8*tile_width = 128 字节，
      // 每字节对应一条 8 行高的竖列，bit j 是 page 内第 j 行。
      uint8_t *row = out + page * 128;
      const uint8_t *col = fb + page * 8 * 128;
      for (int x = 0; x < 128; x++, ++col)
      {
        uint8_t b = 0;
        const uint8_t *p = col;
        for (int j = 0; j < 8; j++, p += 128)
          if ((*p ^ invertOn) & 1)
            b |= (uint8_t)(1 << j);
        row[x] = b;
      }
    }
  }
  if (contrast)
  {
    const int bright = clampi(TACT_APP.brightness ? TACT_APP.brightness() : 100, 0, 100);
    const float lum = (.45f + .55f * bright / 100.f) * (dimSec > 0.f && idle > dimSec ? dimLum : 1.f);
    *contrast = clampi(JR(255.f * lum), 0, 255);
  }
}

// 公共只读视图 API（声明见 tact_ui.h，tact:: 门面见 tact_view.h）。
TactPage tact_page()
{
  switch (screen)
  {
  case SC_HOME: return TACT_PAGE_HOME;
  case SC_CHART: return TACT_PAGE_CHART;
  case SC_ICONS: return TACT_PAGE_ICONS;
  case SC_LIST: return TACT_PAGE_LIST;
  case SC_PANEL: return TACT_PAGE_PANEL;
  case SC_DIALOG: return TACT_PAGE_DIALOG;
  case SC_TIME: return TACT_PAGE_TIME;
  case SC_SLEEP: return TACT_PAGE_SLEEP;
  default: return TACT_PAGE_BOOT;
  }
}

void tact_idle_reset()
{
  idle = 0.f;
}

const char *tact_load_title() { return loadTitle(); }
float tact_load_width() { return loadBoxWidth(); }

void tact_set_sleep_timing(float dimAfterSec, float sleepAfterSec, float lum)
{
  dimSec = dimAfterSec > 0.f ? dimAfterSec : 0.f;     // <=0：关闭变暗
  sleepSec = sleepAfterSec > 0.f ? sleepAfterSec : 0.f; // <=0：关闭自动熄屏
  dimLum = lum < 0.f ? 0.f : (lum > 1.f ? 1.f : lum); // 夹到 [0,1]
}

float tact_dim_sec() { return dimSec; }
float tact_sleep_sec() { return sleepSec; }
float tact_dim_lum() { return dimLum; }

#if TACT_SELFTEST
// 导航栈自检（只在自检固件里编译，且在冻结脚本跑完之后调用）：
// 验证 push 后 cur() 指向子层、二级 push 后父层 sel/cam 原样保留、
// pop 能逐层恢复、栈底 pop 不越界。返回 0 表示通过。
int tact_level_selftest()
{
  int fail = 0;
  g_depth = 0;
  lvl().items = g_root;
  lvl().count = ROOT_COUNT;
  lvl().sel = 3;
  lvl().cam = Spring(0, SCROLL_RESP, SCROLL_DAMP);
  if (g_depth != 0 || cur() != g_root[3])
    fail |= 1;

  Item **sysSub = g_root[3]->sub;
  const int sysCount = g_root[3]->subCount;
  pushLevel(sysSub, sysCount);
  if (g_depth != 1 || cur() != sysSub[0] || lvl().count != sysCount)
    fail |= 2;

  lvl().sel = 2;
  lvl().cam.t = 32.f;
  pushLevel(g_root[2]->sub, g_root[2]->subCount); // WIRELESS：1 项
  if (g_depth != 2 || lvl().count != 1)
    fail |= 4;

  popLevel();
  if (g_depth != 1 || lvl().sel != 2 || lvl().cam.t != 32.f)
    fail |= 8;

  popLevel();
  if (g_depth != 0 || cur() != g_root[3] || lvl().sel != 3)
    fail |= 16;

  popLevel(); // 栈底再 pop 不应越界
  if (g_depth != 0)
    fail |= 32;

  // 恢复初始层，避免影响后续测试/运行。
  g_depth = 0;
  lvl().items = g_root;
  lvl().count = ROOT_COUNT;
  lvl().sel = 0;
  lvl().cam = Spring(0, SCROLL_RESP, SCROLL_DAMP);
  return fail;
}

// 导航状态探针：给新功能脚本做“路径真的走到了”的证据，不参与像素哈希。
void tact_selftest_state(int *o)
{
  o[0] = g_depth;
  o[1] = nestOther;
  o[2] = (int)(clamp01(nestRows[3].x) * 1000.f);
  o[3] = lvl().count;
  o[4] = g_dbgSelSwitch;
  o[5] = g_dbgSelDrawn;
}

// 小组件探针：当前屏索引、屏间滑动是否进行中、滑动进度（0..1000）。
void tact_selftest_widget(int *o)
{
  o[0] = g_widget;
  o[1] = widgetFlying ? 1 : 0;
  o[2] = (int)(clamp01(widgetPos.x) * 1000.f);
}

// toast 图标探针：当前图标编号、笔划进度（0..1000）、是否仍在读秒，
// 以及卡片宽度与目标宽度（十分之一像素）——用来验证“弹出那一帧宽度就到位”。
void tact_selftest_toast(int *o)
{
  o[0] = toastIcon;
  o[1] = (int)(clamp01(tick.x) * 1000.f);
  o[2] = toastLeft > 0.f ? 1 : 0;
  o[3] = (int)(g_toastW * 10.f + .5f);
  o[4] = (int)(toastWidth(toastText, toastIcon) * 10.f + .5f);
}

void tact_selftest_dialog(int *o)
{
  o[0] = (int)(clamp01(dlgTick.x) * 1000.f);
  o[1] = screen == SC_DIALOG ? 1 : 0;
  o[2] = o[1] ? (int)cur()->dlgKind : -1;
}

// 展开组探针：组是否展开、第一个子项的高度进度（0..1000）、光标是否落在子项/
// 复选行上、组内已勾选数量。只做路径证据，不参与像素哈希。
void tact_selftest_acc(int *o)
{
  o[0] = g_accOpen ? 1 : 0;
  o[1] = (int)(clamp01(accRows[0].x) * 1000.f);
  o[2] = (screen == SC_LIST && cur()->kidOf) ? 1 : 0;
  o[3] = (screen == SC_LIST && cur()->kind == K_CHECK) ? 1 : 0;
  o[4] = g_accOpen ? accOns(g_accOpen) : -1;
  // 展开期间光标是否跑到标题行上：参考稿里 grp 展开后父行不可达，这一项必须恒为 0。
  o[5] = (g_accOpen && cur() == g_accOpen) ? 1 : 0;
  // 相机滚动量（0.1px）：与 o[1] 一起用，能证明“页面滚动”和“子项展开”同帧开始。
  o[6] = (int)(clampf(lvl().cam.x, -8.f, 200.f) * 10.f);
  // 五根子项行高的散布（0.001 精度）：五根共用同一组弹簧参数、同步驱动，恒为 0。
  // 谁把逐行错开（.32 + j*.04）加回来，这里会立刻涨到几十上百，ACC 判 FAIL。
  // lo/hi 的初值不能取 0/1：带 .76 阻尼的弹簧会过冲到 1.02，取 1 会把峰值当成下界。
  o[7] = 0;
  const int kn = g_accOpen ? g_accOpen->subCount : 0;
  if (kn > 0)
  {
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < kn; i++)
    {
      lo = min(lo, accRows[i].x);
      hi = max(hi, accRows[i].x);
    }
    o[7] = (int)((hi - lo) * 1000.f);
  }
}

// 模型构建探针：容量/一致性故障位，0 = 正常。自检在每次 tact_ui_init 之后读它，
// 任何一处池溢出或组类型混用都会让这一项非 0（以前是静默兜底，看不出来）。
int tact_selftest_model()
{
  return (int)g_modelFault;
}

// 单选组探针：展开组内选中项数量（必须恒为 1）、选中项下标（-1 = 没有）、
// 提交回调累计次数、光标是否停在单选项上。
void tact_selftest_radio(int *o)
{
  o[0] = g_accOpen ? accOns(g_accOpen) : -1;
  o[1] = g_accOpen ? accSel(g_accOpen) : -1;
  o[2] = g_changeCalls;
  o[3] = (screen == SC_LIST && cur()->kind == K_RADIO) ? 1 : 0;
}
#endif