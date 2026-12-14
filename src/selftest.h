#pragma once

//
// 自检固件（-DTACT_SELFTEST=1）的入口与探针清单。
//
// 全套脚本（约 1000 行）在 src/selftest.cpp 里，整篇被 #if TACT_SELFTEST 包住；
// 正式固件编译出来的是一个空 TU，main.cpp 里也只剩一个受同一开关保护的调用。
// 这里只放“脚本要调谁”的声明：引擎侧探针（tact_api.cpp 提供）与内容侧探针
// （demo_app.cpp 提供），两边都只在自检固件里定义。
//

#include "tact_model.h" // tact::Item

#if TACT_SELFTEST

// 跑完整套脚本化按键序列：逐帧打印 FNV-1a 哈希，跑完进 for(;;) 不返回。
void tact_selftest_run();

// 引擎侧探针：定义在 lib/TactUI/src/tact_api.cpp，仅自检固件提供。
int tact_level_selftest();
void tact_selftest_state(int *o);
void tact_selftest_widget(int *o);
void tact_selftest_toast(int *o); // o[3]=卡片宽度、o[4]=目标宽度（十分之一像素）
void tact_selftest_dialog(int *o);
void tact_selftest_acc(int *o);
void tact_selftest_radio(int *o);
int tact_selftest_model();

// 定义在 src/demo_app.cpp，仅自检固件提供
namespace tacti {
void tact_demo_widgets(int n);
void tact_demo_toast(int icon);
void tact_demo_dialog(int kind);
int tact_demo_changes();
int tact_demo_restores();
tact::Item *tact_demo_theme();
tact::Item *tact_demo_invert();
tact::Item *tact_demo_bright();
const char *tact_demo_change_text(const tact::Item *it);
int tact_demo_groups();
int tact_demo_group_changes();
const char *tact_demo_group_text(const tact::Item *g);
const char *tact_demo_alerts_text();
void runAct(tact::Item *it); // 引擎侧动作行分派（tact_menu.cpp）
tact::Item *tact_demo_act(int which);
int tact_demo_acts();
tact::Item *tact_demo_rng();
tact::Item *tact_demo_fnum();
const char *numStr(int v, int dec); // tact_menu.cpp：dec=0 时与 intStr 相同
tact::Item *tact_demo_alerts();
}

#endif
