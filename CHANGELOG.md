# CHANGELOG

本文件记录**当前版本相对上一个已发布版本**的变更。更早的逐条开发记录见
git 历史（`git log`）。

基线判定规则：纯重构要求 `ALL` + 全部 `SEG` + `TAIL` 逐项一致；功能/视觉改动
须同步更新 `tools/selftest_capture_latest.txt` 并说明原因。基线值不接受“只更新 ALL”。

## 1.2.0（相对 1.1.0）

库版本 `1.1.0 → 1.2.0`（`lib/TactUI`、`lib/TactUI_Arduino` 与 `TACT_UI_VERSION` 同步）。
这一版加入可选中文/多字节补字库（精品點陣體9×9，`TACT_CJK_FONT` 编译开关）及据此重写
的 UTF-8 排版/绘制路径（含掉帧修复），并新增动态行文案/右侧状态钩子与公开只读视图
API；全部是新增能力：不接新钩子、不启用补字库时与 1.1.0 逐像素一致。

### 修复：SYNC 加载框标题溢出与进入转场缺少白→黑填充

- **标题自适应窗口宽度**：加载框不再固定 56px。标题取当前 `K_SYNC` 项文案
  （`labelOf`，`rowLabel` 可动态覆盖），宽度 = `textWidth(标题)+11`（左右各 5px 内边距
  + 行末 1px 格宽），向上取偶数使 `x=64` 整数居中，夹到 `[56,128]`；高度固定 35。
  `LOAD_BOX`/`LOAD_BOX_DONE` 退为基准几何（最小宽度与 y 值），`loadBoxRect()` 算目标。
- 新公开读取 API：`tact_load_title()` / `tact_load_width()`，`tact_view.h` 门面
  `tact::loadTitle()` / `tact::loadWidth()`；demo 的 `loadContent` 改用它们画标题与
  分隔线（spinner 仍沿 x=64 对称），K_SYNC 文案变长时不再溢出被裁。卡片彻底收起
  （或新 toast 接班）后清空 `loadItem`，两者回到未加载态 `""` / 56，不保留旧项指针。
- **进入/退出白→黑抖动填充**：加载框复用 toast 的 `toastMix` 填充（`loadCardContent`），
  从列表卡片切到加载框时与 toast 一样先铺白再碎成点阵退黑，经过显示后反向聚白收拢；
  `K_SYNC` 触发时重置 `toastMix`。`loadContent` 内容全部用 XOR（`mode=2`）叠画；
  回调留空时只画卡片框与填充。自定义 `loadContent` 需同步改为 XOR 绘制。
- 验证：PC `view` 新增 12 项加载框用例（宽度自适应/上限/rowLabel/填充动画/关闭释放），
  共 51 项全 PASS；`selftest` 不触发 `K_SYNC`，554 行冻结基线与改动前逐字节一致
  （`tools/selftest_capture_latest.txt` 未改）；实机探针截帧确认 100px / 70px 加宽框、
  白→黑抖动填充与 BACK 反向聚白；固件 `esp32c3` 670992 B、`selftest` 417120 B。

### 新增：屏幕节能阈值（`tact_config.h` 只作默认值，运行期可调）

- `tact_config.h` 新增 3 个编译期默认值（均 `#ifndef`，可用 build_flags `-D` 覆盖）：
  `TACT_DIM_SEC`（`20.0f` 秒，变暗阈值）、`TACT_SLEEP_SEC`（`40.0f` 秒，熄屏阈值）、
  `TACT_DIM_LUM`（`0.35f`，变暗亮度倍率）。
- 内核实际用的是运行期变量 `dimSec/sleepSec/dimLum`（初值取上述宏，`tact_state.cpp`，
  +12 B RAM），`tact_present()` 的对比度压暗与 `autoSleep()` 自动熄屏判断改读变量；
  `tact_ui_init()` 不重置（属配置而非动画状态），掉电后回到编译期默认。
- 新公开 API（`tact_ui.h` / `tact_view.h`）：
  - `tact_set_sleep_timing(dimSec, sleepSec, lum)` / `tact::setSleepTiming(...)`：
    运行期修改，下一帧生效；`dimSec<=0` 关闭自动变暗，`sleepSec<=0` 关闭自动熄屏，
    `lum` 夹到 `[0,1]`。
  - `tact_dim_sec()` / `tact_sleep_sec()` / `tact_dim_lum()`（`tact::dimSec/sleepSec/dimLum`）
    读回当前值，供设置页回显/存档；持久化由应用自己写 NVS。
- 默认值与原硬编码 `20.f` / `0.35f` / `40.f` 行为完全一致，像素与自检基线不变。
- 文档同步：`USAGE.md` §5“屏幕节能”小节改为编译默认 + 运行期可调并补 API 表；
  `tact_app.h`、`tact_ui.h`、`tact_config.h` 注释同步。

