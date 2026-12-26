# TactUI - 128x64 OLED 小屏 UI 库

**⚠AI Slop警告**

一个适用于 128×64 单色 OLED 的弹簧动效 UI 引擎：硬件无关内核 + ESP32-C3/SSD1306 平台层，内置确定性 FNV-1a 像素基线自检、便于Agent验证画面一致性。

动画全部是二阶弹簧按真实 `dt` 的积分，不是时间轴；内核不读时钟、不碰外设、不用堆，同一份按键脚本必然产出逐字节相同的帧 —— 所以**画面改动能用哈希验收**，人和 agent 都能自动回归。

<p align="center">
  <img src="docs/screenshots/home.png" width="31%">
  <img src="docs/screenshots/icons.png" width="31%">
  <img src="docs/screenshots/list.png" width="31%"><br>
  <img src="docs/screenshots/panel.png" width="31%">
  <img src="docs/screenshots/radio.png" width="31%">
  <img src="docs/screenshots/widget.png" width="31%">
</p>

<p align="center"><sub>主页 / 图标页 / 列表 / 数值面板 / 单选展开 / 纯显示小组件。这些帧由 PC 端验证器渲染，与实机输出逐字节一致。</sub></p>

工程分三层：

| 层 | 目录 | 职责 |
| --- | --- | --- |
| UI 内核 | `lib/TactUI` | 硬件无关：弹簧、像素原语、卡片/toast、导航、转场、模型构造器 |
| 平台层 | `lib/TactUI_Arduino` | ESP32-C3 适配：按键消抖、SSD1306 异步刷屏、`tact::` 便捷 API |
| 应用内容 | `src/demo_app.cpp` | 菜单树、图标画笔、主页/曲线页、采样数据、对话框/加载框内容 |

```
.
├─ lib/TactUI/              内核：不 include 任何 Arduino 头
│  ├─ src/tact_ui.h         对外 API（tact_ui_init/update/draw/present、tact:: 构造器）
│  ├─ src/tact_view.h       公共门面（tact::textWidth/page/idleReset、loadTitle/loadWidth、setSleepTiming 等）
│  ├─ src/tact_app.h        内容接缝 TactApp（函数指针表）
│  ├─ src/tact_model.h      菜单模型 Item + 构造器（sw/check/num/fnum/opts/group/acc/radio…）
│  ├─ src/tact_config.h     容量常量 CAP_*（编译期 static_assert 卡住）
│  ├─ src/font5x7.h         ASCII 5×7 基础字库（A-Z 0-9 - . : > / ?）
│  ├─ src/font_cjk.h        BMP 中文/全角补字库（精品點陣體9×9，OFL 1.1）
│  └─ src/tact_*.cpp        弹簧 / 画布 / 卡片 / 导航 / 面板 / 转场 / 状态
├─ lib/TactUI_Arduino/      平台层：SSD1306（Wire 1MHz）+ 按键 + 异步刷屏 worker
├─ src/main.cpp             入口：setup() 起平台层，loop() 交给平台层
├─ src/demo_app.cpp         应用内容：菜单树、图标、主页、展板、对话框
├─ src/demo_probe.*         自检探针：回调计数 / 只建不上屏的测试项 / 脚本导出面
├─ src/selftest.*           自检脚本（~1000 行，仅 -DTACT_SELFTEST=1 编译）
├─ tools/capture_selftest.py  串口抓取自检输出
├─ tools/selftest_capture_latest.txt  当前像素基线
├─ tools/gen_font_cjk.py    从 BDF（支持 .gz）重新生成 font_cjk.h
├─ boutique-bitmap--BoutiqueBitmap9x9_1-92-10px.bdf.gz  补字库源文件（精品點陣體9×9，OFL 1.1）
├─ OFL.txt                  补字库授权全文
├─ docs/screenshots/        README 用的渲染帧
├─ USAGE.md                 使用手册：快速开始 / 菜单模型 / 接缝 / 通知 / 移植
├─ CHANGELOG.md             每条改动的“哪几段像素变了、为什么”
└─ platformio.ini           两个 env：esp32c3（正式）/ selftest（确定性自检）
```

当前接口版本 `TACT_UI_VERSION = "1.2.0"`（两个库目录的 `library.json` 与之同步）。

内核只操作内部帧缓冲（每像素 1 字节），按外部传入的 `dt` 积分动画；不读墙上时钟、不碰外设、不用堆。应用通过 `const TactApp TACT_APP` 函数表向引擎提供内容——换项目只替换 `demo_app.cpp`，引擎不动。

