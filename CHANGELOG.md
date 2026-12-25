# CHANGELOG

本文件记录**当前版本相对上一个已发布版本**的变更。更早的逐条开发记录见
git 历史（`git log`）与 `.workbuddy/memory/YYYY-MM-DD.md`。

基线判定规则：纯重构要求 `ALL` + 全部 `SEG` + `TAIL` 逐项一致；功能/视觉改动
须同步更新 `tools/selftest_capture_latest.txt` 并说明原因。基线值不接受“只更新 ALL”。

## 未发布（1.1.0 之后的修复批次）

### Bug 修复

- **字库/空格推进**：`text()` 对缺字（含空格）原来只推进 1·k，导致 `KEY TONE`、`25.1 C`
  等所有带空格文案挤在一起且与 `width()` 不一致。现改为按完整字符格 6·k 推进；
  `width("")/width(nullptr)` 由返回 `-k` 修正为 `0`。
- **`fnum()` 取值域回绕**：`newFnum()` 现在同时校验 `min/max/step` 落在 `Item` 的
  `int16_t` 范围内，`dec=0` 的 5 位整数（如 40000）不再写入后回绕成负数。
- **正常固件清单开关双 toast**：demo 的 `appChanged()` 不再对 `K_SWITCH` 二次
  `tact_notify()`，避免“`WIRELESS ON` → `WIRELESS:1`”连弹两条；引擎按键路径保留状态 toast。
- **多个展开组共用 `accRows` 串扰**：新增 `g_accAnim`（当前展开/收起动画组），
  `rowH()/accProg()/子项绘制` 只认该组的子项；同层第二个 `K_ACC` 不再被误画/误算行高。
- **独立 `K_RADIO` 不显示 / `K_OFF` 列表无响应**：列表右侧补画 `K_RADIO` 圆环，图标页
  状态显示支持 `K_CHECK/K_RADIO`，`SC_LIST` 的 `K_OFF` 行恢复为 `sleepNow()`。
- **收起落定判断**：`accRowsSettled` 使用 `fabsf(x)/fabsf(v)`，不会在负速度途中提前
  触发 `groupClosed()`；`closeGroup(false)` 清 `g_accDirty`，离开列表页取消待汇报。
- **状态残留**：`nestFlying` 在离开列表页时复位；`tact_ui_init()` 重置 `slots/hslots`
  字符与 `g_accAnim`；`motion()/brightness()` 返回值夹到 `0..100`。
- **Arduino 平台层**：`frameLockWait()` 改用 `micros()` 回绕安全差值，不再依赖 1kHz
  FreeRTOS tick、不会在 71.6 分钟回绕后失效/挂死；异步刷屏初始化失败路径不再向 NULL
  队列起 worker 或泄漏任务；重发快照不再覆盖主循环更新的全帧快照；同步对比度失败会恢复总线重试。
- **工具/移植**：`capture_selftest.py` 改为复位释放前清输入，超时缺 `FNUM` 返回非 0；
  核心补 `<stdlib.h>`（`abs`）；`radioGroup` 语义值数组重载接受 `const int[]`。

### 改进

- **图标菜单项数可配置**：页数与顶部指示器行程改由 `ROOT_COUNT` 推出（原来分母写死 7），
  末页不足 `ROOT_COLS`（4）项时整行居中；绘制、焦点锚点、缩放转场、返回动画四处坐标
  统一走 `constexpr iconSlotX()`，翻页判定/转场统一走 `constexpr iconPage()`
  （不再写死 `>> 2`），整页居中基准随 `ROOT_COLS`（限 1..4 列）计算。
  当前 demo 为 `ROOT_COUNT = 9`、`ROOT_COLS = 4`（3 页，末页 1 项居中）。

- **清理等价硬编码**：新增 `TOAST_Q`（环形队列容量与位掩码同源，配 2 的幂断言）、
  `TOAST_TEXT_MAX`（三处文本缓冲统一）、`HSLOTS`（声明与循环上界同源）；
  `LEVEL_MAX` 层相机、`hslots`/`sleepNow` 弹簧数组改循环或 `sizeof` 推导，
  `SEG[0]` 替代裸 18；`TACT_UI_WIDTH/HEIGHT/FB_BYTES` 标明为固定设计边界的说明性
  常量，避免误以为改宏即可换屏。全部为等值替换，值不变（仅 `tact_api.cpp.o` 的
  `.text` 因循环替代手写注册 +56 B，data/bss 与其余所有目标文件全等）。

