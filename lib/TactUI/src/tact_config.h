#pragma once

//
// 容量上限与手感常量。默认值即逐帧等价移植的现值，改这里会改变像素结果。
// 手感常量被头文件里的内联函数/构造引用，必须外部链接（定义在 tact_state.cpp），
// 否则每个编译单元各持一份内部链接副本，违反 ODR。
//

#include "tact_math.h"

// 中文/多字节补充字库（font_cjk.h，精品點陣體9×9，SIL OFL 1.1）：
// 1 = 编译进固件（默认）；0 = 整张字形表与对应查表/绘制分支都不参与编译，
// 只保留 5×7 英文数字字库。可在 build_flags 覆盖：-DTACT_CJK_FONT=0
#ifndef TACT_CJK_FONT
#define TACT_CJK_FONT 1
#endif
// 补字格几何（必须与 tools/gen_font_cjk.py 顶部常量一致，生成前会校验）：
// 9×9 格、全角推进 10（半角取 BDF DWIDTH）。关闭补字库时多字节缺字按 FULL_ADV 占位。
#define TACT_CJK_CELL_W 9
#define TACT_CJK_CELL_H 9
#define TACT_CJK_FULL_ADV 10

namespace tacti {

extern const float FAST, MOVE, SLOW;
extern const float POP, BOUNCY, SOFT;
// 列表滚动：一格 16px。原来的 SLOW/SOFT 每格只过冲 0.45px（看不出弹性）；
// 改成 .28 响应 + .55 阻尼，每格越过约 2px 再收回，16px 的步进才有一点弹。
// CALM 仍由 integrateSprings 强制成临界阻尼，不会在这里额外判断。
extern const float SCROLL_RESP, SCROLL_DAMP;
// 展开组开合：相机一次换位两行（32px），列表滚动的 .28/.55 会冲过头三四像素
// 再晃四十多帧，肉眼就是“整页在抖”，所以换成近临界阻尼一次滑到位。
// **只换 cam 自己的参数**：卡片四边一律走静止目标值（anchorListAt 的 rowYT+cam.t）
// 与列表常态的 MOVE/BOUNCY，不跟着这组参数走。曾经让卡片在滑行期间也换成
// GLIDE：卡片去追一个自己也在动的目标，落后十几像素、整段开合都在慢慢滑，
// 读起来就是“光标发飘”。这条别改回去。
extern const float GLIDE_RESP, GLIDE_DAMP;
extern const int SHADOW;

#ifndef TACT_BOUNCE
#define TACT_BOUNCE 1.0f
#endif
extern const float BOUNCE;

// 屏幕节能：空闲计时 idle（秒，任意菜单按键与 tact_idle_reset() 清零）超过阈值后
//   TACT_DIM_SEC  → tact_present() 写入的对比度压到 TACT_DIM_LUM 倍（屏幕变暗，
//                   只看 idle，不看 autoSleep）
//   TACT_SLEEP_SEC→ 每帧询问 TACT_APP.autoSleep()，返回 true 才进 SC_SLEEP（熄屏）
// 下面只是编译期默认值；运行期可随时用 tact_set_sleep_timing() / tact::setSleepTiming()
// 调整（<=0 关闭对应行为，tact_ui_init() 不会重置）。也可在 build_flags 改默认：
// -DTACT_DIM_SEC=15.0f -DTACT_SLEEP_SEC=60.0f
#ifndef TACT_DIM_SEC
#define TACT_DIM_SEC 20.0f
#endif
#ifndef TACT_SLEEP_SEC
#define TACT_SLEEP_SEC 40.0f
#endif
#ifndef TACT_DIM_LUM
#define TACT_DIM_LUM 0.35f
#endif

// 容量上限集中声明：编译期断言保证模型构建不会越界，运行期写入再加一道保护，
// 避免后续扩展菜单时悄悄踩坏相邻静态数据。
// 实测（native-check/count.exe，TACT_CJK_FONT=1）：items 71 / leaves 55 /
// 开关弹簧 48 / 弹簧 116；TACT_CJK_FONT=0 时为 52/40/30/98。
// 每次扩菜单先跑一遍 count，再回填这里的数字，别靠心算。
// 根图标数与每页格数：g_root 数组、栈底 lvl().count、页数、指示器行程都由此推出。
// 页数 = (ROOT_COUNT + ROOT_COLS - 1) / ROOT_COLS；末页不足 ROOT_COLS 项时整行居中。
// 启用中文字库时多挂一个“中文测试”根菜单（第 10 格）；关闭时保持原 9 格。
#if TACT_CJK_FONT
const int ROOT_COUNT = 10;
#else
const int ROOT_COUNT = 9;
#endif
const int ROOT_COLS = 4;
// 当前实测 71/55/48（含中文测试组 18 项）；池子留余量给应用继续加行。
const int CAP_ITEMS = 80;
const int CAP_LEAVES = 64;
const int CAP_SWITCH_SPRINGS = 56;
// 展开组子项上限：ALERTS 用满 5 项；高度弹簧按 kidIdx 共用（同一时刻只展开一个组）。
const int CAP_ACC_KIDS = 5;
// 选项滚轮项数上限：只是“防止误传一个巨大数字”的护栏（滚轮是整列滚动、超出的
// 部分被裁剪带切掉，几十项既没意义也拖帧）。文字数组按指针存，不占项池。
const int CAP_OPTS = 12;
// 数值面板的滚动数字槽：一位一个槽。5 个够 "-999" 与 "-24.6"（3 倍字号下，
// 128px 屏最多放 7 位，5 位是“留够标题和边距”的实用上限）。
// 非负数用不到的槽是空格，绘制端直接跳过 —— 槽位扩到 5 对整数行零像素影响。
const int CAP_NUM_SLOTS = 5;
// 实测（native-check/count.exe）：demo 共注册 116 根（含中文测试组新增的弹簧与
// 应用侧 3 根演示旋钮；关闭中文字库时为 98）。注册表满了 addSpring 是
// **静默丢弃**，那个开关的动效就永远不动（模型值照改、屏上不动）；128 留余量。
const int CAP_SPRINGS = 128;
static_assert(CAP_ITEMS >= 71, "CAP_ITEMS 不足：菜单模型会越界");
static_assert(CAP_LEAVES >= 55, "CAP_LEAVES 不足：扁平菜单会越界");
static_assert(CAP_SWITCH_SPRINGS >= 48, "CAP_SWITCH_SPRINGS 不足：开关弹簧会越界");
static_assert(CAP_SPRINGS >= 116, "CAP_SPRINGS 不足：弹簧注册表会越界");

// 导航层级栈固定深度：不引入堆，也不破坏自检的确定性。
const int LEVEL_MAX = 4;

// 环形 toast 队列与文本缓冲：容量与位掩码共用 TOAST_Q，文本长度三处共用
// TOAST_TEXT_MAX（队列项 / say() 独占缓冲 / tact_notify 临时缓冲），改容量不会静默回绕。
const int TOAST_Q = 4;
static_assert((TOAST_Q & (TOAST_Q - 1)) == 0, "TOAST_Q 须为 2 的幂");
const int TOAST_TEXT_MAX = 48;
// 主页大数字滚动槽位数：声明与循环上界共用，避免加元素时漏注册/漏清零。
const int HSLOTS = 4;

extern const int SEG[2];
// 卡片绘制/让位门限（与 popup 的 .03 不是同一个门）。
extern const float CARD_DRAW_MIN;
// toast / 错误卡片的固定高度：普通 19px，ERROR 样式 35px。
extern const float CARD_H, CARD_H_ERR;
extern const float TOAST_HOLD;

// SYNC 加载框基准几何（原四处分散值统一命名：14.5 是弹簧目标，15 是加载结束后
// 接续 toast 的起点，内容原点 14 让边框落在 15）。宽度 56 只是最小宽度：实际宽度
// 按 K_SYNC 项标题文字自适应（tact_load_width()，左右各留 5px、夹在 [56,128] 并取
// 偶数），窗口始终以 x=64 居中；高度固定 35。填充与 toast 共用 toastMix 白→黑动画。
extern const R LOAD_BOX;
extern const R LOAD_BOX_DONE;

} // namespace tacti