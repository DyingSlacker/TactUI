//
// 应用内容（demo）：菜单树、图标画笔、主页/曲线页、采样数据、对话框/加载框内容。
// 这些原来混在引擎里，阶段 B 倒置到应用侧；引擎（lib/TactUI）只保留通用机制，
// 经 const TactApp TACT_APP 函数指针表读取这里的内容。函数体自内核逐字搬移，
// 调用顺序/取整位置/浮点运算不变，逐帧像素等价由冻结自检哈希验收。
//
// 本文件包含 tact_internal.h 以使用引擎的绘制原语（rect/text/px/...）与共享状态
// （弹簧/裁剪/DX-DY/导航栈等）。第一版只要求逐像素重建现有 demo；
// 便捷 API（tact::begin/setInput/模型构造器）见 tact.h 与 tact_model.h。
//

#include "tact_internal.h"

#include "demo_probe.h" // 自检探针（正式固件里全是内联空实现/编译期常量）

namespace tacti {

// ---------------------------------------------------------------------------
// 采样数据（温度曲线）：缓冲、计数与时钟都属应用内容。
// ---------------------------------------------------------------------------
// 第 3 号图标（三条旋钮）的三根弹簧：纯 demo 内容，由应用侧注册进引擎积分表，
// 目标值在 dataTick 里写，引擎不感知它们的存在。
static Spring demoKnobs[3];

static float samples[57];
static float sampleClock = 0.f;
static int sampleN = 60;

static float sample(int n) { return 24.6f + sinf(n * .13f) * 1.1f + sinf(n * .41f) * .45f; }

static const char *temp()
{
  char *p = scratch<ScratchId::TEMP, 12>();
  // 避免每帧 snprintf("%.1f") 的软浮点格式化；采样值恒为正。
  const int v = (int)(samples[56] * 10.f + 0.5f);
  snprintf(p, 12, "%d.%d", v / 10, v % 10);
  return p;
}

// 温度值 → 曲线纵坐标（24.6 基准、11 缩放），demo 特定的映射。
static int chartY(float v) { return JR(clampf(40.f - (v - 24.6f) * 11.f, 20.f, 60.f)); }

// ---------------------------------------------------------------------------
// 菜单模型：命名项指针与子表是 demo 内容；构造器（mk/newNum/...）由引擎提供。
// ---------------------------------------------------------------------------
static Item *g_volume, *g_vibrate, *g_timer, *g_motion, *g_wireless, *g_autoSleep, *g_calm;
Item *g_bright; // BRIGHTNESS 数值行：自检脚本要写它（见 demo_probe.h）
Item *g_invert; // INVERT 开关：同上
static Item *g_erase; // ERASE 对话框：确认后复位全部设置
Item *g_dlgSub[4]; // 对话框变体演示（完成/询问/警告/错误），自检脚本用它直接打开某个变体
static Item *g_displaySub[7], *g_soundSub[9], *g_systemSub[12], *g_timeSub[2];
static Item *g_gamma, *g_offset; // 正常固件的定点小数演示行（自检树不建这两行）
// 动作行的回调（定义在 appChanged 附近）：buildModel 里要拿它的地址。
static void appBeep(Item *it);
#if TACT_CJK_FONT
static void appCjkAction(Item *it);
#endif
// 下面几个是“自检脚本要看的内容句柄”：正式固件里没人从外部引用，自检固件里
// 经 demo_probe.h 的声明放开给 src/demo_probe.cpp（取句柄、取文案）。
// 只建不上屏的测试项（RNG/FIX/PING/PONG）不在这个文件里，见 demo_probe.cpp。
Item *g_theme;  // 单选组（THEME → DARK/LIGHT/AUTO）
Item *g_alerts; // 复选组（ALERTS → 5 个勾选项），自检校验复选组文案

// 正式固件在 SYSTEM 末尾追加的那一段：TOAST / DIALOG / BEEP / GAMMA / OFFSET。
// 单独成函数是因为自检固件的 SYSTEM 必须冻结在 6 项（加一行就改像素），
// 由 demo_probe::kFrozenTree 决定调不调；它不是测试代码，是 demo 内容的一部分。
static void buildSystemExtras()
{
  // 图标动画选项测试：TOAST 组四个 K_INFO 各带一种图标，OK 即弹对应动画。
  static Item *toastSub[4];
  static const char *toastNames[4] = {"CHECK", "CROSS", "WARN", "PARTY"};
  for (int i = 0; i < 4; i++)
  {
    Item *ti = mk(toastNames[i], K_INFO);
    ti->icon = (uint8_t)(i + 1); // TACT_TOAST_CHECK..PARTY
    toastSub[i] = ti;
    addLeaf(ti);
  }
  g_systemSub[6] = newGroup("TOAST", toastSub, 4);
  g_systemSub[7] = newGroup("DIALOG", g_dlgSub, 4);
  // 动作行演示：按 OK 直接调 appBeep（不换层、不弹固定文案，由应用自己决定反馈）。
  g_systemSub[8] = tact::action("BEEP", appBeep);

  // 定点小数行演示：
  //   GAMMA   1.8   —— dec=1，域 0.8..2.5，每次 ±0.1
  //   OFFSET -0.35  —— dec=2 且带负号，域 -0.50..0.50，每次 ±0.05
  // 与整数行是同一个 kind：样式、面板、步进、夹取完全一样，只有显示多一个小数点。
  g_gamma = tact::fnum("GAMMA", 18, 8, 25, 1, 1);
  g_offset = tact::fnum("OFFSET", -35, -50, 50, 5, 2);
  g_gamma->user = "gamma";   // 存档用的稳定 key（n 是屏上文案，改文案不能弄坏 key）
  g_offset->user = "offset";
  addLeaf(g_gamma);
  addLeaf(g_offset);
  g_systemSub[9] = g_gamma;
  g_systemSub[10] = g_offset;
}

#if TACT_CJK_FONT
// 中文排版测试组（根图标第 10 格）：只在 TACT_CJK_FONT=1 时构建并显示。
// 18 行覆盖列表/开关/数值/小数/选项/时间/单选组/复选组/提示 toast/对话框/动作行；
// 文案混排中文、ASCII 与全角标点，用来检查居中、右对齐、展开缩进、面板槽位与 toast 宽度。
static Item *buildCjkDemo()
{
  static Item *cnSub[18];
  static Item *cnThemeSub[3];
  static const char *themeNames[3] = {"深色", "浅色", "跟随"};
  static int themeVals[3] = {10, 20, 30};
  static const char *modeOpts[3] = {"自动", "手动", "夜间"};
  static Item *cnAlertSub[5];
  static const char *alertNames[5] = {"温度", "电量", "无线", "定时", "更新"};
  static const bool alertDef[5] = {true, false, true, false, false};

  Item *wifi = newSw("WiFi 无线", true);
  addLeaf(wifi);
  Item *bright = newNum("屏幕亮度", 80);
  addLeaf(bright);
  Item *offset = tact::fnum("温度偏移", -35, -50, 50, 5, 2);
  addLeaf(offset);
  Item *mode = tact::opts("USB 模式", modeOpts);
  addLeaf(mode);
  Item *timer = newTime("定时关机", 7, 30);
  addLeaf(timer);
  Item *theme = tact::radioGroup("主题配色", cnThemeSub, themeNames, themeVals, 1);
  // 子项必须先建好再交给 newAcc：newAcc 只给自己看到的 sub[] 写 kidOf/kidIdx，
  // 建完组之后再往 cnAlertSub 里塞新项，它们没有 kidOf，会被当成顶层行平铺显示、
  // 永远不参与展开/收起（上一版就是这么错的）。与 buildModel() 的 ALERTS 同序。
  for (int i = 0; i < 5; i++)
  {
    cnAlertSub[i] = newCheck(alertNames[i], alertDef[i]);
    addLeaf(cnAlertSub[i]);
  }
  Item *alerts = newAcc("消息提醒", cnAlertSub, 5);
  Item *info = mk("版本信息", K_INFO);
  // 9×9 字库下全角字宽 10；这行 8 个全角 + "24.6" = 103px，居中进 116px 卡片。
  // （9×9 表里没有 U+2103 ℃，原串会缺字占位又超宽，故去掉单位。）
  info->info = "你好，世界！温度24.6";
  addLeaf(info);
  Item *dlg = newDlg("确认重启？", "设置不会丢失", TACT_DLG_ASK, "确定", "取消");
  addLeaf(dlg);
  Item *act = tact::action("提示音", appCjkAction);

  int n = 0;
  n = tact::put(cnSub, n, wifi);
  n = tact::put(cnSub, n, bright);
  n = tact::put(cnSub, n, offset);
  n = tact::put(cnSub, n, mode);
  n = tact::put(cnSub, n, timer);
  n = tact::put(cnSub, n, theme);
  n = tact::put(cnSub, n, alerts);
  n = tact::put(cnSub, n, info);
  n = tact::put(cnSub, n, dlg);
  n = tact::put(cnSub, n, act);
  return newGroup("中文测试", cnSub, n);
}
#endif

static void buildModel()
{
  g_nitems = g_nleaves = g_nswsprings = 0;

  static const char *modeOpts[3] = {"AUTO", "MANUAL", "NIGHT"};
  g_bright = newNum("BRIGHTNESS", 80);
  Item *invert = g_invert = newSw("INVERT", false);
  // 数组重载：项数由数组推出来（不用再写那个 3，写错了就是越界读）
  Item *mode = tact::opts("MODE", modeOpts);
  // 单选组：与 ALERTS 同一套展开机制，只是子项互斥（选中一项其余清零）。
  // radioGroup 一次建好 3 个圆环行 + 父项，并自动进叶子表（不用逐个 addLeaf）；
  // 值表是给落盘用的语义值（10/20/30）——以后往组里插一项，旧存档不会指错人。
  static Item *themeSub[3];
  static const char *themeNames[3] = {"DARK", "LIGHT", "AUTO"};
  static int themeVals[3] = {10, 20, 30}; // 非 const：数组重载要求“数组变量”（挡掉临时列表）
  // 默认 LIGHT：第一行不是选中项，看得更清楚
  // 三个数组的长度由编译器核对（子项/文字/语义值必须同长）
  g_theme = tact::radioGroup("THEME", themeSub, themeNames, themeVals, 1);

  // put() 负责“父项 + 全部子项按顺序摆好”：子项必须紧跟父项这条布局约束
  // 由构造器代管，应用侧不再手抄下标（漏抄一段就是整组展开错位）。
  int dn = 0;
  dn = tact::put(g_displaySub, dn, g_bright);
  dn = tact::put(g_displaySub, dn, invert);
  dn = tact::put(g_displaySub, dn, mode);
  dn = tact::put(g_displaySub, dn, g_theme);

  g_volume = newNum("VOLUME", 45);
  Item *keyTone = newSw("KEY TONE", true);
  // ALERTS：可展开的复选组（参考稿 SOUND 菜单里的同名控件）。子项必须紧跟父项
  // 放在同一个数组里——展开时按高度弹簧逐行从父行下方长出来，收起时高度归零、
  // 行直接跳过；父行右侧显示“已勾选/总数”，展开后光标落到第一个子项。
  static Item *alertSub[5];
  static const char *alertNames[5] = {"TEMP", "BATTERY", "WIFI", "TIMER", "UPDATE"};
  static const bool alertDef[5] = {true, false, true, false, false};
  for (int i = 0; i < 5; i++)
  {
    alertSub[i] = newCheck(alertNames[i], alertDef[i]);
    addLeaf(alertSub[i]); // 进叶子表：a/b 弹簧才会跟随 on 变化
  }
  Item *alerts = g_alerts = newAcc("ALERTS", alertSub, 5);
  // 复选组后面跟一行普通开关：一是按 demo 的样子验证“展开把后面的行顶下去”
  // 的滚动，二是收起后列表尾巴不空，能看清组和普通行的行高是不是同一条基线。
  g_vibrate = newSw("VIBRATE", false);

  int sn = 0;
  sn = tact::put(g_soundSub, sn, g_volume);
  sn = tact::put(g_soundSub, sn, keyTone);
  sn = tact::put(g_soundSub, sn, alerts); // 父项 + 5 个子项
  sn = tact::put(g_soundSub, sn, g_vibrate);

  // 主菜单不再直接放开关：WIRELESS 改成子页面，真正的开关放进去。
  static Item *wirelessSub[1];
  g_wireless = newSw("WIRELESS", true);
  wirelessSub[0] = g_wireless;

  g_motion = newNum("MOTION", 50);
  Item *motion = g_motion;
  Item *autoSleep = g_autoSleep = newSw("AUTO SLEEP", true);
  Item *calm = g_calm = newSw("CALM", false);
  Item *reset = mk("RESET", K_HOLD);
  g_erase = newDlg("ERASE ALL?", "CLEARS SETTINGS", TACT_DLG_WARN, "ERASE", "CANCEL");
  g_systemSub[0] = motion;
  g_systemSub[1] = autoSleep;
  g_systemSub[2] = calm;
  g_systemSub[3] = reset;
  g_systemSub[4] = g_erase;

  // 嵌套列表演示：SYSTEM 的第二层。三种叶子各一个（提示 / 数值面板 / 开关），
  // 顺带覆盖“在嵌套层里开面板再返回”的路径。
  static Item *diagSub[3];
  Item *uptime = mk("UPTIME", K_INFO);
  uptime->info = "2H 14M";
  Item *samplesItem = newNum("SAMPLES", 32);
  Item *logSw = newSw("LOG", false);
  diagSub[0] = uptime;
  diagSub[1] = samplesItem;
  diagSub[2] = logSw;
  g_systemSub[5] = newGroup("DIAGNOSTICS", diagSub, 3);

  Item *chart = mk("CHART", K_CHART);
  g_timer = newTime("TIMER", 7, 30);
  Item *sync = mk("SYNC", K_SYNC);
  g_timeSub[0] = g_timer;
  g_timeSub[1] = sync;

  g_root[0] = newGroup("DISPLAY", g_displaySub, 7);
  g_root[1] = newGroup("SOUND", g_soundSub, 9);
  g_root[2] = newGroup("WIRELESS", wirelessSub, 1);
  // 四种对话框变体（完成/询问/警告/错误）：正常固件挂在 SYSTEM → DIALOG；
  // 自检固件不进菜单树（冻结树保持 6 项），仅供第五段脚本经 tact_demo_dialog 打开。
  g_dlgSub[0] = newDlg("SAVED", "SETTINGS STORED", TACT_DLG_DONE, 0, 0);
  g_dlgSub[1] = newDlg("REBOOT?", "RESTART DEVICE", TACT_DLG_ASK, 0, 0);
  g_dlgSub[2] = newDlg("LOW POWER", "BATTERY BELOW 10", TACT_DLG_WARN, 0, 0);
  g_dlgSub[3] = newDlg("NO LINK", "CHECK WIRELESS", TACT_DLG_ERROR, 0, 0);
  for (int i = 0; i < 4; i++)
    addLeaf(g_dlgSub[i]);
  // 自检固件的 SYSTEM 是冻结的 6 项（加一行就改像素，冻结段的哈希就不能用了）；
  // 正式固件在末尾追加 TOAST/DIALOG/BEEP/GAMMA/OFFSET。开关在 demo_probe.h。
  if (!demo_probe::kFrozenTree)
    buildSystemExtras();
  g_root[3] = newGroup("SYSTEM", g_systemSub, demo_probe::kFrozenTree ? 6 : 11);
  g_root[4] = chart;
  g_root[5] = newGroup("TIME", g_timeSub, 2);
  // 版本信息同样改成子页面：进入后分行显示，点击单行弹提示。
  static Item *aboutSub[2];
  Item *ver = mk("VERSION", K_INFO);
  ver->info = "UI V12";
  Item *model = mk("MODEL", K_INFO);
  model->info = "ESP32-C3";
  aboutSub[0] = ver;
  aboutSub[1] = model;
  g_root[6] = newGroup("ABOUT", aboutSub, 2);
  g_root[7] = mk("POWER", K_OFF);
  // 第 9 项：3 页（4+4+1）的末页居中样例，同时多一个 K_INFO 提示项。
  g_root[8] = mk("NOTES", K_INFO);
  g_root[8]->info = "2 NEW";
#if TACT_CJK_FONT
  g_root[9] = buildCjkDemo();
#endif

  // root.flatMap(i => i.sub || [i])，顺序保持一致
  addLeaf(g_bright);
  addLeaf(invert);
  addLeaf(mode);
  addLeaf(g_volume);
  addLeaf(keyTone);
  addLeaf(g_vibrate);
  addLeaf(g_wireless);
  addLeaf(motion);
  addLeaf(autoSleep);
  addLeaf(calm);
  addLeaf(reset);
  addLeaf(g_erase);
  addLeaf(chart);
  addLeaf(g_timer);
  addLeaf(sync);
  addLeaf(ver);
  addLeaf(model);
  addLeaf(uptime);
  addLeaf(samplesItem);
  addLeaf(logSw); // 嵌套层的开关也必须进表，否则 a/b 弹簧不会跟随 on 变化
  addLeaf(g_root[7]);
  addLeaf(g_root[8]);

  // 稳定身份：存档 key 用 user，不用 n。n 是屏上文案，改文案就把存储 key 弄坏了；
  // 引擎完全不碰 user，它只是“这一项是谁”的标签。
  g_bright->user = "bright";
  invert->user = "invert";
  g_theme->user = "theme";
  g_vibrate->user = "vibrate";

  // 自检用的 PING/PONG/RNG/FIX：建出来但不入树（挂了会改池下标与像素）。
  demo_probe::buildExtraItems(appBeep);
}

// 冷启动数据复位：填充采样缓冲、初始化主页大数字、复位采样计数。
static void appInit()
{
  demo_probe::resetCounters(); // 冷启动：回调计数与引擎的 g_changeCalls 一起归零
  for (int i = 0; i < 57; i++)
    samples[i] = sample(i + 4);
  setHomeTemp(0); // 初始化主页大数字槽位
  sampleClock = 0;
  sampleN = 60;
  demoKnobs[0] = Spring(4, .3f, .55f);
  demoKnobs[1] = Spring(11, .3f, .55f);
  demoKnobs[2] = Spring(7, .3f, .55f);
  for (int i = 0; i < 3; i++)
    addSpring(&demoKnobs[i]);
}

// ---------------------------------------------------------------------------
// 设置读取：引擎每帧据此驱动全局动效/送屏。直接读 demo 菜单项。
// ---------------------------------------------------------------------------
static int appMotion() { return g_motion->v; }
static int appBrightness() { return g_bright->v; }
static bool appInvert() { return g_invert->on; }
static bool appCalm() { return iconOn(g_calm); }
static bool appAutoSleep() { return iconOn(g_autoSleep); }
static bool appIconOn(int n) { return iconOn(n == 2 ? g_wireless : g_root[n]); }

// 每帧应用内容推进：三条旋钮的目标值 + 采样移位/取新值/主页大数字滚动。
static void appDataTick(float dt)
{
  // 三条旋钮的目标值：进入第 3 号图标时换到活动姿态，其余时候回到常态。
  for (int i = 0; i < 3; i++)
    demoKnobs[i].t = (screen == SC_ICONS && pick == 3) ? (i == 0 ? 10.f : i == 1 ? 3.f : 9.f)
                                                       : (i == 0 ? 4.f : i == 1 ? 11.f : 7.f);
  sampleClock += dt;
  if (sampleClock > .25f)
  {
    sampleClock = 0;
    for (int i = 0; i < 56; i++)
      samples[i] = samples[i + 1];
    const float prev = samples[56];
    samples[56] = sample(++sampleN);
    setHomeTemp(samples[56] > prev ? 1 : -1);
  }
}

// SYNC 加载完成：从加载框位置接续形变成 toast，成功/失败文案由 wireless 决定。
static void appSyncDone()
{
  // 错误状态随消息入队，只有轮到它显示时才生效，不会错盖到别的提示上。
  const R loadBox = loadBoxRect(true);
  const bool ok = iconOn(g_wireless);
  sayFrom(ok ? "SYNCED" : "NO LINK", ok, &loadBox, .5f, false, !ok, true);
}

// 对话框确认：ERASE 的右键（ERASE）复位全部设置并弹提示；其它对话框只关闭。
static void appDlgResult(const Item *it, int choice)
{
  if (it == g_erase && choice == 1)
  {
    resetAll();
    say("ERASED", TACT_TOAST_CHECK);
  }
}

// 文案摘取：ASCII 保留旧的“最多 9 字符 + 小写转大写”（'=' 等无字形字符仍不出现
// 在提示里）；含非 ASCII 时按 UTF-8 码点整字复制到 cap-1 字节，不截半个汉字。
static void labelKey(char *dst, size_t cap, const char *src)
{
  if (!dst || cap == 0)
    return;
  size_t i = 0;
  if (!src)
  {
    dst[0] = 0;
    return;
  }
  bool wide = false;
  for (const char *q = src; *q; q++)
    if ((uint8_t)*q >= 0x80)
    {
      wide = true;
      break;
    }
  while (src[i] && i + 1 < cap)
  {
    const uint8_t b = (uint8_t)src[i];
    if (b < 0x80)
    {
      char c = (char)b;
      if (c >= 'a' && c <= 'z')
        c = (char)(c - 'a' + 'A');
      dst[i++] = c;
      if (!wide && i >= 9)
        break;
    }
    else
    {
      const int len = (b & 0xE0) == 0xC0 ? 2 : (b & 0xF0) == 0xE0 ? 3 : (b & 0xF8) == 0xF0 ? 4 : 1;
      if (i + (size_t)len >= cap)
        break;
      for (int k = 0; k < len && src[i + k]; k++)
        dst[i + k] = src[i + k];
      i += (size_t)len;
    }
  }
  dst[i] = 0;
}

// 回调提示文案：所有控件同一张脸——名字取 user（没挂就退回 n），值取 tact::value()。
// 单选子项再带上“组内第几项/共几项”，一眼能和屏上的圆环位置对上。
// 默认 5×7 字库只有 A-Z 0-9 和 . : > / ?，所以 key 转大写、分隔符只用 ':'；
// 启用补字库后中文名按 UTF-8 整字摘取（labelKey），不会截半个汉字。
const char *changeText(const Item *it)
{
  static char buf[40];
  const bool radio = it->kind == tact::K_RADIO;
  const char *src = radio && it->kidOf ? it->kidOf->n : (const char *)it->user;
  if (!src)
    src = it->n;
  char key[20];
  labelKey(key, sizeof(key), src);
  if (radio && it->kidOf)
    snprintf(buf, sizeof buf, "%s:%d %d/%d", key, tact::value(it), it->kidIdx + 1,
             it->kidOf->subCount);
  else
    snprintf(buf, sizeof buf, "%s:%d", key, tact::value(it));
  return buf;
}

// 设置提交回调：引擎在“值真的变了”的提交点调一次（开关/复选/单选/数值/时间/
// 选项，以及 resetAll 的整批复位 it = nullptr）。真机上这里做副作用——写 NVS、
// 下发外设、上报状态；要提示用户请用 tact_notify()（入队），不要在这里 say()：
// 回调发生在输入阶段，直接弹浮窗等于重入。
//
// 提示策略：
//   · 单项开关（K_SWITCH）的 "NAME ON/OFF" toast 由引擎按键路径直接发，这里只做
//     落盘/上报等副作用，**不要**再 tact_notify 一次，否则会连弹两条；
//   · 组内选择（K_CHECK / K_RADIO）：引擎静默切换，结果交给 appGroupClosed() 汇总；
//   · 数值/选项/时间：连续调参不弹，屏上本来就看得到。
static void appChanged(const Item *it)
{
  demo_probe::noteChanged(); // 自检计数（正式固件 = 空操作）
  // 真机上在这里做副作用，例如：
  //   if (!it) { markAllDirty(); return; }     // 整批复位：改动要写回存储
  //   saveSetting(it->user, tact::value(it));  // user 是构造时挂的稳定 key
  (void)it;
}

// 展开组文案：单选组报“组名 选中项名字”（这就是用户要的结果），复选组报
// “组名 已勾/总数”。组名取 user（没挂就退回显示名），同 changeText 走 labelKey：
// ASCII 最多 9 字符转大写；中文按 UTF-8 整字摘取（启用补字库后可正常显示）。
const char *groupText(const Item *g)
{
  static char buf[40];
  const char *src = (const char *)g->user;
  if (!src)
    src = g->n;
  char key[20];
  labelKey(key, sizeof(key), src);
  if (g->subCount > 0 && g->sub[0]->kind == tact::K_RADIO)
  {
    const int k = tact::getIndex(g);
    const char *lbl = (k >= 0 && k < g->subCount) ? g->sub[k]->n : "NONE";
    snprintf(buf, sizeof buf, "%s %s", key, lbl);
  }
  else
  {
    int n = 0;
    for (int j = 0; j < g->subCount; j++)
      if (g->sub[j]->on)
        n++;
    snprintf(buf, sizeof buf, "%s %d/%d", key, n, g->subCount);
  }
  return buf;
}

// 展开组收起落定（引擎的 groupClosed 钩子，在行高弹簧归零那一帧调）。
// changed 是引擎比出来的“这一趟改没改”：进去看一眼又出来时为 false，什么都不做。
// 这里只入队、不修改任何模型 —— 此刻收起动画刚结束，位图上还是上一帧。
static void appGroupClosed(const Item *g, bool changed)
{
  demo_probe::noteGroupClosed(changed);
  if (demo_probe::kSuppressToasts) // 自检：toast 会盖住收起动画，只记次数
    return;
  if (!g || !changed) // 先判空再判 changed：groupText 会解引用 g
    return;
  tact_notify(groupText(g), TACT_TOAST_CHECK);
}

// 动作行（K_ACT）：按 OK 时被引擎调用，在输入相位同步发生——和 changed 一样，
// 这里只做副作用，不改模型/光标/层级；要提示用户走 tact_notify()（入队）。
// demo 用它在 SYSTEM 末尾挂了个 BEEP 行：按一下弹一条 "BEEP"。
static void appBeep(Item *it)
{
  demo_probe::noteAct(it); // 自检只记次数（空项不计）
  if (demo_probe::kSuppressToasts)
    return;
  tact_notify(it ? it->n : "ACT", TACT_TOAST_CHECK);
}
#if TACT_CJK_FONT
// 中文测试组的动作行：弹一条中文提示，验证动作行文案与中文 toast。
static void appCjkAction(Item *it)
{
  demo_probe::noteAct(it);
  if (demo_probe::kSuppressToasts)
    return;
  tact_notify("提示音已响", TACT_TOAST_CHECK);
}
#endif
// 集中兜底：项自己没带 act 函数时才走到这里。真实项目在这里按 user 分派
// （打日志、上报、执行命令），比给每一行都挂一个函数更省事。
static void appAct(const Item *it)
{
  demo_probe::noteAct(it);
  if (demo_probe::kSuppressToasts)
    return;
  tact_notify(it ? it->n : "ACT", TACT_TOAST_NONE);
}

// 冷启动批量恢复的收尾（tact::restoreDone → 引擎的 restored 钩子）。
// 注意它与上面 it == nullptr 的分支不是一回事：那个来自 ERASE/RESET 复位，
// 要把出厂值写回存储；这里刚把存储里的值装进来，只重读、绝不回写。
// 从前两者共用 changed(nullptr)，应用根本分不开，只能二选一。
static void appRestored()
{
  demo_probe::noteRestored();
}

// ---------------------------------------------------------------------------
// 主页 / 曲线页内容
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// 大号读数排版：小数点只占半格（12px @4x / 9px @3x / 6px @2x）。
//
// 为什么要自己排：字库的 '.' 是 2×2 的墨迹，但 text() 按整格推进（6px × 字号），
// 4 倍字号下就是“8px 的墨占 24px 的格”，点两侧各多出一整格的空白 —— 主页读成
// "25.  9"。数值面板早就按“点占半格”画（`numSlotW` 给点 9px 而不是 18px），
// 这里把同一条规矩用到 2 倍以上的大字号上；1 倍字号（列表行、曲线标题）保持
// text() 不动：那里整格推进的空白只有 1~2px，改了只是白动冻结基线。
//
// 点的位置：墨迹在字格的第 1..2 列（宽 2×k），格子里左留 k、右留 2k。要让它两侧
// 的空白都等于数字之间的那一格（数字墨宽 5×k、推进 6×k，所以间距正好是 k），
// 就把整格左移 k：墨迹贴住格左缘（2×k + k = 3×k 的格）。居中对齐反而会挤到右边
// 那位数字上（实测 new: 前 6 / 后 2；左对齐是 4 / 4）。
// ---------------------------------------------------------------------------
static float bigAdv(char c, float k) { return (c == '.' ? 3.f : 6.f) * k; }

static void bigChar(char c, float x, float y, float k, int mode, float density)
{
  if (c == '.')
    text(".", x - k, y, k, mode, density);
  else
    text(charStr(c), x, y, k, mode, density);
}

// 整串大号读数。返回值只画，不算宽 —— 要宽度用 bigWidth()。
static void bigText(const char *s, float x, float y, float k, int mode, float density)
{
  float cx = x;
  for (const char *p = s; p && *p; ++p)
  {
    bigChar(*p, cx, y, k, mode, density);
    cx += bigAdv(*p, k);
  }
}

// 与引擎 width() 同口径：末字符不算它的右留白（width = 6n-1 而不是 6n）。
// 用它定位“读数后面紧跟的东西”（单位 C、光标卡片），否则会多留一格。
static float bigWidth(const char *s, float k)
{
  float w = 0.f;
  for (const char *p = s; p && *p; ++p)
    w += bigAdv(*p, k);
  return w > 0.f ? w - k : 0.f;
}

static void drawHome(float density)
{
  const float n = nudge.x;
  auto off = [&](int r) { return -pageRows[r].x * 128.f; };
  text("ROOM", 8 + off(0), 6 + n, 1, 1, density);
  // 大数字窄了 12px（点从整格变半格），单位的 C 跟着左移同样的量：
  // 原来是“数字末列 99 → C 108”（中间空 8 列），现在末列 87 → 96，空列数不变。
  text("C", 96 + off(1), 20 + n, 1, 1, density);
  {
    // 主页大数字与数值面板同款滚动：旧字先清除，新字再写入，避免重叠闪烁。
    const float baseX = 8 + off(1), baseY = 20 + n;
    // 设计理念：反馈位移 1~3px 就够。大数字只做一次轻微的“跳格”，
    // 不再整字滚过一整个字高，避免喧宾夺主。
    static const float STEP = 8.f;
    clipTop = 17;
    clipBottom = 58;
    // 槽位改成累进：宽由字符决定（数字 24、点 12、空格 0），所以点后面那位
    // 与单位 C 都会左移一格半。demo 的温度串形状恒定（"NN.N"），不会中途重排；
    // 应用若让位数变（9.9 -> 10.0），整串本来就整个重排，不是这条引入的。
    float cx = baseX;
    for (int i = 0; i < 4; i++)
    {
      Slot &o = hslots[i];
      if (o.now == '.' || o.now == ' ')
      {
        bigChar(o.now, cx, baseY, 4, 1, density);
        cx += bigAdv(o.now, 4.f);
        continue;
      }
      const float q = o.s.x;
      if (o.old != ' ' && fabsf(q) > .02f)
        bigChar(o.old, cx, baseY + (q - o.dir) * STEP, 4, 0, density);
      bigChar(o.now, cx, baseY + q * STEP, 4, 1, density);
      cx += bigAdv(o.now, 4.f);
    }
    clipTop = 0;
    clipBottom = 64;
  }
  const int x = JR(off(0) + 105), y = JR(6 + n);
  // 电池与无线图标必须和主页文字共用 density：亮屏/息屏整页淡入淡出时
  // 一起抖动消失，不能保持满亮留在右上角。
  frameRect(x, y, 15, 7, density);
  rect(x + 15, y + 2, 2, 3, 1, density);
  rect(x + 2, y + 2, 9, 3, 1, density);
  if (iconOn(g_wireless))
  {
    rect(x - 11, y, 7, 1, 1, density);
    rect(x - 12, y + 1, 1, 1, 1, density);
    rect(x - 4, y + 1, 1, 1, 1, density);
    rect(x - 9, y + 3, 3, 1, 1, density);
    rect(x - 10, y + 4, 1, 1, 1, density);
    rect(x - 6, y + 4, 1, 1, 1, density);
    rect(x - 8, y + 6, 1, 1, 1, density);
  }
}

static void drawChart()
{
  place(20, 5, 0);
  text("ROOM", 3, 2);
  place(108, 5, 0);
  {
    const char *s = msg2(temp(), " C");
    text(s, 125 - width(s), 2);
  }
  place(64, 11, 1);
  rect(0, 11, 128, 1);
  for (int x = 2; x < 118; x += 4)
  {
    place(x, 40, 2);
    px(x, 40, 1);
  }
  const float k = g_Zactive ? rowS[2].x : 1.f;
  const float f = sampleClock / .25f;
  auto mx = [&](float x) { return JR(64.f + (x - 64.f) * k); };
  auto my = [&](float y) { return JR(32.f + (y - 32.f) * k); };
  place(64, 32, 2);
  bool hasLast = false;
  int lastX = 0, lastY = 0;
  for (int i = 0; i < 57; i++)
  {
    const float x = 7.f + (i - f) * 2.f;
    if (x < 2.f || x > 119.f)
    {
      hasLast = false;
      continue;
    }
    const int X = mx(x), Y = my((float)chartY(samples[i]));
    if (hasLast)
    {
      const int mid = JR((lastX + X) / 2.f);
      rect(lastX, lastY, max(1, mid - lastX), 1);
      rect(mid, min(lastY, Y), 1, abs(Y - lastY) + 1);
      rect(mid, Y, max(1, X - mid), 1);
    }
    lastX = X;
    lastY = Y;
    hasLast = true;
  }
}

// ---------------------------------------------------------------------------
// 纯显示小组件：第 0 屏 = 温度曲线（原 drawChart 逐字保留，冻结基线）；
// 第 1~3 屏 = 数据展板（大号读数 / 双指标分栏 / 信号波形）。
// 展板统一极简版式：细标题行 + 1px 分隔线 + 大号数字 + 底部图形，留白克制。
// 自检默认 1 屏保持冻结前缀；正常固件默认 4 屏。
// ---------------------------------------------------------------------------
// 小组件屏数由 demo_probe 管：正式固件恒 4 屏（内联常量，不占内存），
// 自检固件默认 1 屏保持冻结前缀、脚本可临时改（见 demo_probe.h）。
static int appWidgetCount() { return demo_probe::widgetPages(); }

// 数据只来自 demo 自身状态，不读墙上时钟；锚点与绘制共用同一组坐标。
static int miniBar(int i, int cen, int span, int lo, int hi)
{
  return clampi(JR((samples[i * 2] - (float)cen) * (float)span), lo, hi);
}

// 第 1 屏：主读数展板。大号温度 + 底部一条安静的迷你趋势。
static void drawBoardTemp(float density)
{
  text("TEMP", 8, 6, 1, 1, density);
  {
    const char *s = msg2(temp(), " C");
    text(s, 120 - width(s), 6, 1, 1, density);
  }
  rect(8, 15, 112, 1, 1, density);

  const char *v = temp();
  bigText(v, 8, 22, 3, 1, density); // 点半格（见 bigText 的说明）
  text("C", 8.f + bigWidth(v, 3.f) + 3.f, 34, 1, 1, density);

  for (int i = 0; i < 28; i++)
  {
    const int h = miniBar(i, 25, 7, 2, 12);
    rect(8 + i * 4, 55 - h, 1, h, 1, density);
  }
}

// 第 2 屏：双指标分栏。左温度、右亮度，中间一根 1px 竖线，底部进度条。
static void drawBoardSplit(float density)
{
  text("SENSOR", 8, 6, 1, 1, density);
  rect(8, 15, 112, 1, 1, density);

  text("TEMP", 8, 20, 1, 1, density);
  bigText(temp(), 8, 30, 2, 1, density); // 点半格
  text("BRIGHT", 70, 20, 1, 1, density);
  text(intStr(g_bright->v), 70, 30, 2, 1, density);
  rect(63, 19, 1, 21, 1, density);

  frameRect(8, 46, 112, 8, density);
  // 进度条的填充由光标框承担（见 appWidgetAnchor）：两者几何完全重合，
  // 如果这里也画一遍，XOR 会把填充抵消成黑色。外框仍留在这里。
}

// 第 3 屏：信号波形。28 根 2px 柱贴地，数据与温度曲线同源。
static void drawBoardWave(float density)
{
  text("SIGNAL", 8, 6, 1, 1, density);
  text("72 BPM", 120 - width("72 BPM"), 6, 1, 1, density);
  rect(8, 15, 112, 1, 1, density);
  rect(8, 54, 112, 1, 1, density);
  for (int i = 0; i < 28; i++)
  {
    const int h = miniBar(i, 23, 10, 3, 22);
    rect(8 + i * 4, 54 - h, 2, h, 1, density);
  }
}

static void appDrawWidget(int i, float density)
{
  // 第 0 屏曲线页是冻结基线，不参与限位轻推。
  if (i == 0)
  {
    drawChart();
    return;
  }
  // 限位轻推：和主界面 UP 到顶时同一条 nudge 弹簧，整块展板跟着上下弹一下。
  // 用 DY 偏移而不是逐处改 y，展板里的文字/线条/柱子一起走，绘制体保持原样。
  const int dy = DY;
  DY = JR(nudge.x);
  if (i == 1)
    drawBoardTemp(density);
  else if (i == 2)
    drawBoardSplit(density);
  else
    drawBoardWave(density);
  DY = dy;
}

static R appWidgetAnchor(int i)
{
  if (i == 0)
    return makeR(117, (float)chartY(samples[56]) - 2.f, 5.f, 5.f);
  // 展板光标贴各屏自己的语义定形，水平坐标都不跟数据乱跑：
  //   TEMP  —— 读数行尾的白色块（4x21，紧接在 "24.6 C" 之后），与数字同高；
  //   SPLIT —— 就是底部那根进度条的填充段（外框留给内容画），宽度随亮度，
  //            翻页时进度条自己从光标前一形态长出来；
  //   WAVE  —— 中间那根信号柱顶上的悬浮标记（4x4），纵向随柱高走。
  // 展板内容用 DY 做限位轻推，锚点必须加同一个整数位移，否则轻推瞬间
  // 光标留在原地、和内容错开。
  const float n = (float)JR(nudge.x);
  if (i == 1)
  {
    // 读数行尾的白色块：紧跟在 "24.6 C" 之后。宽度按 bigWidth() 算（点占半格），
    // 用 width() 会多算一格、块就飘出去 9px。这个式子在大号读数还用整格时
    // 正好等于原来写死的 89（8 + 69 + 3 + "C" 5 + 4），换算法不会挪动它。
    const char *v = temp();
    return makeR(8.f + bigWidth(v, 3.f) + 3.f + width("C") + 4.f, 22.f + n, 4.f, 21.f);
  }
  if (i == 2)
    return makeR(9.f, 47.f + n, (float)JR(110.f * g_bright->v / 100.f), 6.f);
  const int h = miniBar(14, 23, 10, 3, 22);
  return makeR(63.f, 49.f - h + n, 4.f, 4.f);
}

// ---------------------------------------------------------------------------
// 图标画笔：R/P/box 三个方法 + 每个图标的绘制体。坐标相对 ix/iy，
// 每个分支内部的调用顺序、取整位置与原来逐句一致。
// ---------------------------------------------------------------------------
struct IconPen
{
  int ix, iy;
  void R(int a, int b, int w, int h, int m = 1) { rect(ix + a, iy + b, w, h, m); }
  void P(const int (*list)[2], int cnt)
  {
    for (int i = 0; i < cnt; i++)
      R(list[i][0], list[i][1], 1, 1);
  }
  void box(int a, int b, int w, int h)
  {
    R(a, b, w, 1);
    R(a, b + h - 1, w, 1);
    R(a, b, 1, h);
    R(a + w - 1, b, 1, h);
  }
};

// 0：显示器 + 逐行填充
static void iconDisplay(IconPen &p, float t)
{
  p.box(1, 1, 16, 12);
  p.R(8, 13, 2, 2);
  p.R(5, 15, 8, 1);
  const int k = JR(clampf(t * 1.4f) * 6.f);
  p.R(4, 4, k, 1);
  p.R(4, 6, max(0, k + 2), 1);
  p.R(4, 8, max(0, k - 2), 1);
}

// 1：喇叭 + 两档信号弧
static void iconSpeaker(IconPen &p, float t)
{
  static const int wifi1[4][2] = {{11, 7}, {12, 8}, {12, 9}, {11, 10}};
  static const int wifi2[10][2] = {{13, 4}, {14, 5}, {15, 6}, {15, 7}, {15, 8}, {15, 9}, {15, 10}, {15, 11}, {14, 12}, {13, 13}};
  p.box(1, 6, 4, 6);
  for (int i = 0; i < 5; i++)
  {
    p.R(5 + i, 5 - i + 1, 1, 1);
    p.R(5 + i, 11 + i, 1, 1);
  }
  p.R(9, 2, 1, 14);
  if (t > .25f)
    p.P(wifi1, 4);
  if (t > .6f)
    p.P(wifi2, 10);
}

// 2：WIRELESS 的三档信号弧（HTML 里分别是 8 / 12 / 16 点）
static void iconWireless(IconPen &p, float t, bool on)
{
  static const int arc1[8][2] = {{5, 11}, {6, 10}, {7, 9}, {8, 9}, {9, 9}, {10, 9}, {11, 10}, {12, 11}};
  static const int arc2[12][2] = {{3, 8}, {4, 7}, {5, 6}, {6, 5}, {7, 5}, {8, 5}, {9, 5}, {10, 5}, {11, 5}, {12, 6}, {13, 7}, {14, 8}};
  static const int arc3[16][2] = {{1, 5}, {2, 4}, {3, 3}, {4, 2}, {5, 2}, {6, 1}, {7, 1}, {8, 1}, {9, 1}, {10, 1}, {11, 1}, {12, 2}, {13, 2}, {14, 3}, {15, 4}, {16, 5}};
  p.R(8, 13, 2, 2);
  if (t > .2f)
    p.P(arc1, 8);
  if (t > .45f)
    p.P(arc2, 12);
  if (t > .7f)
    p.P(arc3, 16);
  if (!on)
    for (int i = 1; i < 16; i++)
    {
      p.R(i + 1, i, 1, 1, 0);
      p.R(i, i, 1, 1);
    }
}

// 4：折线图
static void iconChart(IconPen &p, float t)
{
  static const int chartPts[13][2] = {{3, 12}, {4, 11}, {5, 10}, {6, 9}, {7, 10}, {8, 11}, {9, 10}, {10, 8}, {11, 6}, {12, 5}, {13, 6}, {14, 4}, {15, 2}};
  p.R(1, 1, 1, 15);
  p.R(1, 15, 17, 1);
  const int m = JR(clampf(t) * 13.f);
  for (int i = 0; i < m; i++)
    p.R(chartPts[i][0], chartPts[i][1], 2, 2);
}

// 5：方框 + 旋转扇叶
static void iconSpinner(IconPen &p, float t)
{
  p.box(2, 2, 15, 15);
  p.R(9, 5, 1, 5);
  const int q = JR(clampf(t) * 4.f) % 4;
  if (q == 0)
    p.R(10, 9, 4, 1);
  else if (q == 1)
    p.R(9, 10, 1, 4);
  else if (q == 2)
    p.R(5, 9, 4, 1);
  else
    p.R(10, 9, 4, 1);
}

// 6：方框 + 电量条
static void iconGauge(IconPen &p, float t)
{
  p.box(2, 2, 15, 15);
  p.R(8, 5, 3, 2);
  p.R(8, 8, 3, max(1, JR(clampf(t) * 6.f)));
}

// 7：灯泡 + 灯丝
static void iconBulb(IconPen &p, float t)
{
  p.R(3, 5, 1, 9);
  p.R(15, 5, 1, 9);
  p.R(4, 14, 2, 1);
  p.R(13, 14, 2, 1);
  p.R(6, 15, 7, 1);
  p.R(4, 4, 2, 1);
  p.R(13, 4, 2, 1);
  p.R(8, 1 + JR((1.f - clampf(t)) * 3.f), 3, 8);
}

// 3（以及任何未列出的编号）：三条旋钮
static void iconKnobs(IconPen &p)
{
  for (int i = 0; i < 3; i++)
  {
    const int b = 3 + i * 5, k = JR(demoKnobs[i].x);
    p.R(1, b, 16, 1);
    p.R(k, b - 2, 5, 5, 0);
    p.box(k, b - 2, 5, 5);
  }
}

static void drawIcon(int n, float x, float y, float t, bool on)
{
  IconPen p = {JR(x), JR(y)};
  if (n == 0)
    iconDisplay(p, t);
  else if (n == 1)
    iconSpeaker(p, t);
  else if (n == 2)
    iconWireless(p, t, on);
  else if (n == 4)
    iconChart(p, t);
  else if (n == 5)
    iconSpinner(p, t);
  else if (n == 6)
    iconGauge(p, t);
  else if (n == 7)
    iconBulb(p, t);
#if TACT_CJK_FONT
  else if (n == 9) // 中文测试图标：2× 的“中”，9×9 格 ×2 正好占满 18×18 图标区
    text("中", x, y + 2.f, 2.f, 1, 1.f); // 补字上移 1px·k=2px，y+2 抵消后居中
#endif
  else
    iconKnobs(p);
}

// ---------------------------------------------------------------------------
// SYNC 加载框内容（对话框内容改用引擎通用布局：dlgContent = nullptr）
// ---------------------------------------------------------------------------
static void loadContent(int x, int y)
{
  // 标题取 K_SYNC 项文案（rowLabel 可动态覆盖）；窗口已由引擎按 tact_load_width()
  // 居中撑宽，分隔线跟着窗口走，四个点仍以屏幕中线（x=64）对称。
  // 卡片带白→黑抖动填充，全部内容用 XOR（mode 2）叠画，白底时呈黑、黑底时呈白。
  const float w = loadBoxWidth();
  text(loadTitle(), x + 5, y + 4, 1, 2);
  rect(x, y + 14, w, 1, 2);
  for (int i = 0; i < 4; i++)
  {
    const float up = max(0.f, sinf(spin * 9.f - i * .8f));
    rect(47 + i * 9, JR(y + 24.f - up * 4.f), 6, 6, 2);
  }
}

// ---------------------------------------------------------------------------
// 内容接缝实例：引擎经这张表读取上面的全部内容。
//
// 用**具名赋值**而不是按位置的初始化列表：位置初始化里把两个同类型钩子写反，
// 编译器一句不响，症状是“某一页显示了隔壁钩子的内容”，而且只有翻到那一页才看得见。
// 具名赋值把这类错变成编译错误（名字写错/字段改名都当场报）。
// constexpr 仍然是常量初始化——这张表照旧留在 flash（.rodata），不占 RAM。
//
// 没列出的钩子留空，走引擎的缺省行为（各字段的缺省见 tact_app.h）：
//   dlgContent 留空 = 用引擎的通用对话框布局（Item 的 dlgKind/按钮标签）
// ---------------------------------------------------------------------------
constexpr TactApp makeApp()
{
  TactApp a{};
  a.buildModel = buildModel;
  a.init = appInit;
  a.motion = appMotion;
  a.brightness = appBrightness;
  a.invert = appInvert;
  a.calm = appCalm;
  a.autoSleep = appAutoSleep;
  a.iconOn = appIconOn;
  a.drawHome = drawHome;
  a.drawIcon = drawIcon;
  a.widgetCount = appWidgetCount;
  a.drawWidget = appDrawWidget;
  a.widgetAnchor = appWidgetAnchor;
  a.dataTick = appDataTick;
  a.temp = temp;
  a.loadContent = loadContent;
  a.syncDone = appSyncDone;
  a.dlgResult = appDlgResult;
  a.changed = appChanged;
  a.restored = appRestored;
  a.groupClosed = appGroupClosed;
  a.onAct = appAct; // K_ACT 的集中兜底（项没带函数时才走到）
  return a;
}
const TactApp TACT_APP = makeApp();

} // namespace tacti
