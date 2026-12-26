#pragma once

/**
 * @file tact_ui.h
 * @brief TactUI 内核的 C 级接口：初始化、按键注入、update/draw/present、外部通知。
 *
 * 应用侧一般不直接调这些函数：平台层（`lib/TactUI_Arduino` 的 `tact::begin/tick`）
 * 已经把按键、dt、刷屏串起来了。搭菜单树用 `tact_model.h` 的构造器
 * （`tact::num/fnum/opts/group/…`），提供页面内容用 `tact_app.h` 的 `TactApp` 函数表；
 * Arduino 工程直接 `#include "tact.h"` 就拿到这三样。
 *
 * 本内核只依赖内部帧缓冲（每像素 1 字节）与固定 dt 驱动，不直接访问任何硬件外设：
 * 平台层负责按键采样、时钟、显示后端。所有动画均按传入的 dt 积分，
 * 内核不读取墙上时钟，因此同一脚本可在不同平台上复现完全一致的像素结果。
 */

#include <stdint.h>

/** @name 显示与帧缓冲常量
 * @{ */
// 说明性常量：内核布局与帧缓冲按 128×64 固定设计，以下三值仅作文档与外部对接参考，
// 修改它们不会改变内核行为（换屏需同步改布局坐标、行/格几何与平台显示驱动）。
#define TACT_UI_WIDTH 128                 /**< 屏幕宽度（像素，固定） */
#define TACT_UI_HEIGHT 64                 /**< 屏幕高度（像素，固定） */
#define TACT_UI_FB_BYTES 1024             /**< present 打包输出字节数（1bpp，8 页 × 128 列，固定） */
#define TACT_UI_VERSION "1.2.0"           /**< 接口版本（semver：1.2 = 只加能力，无破坏性改名） */
/** @} */

/** @brief 按键编码。顺序固定：平台层的按键映射表依赖它。 */
enum TactKey
{
  TACT_UP = 0,      /**< 上 */
  TACT_DOWN,        /**< 下 */
  TACT_OK,          /**< 确认 */
  TACT_BACK,        /**< 返回 */
  TACT_KEY_COUNT    /**< 键数哨兵（不是有效按键）：内核键状态表与范围校验按它推导 */
};

/**
 * @brief toast 图标动画编号（tact_notify 第二参数）。
 *
 * 0/1 与旧 check 布尔语义兼容：false=NONE、true=CHECK。
 * 所有图标共用同一条笔划进度弹簧：卡片展开到 80% 后起划，关闭时反向擦除。
 */
enum TactToastIcon
{
  TACT_TOAST_NONE = 0,  /**< 无图标 */
  TACT_TOAST_CHECK = 1, /**< 对勾：7 段折线逐笔划出 */
  TACT_TOAST_CROSS = 2, /**< 叉：两条对角线先后划出 */
  TACT_TOAST_WARN = 3,  /**< 警告：三角轮廓 + 感叹号 */
  TACT_TOAST_PARTY = 4  /**< 烟花：8 方向粒子随进度迸发 */
};

/**
 * @brief 对话框变体（K_DIALOG 的 dlgKind 字段）。
 *
 * 决定图标动画与默认按钮集：ASK 默认 [CANCEL, OK] 两键，其余变体默认单 OK 键；
 * 按钮标签可在构造时传参覆盖（传 cancel = nullptr 则强制单键）。
 * 图标与 toast 共用同一套段表/笔划机制，由 dlgTick 弹簧随卡片展开划出、关闭擦除。
 */
enum TactDlgKind
{
  TACT_DLG_ASK = 0,  /**< 询问：问号 */
  TACT_DLG_DONE = 1, /**< 完成：对勾 */
  TACT_DLG_WARN = 2, /**< 警告：空心三角 */
  TACT_DLG_ERROR = 3 /**< 错误：叉 */
};

/**
 * @brief 初始化内部状态、菜单树与弹簧对象。
 *
 * 可在任何显示后端初始化之前调用；本实现不依赖屏幕。
 * 重复调用等价于冷启动（清空提示、恢复默认菜单树与弹簧初值）。
 */
void tact_ui_init();

/**
 * @brief 按键按下沿。由平台层的消抖逻辑调用。
 * @param k 按键编码；越界值被忽略。
 */
void tact_key_down(TactKey k);

/**
 * @brief 按键松开沿。确认 / 返回在松开沿生效（支持长按 K_HOLD）。
 * @param k 按键编码；越界值被忽略。
 */
void tact_key_up(TactKey k);

/**
 * @brief 平台可选的临界区钩子（默认空实现）。
 *
 * 多线程集成时由平台层提供实现（如 FreeRTOS taskENTER_CRITICAL），
 * 用于保护通知队列。单任务环境下不需要重写。
 */
void tact_crit_enter(void);
void tact_crit_exit(void);

/**
 * @brief 线程安全地把一条通知排入队列，由 tact_update() 逐个显示。
 *
 * 文本被复制到内部缓冲，调用方返回后可立即释放自己的缓冲。队列满时
 * 返回 0（丢弃该条，不会阻塞调用方）。可从其它 FreeRTOS 任务调用；
 * 不要在 ISR 中调用。
 *
 * 该队列默认为空，不影响任何原有 UI 流程的像素/动画结果。
 * @param text 通知文本（会被截断到 47 字节）。
 * @param icon TactToastIcon 图标编号；越界值按 NONE 处理。
 * @return 1 入队成功；0 队列满或参数无效。
 */
int tact_notify(const char *text, int icon);

