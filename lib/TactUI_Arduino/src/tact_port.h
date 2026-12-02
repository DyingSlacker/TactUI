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
};

// 初始化硬件：按键消抖器、I2C 总线恢复、SSD1306（含重试）、异步刷屏流水线
// （失败自动降级同步）。在 tact_ui_init() 之前调用。重复调用按新配置重新初始化。
void begin(const Config &cfg = Config());

// 主循环一帧：真实 dt、按键轮询、自定义输入、update/draw/present、脏页差分、
// 背压入队/失败重发、心跳日志。内部 vTaskDelay(1)，不人为节流。
void tick();

// 注册自定义输入源。每帧在 GPIO 按键轮询的同一位置调用 poll()，在其中调
// tact_key_down()/tact_key_up() 注入按键沿（消抖/长按由调用方负责）。
// 传 nullptr 取消注册。可与 GPIO 按键并存，也可把按键引脚设 -1 后完全替代。
void setInput(void (*poll)());

} // namespace tact

// 兼容入口：等价于 tact::begin()（默认配置）/ tact::tick()。
void tact_port_begin();
void tact_port_tick();