#pragma once

//
// TactUI Arduino 移植层（ESP32-C3 / SSD1306 128x64）。
// 阶段 C：引脚 / I2C / 按键经 tact::Config 参数化注册，输入可经 tact::setInput
// 自定义（编码器、矩阵键盘等）。所有默认值与历史硬编码完全一致，因此
// tact_port_begin()/tact_port_tick() 以及冻结自检的像素结果保持不变。
//

#include <stdint.h>

#include "tact_ui.h"

// 编译期默认 I2C 引脚/时钟（可被 build_flags 覆盖）；按键引脚与地址的默认值
// 在 Config 里，运行时由 tact::Config 覆盖。
#ifndef TACT_OLED_SDA
#define TACT_OLED_SDA 8
#endif
#ifndef TACT_OLED_SCL
#define TACT_OLED_SCL 9
#endif
#ifndef TACT_I2C_CLOCK
#define TACT_I2C_CLOCK 1000000UL
#endif

// 编译期默认锁帧参数（可被 platformio.ini build_flags 覆盖）。
// TACT_FRAME_LOCK=0 表示默认全速；TACT_FRAME_LOCK_FPS=0 也视为关闭。
#ifndef TACT_FRAME_LOCK
#define TACT_FRAME_LOCK 0
#endif
#ifndef TACT_FRAME_LOCK_FPS
#define TACT_FRAME_LOCK_FPS 60
#endif

namespace tact {

// 硬件配置。默认值 = ESP32-C3 参考接线：SDA=8 / SCL=9 / 1MHz / 0x3C，
// 按键 UP=3 / DOWN=4 / OK=5 / BACK=6（低有效，内部上拉）。
// 任一按键引脚设为 -1 表示禁用该 GPIO 按键，改由 tact::setInput 注入。
struct Config
{
  int sda = TACT_OLED_SDA;
  int scl = TACT_OLED_SCL;
  uint32_t i2cClock = TACT_I2C_CLOCK;
  uint8_t oledAddr = 0x3C;
  int pinUp = 3;
  int pinDown = 4;
  int pinOk = 5;
  int pinBack = 6;
  // 锁帧（frame lock）：把 update/draw/present 节流到目标帧率。
  // 默认关闭 = 全速运行（历史行为）。dt 仍按真实经过时间计算，动画速度不变。
  // 注意：fps 低于约 30 时会撞上内核 dt=33ms 的上限，动画会略慢于真实时间。
  bool frameLockEnabled = (TACT_FRAME_LOCK != 0);
  uint16_t frameLockFps = TACT_FRAME_LOCK_FPS; // 1..1000；0 也视为关闭
};

// 初始化硬件：按键消抖器、I2C 总线恢复、SSD1306（含重试）、异步刷屏流水线
// （失败自动降级同步）。在 tact_ui_init() 之前调用。重复调用按新配置重新初始化。
void begin(const Config &cfg = Config());

// 主循环一帧：真实 dt、按键轮询、自定义输入、update/draw/present、脏页差分、
// 背压入队/失败重发、心跳日志。默认全速（仅 vTaskDelay(1) 让出 CPU）；
// 打开锁帧时先对齐到目标帧率，再执行同样的流程。
void tick();

// 运行期开关锁帧：on=false 或 fps=0 时恢复全速；否则下一帧起按 1/fps 节流。
// 只影响 update/draw/present 的调用频率，dt 仍取真实时间，动画轨迹不变。
// 可在 loop 里随时调用（例如按负载动态降帧），无需重新 begin()。
void setFrameLock(bool on, uint16_t fps);

// 注册自定义输入源。每帧在 GPIO 按键轮询的同一位置调用 poll()，在其中调
// tact_key_down()/tact_key_up() 注入按键沿（消抖/长按由调用方负责）。
// 传 nullptr 取消注册。可与 GPIO 按键并存，也可把按键引脚设 -1 后完全替代。
void setInput(void (*poll)());

} // namespace tact

// 兼容入口：等价于 tact::begin()（默认配置）/ tact::tick()。
void tact_port_begin();
void tact_port_tick();