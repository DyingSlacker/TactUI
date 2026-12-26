#pragma once

#include "tact_math.h"

//
// 内容接缝：引擎（lib/TactUI）只保留通用 UI 机制，具体“显示什么”由应用侧
// 定义的 const TactApp TACT_APP 提供（见 src/demo_app.cpp）。引擎在每帧/每次
// 采样时经这张函数指针表读取内容，间接调用都发生在帧级而非像素级热点，
// 不影响 fps。应用侧包含 tact_internal.h 即可使用引擎的绘制原语与共享状态。
//
// 第一版只要求“逐像素重建现有 demo”，不做运行时换 app/主题等泛化；
// 硬件/输入/模型的便捷注册 API 已提供（见 tact.h 与 tact_model.h）。
//

namespace tact {
struct Item; // 菜单项（定义见 tact_model.h），对话框回调用它标识当前对话框
}

namespace tacti {

struct TactApp
{
  // 模型：构建菜单树（调用引擎构造器 mk/newNum/...），以及冷启动数据复位。
  void (*buildModel)();
  void (*init)();

  // 设置读取：引擎每帧据此驱动全局动效/送屏。返回当前菜单项的值。
  int (*motion)();      // 0..100，全局速度缩放
  int (*brightness)();  // 0..100，送屏对比度
  bool (*invert)();     // 送屏反相
  bool (*calm)();       // 临界阻尼（关闭回弹）
  bool (*autoSleep)();  // 空闲超 sleepSec（初值 TACT_SLEEP_SEC，默认 40s，运行期可调）后每帧询问：当前允许自动睡眠吗（应用忙返回 false）
  bool (*iconOn)(int n); // 第 n 个图标的开关状态

  // 页面与图标绘制（引擎负责布局/转场，这里只画内容）。
  void (*drawHome)(float density);
  void (*drawIcon)(int n, float x, float y, float t, bool on);

  // 主页下方的纯显示小组件：共 widgetCount() 屏，DOWN/UP 逐屏翻（边界夹住+轻推），
  // 第一屏 UP/OK/BACK 回主页。drawWidget(i, density) 画第 i 屏内容；
  // widgetAnchor(i) 给第 i 屏的焦点锚点——全局光标卡片附着其上，翻页时四边弹簧飞过去。
  int (*widgetCount)();
  void (*drawWidget)(int i, float density);
  R (*widgetAnchor)(int i);

  // 数据：每帧采样推进、温度字符串（喂给引擎滚动槽位）。
  void (*dataTick)(float dt);
  const char *(*temp)();

  // 浮窗内容：对话框 / SYNC 加载框 / 加载完成后的提示。
  // dlgContent 非空时接管对话框内容（完全自定义）；为空则用引擎的通用
  // 对话框布局（Item 的 dlgKind/btnOk/btnCancel + 变体动画图标）。
  // loadContent 是 SYNC 加载框内容（x,y 为卡片内容原点）：标题与窗口宽度由引擎按
  // 当前 K_SYNC 项文案决定（labelOf/rowLabel；tact_load_title/width 可取），
  // 最小宽 56、随标题撑宽到上限 128；卡片自带 toast 同款白→黑抖动填充，回调里
  // 请用 XOR（text/rect mode=2）叠画内容。
  void (*dlgContent)(int x, int y);
  void (*loadContent)(int x, int y);
  void (*syncDone)();

  // K_DIALOG 确认回调：OK 落在对话框按钮上时调用（BACK 取消不调用）。
  // it = 该对话框项，choice = 选中按钮下标（0 = 左键/单键，1 = 右键）。
  void (*dlgResult)(const tact::Item *it, int choice);

