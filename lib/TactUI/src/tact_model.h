#pragma once

//
// TactUI 公共菜单模型：Item / Kind 与构造器。
// 应用侧只需 include 本头文件即可搭建菜单树，无需接触内核内部头文件。
// 这些类型与构造器是引擎通用机制的公开门面：构造器实现仍在内核
// （tact_menu.cpp），本文件只是把同一套机制暴露到 tact:: 命名空间。
//
// 用法（在应用的 buildModel 里构造菜单项，再填入根表）：
//   tact::Item *bright = tact::num("BRIGHTNESS", 80);
//   tact::Item *inv    = tact::sw("INVERT", false);
//   tact::Item *sub[]  = { bright, inv };
//   tact::Item *disp   = tact::group("DISPLAY", sub, 2);
//   tact::leaf(bright); tact::leaf(inv);
//
// 门面名（num/sw/group/...）刻意区别于内核内部构造器（newNum/newSw/...），
// 这样引擎内部以 Item/Kind 为实参的非限定调用不会经 ADL 撞上公共门面，
// 内核代码因此无需任何改动。
//

#include <stdint.h>

namespace tacti {
struct Spring; // 内核弹簧类型（Item 的 a/b 指针指向它，应用侧无需访问）
}

namespace tact {

// 菜单项类型（与内核 Kind 逐字一致）。
enum Kind : uint8_t
{
  K_GROUP,
  K_NUM,
  K_SWITCH,
  K_OPTS,
  K_TIME,
  K_HOLD,
  K_DIALOG,
  K_SYNC,
  K_INFO,
  K_OFF,
  K_CHART,
  // 展开式分组：子项在本层父行正下方原地长出（不进入下一层），
  // 父行右侧显示已勾选计数，展开后光标直接落在第一个子项上。
  K_ACC,
  // 复选行：K_SWITCH 的方形面（9×9 方框 + 中心实心块），切换时不弹 toast。
  // 通常作为 K_ACC 的子项存在（kidOf 非空），也可以单独放进普通列表。
  K_CHECK,
  // 单选行：与 K_CHECK 同款布局（9×9），面改成圆环 + 圆心点。同一组内互斥——
  // 选中一项会把同组其它项清零，所以组内**恒有且只有一项**是选中态。
  // 状态同样落在 on 上（复用开关的 a/b 弹簧做圆心动画），父行计数显示“第几项/总数”。
  K_RADIO,
  // 动作行：按 OK 直接调应用给的函数（Item::act；为空则落到 TactApp.onAct）。
  // 与 K_INFO 的区别：INFO 是“显示一句固定文案”，ACT 是“执行我的代码”。
  // 不换层、不弹提示、不参与 resetAll —— 它只是把“用户按了 OK”这件事交出去。
  K_ACT
};

// 菜单项。字段含义与内核完全相同；a/b 是引擎内部弹簧指针，应用侧不必读写。
struct Item
{
  const char *n;
  const char *info = 0;
  uint8_t icon = 0;   // K_INFO 弹 toast 时的图标动画（TactToastIcon，见 tact_ui.h）
  uint8_t dlgKind = 0; // K_DIALOG 变体（TactDlgKind，见 tact_ui.h），决定图标与默认按钮
  const char *btnOk = 0;     // K_DIALOG 确认键标签（单键时就是它；0 按 "OK"）
  const char *btnCancel = 0; // K_DIALOG 取消键标签；0 = 单键对话框
  Kind kind;
  int v = 0, defv = 0;
  bool hasDef = false;
  bool on = false;
  // K_NUM 的取值域与步进：setNum 按它夹取，面板按 vstep 步进、进度条按
  // (v-min)/(max-min) 归一。vmax 上限 999 是“整数三位”的显示约定（面板滚动槽
  // CAP_NUM_SLOTS = 5，另留符号位与边距）；
  // 构造期越界置 MF_NUMRANGE 并退回 0..100/5，不会建出一个画不出来的项。
  int16_t vmin = 0, vmax = 100;
  // vstep 是 int16_t 而不是 uint8_t：步长可以合法地大于 255（0..999 的域里
  // “半程步长 500”是常见写法），窄类型会静默把 500 变成 244。
  int16_t vstep = 5;
  // K_NUM 的小数显示位（fnum() 才有非零值）：0 = 整数，1..2 = 定点小数。
  // 值本身永远是整数 v，**按 10^dec 放大**：fnum("T", 246, 200, 300, 10, 1) 屏上
  // 显示 24.6、value() 返回 246。用放大整数而不是 float：夹取/步进/判重/存档全是
  // 整数运算，没有累加误差，NVS 存 int 也天然合适。
  uint8_t dec = 0;
  tacti::Spring *a = 0, *b = 0;
  // 选项文字表（K_OPTS）：**调用方的数组必须长期有效**（static 或字面量数组），
  // 引擎只存指针、不复制。项数由 optc 给出，不再有“固定 3 槽”的上限。
  // 类型带 `*const`：这样 `const char *const tab[]`（更贴切的写法）也能传进来。
  const char *const *opts = 0;
  int optc = 0, i = 0; // i 是当前选项下标；构造值恒为 0（选项无初值参数）
  int time[2] = {0, 0};
  int deftime[2] = {0, 0}; // K_TIME 的默认时分，resetAll 据此复位
  Item **sub = 0;
  int subCount = 0;
  // 展开组的子项：kidOf 指回父项（非空即“本行属于某个 K_ACC”），kidIdx 是它在组内的序号，
  // 用于选高度弹簧与引导条长度。普通行两者都为 0。
  Item *kidOf = 0;
  uint8_t kidIdx = 0;
  // 单选组的“语义值”表（可空）。空 = 值就是组内下标（0 起）。
  // 给了表之后 value(group) 返回的是表里的数：往组里插一项不会让已有存档
  // 指到别的选项上。引擎只读它，不参与布局与绘制。
  const int *vals = 0;
  // 应用侧的稳定身份（NVS key、枚举名之类）。引擎完全不碰它。
  // it->n 是显示文案，改文案就把存储 key 弄坏了；user 才是身份。
  // 构造后自己挂：g_theme->user = "theme";
  const void *user = 0;
  // K_ACT 的动作函数（可空）。按 OK 时先调它；为空则落到 TactApp.onAct。
  // 传进来的是本项本身，应用据此读 n/user 等字段。
  void (*act)(Item *it) = 0;
};

// 模型构造器（薄封装，转发内核实现）。从静态池分配，需在 buildModel 内调用。
Item *item(const char *n, Kind k);
// 数值行：min/max/step 决定面板的步进、进度条归一与 setNum 的夹取范围。
// 默认 0..100 步进 5（历史行为）。约束 0 <= min < max <= 999 且 step >= 1，
// 违反时置 MF_NUMRANGE 并退回默认值。上限 999 是“整数三位”的约定（面板槽位
// 够画 5 位，但 num() 保持三位不动：换了域就得重算进度条与文档，收益不抵风险）。
// 要负数或小数用 fnum()。
Item *num(const char *n, int v, int min = 0, int max = 100, int step = 5);
// 定点小数行：**样式、kind、面板、步进、夹取、存档全部与 num() 相同**，只有
// “显示”多了个小数点。所以它不是新控件，是同一个控件的小数显示模式。
//
//   tact::fnum("TEMP", 246, 200, 300, 10, 1);   // 屏上 24.6，value() = 246
//
// v / min / max / step 都是**放大 10^dec 倍**的整数（上面的 246 表示 24.6，
// step 10 表示每次 ±1.0）。dec ∈ 0..2；dec = 0 时与 num() 完全等价。
// 域超出面板槽位（放大后总字符数 > CAP_NUM_SLOTS）、dec 非法或值域/步进超出
// int16（-32768..32767）→ 退回整数显示并置 MF_NUMRANGE，不会建出“最高位被裁掉”
// 或 int16 回绕的项。
Item *fnum(const char *n, int v, int min, int max, int step, int dec);
Item *sw(const char *n, bool on);
Item *opts(const char *n, const char *const *options, int cnt);
Item *time(const char *n, int h, int m);
Item *group(const char *n, Item **sub, int cnt);
// 展开式分组：sub 是子项数组，应用侧**必须**把子项紧接着父项放进同一 items 数组，
// 展开时父行高度不变、子项按各自高度弹簧在下方逐行长出（父项下标 +1 起）。
Item *acc(const char *n, Item **sub, int cnt);
// 复选行：方形面开关，切换不弹 toast。可单独存在，也可作为 acc 的子项。
Item *check(const char *n, bool on);
// 单选行：圆环面。放进 acc() 后自动成为单选组（互斥、不允许全空）；
// 单独放时就是个“选中标记”，可以再按一次取消（与复选行同语义，只是面不同）。
Item *radio(const char *n, bool on);
// 动作行：按 OK 调 fn(it)（fn 为空则交给 TactApp.onAct）。不换层、不弹提示、
// 不参与 resetAll。清单里任何位置都可以放，是应用往菜单里挂“命令”的口子。
Item *action(const char *n, void (*fn)(Item *));
// 带语义值的版本：vals[i] 是第 i 项的“值”（落盘/上报用这个，不用下标）。
// 这个重载与上一个只差一张值表，位置在 labels 之后，避免与 cnt 混淆。
Item *radioGroup(const char *n, Item **sub, const char *const *labels, const int *vals, int cnt,
                 int defIdx);
// 单选组：一次建好 cnt 个 radio + 父项，并自动把子项登记进叶子表（不会忘 leaf）。
// sub 是调用方提供的 cnt 元素数组；labels 是各项文字；defIdx 是默认选中项（0 起）。
// cnt 必须在 1..CAP_ACC_KIDS（当前 5）之内：超了不会建出半个组，而是置
// MF_ACCCOUNT 并夹到上限——先建满再截断会白占项池和叶子表。
// 注意：**子项仍要按展开组约定紧跟父项放进 items 数组**——展开组的行模型按
// 数组相邻定位（父项下标 +1 起），这条约束无法在构造器里代管。
Item *radioGroup(const char *n, Item **sub, const char *const *labels, int cnt, int defIdx);

// ---------------------------------------------------------------------------
// 数组版本（推荐）：容量由数组本身推出来，没有“项数”可以写错。
//
//   static const char *modeOpts[3] = {"AUTO", "MANUAL", "NIGHT"};
//   Item *mode = tact::opts("MODE", modeOpts);        // optc 由 N 推出来 = 3
//
//   static Item *themeSub[3];  static const char *names[3];  static const int vals[3];
//   tact::radioGroup("THEME", themeSub, names, 1);           // 两个数组必须同长
//   tact::radioGroup("THEME", themeSub, names, vals, 1);     // 三个数组必须同长
//
// 上面“裸指针 + 项数”那两组签名留着，给堆上的动态数组用。区别只是少/多一个参数。
// 为什么推荐这一组：项数比数组实际长度大就是越界读（绘制、取值、面板滚动都会踩），
// 而运行时查不出来——长度写错的那个参数本身是合法的。编译器在这里替你数。
// 长度不一致直接编译失败（static_assert），不会生成一个会踩内存的调用。
//
// 参数类型是“数组的引用”，不是指针——所以**只能传数组变量**，传花括号列表会
// 编译失败。这是故意的：`opts("M", {"A","B"})` 里那个数组是临时对象，出了这一行
// 就销毁，而引擎存的是它的地址（Item 只存指针、不复制），后面每次重绘都是野读。
// ---------------------------------------------------------------------------
template <int N>
inline Item *opts(const char *n, const char *(&tab)[N])
{
  return opts(n, tab, N);
}
template <int N>
inline Item *group(const char *n, Item *(&sub)[N])
{
  return group(n, sub, N);
}
template <int N>
inline Item *acc(const char *n, Item *(&sub)[N])
{
  return acc(n, sub, N);
}
template <int N, int M>
inline Item *radioGroup(const char *n, Item *(&sub)[N], const char *(&labels)[M], int defIdx)
{
  static_assert(N == M, "radioGroup：子项数组与文字表长度必须一致（N != M）");
  return radioGroup(n, sub, labels, N, defIdx);
}
template <int N, int M, int K>
inline Item *radioGroup(const char *n, Item *(&sub)[N], const char *(&labels)[M], const int (&vals)[K],
                        int defIdx)
{
  static_assert(N == M && N == K, "radioGroup：子项/文字/语义值三个数组长度必须一致");
  return radioGroup(n, sub, labels, vals, N, defIdx);
}
// 对话框：标题 n、正文 body、变体 kind（TactDlgKind）、按钮标签。
// ok 为空按 "OK"；cancel 为空时 ASK 默认 "CANCEL"（两键），其它变体为单键。
Item *dialog(const char *title, const char *body, int kind, const char *ok = 0,
             const char *cancel = 0);
void leaf(Item *it);
// 把 it（展开组连同全部子项、按正确顺序）追加到 arr 的第 n 格起，返回新的长度：
//   int n = 0;
//   n = tact::put(g_sub, n, bright);
//   n = tact::put(g_sub, n, theme);   // 父项 + 3 个子项，一次摆好
// “子项必须紧跟父项”这条布局约束从此由这里代管，应用侧不用再手抄循环。
//
// 传**数组**时走下面的模板：容量由编译器算出来，放不下就置 MF_PUT 并原样返回 n，
// 不会越界写相邻静态数组（demo 的 g_displaySub[7] 恰好 7 格，多一行从前就是
// 静默写坏隔壁数组）。传裸指针（堆上的动态数组）走四参版本，必须自己给 cap。
int put(Item **arr, int n, int cap, Item *it);
template <int N>
inline int put(Item *(&arr)[N], int n, Item *it)
{
  return put(arr, n, N, it);
}

// ---------------------------------------------------------------------------
// 写入门面：程序改值。
//
// 为什么要它：设置只有一份真相（Item 上的 on/v/i），但此前只有“读”的路——
// changed() 报变化，却没有改值的 API。于是从 NVS 恢复设置只能把存的值当构造
// 参数传给 num()/sw()，而那同时会把 defv（复位值）一起污染，ERASE 会把
// “上次存的值”当“出厂值”复位回去。
//
// 这几个是**修改模型的唯一入口**：按键处理（confirm、数值面板、选项滚轮、时间页、
// 图标页开关）内部也调它们，所以判重、夹范围、回调次数只有一份实现——在 setOn 里
// 加的任何不变式，用户按键不会绕过去。返回 true = 值真的变了（已回调）；
// 类型不符 / 越界 / 值没变返回 false。
//
// Quiet 变体只改模型、**不回调**，供冷启动批量恢复：逐项静默写入，最后调一次
// restoreDone()。restoreDone 走的是 restored() 钩子（不是 changed(nullptr)）：
// 两者都是“全部设置都变了”，但 resetAll 要求把出厂值写回存储，而恢复刚把存储
// 里的值装进来、绝不能回写。分开之后，应用不会把开机变成一次 flash 擦写。
// 同样不会触发 N 次落盘。
bool setOn(Item *it, bool on);
bool setNum(Item *it, int v);
bool setOpt(Item *it, int i);      // K_OPTS 的选项下标
bool setIndex(Item *group, int i); // 单选组：g 是 acc() 返回的父项
bool setOnQuiet(Item *it, bool on);
bool setNumQuiet(Item *it, int v);
bool setOptQuiet(Item *it, int i);
bool setIndexQuiet(Item *group, int i);
void restoreDone();

// ---------------------------------------------------------------------------
// 统一值访问器：所有“有值”的控件用同一对函数，应用侧不必按 kind 分支。
//
//   value(it)         开关/复选 → 0/1；单选子项 → 它的语义值；
//                     单选组 → 当前选中项的值；数值 → v；选项 → 下标；
//                     时间 → 小时*60+分钟（0..1439）；复选组 → 已勾数量。
//                     注意复选组读的是“几项被勾”，和子项的 0/1 不是同一层含义，
//                     而单选组读的是“选中项的值”：两者都是为落盘服务的派生读。
//   setValue(it, v)   单选**组**按语义值选（表里没有就返回 false，不猜）；
//                     单选**子项** v != 0 即选中；其余按上面的规则写回。
//                     返回 true = 值真的变了（已回调）。
//
// 两条不变量（应用可以依赖）：
//   1. value(组) == value(当前选中的那个子项)；
//   2. setValue(x, value(x)) 恒为 false（不会因为“读出来再写回去”而多一次回调）。
//      这一条对 hasValue(x) 为 true 的项成立。单选子项是唯一的例外：它的 value()
//      是“它是哪个选项”而不是“它自己是什么状态”，写回去等于“选中我”——
//      所以才有了下面的 hasValue，把子项排除在单值存取之外。
// 单个叶子存档只剩一行：save(it->user, tact::value(it))。
//
// 但**遍历整棵树**存档时要先问 hasValue()：分组、动作行、同步行这些项没有值，
// value() 给的 0 不是“它的值”，存下去只会让存档里多出一堆无意义条目。
int value(const Item *it);
bool setValue(Item *it, int v);
bool setValueQuiet(Item *it, int v);

// ---------------------------------------------------------------------------
// 这一项“有没有可存的单值”。遍历整棵树落盘时先问它：
//
//   for (每个可达的项 it)
//     if (tact::hasValue(it))            save(it->user, tact::value(it));
//     else if (it->kind == K_ACC)        save(it->user, tact::bits(it));   // 复选组
//
// 为 true：开关 / 复选行 / 数值 / 选项 / 时间 / 单选组 / 单独放的单选行。
// 为 false：
//   - 分组、动作行、同步行、对话框、信息行、关闭行：它们“按 OK 换层或做事”，
//     没有值；value() 返回的 0 只是缺省，存下去就是垃圾条目。
//   - **单选组的子项**：value() 给的是“它是哪个选项”（语义值，或组内下标），
//     不是它的状态。读出来再 setValue 写回去等于“选中我”：遍历存档时若照写，
//     恢复过程会把组一项项改过去，最后一项赢。**单选只存组自己**。
//   - 复选组：它真正的结果是“哪几项被勾”，而 value() 只给“勾了几项”（够显示，
//     不够落盘）。存档请用 bits()/setBits()，见下一节。
//
// 与 setValue 对齐：hasValue(it) 为 true 的项，setValue(it, value(it)) 不改任何
// 东西（返回 false 表示“本来就一样”，不是失败）。
bool hasValue(const Item *it);

// ---------------------------------------------------------------------------
// 复选组：位图存取（只对“复选组”有意义）。
//
// 为什么不能只靠 value/setValue：复选组的结果是一组勾选的**组合**，而 value()
// 给的是“勾了几项”——勾 AC 和勾 BC 数量相同、组合不同，分不出来；setValue 也
// 无法反向恢复。所以复选组落盘存位图，单选组/单项照旧用 value()。
//
//   int b = tact::bits(g);      // 位 i = g->sub[i]->on
//   tact::setBits(g, b);        // 按位图整组写一次，末尾只回调一次（it = g）
//   tact::bitsOf(g, 2)          // 单项查询
//
// 单选组调 setBits 返回 false（互斥由 setIndex 负责，中间态位图对它没意义）。
// setBits 与 setIndex 一样：先整批写模型，最后回调一次。配合 setBitsQuiet +
// restoreDone() 就是复选组的开机恢复路径。
// ---------------------------------------------------------------------------
int bits(const Item *group);
bool bitsOf(const Item *group, int i);
bool setBits(Item *group, int bits);
bool setBitsQuiet(Item *group, int bits);

// 单选组当前选中下标（0 起），-1 = 未选中。等价于引擎内部的 accSel()。
int getIndex(const Item *group);
// 模型构造期的容量/一致性故障位，0 = 正常。在 tact_ui_init() 之后读一次：
// 项池满 1 / 叶子表满 2 / 开关弹簧池满 4 / 展开组构造非法 8 / 选项数非法 16 /
// 展开组混用 32 / put 容量不足 64 / 展开组子项与父项不相邻 128 / 数值域非法 256 /
// 列表里有空槽 512 / 内容接缝缺 buildModel 1024 / 弹簧注册表满 2048。
// 最后一位值得单独说：注册表满了，那根弹簧就不再被积分——模型值照改、屏上不动，
// 表现是“按了没反应”，而且只在你比 demo 多加了几行时才出现（旧上限正好被 demo
// 用满）。看到 2048 就去 CAP_SPRINGS 加余量，别去查按键。
// 非 0 说明这份菜单树已经和代码意图不一致了
// （构造器会兜底，但兜底的代价是“某一项共用别人的槽”或“某一行永远不出现”）。
int modelFault();

} // namespace tact