### 修复：中文补字上移 1px、空格收紧到 3px、图标居中与中文测试页复选组

- **中文补字整体上移 1px（随缩放 `k`）**：9×9 字形底边与 5×7 ASCII 平齐时视觉偏低
  1px。`text()` 的补字分支行坐标改用 `cjkY0 = accY0 - step`（1× 上移 1px、2× 上移
  2px…），垂直提前返回的范围同步按上移后的行范围取；ASCII 路径与
  `TACT_CJK_FONT=0` 保持不变。
- **半角空格收紧到 3px（`TACT_CJK_FONT=1`）**：`text()` 中 `' '` 推进 3·k、`width()`
  计 3，替代原 6·k；缺字仍 6·k，关闭补字库时仍 6·k（冻结基线不受影响）。
  `"WiFi 无线"` 宽 49 → 46。
- **demo 第 10 格“中”居中**：前一轮曾给引擎新增 `iconSlotXNow(n)`（槽位 + 翻页
  相机 `menu.x` + 滑入偏移 `pageRows[1]`）并让 `anchorIcons`/`drawIcons`/缩放起点
  统一跟它走，图片里“中”与白块错位其实只是 demo 画笔把 2×“中”画在 `x+3, y+3`
  （偏右下 3px）；引擎改动反而把选中卡片的弹簧目标变成“跟着滑动的页面走”，
  翻页时光标卡片不再是原来独立飞向目标槽位的轨迹，动画手感变了。现已**还原引擎
  三处回静态 `iconSlotX(pick)` 并删除 `iconSlotXNow`**；`drawIcon` 改为
  `text("中", x, y + 2.f, 2.f, 1, 1.f)`（+2 抵消补字 2× 上移 2px，9×9×2 正好占满
  18×18 图标区）。
- **中文测试页“消息提醒”子项构造顺序**：`buildCjkDemo()` 原先先
  `newAcc("消息提醒", cnAlertSub, 5)` 再循环填 `cnAlertSub[i] = newCheck(...)`；
  `newAcc` 只给建组当时看到的 `sub[]` 写 `kidOf/kidIdx`，后填的 5 个复选行没有
  `kidOf`，被列表当成顶层行一直平铺显示（不缩进、收起不隐藏、父行展开后光标
  无处可落、行内 OK 也无法按组统计）。改为先建 5 个子项再 `newAcc`（与
  `buildModel()` 的 ALERTS 同序）；收起只显示 10 个顶层行，展开缩进、2/5→3/5
  计数、BACK 收起后 toast 正常。
- **验证**：PC `cjk_on/cjk_off`（上移 30/55 点、2× 偏移、空格 3px 断言）、
  `view.exe`、`hooks_min/none` 全 PASS；关闭补字库 800 帧哈希 `HASH_IDENTICAL`；
  `count.exe` 71/55/48/116；`selftest` 554 行与改动前冻结基线逐字节一致
  （`tools/selftest_capture_latest.txt` 未变）；`firmware.bin` 670304 B、`selftest`
  416448 B；实机 COM4 导出帧确认“中”居中、翻页卡片恢复原动画、消息提醒复选组
  收起/展开/切换正常、主题配色单选组正常。

### 新增：动态行文案/右侧状态钩子与公开只读视图 API

- **`TactApp` 追加两个只读内容钩子**（`tact_app.h` 末尾，字段数断言 24→26）：
  - `rowLabel(it)`：绘制相位、行焦点卡片测宽与触发提示时调用（每帧每可见行
    至多一两次）；返回 `nullptr` 回退 `Item::n`，
    非空则替换该标题——覆盖列表行（含展开子项）、图标页底栏选中名、面板/展开卡
    标题、对话框标题、开关与 `K_INFO` 的 toast 标题、行焦点卡片测宽（统一走
    `labelOf()`）；不影响 `info` 正文、`opts` 选项、对话框正文。字符串由应用持有，
    引擎不复制、不保留。
  - `rowValue(it)`：只对 `K_ACT` / `K_INFO` 列表行生效（`rowValueOf()` 按 kind
    过滤），非空时右对齐画在 x+121（与 NUM/OPTS 右值同一基线）并替代 `>`，
    普通列表与展开卡/焦点卡路径一致；`nullptr` 维持旧样。
  两者缺省为空指针时与旧版逐像素一致，冻结自检基线不变。
