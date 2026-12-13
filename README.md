# TactUI - 128x64 OLED 小屏 UI 库

一个适用于 128×64 单色 OLED 的弹簧动效 UI 引擎：硬件无关内核 + ESP32-C3/SSD1306 平台层，内置确定性 FNV-1a 像素基线自检、便于Agent验证画面一致性。

**⚠AI Slop警告**

工程分三层：

| 层 | 目录 | 职责 |
| --- | --- | --- |
| UI 内核 | `lib/TactUI` | 硬件无关：弹簧、像素原语、卡片/toast、导航、转场、模型构造器 |
| 平台层 | `lib/TactUI_Arduino` | ESP32-C3 适配：按键消抖、SSD1306 异步刷屏、`tact::` 便捷 API |
| 应用内容 | `src/demo_app.cpp` | 菜单树、图标画笔、主页/曲线页、采样数据、对话框/加载框内容 |

内核只操作内部帧缓冲（每像素 1 字节），按外部传入的 `dt` 积分动画；不读墙上时钟、不碰外设、不用堆。应用通过 `const TactApp TACT_APP` 函数表向引擎提供内容——换项目只替换 `demo_app.cpp`，引擎不动。

- **用法 / 集成**：见 [USAGE.md](USAGE.md)（快速开始、硬件配置、自定义输入、菜单模型、内容接缝、多屏小组件、通知、移植契约）。

## 设计哲学

### 1. 像素结果可验收

内核不读时钟，固定 `dt` + 固定按键脚本必然产生逐字节相同的帧缓冲。冻结脚本（`runSelftest()`）在每次修改后重新跑，`ALL/TAIL` 与全部段落哈希构成回归门；任何意外差异都能定位到具体段落。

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

调参原则：反馈位移 1~3px 就够，过冲量以“看得见但不喧宾夺主”为准；每一条改动都写进 CHANGELOG 并用哈希验证影响了哪些段。

### 5. 整数像素收敛与 XOR 安全

浮点只用于推进动画，落地一律取整：

- 浮窗卡片的目标矩形先 `JR` 取整再交给弹簧，避免收尾时亚像素残差在相邻像素间回跳。
- 图标画笔与卡片内容用 XOR（mode 2）叠加，段表必须互不重叠，否则会互相抵消（详见 CHANGELOG）。
- 淡入淡出用 density + Bayer 阈值，保证像素数按比例增减而不是整块闪现。

### 6. 确定、静态、无堆

- 全部静态分配：帧缓冲、模型池、弹簧注册表、缩放掩码都是固定数组，容量用 `CAP_*` 常量 + `static_assert` 在编译期卡住。
- 设置只有一份真相：值住在 `Item` 上，控件只引用它。读写走同一对 `value/setValue`，没有第二份状态，也就不需要 `blockSignals` 那种回声抑制。
- 不读随机数：烟花图标的粒子也是笔划进度的纯函数。
- 稳态循环零堆分配；平台层只在 `setup()` 创建一次 FreeRTOS 对象。

### 7. 渲染与 I/O 解耦

主循环只负责 update/draw/present，刷屏交给独立 worker：3 缓冲异步流水线 + 背压（宁可本帧慢一点也不丢帧）+ 脏页 `memcmp` + 失败快照重发。主循环不被 I2C 阻塞，默认全速（仅 `vTaskDelay(1)` 让出 CPU）；可选锁帧（`Config::frameLockEnabled/frameLockFps` 或 `tact::setFrameLock()`）把 update/draw/present 节流到目标帧率，`dt` 仍取真实时间，动画轨迹不变；显示链路失败时运行时降级为同步刷屏，而不是崩溃。

### 8. 有意的像素改动必须留痕

纯重构要求 `ALL` + 全部 `SEG` + `TAIL` 逐项一致；功能/视觉改动必须记录“哪几段变了、为什么”，同步更新本节基线并追加 CHANGELOG。基线值不接受“只更新 ALL”。

### 9. 扩展点：加东西不用改引擎

库的价值一半在“能做什么”，另一半在“加新的要改多少代码”。下面这些都不碰内核：

| 想做的 | 怎么加 |
| --- | --- |
| 按 OK 执行我的函数 | `tact::action("NAME", fn)` 挂一行（`K_ACT`）；不想逐行挂函数就只填 `TactApp.onAct` 一处集中分派 |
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

使用 PlatformIO 环境：

```powershell
& platformio run
& platformio run -t upload --upload-port COM4 -e esp32c3
```

## 工具

tools目录下有配套自检程序，便于Agent自动检测UI与动画变化。

| 文件 | 作用 |
| --- | --- |
| `capture_selftest.py` | 串口抓取自检输出：拉低 EN 复位、最多等 120 s，收到 `ACT:`（最后一段）后停止，默认写入脚本同目录的 `selftest_capture_latest.txt`；`-p/--port` 指定串口（缺省取 `TACT_PORT`，再缺省 `COM4`），`-o/--out` 指定输出路径 |
| `selftest_baseline.txt` | 库拆分前的冻结基线（原始单文件引擎），零差异比对的起点 |
| `selftest_capture.txt` | 内核/平台层拆分完成后的抓取；与 baseline 的 33 个哈希逐字节一致 |
| `selftest_capture_B.txt` | 内容反转（菜单/图标/页面迁入 `src/demo_app.cpp`、经 `TactApp` 读取）后的抓取；除恢复 `K_TIME` 默认时间 7:30 外与上一阶段一致 |
| `selftest_capture_C.txt` | 便捷 API 收口（`tact::setInput`、`tact::` 构造器等）后的抓取；与 `_B` 逐字节相同 |
| `selftest_capture_latest.txt` | 当前基线：主脚本 + 九个功能脚本（NEST/SWITCH/WIDGET/TOAST/DIALOG/ACC/RADIO/SET+FAULT/TOASTW/GROUP/ACT）的全部 `SEG/ALL/TAIL` 与证据行，回归时直接与此文件比对 |

抓取流程：以 `-DTACT_SELFTEST=1` 编译烧录后运行
`python tools/capture_selftest.py -p COM4`，再逐段对照 `selftest_capture_latest.txt`。

## 致谢

本项目部分参考了以下仓库的视觉设计/代码，感谢各位开发者的无私奉献：
- puxel：https://github.com/lumpenspace/puxel
- LUMEN：https://github.com/Xulijun180/LUMEN
- lilt：https://github.com/chhongzh/lilt