- **引擎去除 demo 业务残留**：第 3 号图标（三条旋钮）的 `knobs[3]` 从内核移到
  `src/demo_app.cpp`（`demoKnobs`）：定义、初值、`addSpring` 注册、目标写入全部
  归应用侧（`appInit` / `appDataTick`），内核不再含 `pick == 3` 等业务语义。
  改图标顺序/个数不再触发错位动画；引擎 ELF 无 `knobs` 符号。PC 侧 600 帧哈希
  （含 `pick == 3` 旋钮路径）搬移前后逐帧一致。

- **可选项同源化**：新增 `TACT_KEY_COUNT`（`TactKey` 枚举末尾哨兵，键状态表、循环上界、
  按键入参范围统一按它推导，不再写死 4）、`SCRATCH_SLOTS`（字符串轮转缓冲容量与掩码
  同源，配 2 的幂断言）；`TactApp` 末尾新增 `chartWidget()` 钩子（`K_CHART` 进入哪一屏
  由应用决定，缺省/越界落第 0 屏，字段数断言 23→24）。默认配置下行为与像素完全不变。

### 自检基线

- 字库空格推进属于视觉修复，改变了冻结脚本与各功能脚本中的带空格文案像素；
  `tools/selftest_capture_latest.txt` 已在 ESP32-C3（COM4）实机重跑刷新，脚本本身未改。
- 实机自检全部逻辑段通过（`ACC/SET/FAULT/GROUP/ACT/FNUM` 等均 OK，无 FAIL）；
  新基线：`ALL:34747C1B`、`TAIL:68B42F59`、`FALL:3B0360B0`、`WALL:F250EA8C`、
  `TALL:A86B9C6F`、`DALL:7BBEEF2C`、`AALL:16A41E48`、`RALL:E734AE73`。
- `FNUM` 段新增 `badOk` 断言（仍复用原输出行格式），验证 `fnum` int16 域保护。

## 1.1.0（相对 1.0.0）

库版本 `1.0.0 → 1.1.0`（`lib/TactUI`、`lib/TactUI_Arduino` 同步）。这一版把内核
从 demo 里真正抽出来，补齐了“给别人当通用库用”所缺的接口、健壮性与确定性自检。

### 新增控件与接口

- **控件**：展开式分组 `K_ACC`、复选行 `K_CHECK`、单选组 `K_RADIO`（圆环面、
  组内互斥、父行报第几项）、定点小数行 `fnum()`（沿用整数样式，多一个小数点与步进）。
- **值访问器**：统一 `value()` / `setValue()`，新增 `hasValue()`；单选组支持语义值；
  批量写 `put()` / `user()` 与复选组位图 `bits()` / `setBits()`。
- **写回与反馈**：`setOn()` / `setIndex()` / `restoreDone()`；新增 `groupClosed` 钩子
  （退出组时反馈，单选/复选不再在切换瞬间回调）；动作行 `K_ACT`。
- **模型故障位** `modelFault()`：池满、空槽、越界等不再静默失败或重启，置位可查。
- **健壮性**：内容接缝的每个钩子都允许留空（缺省不崩）；接数组重载让编译器数长度；
  空槽、空层、重复 init 都有兜底。

### 行为与视觉

- 弹簧手感统一：位移轻微回弹、数值面板放大居中不再“顿”、符号位弹簧与个位同档；
  大号读数小数点改半格。
- toast 首次弹出不再从 0 宽度张开；展开组开合与滚动同帧、整块直边揭示。
- 动画引擎与 LUMEN 参考实现不同：本库为标准质量-弹簧-阻尼模型 + 固定子步。

### 工程与发布

- `src/` 拆分：`main.cpp` 35 行，脚本、探针、内容、入口各归各位；自检代码在正式固件
  里完全不编译（空 TU，符号表可验证）。
- 确定性自检：6 段脚本化按键 + 逐帧 FNV-1a 哈希，基线 554 行；`selftest` 与
  `esp32c3` 两个 env 分离。
- MIT 协议发布（LICENSE 取自官方模板）；README 补截图、目录与边界说明。

### 从 1.0.0 迁移

- **版本号**：库版本升到 1.1.0；依赖处若锁定版本需同步。
- **回调时机变了**：单选/复选改为**退出组时**经 `groupClosed` 反馈，原来在切换瞬间
  触发的通知需迁移到该钩子。
- **取值改用访问器**：直接读写项字段的代码应改用 `value()` / `setValue()`；
  存档恢复用 `hasValue()` 过滤，避免写出垃圾条目。
- **新增钩子是可选的**：`groupClosed`、`motion` 等均可留空，老代码不接也照常工作。
- **故障排查**：遇到“点了没反应/整树变一行”，先查 `modelFault()` 对应位，多半是
  静态池容量不够，去加 `CAP_*`，不是按键问题。