/**
 * @brief 按实际经过的秒数推进动画。
 *
 * 语义与 HTML 的 requestAnimationFrame 一致：dt 会被截断到 [0, 0.033] 秒，
 * 因此调用频率可以不同（采样越密越平滑），动画轨迹保持一致。
 * @param dt 距上次调用经过的秒数。
 */
void tact_update(float dt);

/**
 * @brief 把当前 UI 状态重画到内部帧缓冲（每像素 1 字节，0/1；present 时打包成 1bpp）。
 *
 * 调用顺序固定为 tact_update() → tact_draw() → tact_present()。
 */
void tact_draw();

/**
 * @brief 把内部帧缓冲打包成显示后端需要的 1024 字节缓冲。
 *
 * 输出格式与 U8g2 全缓冲一致：page=8 行，LSB 在上，每页 128 字节。
 * 同时输出 SSD1306 对比度（0..255），对应 HTML 的亮度与闲置变暗。
 * @param[out] out1024 长度至少为 TACT_UI_FB_BYTES 的输出缓冲；可为 NULL。
 * @param[out] contrast 对比度输出；可为 NULL。
 */
void tact_present(uint8_t *out1024, int *contrast);

/** @brief 当前页面（只读，供应用做采样暂停/差异刷新等判断）。 */
enum TactPage
{
  TACT_PAGE_BOOT = 0, /**< 启动转场 */
  TACT_PAGE_HOME,     /**< 主页 / 小组件页 */
  TACT_PAGE_CHART,    /**< 曲线页（K_CHART） */
  TACT_PAGE_ICONS,    /**< 根图标菜单 */
  TACT_PAGE_LIST,     /**< 列表层（含嵌套列表） */
  TACT_PAGE_PANEL,    /**< 数值/选项/时间面板 */
  TACT_PAGE_DIALOG,   /**< 对话框 */
  TACT_PAGE_TIME,     /**< 时间编辑页 */
  TACT_PAGE_SLEEP     /**< 熄灭 */
};

/**
 * @brief 当前底层页面。toast/加载框等覆盖层不会改变它（仍返回被覆盖的页面）；
 * 对话框（TACT_PAGE_DIALOG）、数值/选项面板（TACT_PAGE_PANEL）、时间编辑
 * （TACT_PAGE_TIME）各有自己的页面。
 * 在 update/draw 与按键回调里读到的值一致；屏幕滑动转场期间按键已切到目标页。
 */
TactPage tact_page();

/**
 * @brief 文本像素宽度（与引擎 text()/width() 同口径，含 5×7 英文与补字库）。
 *
 * 返回各字符推进之和减末尾 1 格（空串/NULL = 0）；ASCII 6·k，补字取 BDF
 * DWIDTH（全角 10·k、半角 5·k），缺字/关闭补字库时多字节字符按 10·k 占位。
 * @param s UTF-8 字符串，可为 NULL。
 * @param k 缩放倍数（默认 1；支持小数如 1.5f/2.f）。
 */
float tact_text_width(const char *s, float k);

/**
 * @brief SYNC 加载框标题：当前 K_SYNC 项的显示文案（labelOf：rowLabel 可覆盖 n）。
 *
 * 加载框显示期（含收起尾段）有效；未加载时返回 ""。供自定义 loadContent 取标题。
 */
const char *tact_load_title();

/**
 * @brief SYNC 加载框当前宽度（像素）：按 tact_load_title() 的文字宽度自适应。
 *
 * 公式：tact_text_width(标题) + 11（左右各 5px 内边距 + 行末 1px 格宽），
 * 下限 56、上限 128，向上取偶数使窗口以 x=64 整数居中；高度固定 35。
 */
float tact_load_width();

/**
 * @brief 清零菜单按键空闲计时（idle）。
 *
 * 应用在非菜单按键的活动（PTT、外部事件）结束或进行时调用，给自动睡眠重新
 * 计时；也可在 autoSleep() 钩子里调用后返回 false。变暗/熄屏的空闲阈值初值见
 * tact_config.h 的 TACT_DIM_SEC / TACT_SLEEP_SEC（默认 20s / 40s，可 -D 覆盖），
 * 运行期用 tact_set_sleep_timing() 调整。
 */
void tact_idle_reset();

/**
 * @brief 运行期设置屏幕节能阈值与变暗亮度倍率（下一帧生效）。
 *
 * 空闲计时 idle 超过 dimAfterSec 秒后 tact_present() 写入的对比度乘
 * lum（屏幕变暗，只看 idle，不看 autoSleep）；超过 sleepAfterSec 秒后每帧
 * 询问 TactApp.autoSleep()，返回 true 才进 TACT_PAGE_SLEEP（熄屏）。
 * 与 tact_ui_init() 无关：init 不会重置这三项（属于配置而非动画状态）。
 * @param dimAfterSec   变暗阈值（秒）；<= 0 关闭自动变暗
 * @param sleepAfterSec 熄屏阈值（秒）；<= 0 关闭自动熄屏
 * @param lum           变暗时的亮度倍率，夹到 [0, 1]（0 = 变暗即全黑）
 */
void tact_set_sleep_timing(float dimAfterSec, float sleepAfterSec, float lum);

/** @brief 当前生效的变暗阈值（秒，0 = 关闭）。 */
float tact_dim_sec();
/** @brief 当前生效的熄屏阈值（秒，0 = 关闭）。 */
float tact_sleep_sec();
/** @brief 当前生效的变暗亮度倍率（0..1）。 */
float tact_dim_lum();
