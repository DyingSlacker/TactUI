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
  K_RADIO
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
  tacti::Spring *a = 0, *b = 0;
  const char *opts[3] = {0, 0, 0};
  int optc = 0, i = 0, defi = 0;
  int time[2] = {0, 0};
  int deftime[2] = {0, 0}; // K_TIME 的默认时分，resetAll 据此复位
  Item **sub = 0;
  int subCount = 0;
  // 展开组的子项：kidOf 指回父项（非空即“本行属于某个 K_ACC”），kidIdx 是它在组内的序号，
  // 用于选高度弹簧与引导条长度。普通行两者都为 0。
  Item *kidOf = 0;
  uint8_t kidIdx = 0;
};

// 模型构造器（薄封装，转发内核实现）。从静态池分配，需在 buildModel 内调用。
Item *item(const char *n, Kind k);
Item *num(const char *n, int v);
Item *sw(const char *n, bool on);
Item *opts(const char *n, const char **options, int cnt);
Item *time(const char *n, int h, int m);
Item *group(const char *n, Item **sub, int cnt);
// 展开式分组：sub 是子项数组，应用侧**必须**把子项紧接着父项放进同一 items 数组，
// 展开时父行高度不变、子项按各自高度弹簧在下方逐行长出（父项下标 +1 起）。
Item *acc(const char *n, Item **sub, int cnt);
// 复选行：方形面开关，切换不弹 toast。可单独存在，也可作为 acc 的子项。
Item *check(const char *n, bool on);
// 单选行：圆环面。放进 acc() 后自动成为单选组（互斥）；单独放时只表示“被选中”。
Item *radio(const char *n, bool on);
// 单选组：一次建好 cnt 个 radio + 父项，并自动把子项登记进叶子表（不会忘 leaf）。
// sub 是调用方提供的 cnt 元素数组；labels 是各项文字；defIdx 是默认选中项（0 起）。
// 注意：**子项仍要按展开组约定紧跟父项放进 items 数组**——展开组的行模型按
// 数组相邻定位（父项下标 +1 起），这条约束无法在构造器里代管。
Item *radioGroup(const char *n, Item **sub, const char **labels, int cnt, int defIdx);
// 对话框：标题 n、正文 body、变体 kind（TactDlgKind）、按钮标签。
// ok 为空按 "OK"；cancel 为空时 ASK 默认 "CANCEL"（两键），其它变体为单键。
Item *dialog(const char *title, const char *body, int kind, const char *ok = 0,
             const char *cancel = 0);
void leaf(Item *it);

// ---------------------------------------------------------------------------
// 写入门面：程序改值。
//
// 为什么要它：设置只有一份真相（Item 上的 on/v/i），但此前只有“读”的路——
// changed() 报变化，却没有改值的 API。于是从 NVS 恢复设置只能把存的值当构造
// 参数传给 num()/sw()，而那同时会把 defv（复位值）一起污染，ERASE 会把
// “上次存的值”当“出厂值”复位回去。
//
// 这些函数与用户按键**走同一条模型变更路径**（单选互斥用 selectRadio()、数值
// 夹到 0..100），所以动画、回调、判重规则完全一致。返回 true = 值真的变了
// （已回调）；类型不符 / 越界 / 值没变返回 false。
//
// Quiet 变体只改模型、**不回调**，供冷启动批量恢复：逐项静默写入，最后调一次
// restoreDone()，它发出的是一次“整批变化”（it = nullptr，与 resetAll 同语义），
// 应用只需实现一条“全量重读”的分支，也不会触发 N 次 NVS 擦写。
bool setOn(Item *it, bool on);
bool setNum(Item *it, int v);
bool setOpt(Item *it, int i);      // K_OPTS 的选项下标
bool setIndex(Item *group, int i); // 单选组：g 是 acc() 返回的父项
bool setOnQuiet(Item *it, bool on);
bool setNumQuiet(Item *it, int v);
bool setOptQuiet(Item *it, int i);
bool setIndexQuiet(Item *group, int i);
void restoreDone();

// 单选组当前选中下标（0 起），-1 = 未选中。等价于引擎内部的 accSel()。
int getIndex(const Item *group);
// 模型构造期的容量/一致性故障位，0 = 正常。在 tact_ui_init() 之后读一次：
// 菜单项池满 / 叶子表满 / 开关弹簧池满 / 展开组超限或混用 / 选项超 3 项
// 都会置位。非 0 说明这份菜单树已经和代码意图不一致了（构造器会静默兜底）。
int modelFault();

} // namespace tact