- **用法 / 集成**：见 [USAGE.md](USAGE.md)（快速开始、硬件配置、自定义输入、菜单模型、内容接缝、多屏小组件、通知、移植契约）。

## 快速开始

```bash
git clone https://github.com/DyingSlacker/TactUI.git
cd TactUI
pio run -e esp32c3                                      # 编译
pio run -e esp32c3 -t upload --upload-port COM4         # 烧板（端口按自己的改）
```

没有 `pio` 命令行就用 VS Code 的 PlatformIO 插件（Build / Upload）。`platformio.ini` 里的 `board_build.flash_mode = dio` 是硬要求：这块板的 Flash 不支持 QIO，默认值会在启动时卡在 `partition 0 invalid magic number`。

改内容只碰 `src/demo_app.cpp`：

```cpp
// src/demo_app.cpp —— 菜单树、图标、页面内容都在这里；引擎与平台层不动
static void buildModel()
{
  static Item *list[3];                                  // 必须是 static：树要活到运行期
  list[0] = tact::num("BRIGHTNESS", 80, 0, 100, 5);      // 步进/进度条/夹取都按这份域走
  list[1] = tact::fnum("GAMMA", 18, 8, 25, 1, 1);        // 屏上 1.8，value() 返回 18
  list[2] = tact::sw("LOG", false);
  g_root[0] = tact::group("DISPLAY", list, 3);           // 根表是图标格；其余格也要填
  // ...
}

constexpr TactApp makeApp()
{
  TactApp a{};
  a.buildModel = buildModel;   // 具名赋值：两个同类型钩子按位置写反了编译器不会响
  // 其余钩子可留空（引擎逐处判空并走缺省，见 USAGE §5）
  return a;
}
const TactApp TACT_APP = makeApp();
```

跑一遍像素自检（需要 `pip install pyserial`）：

```bash
pio run -e selftest -t upload --upload-port COM4
python tools/capture_selftest.py -p COM4
git diff --stat tools/selftest_capture_latest.txt    # 空 = 与基线逐字节一致
```

## 设计哲学

### 1. 像素结果可验收

内核不读时钟，固定 `dt` + 固定按键脚本必然产生逐字节相同的帧缓冲。冻结脚本（`src/selftest.cpp` 的 `runSelftest()`）在每次修改后重新跑，`ALL/TAIL` 与全部段落哈希构成回归门；任何意外差异都能定位到具体段落。

### 2. 内核与硬件、内容彻底解耦

- 内核不知道 I2C、GPIO、Arduino；平台层只负责“输入注入 + 送屏”。
- 内核也不知道“显示什么”：菜单树、图标、页面内容都经 `TactApp` 接缝从应用侧读取。接缝的间接调用只在帧级（每帧数次、每图标一次），不在像素级热点，fps 不受影响。
- 这带来两个直接好处：换硬件只重写平台层；换产品只重写应用内容文件。

### 3. 动画是弹簧的积分，不是时间轴

每个运动量是一个二阶弹簧（位置/速度 + `response`/`damping`），按真实 `dt` 做 8 个子步积分；弹簧系数按参数缓存，静止弹簧提前返回。没有固定节拍的时间轴，采样越密动画越平滑，不会因为刷新错拍而顿挫。`dt` 截断到 `[0, 33ms]`，限制单帧积分步长并保证确定性。

### 4. 手感常量少而可解释

所有手感集中在 `tact_state.cpp` 与弹簧构造点，命名即语义（`response` 越小越快）：

| 常量 | 值 | 用途 |
| --- | --- | --- |
| `FAST` / `MOVE` / `SLOW` | `.18 / .26 / .40` | 快速反馈 / 常规位移 / 缓慢跟随 |
| `POP` / `BOUNCY` / `SOFT` | `.55 / .68 / .76` | 阻尼预设：弹 / 轻弹 / 软 |
| `SCROLL_RESP` / `SCROLL_DAMP` | `.28 / .55` | 列表滚动（越过终点约 2px 再收回） |
| 层间滑动 `nestRows` | 响应 `.24/.27/.30/.34`、阻尼 `.74` | 逐行拖尾，过冲 3~4px |
| 缩放进 / 出 | `.32/.9` / `.36/.62` | 进入几乎不过冲，退回带回弹 |
| toast 展开 / 填充 | `.32/.68`；关闭 `.12/.9` | 展开有弹性，关闭加速让白底先回填 |
| `SHADOW` | `2` | 浮窗卡片右下投影错位 |