- **公开只读视图 API**（`tact_ui.h` + 新头 `tact_view.h`，由 `tact.h` 引入）：
  - `tact_text_width(s, k)` / `tact::textWidth(s, k=1.f)`：与 `text()`/`width()`
    同口径（UTF-8 解码、ASCII 6·k、9×9 补字 `DWIDTH`、末尾减 1 格、空串/NULL=0），
    供应用回调做右对齐/居中，不必 include `tact_internal.h`。
  - `tact_page()` / `tact::page()`：稳定枚举 `TactPage`（BOOT/HOME/CHART/ICONS/
    LIST/PANEL/DIALOG/TIME/SLEEP，映射内部 `Screen`），供按页面暂停采样/按需刷新。
  - `tact_idle_reset()` / `tact::idleReset()`：清零菜单按键空闲计时。
- **`autoSleep()` 语义写清**：它本来就是“空闲超 40 s 后每帧询问允许睡眠吗”的
  谓词，应用忙（长按 PTT 等）返回 `false` 即可，无需新增 `busy()` 钩子；`idle`
  只在菜单按键/初始化时清零，应用活动结束需要重新计时用 `idleReset()`。
  `tact_app.h` 注释、USAGE §5/§8 同步说明。
- **验证**：PC 新增 `native-check/entry_view.cpp`（`build_view.bat` → `view.exe`，
  26 项全 PASS）：textWidth 空/ASCII/中文/缩放与内部一致、page 随 BOOT→HOME→
  ICONS→LIST、rowLabel 回退与逐像素替换、rowValue 仅 ACT/INFO 且替代 `>` 逐像素
  匹配、其它 kind 忽略、idleReset；原 `cjk_on/cjk_off` 全 PASS、`hooks_min/none`
  全 PASS；关闭补字库 800 帧哈希与改前 `HASH_IDENTICAL`；`count.exe` 71/55/48/116。
  固件 `esp32c3` 670272 B（+272 B）、`selftest` 416448 B（+272 B）。实机 COM4：
  `selftest` 采集 554 行与 `tools/selftest_capture_latest.txt` 逐字节一致；烧回
  正式固件后串口 `[TactUI] SSD1306 @0x3C I2C=1000000 Hz` / `[TactUI] ready`。

### 新增：可选中文补字库（`TACT_CJK_FONT`）

- **补字库** `lib/TactUI/src/font_cjk.h`：字形来自精品點陣體9×9（BoutiqueBitmap9x9
  v1.92，© 2020-2022《字言字語》Cen-cyun, Liu. Luke Liu.，SIL OFL 1.1 保留字体名
  `BoutiqueBitmap` / 精品點陣體 / 精品点阵体，`OFL.txt`；源字体含 M+ BITMAP FONTS
  与 ベストテン），按 9 列 × 9 行屏幕格收入 12129 个非 ASCII BMP 字形（CJK 统一
  10481 / 扩展A 57 / 全角半角 152 / 标点 41 / 假名 168 / 符号 377 / 希腊与西里尔 97 /
  谚文 4 / 拉丁扩展等 752），跳过 371 个装不进 9×9 格的字形
  （降部 y≤-3、超宽/零宽等）。每行 1 个 `uint16_t`（9 列需 9 位），表项 22 字节，
  按码点升序二分查找（带 128 槽 RAM 缓存）。ASCII 仍走原 `font5x7.h`，逐字符推进
  与像素不变。源 BDF（`.gz`）与生成脚本 `tools/gen_font_cjk.py` 同步更新。
- **`tact_canvas.cpp`**：`text()` / `width()` 改为 UTF-8 逐码点解码；补字按 BDF
  `DWIDTH` 推进（全角 10·k、半角 5·k；9×9 表内含 U+FFFD 39 点，截断序列会画替换符），
  非法字节按单字节处理，不越界。`width()` 同口径累计后再减末尾 1 格；缺字/关闭补字库
  时多字节字符按全角 10·k 占位（`TACT_CJK_CELL_W/H`、`TACT_CJK_FULL_ADV` 在
  `tact_config.h`，生成脚本会校验一致）。
- **中英混排修复**：`TACT_CJK_FONT=1` 时 ASCII 小写 `a-z` 在 5×7 字库查不到字形就
  退到大写 `A-Z` 同形绘制（如 `WiFi 无线` 原先显示成 `W F  无线`，两个 `i` 留空档）；
  推进仍是 6·k，`width()` 不变。`TACT_CJK_FONT=0` 时仍保持旧行为“小写缺字不落墨”。
