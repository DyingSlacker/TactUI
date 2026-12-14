//
// TactUI - ESP32-C3 / Arduino 演示入口
//
// UI 内核在 lib/TactUI（硬件无关），平台适配在 lib/TactUI_Arduino
// （SSD1306 raw Wire 驱动 + 异步刷屏流水线 + 按键消抖）。
//
// 本文件只有两个函数：setup() 把平台层与菜单树拉起来，loop() 把控制权交给平台层。
// 确定性自检（-DTACT_SELFTEST=1）的整套脚本在 src/selftest.cpp，这里只负责调它；
// 应用内容（菜单树、图标、页面）在 src/demo_app.cpp。
//

#include <Arduino.h>

#include "tact_port.h"
#include "tact_ui.h"

#include "selftest.h"

void setup()
{
  Serial.begin(115200);
  Serial.println("\r\n[TactUI] setup start");
#if TACT_SELFTEST
  tact_selftest_run(); // 内部 for(;;) 不返回：板子停在自检输出上
#else
  tact_port_begin();
  tact_ui_init();
  Serial.println("[TactUI] ready");
#endif
}

void loop()
{
  tact_port_tick();
}
