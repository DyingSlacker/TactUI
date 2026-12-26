#pragma once

//
// TactUI 便捷总入口（Arduino / ESP32-C3）。
// 一个 include 即可拿到：硬件初始化 tact::begin/tick/setInput、公共菜单模型
// tact::Item/num/sw/group/...、公共门面 tact::textWidth/page/idleReset/loadTitle/loadWidth
// 与屏幕节能 tact::setSleepTiming/dimSec/sleepSec/dimLum（tact_view.h）、以及
// 内核 API tact_ui_init/tact_key_down/tact_update/tact_draw/tact_present/tact_notify。
//
// 最小示例：
//   #include "tact.h"
//   void setup() { Serial.begin(115200); tact::begin(); tact_ui_init(); }
//   void loop()  { tact::tick(); }
//
// 自定义引脚 / 编码器输入见 USAGE.md §3“自定义输入”与 §2“硬件配置”。
//

#include "tact_ui.h"
#include "tact_model.h"
#include "tact_view.h"
#include "tact_port.h"