调参原则：反馈位移 1~3px 就够，过冲量以“看得见但不喧宾夺主”为准；每条改动用自检哈希验证影响了哪些段，历史见 git log。

### 5. 整数像素收敛与 XOR 安全

浮点只用于推进动画，落地一律取整：

- 浮窗卡片的目标矩形先 `JR` 取整再交给弹簧，避免收尾时亚像素残差在相邻像素间回跳。
- 图标画笔与卡片内容用 XOR（mode 2）叠加，段表必须互不重叠，否则会互相抵消。
- 淡入淡出用 density + Bayer 阈值，保证像素数按比例增减而不是整块闪现。

### 6. 确定、静态、无堆

- 全部静态分配：帧缓冲、模型池、弹簧注册表、缩放掩码都是固定数组，容量用 `CAP_*` 常量 + `static_assert` 在编译期卡住。
- 设置只有一份真相：值住在 `Item` 上，控件只引用它。读写走同一对 `value/setValue`，没有第二份状态，也就不需要 `blockSignals` 那种回声抑制。
- 不读随机数：烟花图标的粒子也是笔划进度的纯函数。
- 稳态循环零堆分配；平台层只在 `setup()` 创建一次 FreeRTOS 对象。

### 7. 渲染与 I/O 解耦

主循环只负责 update/draw/present，刷屏交给独立 worker：3 缓冲异步流水线 + 背压（宁可本帧慢一点也不丢帧）+ 脏页 `memcmp` + 失败快照重发。主循环不被 I2C 阻塞，默认全速（仅 `vTaskDelay(1)` 让出 CPU）；可选锁帧（`Config::frameLockEnabled/frameLockFps` 或 `tact::setFrameLock()`）把 update/draw/present 节流到目标帧率，`dt` 仍取真实时间，动画轨迹不变；显示链路失败时运行时降级为同步刷屏，而不是崩溃。

### 8. 有意的像素改动必须留痕

纯重构要求 `ALL` + 全部 `SEG` + `TAIL` 逐项一致；功能/视觉改动须同步更新基线并记录原因。基线值不接受“只更新 ALL”。

### 9. 扩展点：加东西不用改引擎

库的价值一半在“能做什么”，另一半在“加新的要改多少代码”。下面这些都不碰内核：

| 想做的 | 怎么加 |
| --- | --- |
| 按 OK 执行我的函数 | `tact::action("NAME", fn)` 挂一行（`K_ACT`）；不想逐行挂函数就只填 `TactApp.onAct` 一处集中分派 |
| 行标题随状态变（`WIFI: <SSID>`） | 填 `TactApp.rowLabel(it)`：返回动态字符串，`nullptr` 回退 `Item::n`；不复制、不改模型 |
| 动作/信息行右侧显示 `BUSY/OK/FAIL` | 填 `TactApp.rowValue(it)`：只对 `K_ACT`/`K_INFO` 行生效，右对齐替代 `>` |
| 右对齐/居中别按字数硬编码 x | `tact::textWidth(s, k)`（与 `text()` 同口径，含 9×9 中文补字库）；`tact::page()` 读当前页面；`autoSleep()` 返回 `false` 拦截应用忙、完事 `tact::idleReset()`；变暗/熄屏阈值编译默认见 `TACT_DIM_SEC/SLEEP_SEC`，运行期用 `tact::setSleepTiming()` 改、`dimSec()/sleepSec()` 读 |
| SYNC 加载框标题很长/动态 | `K_SYNC` 项名或 `rowLabel` 就是标题；窗口按 `textWidth` 自适应（56..128 居中），`loadContent` 用 `tact::loadTitle()` / `tact::loadWidth()` 排版，内容 XOR（mode 2）叠在白→黑填充上 |
| 0..30 的音量、0..999 的阈值 | `tact::num("X", v, min, max, step)` —— 步进、进度条归一、夹取全按这一份域走 |
| 带小数的值（24.6℃、-0.05 偏移） | `tact::fnum("X", 246, 200, 300, 10, 1)` —— 同一个 kind，值按 10^dec 放大：屏上 24.6，`value()` 返回 246。样式/面板/存档全复用整数那套 |
| 5 项以上的选项滚轮 | `tact::opts("NAME", list)`，项数由数组长度推出来（要动态长度再用 `opts(n, list, cnt)`） |
| 复选组落盘/恢复 | `tact::bits(g)` / `tact::setBits(g, b)`（数量相同、组合不同也分得清） |
| 整棵树批量落盘 | 遍历时先问 `tact::hasValue(it)`：分组/动作行没有值（存下去只是 `key=0` 的垃圾），单选子项的值是“它是哪个选项”不是状态（照写会把组切到最后一个） |
| 新的菜单页 | 只写 `src/demo_app.cpp` 一份内容文件，引擎与平台层不动 |