  // 设置提交回调：任一项的值**真正变化**后由引擎调一次（可为 nullptr）。
  //   it = 变化的项；it == nullptr 表示整批复位（resetAll），应用重读全部设置。
  //
  // 与上面那些 motion()/brightness() 读值钩子的分工：
  //   · 读值钩子 = “每帧都要用的值”，引擎每帧拉一次，用于驱动动效/送屏；
  //   · changed    = “发生了变化这件事”，只在提交点触发，用于副作用
  //                  （写 NVS、下发外设、发消息）。
  // 约定（引擎侧保证）：
  //   1. 值先写入模型、回调后调用，所以回调里读到的一定是新值；
  //   2. 一次真正变化只调一次；重复按同一项（值没变）、越界轻推都不会调；
  //   3. 在按键处理的输入阶段同步调用：同一个提交点一帧内只调一次。同一帧里
  //      连按两次是两次真实的按键沿、两次真实的变化，会各回调一次；
  //   4. 回调里不要改模型/光标/层级，也不要弹 toast —— 要提示用户请用
  //      tact_notify()（入队，由下一帧 update 展开），避免重入输入阶段。
  void (*changed)(const tact::Item *it);
  // 冷启动批量恢复的收尾（tact::restoreDone()）。与 changed(nullptr) 刻意分开：
  // 两者都是“全部设置都变了”，但 changed(nullptr) 来自 resetAll（回到出厂值，
  // 应用该把默认值写回存储），restored 则是刚把存储里的值装进来、**不能回写**。
  // 合成一个信号时应用只能二选一：复位不落盘，或每次开机擦一次 flash。
  // 可以不实现（空指针）。
  void (*restored)();

  // 展开组收起**落定**后调用（五根行高弹簧归零那一帧，约在 BACK 后 .2s）：
  //   g       = 刚收起的组；
  //   changed = 这一趟组内有没有**发生过提交**（进组时清零的脏标记）。进去看一眼
  //             又出来是 false；A→B→A 也是 true —— 用户确实动过，此时汇报“现在
  //             是什么”（回到 A）比汇报“什么都没发生”更诚实。
  //
  // 为什么需要它：单选/复选的结果本质是“组里最终是什么”，逐项弹提示会把中间
  // 状态当成结果，还会打断连续调参（弹窗是模态的，按键全被吞 1.2s）。离开时
  // 报一次，既不丢“用户改过”这件事，也不打扰过程。
  //
  // 时机刻意晚于按键：收起动画期间弹提示会盖住动画本身。changed == false
  // （进去看一眼又出来）时可以什么都不做。
  // 与 changed 一样：这里只汇报，不要改模型/光标/层级；要提示用户请用
  // tact_notify()（入队），不要 say()（回调在 update 相位里，直接弹等于重入）。
  // 可以不实现（空指针）——此时这条路径完全静默，行为与旧版一致。
  void (*groupClosed)(const tact::Item *g, bool changed);

  // K_ACT 动作行的集中兜底：项自己带了 act 函数时直接调它，没带才落到这里。
  // 想“所有动作都走一个地方”（统一打日志、统一上报、按 user 分派）就填它。
  // 与 changed 同一相位、同一套规矩：不要改模型/光标/层级；要提示用户走
  // tact_notify()。可以不实现（空指针）——此时没带函数的动作行按下无反应。
  //
  // 注意本表是**追加式**的：新字段一律加在末尾（见文件末尾的字段数断言）。
  void (*onAct)(const tact::Item *it);

  // K_CHART 项按下（缩放转场）后先显示小组件第几屏。缺省（空指针）= 第 0 屏；
  // 返回值越界（<0 或 >= widgetCount()）同样夹回第 0 屏。
  int (*chartWidget)();

