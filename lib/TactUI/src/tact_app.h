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
  bool (*autoSleep)();  // 空闲自动睡眠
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
  //   3. 在按键处理的输入阶段同步调用，一帧最多一次；
  //   4. 回调里不要改模型/光标/层级，也不要弹 toast —— 要提示用户请用
  //      tact_notify()（入队，由下一帧 update 展开），避免重入输入阶段。
  void (*changed)(const tact::Item *it);
};

extern const TactApp TACT_APP;

} // namespace tacti