**布局约束只剩一条**：展开组的子项（`acc()` 的 kids）必须紧跟父项排在同一个
`items` 数组里（行位置按“父项下标 +1”算）。`tact::put()` 代管它，摆错了
`tact::modelFault()` 会返回 `MF_ADJACENT`（每次 `tact_ui_init` 末尾自动校验）。

**写错不会重启**：数组少填一格（`nullptr`）会被填成一行按了没事的空白行
（按下也不惊动 `TactApp.onAct`）、展开组漏初始化的子项会被顶成空复选行、
`group(..., 0)` 这种空分组按下没反应而不是掉进一个零行的列表，
三者各留一个故障位（`512` / `8` / `8`）。
数组少填一格是最常见的误用，而在绘制端它是每行一次空解引用——在 ESP32 上
就是一次重启，日志里只有 backtrace。

**少接一个钩子也不会重启**：`TactApp` 里每个字段都可以留空，引擎逐处判空并走
缺省（内容留黑、事件丢掉、速度 50、对比度 100……完整表见 USAGE §5）；只有
`buildModel` 缺了会置 `MF_HOOK` 让你查得到。填表用**具名赋值**
（`constexpr makeApp()` 里 `a.changed = ...`），不要用按位置的列表——两个同类型
钩子写反编译器是不会响的。

## 硬件

| 项 | 配置 |
| --- | --- |
| 主控 | ESP32-C3-DevKitM-1，160 MHz（无硬件 FPU） |
| 屏幕 | SSD1306 128×64，I2C 地址 0x3C |
| I2C | SDA=GPIO8，SCL=GPIO9，**1 MHz** |
| 按键 | UP=GPIO3 / DOWN=GPIO4 / OK=GPIO5 / BACK=GPIO6，低电平有效 + 内部上拉 |

GPIO8/9 是 strapping 引脚：上电/复位瞬间不要按住按键，否则进不了正常启动模式。

## 构建 / 烧录

使用 PlatformIO：

```powershell
pio run -e esp32c3                                   # 正式固件
pio run -e esp32c3 -t upload --upload-port COM4

pio run -e selftest                                  # 确定性自检固件（TACT_SELFTEST=1）
pio run -e selftest -t upload --upload-port COM4
python tools/capture_selftest.py -p COM4             # 采集后与基线比对
```

`selftest` 与 `esp32c3` 的差别只有 `-DTACT_SELFTEST=1 -DTACT_CJK_FONT=0`：菜单树冻结成 6 项、跑脚本化按键序列、每段输出 FNV-1a 哈希。正式固件里自检代码整段被 `#if` 掉；自检环境关掉补字库以保持冻结的 ASCII 基线（`esp32c3` 默认 `-DTACT_CJK_FONT=1`）。

## 工具