  // 动态行文案（可空）。返回 nullptr = 用该 Item 的静态 n；返回字符串 = 本帧
  // 以它作为标题/行名绘制。只读、不改模型：由应用持有字符串（字面量或长期有效
  // 的缓冲），引擎在本次绘制/取宽后即丢弃指针，不保留、不复制。调用时机为
  // 绘制相位、行焦点卡片测宽与触发提示时（每帧每可见行至多一两次），用于
  // WIFI: <SSID>、重连状态这类运行时文案。
  // 覆盖范围：列表行（含展开组子项）、图标页底栏选中名、面板/展开卡标题、
  // 对话框标题、开关与 K_INFO 的 toast 标题，以及行焦点卡片的测宽；不影响
  // info 正文、opts 选项文字、对话框正文。缺省 nullptr 时与旧版逐像素一致。
  const char *(*rowLabel)(const tact::Item *it);

  // 行右侧状态文本（可空）。仅对列表里的 K_ACT / K_INFO 行生效：返回非 nullptr
  // 时按右对齐画在 x+121（与数值/选项右值同一条基线），并替换原来的 ">"；
  // 返回 nullptr = 维持旧样（画 ">"）。字符串长度由应用控制：满行标签约 15 个
  // ASCII 字符以内不会与状态相撞（如 "RECONNECT" + "BUSY"/"FAIL" 正好放得下）。
  // 缺省 nullptr 时与旧版逐像素一致。
  const char *(*rowValue)(const tact::Item *it);
};

extern const TactApp TACT_APP;

// ---------------------------------------------------------------------------
// 怎么填这张表：**用名字，不用位置**。
//
//   constexpr TactApp makeApp()          // 见 src/demo_app.cpp
//   {
//     TactApp a{};                       // 全空 = 全部走缺省
//     a.buildModel = buildModel;         // 只填自己用得到的
//     a.changed    = appChanged;
//     return a;
//   }
//   const TactApp TACT_APP = makeApp();
//
// 为什么不用 {buildModel, appInit, ...}：那写法里把两个同类型钩子写反，编译器一句
// 不响，症状是“某一页显示了隔壁钩子的内容”，翻到那一页才发现。具名赋值把这类错
// 变成编译错误；顺带“漏填一格”也不再是错——漏掉的就是缺省行为。
// constexpr 保证仍是常量初始化（留在 flash，不占 RAM、没有运行时初始化代码）。
//
// 缺省行为（= 该字段为空指针时引擎怎么做，都不会崩）：
//   buildModel  没有菜单树 -> 屏上一片黑；这是唯一记故障位的（MF_HOOK = 1024）
//   init        跳过（没有一次性初始化）
//   motion      50（库的默认手感，与 demo 的 MOTION 出厂值一致）
//   brightness  100（满对比度）     invert  false（不反相）
//   calm        false（保留回弹）   autoSleep  false（不自动睡眠，别擅自熄屏；
//               接了的话是“允许睡吗”谓词：空闲 >sleepSec（初值 TACT_SLEEP_SEC，默认 40s）后每帧调用，
//               应用忙时返回 false）
//   iconOn      false（图标画“灭”态）
//   drawHome / drawIcon / drawWidget   该内容留黑，卡片框/转场/光标照常
//   widgetCount 1（只有一屏，翻不过去）  widgetAnchor  屏幕中心
//   chartWidget 0（K_CHART 落第 0 屏）
//   dataTick / syncDone / dlgResult / changed / restored / groupClosed / onAct
//               没有回调：事件直接丢掉（不报错、不排队）
//   temp        ""（主页温度槽位全是空格）
//   dlgContent  留空 = 用引擎的通用对话框布局（Item 的 dlgKind/按钮标签）
//   loadContent 留空 = 加载框只画卡片底/边框与白→黑填充，不画应用内容
//   rowLabel    空指针 = 显示各 Item 自己的静态 n
//   rowValue    空指针 = K_ACT / K_INFO 行右侧画 ">"
//
// 字段数钉死：加字段就必须同时改断言（漏改会在编译期报出来），而不是让 sizeof
// 悄悄变大、把按值传递/栈拷贝弄错位。
static_assert(sizeof(TactApp) == 26 * sizeof(void *),
              "TactApp 字段数变了：同步更新本断言与 USAGE.md 的钩子表");

} // namespace tacti