- **进中文测试页掉帧修复（实测 `tact_draw`）**：根因是每个字形亮点都调一次
  `rect()`，而 `rect()` 每次要做 4 次软浮点取整（`JR`，单次实测 5.7µs）；9×9 汉字
  每字 30+ 个亮点，一屏 14 个字稳态 draw 6.7ms，进页缩放时 10 行全画 12–18ms/帧
  （探针均值 12.7ms，超出 70fps 的 14.3ms 预算 → 掉帧）。修复：
  1) `text()` 改用 `TextCtx` + `textSpan()` 直接写帧缓冲：一次取裁剪/位移/密度
     （Bayer 掩码也只算一次），亮点坐标直接整数比较写入，不再逐点走 `rect()`；
  2) `text()` 开头按整段文字高度做垂直裁剪早退，屏外行不解码、不查表；
  3) `wideGlyph()` 加 128 槽直接映射 RAM 缓存（命中也缓存未找到的码点），
     消除每帧几十个汉字在 flash 表上的 14 次依赖式随机读。
  实机探针（ESP32-C3 160MHz，含 update/draw 分开计时）：中文组稳态 draw
  6.7ms → 约 1.5ms（1246–1469µs），进页缩放 12.7ms（峰值 12–18ms）→ 7.25ms（峰值），
  列表下移 6.8ms → 1.5ms；ASCII 组稳态 4.7ms → 1.1ms（与改前逐像素一致，800 帧
  哈希 `HASH_IDENTICAL`）。
- **`tact_card.cpp`**：toast/通知文案截断改为按 UTF-8 码点边界（`copyUtf8`），
  不再截半个汉字；纯 ASCII 行为与旧 `strncpy` 一致。
- **编译开关**：`tact_config.h` 新增 `TACT_CJK_FONT`（默认 1）。`platformio.ini`
  的 `esp32c3` 显式 `-DTACT_CJK_FONT=1`，`selftest` 追加 `-DTACT_CJK_FONT=0` 保持
  ASCII 冻结基线。设为 0 时整张字形表与查表/绘制分支都不编译（实测 `firmware.bin`
  670000 B → 约 401 KB，差约 269 KB）；非 ASCII 仍占一个全角 10·k 格但不落墨。
- **demo 中文排版测试菜单**：`src/demo_app.cpp` 在 `TACT_CJK_FONT=1` 时于根图标第
  10 格新增“中文测试”组（10 行 / 展开后 18 项）：WiFi 开关、屏幕亮度、温度偏移
  fnum、USB 模式 opts、定时关机 time、主题配色单选组、消息提醒复选组、版本信息
  K_INFO、确认重启对话框、提示音动作行，覆盖中文/ASCII/全角标点混排；`labelKey()`
  对含非 ASCII 的文案按 UTF-8 整字拷贝，`changeText/groupText` 可显示中文组名。
  `ROOT_COUNT` 随开关取 10 / 9（3 页，末页 2 项居中）。关闭时该组不构建、根图标
  仍为原 9 个。
- **容量**：`CAP_ITEMS` 56→80、`CAP_LEAVES` 44→64、`CAP_SWITCH_SPRINGS` 32→56、
  `CAP_SPRINGS` 112→128，`static_assert` 下限同步为实测的 71/55/48/116（关闭补字库
  时实测 52/40/30/98）。`native-check/count.exe` 复测通过。
- **验证**：PC 侧 `native-check/build_cjk.bat`（`cjk_on.exe` / `cjk_off.exe`）覆盖
  9×9 点阵、宽度（全角 10→净宽 9、半角 5→4）、全角逗号、2× 放大、混排、4 字节缺字、
  截断 UTF-8（启用时画 2 个 U+FFFD 共 78 点）、小写回退（`a` 与 `A` 逐像素一致、
  `WiFi 无线` 与 `WIFI 无线` 逐像素一致且宽 49（后随空格收紧改为 46，见文首条目）、
  裁剪早退与关闭分支，全部 PASS；
  关闭补字库时 800 帧 ASCII 哈希与修改前逐帧一致；`esp32c3`（670000 B）与
  `selftest`（416176 B）两个 env 编译通过，`count.exe` 71/55/48/116。
  自检冻结基线（`selftest` env 关闭补字库）该阶段不变。
- **实机验证（COM4，ESP32-C3）**：`env:selftest` 烧录后 554 行与
  `tools/selftest_capture_latest.txt` 逐字节一致（`ALL:51C6B742`、`TAIL:AC781D53` 等
  全部哈希与逻辑项一致；容量扩容曾让写死“池 32”的 `FAULT` 段回归，已改为按
  `CAP_SWITCH_SPRINGS - g_nswsprings` 动态造开关，现 `FAULT:OK(...,fault=69)`）。
  探针固件在板端测得 9×9 字库 + 掉帧修复前后的 `draw` 耗时见“进中文测试页掉帧修复”；
  最终烧回正式 `esp32c3`（670000 B），串口启动到
  `[TactUI] SSD1306 @0x3C I2C=1000000 Hz` / `ready`。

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