| 文件 | 作用 |
| --- | --- |
| `tools/capture_selftest.py` | 串口抓取自检输出：复位后最多等 120 s，收到 `ACT:`（最后一段）即停。`-p/--port` 指定串口（缺省取 `TACT_PORT`，再缺省 `COM4`），`-o/--out` 指定输出（缺省写脚本同目录的 `selftest_capture_latest.txt`） |
| `tools/selftest_capture_latest.txt` | 当前基线：主脚本 + 九个功能脚本（NEST/SWITCH/WIDGET/TOAST/DIALOG/ACC/RADIO/SET+FAULT/TOASTW/GROUP/ACT）的全部 `SEG/ALL/TAIL` 与证据行。回归时直接与此文件比对 |
| `tools/gen_font_cjk.py` | 从 [BoutiqueBitmap9x9](https://github.com/scott0107000/BoutiqueBitmap9x9)（精品點陣體9×9 v1.92）的 BDF（支持 `.gz`）重新生成 `lib/TactUI/src/font_cjk.h`：只收完整落入 9×9 屏幕格的非 ASCII BMP 字形（12129 个：CJK 统一 10481 / 扩展A 57 / 标点 41 / 全半角 152 / 假名 168 / 符号 377 / 希腊与西里尔 97 / 谚文 4 / 拉丁扩展等 752），跳过 371 个（降部/超宽/零宽等），按码点升序存放供二分查找；脚本会校验 `tact_config.h` 的 `TACT_CJK_CELL_W/H`、`TACT_CJK_FULL_ADV` 与自身常量一致。用法 `python tools/gen_font_cjk.py <bdf> [-o font_cjk.h]` |

规则写在 [CHANGELOG.md](CHANGELOG.md) 开头：纯重构要求 `ALL` + 全部 `SEG` + `TAIL` 逐项一致；功能/视觉改动必须记录“哪几段变了、为什么”并更新基线。基线值不接受“只更新 ALL”。

## 边界与限制

- **屏幕固定 128×64 单色**：绘制原语、裁剪、页面布局都按这个尺寸写死；换分辨率要改 `tact_canvas.cpp` 的边界与各页面布局。
- **字库**：ASCII 仍是 5×7 点阵的 42 个字符（`font5x7.h`：`A-Z 0-9 - . : > / ?`），缺字按 6·k 推进不落墨；启用补字库时空格收紧到 3·k（缺字仍 6·k，关闭时保持 6·k），小写 `a-z` 借大写字形绘制（混排标签如 `WiFi 无线` 不再留空档），关闭时维持旧行为；非 ASCII 由补字库 `font_cjk.h` 提供（精品點陣體9×9，9×9 格、12129 个 BMP 字形：CJK 统一 10481 / 扩展A 57 / 标点 41 / 全半角 152 / 假名 168 / 符号 377 / 希腊与西里尔 97 / 谚文 4 / 拉丁扩展等 752），`text()`/`width()` 按 UTF-8 解码、字形推进取 BDF `DWIDTH`（全角 10、半角 5，净宽 9/4），补字整体上移 1px·k（9×9 与 5×7 底对齐时视觉偏低），缺字或关闭补字库时按全角 10·k 占位不落墨（表内含 U+FFFD，截断的 UTF-8 序列会画替换符）。编译开关 `TACT_CJK_FONT`（默认 1；`-DTACT_CJK_FONT=0` 时整张字形表与查表/绘制分支都不编译，`firmware.bin` 670304 B → 约 401 KB，省约 269 KB；非 ASCII 只占位不落墨）。仅覆盖 BMP，emoji 等 4 字节码点按缺字处理。绘制直写帧缓冲、整段垂直裁剪早退，查表带 128 槽 RAM 缓存（详 CHANGELOG 掉帧修复）；字表较大，放不下时优先考虑 `TACT_CJK_FONT=0`，暂未拆到独立分区。
- **数值面板最多 5 个槽位**（`CAP_NUM_SLOTS`）：`fnum` 的显示串必须放得进（`dec=2` 时上限 `99.99`），放不进会在构造期退回整数模式并置故障位。
- **静态池有上限**：`CAP_ITEMS=80` / `CAP_LEAVES=64` / `CAP_SWITCH_SPRINGS=56` / `CAP_SPRINGS=128` / `CAP_OPTS=12`（启用补字库时为 demo 留出的余量；关闭时实际用量回到 52/40/30/98）。池满不崩，但会置 `tact::modelFault()` 的对应位（例如 `MF_SPRINGS=2048`），**看到故障位就去加容量，别去查按键**。
- **无抗锯齿**：1bpp，灰阶靠 Bayer 抖动（`density`）；形状边缘只能靠多倍字号和取整策略处理。
- **实机只在 ESP32-C3 + SSD1306 上验证过**；内核本身与平台无关，其他 MCU 需重写 `lib/TactUI_Arduino` 那一层。

## 致谢

交互与视觉设计参考了 puxel、lilt（均为 MIT）；SSD1306 脏页刷屏方案参考了 LUMEN
（AGPL-3.0）——仅借鉴硬件分页刷屏思路，核心控件与动画引擎为独立实现。
感谢各位开发者的无私奉献。

- puxel：https://github.com/lumpenspace/puxel
- lilt：https://github.com/chhongzh/lilt
- LUMEN：https://github.com/Xulijun180/LUMEN
- BoutiqueBitmap9x9（精品點陣體9×9 v1.92，© 2020-2022《字言字語》Cen-cyun, Liu.
  Luke Liu.）：https://github.com/scott0107000/BoutiqueBitmap9x9 —— 补字库字形来源；
  源字形含 M+ BITMAP FONTS（© 2002-2004 COZ）与 ベストテン BestTen-DOT。SIL Open
  Font License 1.1（Reserved Font Name 'BoutiqueBitmap' / 精品點陣體 / 精品点阵体），
  授权全文见 [OFL.txt](OFL.txt)。
