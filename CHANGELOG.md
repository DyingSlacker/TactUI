# CHANGELOG

按时间倒序。每条记录"改了什么、影响了哪几段哈希、为什么"，与
`tools/selftest_capture_latest.txt` 的基线配套。更早的天级明细见
`.workbuddy/memory/YYYY-MM-DD.md`。

基线判定规则：纯重构要求 `ALL` + 全部 `SEG` + `TAIL` 逐项一致；功能/视觉改动
必须写明哪几段变了以及原因。基线值不接受"只更新 ALL"。

## 2026-12-14 采用 MIT 协议发布

- 新增 `LICENSE`：直接取自 licenses/license-templates 官方 MIT 模板，仅替换
  `{{ year }}`/`{{ organization }}` 为 `2026 DyingSlacker`，正文一字未改。
- 比对 LUMEN（AGPL-3.0）源码确认无衍生关系：唯一点名参考的 SSD1306 脏页刷屏
  命令序列属数据手册标准协议；核心弹簧与 LUMEN 的带零点二阶系统完全不同；
  交互设计稿来源是本地 spec/demo，非 LUMEN。README 致谢段据此改为准确表述。
- 纯文档改动，零像素变化。


## 2026-12-14 清掉正式固件里最后一个自检残留 g_changeCalls

拆分之后正式固件已经不编译自检脚本/探针（`selftest.cpp`、`demo_probe.cpp`
都是空 TU，nm 里搜不到 `tact_selftest_*`/`tact_demo_*`/`g_dbg*`）。但符号表还漏着
一个 `g_changeCalls`：定义、冷启动清零、`extern` 声明都是无条件的，只有 `commit()`
的自增和 `tact_selftest_radio()` 的读取在 `#if TACT_SELFTEST` 里 —— 正式固件里它是
一个永远为 0、没人读的 4 字节 bss，外加每次 init 一次无用写。

- `tact_state.cpp` 定义、`tact_api.cpp` 清零、`tact_internal.h` 声明三处包进
  `#if TACT_SELFTEST`；所有引用点本就在开关内（含 `demo_probe.h` 的注释），自检
  固件行为完全不变。**零像素变化**。
- Flash 379682 → **379674 B（-8）**；RAM `g_changeCalls` 的 4 B 移出 `.bss`
  （剩余差异来自段对齐）。自检固件 Flash 391978 不变。
- 验收：自检固件重烧重采，**554 行逐字节一致**（`ALL:64D158BB` 等各段哈希不变）；
  正式固件 nm 无任何自检/计数符号残留，心跳 `loop=68/70 fps fail=0 drop=0`。

## 2026-12-14 拆分 src/：脚本、探针、入口、内容各归各位

`src/main.cpp` 1040 行里 1003 行是自检脚本，`demo_app.cpp` 里散着 12 处 `#if TACT_SELFTEST`。
纯搬家，**零像素变化**（两套验收都逐字节一致，见文末），只有体积的细微差。

- **`src/selftest.cpp`（新，998 行）**：整套脚本化按键序列（12 个脚本 + `runSelftest`）、
  事件表/段表、FNV-1a 哈希与 `SEG/F####/ALL/TAIL` 输出，原样搬入，整篇被
  `#if TACT_SELFTEST` 包住 —— 正式固件编出来是空 TU。入口改名 `tact_selftest_run()`
  （跑完仍进 `for(;;)` 不返回）。
- **`src/selftest.h`（新，53 行）**：入口 + 探针声明（引擎侧 `tact_selftest_*`、内容侧
  `tact_demo_*`）。这些声明原来塞在 `main.cpp` 的 `#if` 里，夹在 `#include` 之间。
- **`src/main.cpp` 1040 → 35 行**：只剩 `setup()`/`loop()`。自检固件里
  `setup()` 调 `tact_selftest_run()`，正式固件里起平台层 —— 两条路径用 `#if/#else`
  分开，不留“跑完会掉进 UI 初始化”的死代码。
- **`src/demo_probe.cpp`（新，130 行）+ `demo_probe.h`（新，71 行）**：`demo_app` 里的
  自检脚手架整体搬出 ——
  - 回调计数器（changed/restored/groupClosed/act），`demo_app` 里改成
    `demo_probe::noteChanged()` 这样一行，正式固件是内联空函数（连调用都不生成）；
  - 只建不上屏的测试项（`PING`/`PONG`/`RNG`/`FIX`），由 `demo_probe::buildExtraItems()`
    装配，动作回调作为参数传进去，不用把 `appBeep` 也放开；
  - `tact_demo_*` 导出面（44 行）整段搬过去。
- **`demo_app.cpp` 969 → 893 行，`#if TACT_SELFTEST` 从 12 处降到 0 处**：菜单变体、
  小组件屏数、toast 抑制都改成 `demo_probe` 的编译期常量/小函数
  （`kFrozenTree` / `kSuppressToasts` / `widgetPages()`）。冻结树的差异仍然是内容差异，
  没有藏起来：`buildSystemExtras()` 是“正式固件才追加的那一段”的函数，由
  `if (!demo_probe::kFrozenTree)` 决定调不调。
- **代价（都是可解释的）**：
  - RAM 49100 → **49108 B（+8）**。4 B 是 `g_alerts` 从“没被引用的 static、被编译器
    优化掉”变成对外可见（它只服务 ACT 段的 `bits/setBits` 与组文案校验）；另 4 B 是
    `.bss` 对齐补的。`demoWidgets` 反过来省了：屏数收进探针，正式固件里
    `widgetPages()` 是内联常量 4，不再占存储。
  - Flash 379594 → **379682 B（+88）**：`buildSystemExtras()` 从内联在 `buildModel`
    里变成一个单独函数（一次调用 + 序言）；自检固件 391880 → 391978 B。
- **验收（这是“纯搬家”的证据）**：
  - 自检固件重烧重采，基线 **554 行逐字节一致**（12 个脚本、计数器、冻结树、
    测试项、toast 抑制全部原样）；
  - PC 端 release 路径：800 帧逐帧 FNV 与改前**完全一致**，`vis`/`show` 的
    14 张关键帧逐字节一致；
  - 正式固件烧板，COM4 `loop=68..70 fps flush=26..30 fps fail=0 drop=0`。

## 2026-12-14 仓库整理：版本号对齐、补 README 截图、清掉四份过期采集

准备公开前的一次整理，**不动任何源码语义**：像素基线（`tools/selftest_capture_latest.txt`）
未变，两个固件体积不变。

- **版本号对齐**：`lib/TactUI/library.json` 与 `lib/TactUI_Arduino/library.json` 还是
  `1.0.0`，而 `TACT_UI_VERSION` 在 2026-12-13 已升到 `1.1.0`。一并改成 `1.1.0`，并补上
  `authors` / `repository`（PlatformIO 注册表与 GitHub 都读这两个字段）。
- **删掉四份过期采集**：`tools/selftest_baseline.txt`（33 行，库拆分前的单文件引擎）、
  `selftest_capture.txt`（35 行）、`_B.txt`、`_C.txt`（各 478 行）都是开发阶段的中途快照，
  内容早被 `selftest_capture_latest.txt`（554 行）取代；留着只会让人不知道该跟哪份比。
  README 的工具表同步收成两行。
- **README**：补 6 张渲染帧（`docs/screenshots/`，由 PC 端验证器输出，与实机逐字节一致）、
  目录结构树、`## 快速开始`（clone → `pio run` → 烧板 → 自检三步）、`## 边界与限制`
  （128×64 固定、41 字符字库、5 个数值槽位、静态池上限与故障位、无抗锯齿、
  实机只验过 ESP32-C3+SSD1306）。构建段补上 `-e selftest` 的用法。
- **USAGE**：开头加一行章节导航；`## 选项回调…` 补成 `## 5.1`，与其余编号对齐。

验收：`pio run -e esp32c3` SUCCESS，RAM 49100 B / Flash 379594 B 与上一提交相同；
自检固件重烧重采，基线 554 行逐字节一致。

## 2026-12-14 数值面板：放大居中那一段不再“顿”（小数点两段排版统一）

- **症状**：`24.6` 这类带小数点的行，按 OK 打开面板时数字从行右侧放大滑到中央，
  中途会顿一下；按 BACK 收起时同样。整数行（BRIGHTNESS / SAMPLES）没有这个问题。
- **根因**（逐帧像素取证 `native-check/entry_open.exe`）：面板展开分两段画 ——
  `e<.95` 用整串一次 `text()` 滑向居中并放大，`e>.95` 换成逐位槽位。字库的 `.` 按
  **整格** `6k` 推进，而槽位是 **9px 窄槽**，于是接缝那一帧点右边所有字符一起左跳
  9px。实测 `1.8`：`1` 同一帧只走 4px（= expand 的正常位移），`8` 走了 11px；换到
  `24.6` 内部间距从 51px 掉到 45px，而按 `k` 只该变 1.6px。整数串没有点，两段推进
  相同，所以看不出来。
- **改法**：放大段改成逐字符排版，与槽位共用一套推进 —— `numDotAdv(k) = 1.5k + 4.5`
  （`k=1` 正好是字库的 6px，`k=3` 正好是面板的 9px，中间线性过渡）；小数点画成随
  `k` 长的方块 `rect(x+1, y+5k, k+1, k+1)`，`k=1` 退化成字库那个 2×2（位置、大小都
  一致），`k=3` 就是槽位那个 4×4。**两端与原样逐像素重合，中间连续**，所以第一帧
  仍与列表行一致、落定帧与槽位一致，接缝不再有位移。
  整串占宽 `wv` 也改用同一套推进算（`dots=0` 时等于 `width(value,3)`）；`dots=0`
  的整数串仍走原来的整串一次 `text()`，**一个像素都不动**。
- **验证**：
  - `entry_fnum` 新增第 7 段 3 条：`zoom.open` / `zoom.close`（逐帧量“首字形到末字形
    起点”的内部间距，与 `13.5k + 4.5` 比，最大偏差必须 ≤2px）、`zoom.open.3x`（落定
    45px = `12·3 + 9`）。实测最大偏差从 **8.7px / 5.2px** 降到 **0.3px / 0.2px**；
    用改前引擎构建 `fnum_pre.exe` 跑同一套，两条 FAIL —— 断言有牙。
  - 整数面板零回归：`open.exe int`（SYSTEM→DIAGNOSTICS→SAMPLES）41 帧与改前
    `cmp` **逐字节一致**；`show.exe` 五个稳定帧（列表 / GAMMA 面板 / GAMMA 2.1 /
    OFFSET -0.35）也逐字节一致。
  - `entry_hash` 800 帧逐帧 FNV 与改前**完全一致**；自检基线 **554 行逐字节一致**。
- **基线**：没有动。这次改的是“过渡帧”，自检固件的冻结树里没有 `fnum` 行，采集
  文件逐字节未变，与旧提交仍可比。

验收：RAM 49100 B 不变、Flash 379374 → 379594 B（+220 B：逐字符排版函数）；COM4
`loop=68..70 fps flush=26..29 fps fail=0 drop=0`。

## 2026-12-14 大号读数的小数点改半格（主页/展板视觉改动，基线已重定）

复查时量出来的一处排版缺陷：2 倍以上的大字里，小数点按**整格**推进。

- **症状**（像素扫描，点前/点后空白）：主页 4x `25.9` = **8 / 12**、TEMP 展板 3x
  `24.5` = 6 / 9、SPLIT 展板 2x = 4 / 6；而数值面板 3x `-0.35` 早已是 4 / 4。也就是说
  面板那条“点占半格”的规矩没普及到大字号：4x 下一个 8px 的点占 24px 的格，中间多出
  12px 空白，`25.9` 读成 `25.  9`。
- **改法**：`src/demo_app.cpp` 新增 `bigChar/bigText/bigWidth`（点推进 `3k`、数字 `6k`，
  点的墨迹**贴格左缘**）。为什么不是居中：墨迹在字格第 1..2 列，居中后实测变成
  前 6 / 后 2（挤到右边那位数字上）；贴左缘则两侧空白都等于数字之间的间距（4x 下
  4 / 4，实测）。引擎侧一个字没动——`text()` 是字库统一步进，改它连 1x 列表行一起变。
- **跟着走的两处**：主页单位 `C` 的 x 从 108 → 96（数字窄了 12px，保持原来的 8 列空档）；
  TEMP 展板行尾光标块从写死的 89 改成 `8 + bigWidth + 3 + width("C") + 4`，这个式子在
  旧布局下**正好等于 89**，所以只是把“手调过的常数”换成同值的推导，方便以后再改字号。
- **影响范围**（实测 `cmp`）：主页、TEMP 展板、SPLIT 展板三帧变；ICONS / LIST / SYSTEM /
  RADIO 展开 / ALERTS 展开 / 曲线屏（1x 标题）**逐字节不变**。
- **基线**：这是视觉改动，`tools/selftest_capture_latest.txt` 已按新画面重定。所有含主页
  帧的段都跟着变（SEG:BOOT/HOME/PANEL/LIST2/SYSTEM/DIALOG/ABOUT/SLEEP/SYNC 与
  FSEG/WSEG/TSEG/DSEG/RSEG/ASEG 各家族），**全部断言文本一字未改**（`diff` 里只剩
  哈希行），`ALL`/`TAIL` 同步更新。与旧提交的哈希从此不可比。

验收：RAM 49100 B、Flash 378886 → 379374 B（+488 B：三个排版函数 + 累进槽位 + 推导式锚点）；
COM4 `loop=68..70 fps fail=0 drop=0`。

## 2026-12-14 全库复查：裸项/运行期改树的空解引用、弹簧注册表零余量

一轮“把整个库当别人会用”的复查。每条都先在 PC 端探针里跑出实证（不带证据的不改），
再拿改前的备份引擎跑同一套断言，确认断言抓得住旧行为。

- **裸项崩溃（SIGSEGV / ESP32 重启）**：`tact::item(n, K_SWITCH)` 是公开的“裸项”入口，
  拿它拼一行放进列表，`drawSwitch()` 会读 `m->a->x` —— 裸项身上没有弹簧，就是一次空
  解引用。`K_CHECK` / `K_RADIO` 同理（`drawCheck` / `drawRadio` 读 `a` 和 `b`）。
  改法：三个函数统一走 `swSprings(m, a, b)`，没有弹簧就退回**按 `on` 画静止态**。
  没选“补两根备用弹簧”：补了也不会动——开关动画靠叶子表每帧写 `a->t`，没 `leaf()`
  过的项没人推它，屏上照样是“点了没反应”，只是从崩溃变成了假象。`entry_audit`
  的 `bareswitch` / `barecheck` 两段在旧引擎上是段错误、新版 ALL OK。

- **运行期改树的按键路径（SIGSEGV ×3）**：`draw` / `update` / `confirm` 都判过 `cur()`
  为空，只有 `step()` 漏了 —— 面板开着时 `cur()->kind == K_OPTS`（连分支条件都解引用）、
  时间页的 `it->time[seg]`、对话框的 `cur()->btnCancel`，三处都是“应用在运行期换了
  `items`”就崩。三个分支入口补判空，按键变成“没反应”。`entry_audit` 的
  `nulpanel` / `nultime` / `nuldialog`：旧引擎崩在 `step()`，新版 ALL OK。

- **弹簧注册表零余量 + 静默丢动画**：`CAP_SPRINGS` 旧值 96，实测 demo 树就要 94 根；
  再多几个开关，`addSpring()` 满了直接 return —— 那根弹簧从此不被积分，**模型值照改、
  屏上不动**，表现和“按键坏了”一模一样。三处一起改：上限 96 → 112；满了置新故障位
  `MF_SPRINGS = 2048`（`modelFault()` 查得出）；备用弹簧 `g_faultA/g_faultB` 从
  `tact_menu.cpp` 的 static 搬到 `tact_state.cpp` 并**注册进积分表**（开关弹簧池溢出
  的那些项共用它们，以前它们不进表，溢出项等于没有动画）。`entry_audit` 的
  `spoverflow`：18 个开关时旧引擎 `springs=96/96 lost=3`，新版 `lost=0`。

- **图标页对非开关行报 “ON”**：图标位放了 `K_NUM / K_OPTS / K_TIME / K_ACC`（图标页
  没有列表行可进），按下 OK 以前一律 `say("NAME ON")` —— 报了一个没发生的变化。
  现在以 `setOn()` 的返回值为准：真的变了才弹提示、才做图标弹跳。对照组
  `iconswitch` 保证正常开关路径没被一起关掉。

- **面板不跟程序改的值**：面板开着时 `tact::setNum()` 改值，显示槽位不动 —— 屏上还是
  旧数字，而 `drawNumPanel()` 的居中宽度已经按新值算过，整串半格错位直到用户按一下键。
  新增 `setDigitsFollow(v, dec)`（值没变是空操作），在 `update` 里每帧比一次。
  `entry_audit` 的 `panelfollow`：旧引擎 `before='50' after='50'`，新版 `after='80'`。

- **顺手两处**：`updateFeedback()` 的叶子循环补判 `!m->b`（只挂了一根弹簧的手工项会在
  `m->b->response` 上崩）；`accProg(nullptr)` 返回 0（调用点都先判过，第二道）。

验收：PC 端 800 帧逐帧 FNV 哈希与改前**完全一致**（`hash_pre.exe` vs `hash.exe`），
说明这一轮零像素改动；自检基线 **554 行与 HEAD 逐字节一致**；全部既有断言
（api/guard/null/hooks/save/fnum/radio/num/toast）仍旧 ALL OK。RAM 49036 → 49100 B
（`CAP_SPRINGS` 16 根指针），Flash 378678 → 378886 B。

## 2026-12-14 数值面板：符号位弹簧对齐个位（横向擦入的方案已回退）

- **真正的病因**：`slots[p].s` 的 `response` 按 `p < 3 ? p : 2` 分档（`.24 / .29 /
  .34`），符号位（`p = 4`）跟着第三档走 `.34` —— 比个位的 `.24` **慢 40%**。而符号
  出现/消失的那一帧个位必然也在滚（跨过 0 必然经过 `x.00 / x.05`），两条轨迹是并排
  摆给眼睛比较的：q4 `-0.95 -0.84 -0.69 -0.52 -0.36 -0.22 -0.09` 对着 q0
  `-0.91 -0.71 -0.48 -0.26 -0.08 +0.04 +0.11` —— 到第 7 帧一个刚过零、一个已经在
  回弹，负号看起来“掉得慢、也没回弹”，就是用户说的“参数和数字不太一样”。
- **改法**：末位单独给 `k = 0`，`response/damping` 与个位同为 `.24 / .52`。修完逐帧
  `q4 == q0`（最大偏差 0.000），滚动动画本身一个字没动 —— 轨迹、方向、回弹、
  `DIGIT_STEP` 全是原来的。
- **走过的弯路（fb1fd60，本提交回退）**：一度判定“3px 高的横杠没法滚”，把它改成横向
  擦入/擦出。形状分析没错（它确实只有“没出现”和“整条出现”两种状态），但那是拿机制
  换掉了用户要的动作 —— 反馈是“原来的动画挺好的，只不过参数不一样”。回退后只改参数，
  同一个症状解决。教训：**用户说“参数不一样”时，先把参数打出来对比**
  （`response/damping`、逐帧 `q`），别先怀疑形状/机制。
- **断言**：`entry_fnum` 第 6 段换成 `sign.param`（符号位与个位的 response/damping
  相等）、`sign.track`（8 帧内 q4 与 q0 逐帧偏差 < 0.01）、`sign.roll`（起滚 ≈ -0.9、
  8 帧后 `|q| < 0.2`，整程滚完）。拿回退前的引擎（备份目录）跑同一套：
  `sign.param` 报 `0.34 vs 0.24`、`sign.track` 偏差 `0.283`，两条都 FAIL。
- **零像素改动**：`tact_shell_draw.cpp` 已回到 fb1fd60 之前，过程帧与静止帧逐字节一致。
- 上一轮顺带改的 `tools/capture_selftest.py`（写文件固定 `newline="\n"`，否则 Windows
  文本模式让 554 行全被判成改动）保留。

验收：基线与 HEAD **554 行逐字节一致**。RAM 49036 B、Flash 378668 -> 378678 B
（init 里多一个条件），COM4 `loop=68 fps flush=30 fps fail=0 drop=0`。

## 2026-12-13 数值面板：负号退出不再压字、位数变化有水平滑移

- **负号退出时的横向重叠**：`-0.05 -> 0.00` 时最左槽的 `now` 变成空格，槽宽按
  `now` 算就塌成 0，负号被画在左邻数字的同一 x 上（实测两槽都在 34）。新增
  `numSlotW()`：空格但旧字符仍在滚出（`|q| > .02`）时保留旧字符的占宽；绘制端
  改用它算槽位推进。`entry_fnum` 的 `minus.cont` 钉住“第一帧最左墨迹不跳”。
- **位数变化加水平滑移**：整串按 `wv` 重新居中，右缘 R 会跳半个字符宽（9px）。
  新增 `numSlide` 弹簧，`setDigits` 在位数变化那一刻给它一个与旧布局对齐的初值，
  之后弹回 0。手感对齐数字滚动槽（`.24 / .52`）：这里取 `.32 / .58`，约 8 帧到位、
  过冲 10%（9px 行程上约 0.9px）—— 再软会显得滞后，再硬会和数字滚动叠成抖动。
  参数不是拍脑袋：`native-check/entry_sweep.cpp` 把候选的归一化进度曲线与数字槽
  打在同一行里对比（数字槽 `9 29 52 74 92 104`，滑移 `5 17 33 49 65 79`）。
- **小数点抬高 2px**：4×4 的点原来压在基线上（39..42），3 倍字号下像从数字身上
  掉下来的一块；现在落在 37..40。
- **连续按键不再重复触发滑移**：判断“串宽变没变”改用**上一次的字符串宽度**
  （`g_numW`）。原来比的是“槽位当前占宽”，而滚出中的旧字符还占着位置——刚跨过
  位数边界那几帧再按一下（`99 -> 98`、`0.00 -> 0.05`）会被误判成又变宽，于是再补
  9px，看到的就是“位移动画触发两次”（实测初值 8.8 被顶到 17.5，翻了一倍）。
  `entry_fnum` 的 `slide.once` 钉住这条。

验收：`git HEAD` 基线与本轮采集 **554 行逐字节一致**（整数行零像素——冻结树里没有
小数点与负号）。`entry_fnum` 新增第 5 段（`neg.open/reach`、`minus.cont/occ/gone`、
`slide.kick/once/settle`、`dot.rows` 共 10 条），反向四次全部真会失败（L 28->34、
`numSlotW=0`、`numSlide.x=0`、8.83->17.50、`rows 39..42`）。
RAM 48980 -> 49036 B、Flash 378102 -> 378668 B，COM4 `loop=67 fps flush=44
fail=0 drop=0`。

## 2026-12-13 定点小数行 fnum()：同一个 kind，多一个小数点

`tact::fnum(n, v, min, max, step, dec)`。它**不是新控件**：kind 仍是 `K_NUM`，
面板、步进、进度条归一、夹取、`value/setValue`、`hasValue`、存档全部原样复用，
只有“把 v 变成字符串”那一步插一个小数点。

为什么不做成新 kind：`Kind` 是封闭枚举，加一种要在十来处 `if (kind == ...)` 里
补分支，漏一处就是“某页空白/按 OK 没反应”，而且不崩、只静默错。而“小数”对引擎
来说真的只是显示差异——值、域、步进都是同一套。

### 值永远是整数（按 10^dec 放大）

`fnum("TEMP", 246, 200, 300, 10, 1)` → 屏上 24.6，`value()` 返回 246。
不用 float 的理由：夹取/步进/判重/比较全是整数运算，没有 `0.1*3 != 0.3` 那类
累加误差，NVS 存 `int` 也天然合适。代价是应用上报时自己除以 `10^dec`（文档写明）。

### 三处必须改的细节

1. **槽位 3 → 5**（`CAP_NUM_SLOTS`）。`-24.6`、`999.9` 都是 5 字符。非负数用不到
   的槽是空格，绘制端 `if (now != ' ')` 直接跳过。
2. **小数点只占 9px**（数字占 18px）。3 倍字号下给满 18px 会把 `24.6` 摊成
   `2 4 . 6`。dx 从 `right - 15 - p*18` 改成按字符步长累加——纯数字串每步仍是 18，
   结果逐位相同，所以整数行零像素。
3. **负号 + 小数不能直接按整数除余拆**：`-246/10 = -24`、`-246%10 = -6`，拼出来是
   `-24.-6`。按绝对值拆、再补符号；小数段按 `dec` 补零（`0.05` 不能显示成 `0.5`）。

另外域校验由 `fnum` 自己做，**不复用 `num()` 的 999 上限**：那是“整数三位”的约定，
而放大后的域本来就能到 9999。判据只有一条——显示字符串放得进槽位（`dec=1` 上限
`999.9`，`dec=2` 上限 `99.99`），放不下退回整数显示并置 `MF_NUMRANGE`。

### 验收

- 固件：`git HEAD` 基线与本轮采集**去掉新增的 `FNUM` 行后 553 行逐字节一致**，
  冻结段 107 行一致。零像素——整数行一个像素没动。
- 新增 `native-check/entry_fnum.cpp`（24 条断言，自建树）：18 个格式化用例
  （含 `-0.06`/`-2.46`/`0.05` 补零）、`dec=0` 与 `intStr` 在 286 个值上逐字节相同、
  构造与三种非法域、按键端到端（HOME→图标页→列表→面板、步进到 200/300 停住、
  `bar.t` 46→0→100）、**槽位内容**（`slot='0.02 '`，专门抓“`setDigits` 忘了传 dec”
  这种传参掉了、但字符串仍然正确的错）。
- 反向三处：`numChars` 把整数位数算成放大值位数 → `ctor.edge` FAIL；`numStr` 忘了
  按绝对值拆 → `fmt.table` 打出 `--24.-6`；`setDigits` 忽略 dec → `panel.slot`
  打出 `slot='002  '`。三处都真的会失败。
- 固件自检加 `FNUM:` 段（采集收尾标记同步改成 `FNUM`），复用 `runFaultScript`
  之后的位置所以**一个项都不建**（那时池已被故意撑满）。
- RAM 48588 → 48956 B（+368 = 2 个 Slot），Flash 377518 → 377678 B（+160），
  COM4 `loop=68 fps flush=30 fps fail=0 drop=0`。

### 这轮踩的坑

`runFnumScript` 一上机就是 `Guru Meditation (Load access fault)`，重启了四次。
`addr2line` 指到 `_svfprintf_r`：我把 `const bool loStr` 用 `%s` 打印了，于是
`Serial.printf` 去读地址 `0x1`。**改探针输出时，格式串和参数类型要逐个对**
（和“探针数组从 3 扩到 5、调用点还写 `int st[3]`”是同一类事故）。

---

## 2026-12-13 版本 1.1.0 + hasValue()：整树存档不再出垃圾/改错

`TACT_UI_VERSION` 从 `"1.0.0"` 升到 `"1.1.0"`。semver 的 minor：这十几轮只加能力、
没有破坏性改名。

新增 `tact::hasValue(const Item *it)`：**这一项有没有可存的单值**。它补的是
`value/setValue` 文档里那句“存档只剩一行”——那句话只对“用户改了某一项”成立；
一旦换成**遍历整棵树**批量落盘，就会撞上两类没有单值的项：

1. 分组、动作行、同步行、对话框、信息行、关闭行：`value()` 给的 `0` 只是缺省，
   存下去就是一条 `key=0` 的垃圾条目（demo 的树上有 26 个这样的项）。
2. **单选组的子项**：`value()` 返回的是“它是哪个选项”（语义值 10/20/30），
   **不是它的状态**。`setValue(DARK, value(DARK))` 在一个未选中的子项上会真的把
   它选中、还回调一次——看着是“读-写同一个值”，实际是“切组”。遍历存档时照写，
   恢复过程会把组一项项切过去，**最后一项赢**。

第 2 条是这轮写验证时抓到的：`save.restore` 一开始是“通过”的，但那是巧合——
快照恰好等于最后一个子项的值。把测试改成“每段自己重开出厂态”后，反向验证立刻
暴露：`group 'THEME' now=30 want=20`、`mismatch=1 first='THEME'`。

`hasValue` 只报“有单值”，所以复选组（值应存位图）与单选子项（值不是状态）都是
`false`，配 `bits()` 正好把三种情况分流干净：

```cpp
if (tact::hasValue(it))       save(it->user, tact::value(it));
else if (it->kind == K_ACC)   save(it->user, tact::bits(it));
```

`setValue` 的行为**一点没变**（单选子项照样能“按值选中”——那是合理用法），变的只是
“整树存档该走哪条路”有了可查询的答案。文档里 `setValue(x, value(x)) 恒为 false`
这条不变量也加了限定：它对 `hasValue(x)` 为真的项成立。

验收：`git HEAD` 基线与本轮采集归一换行后 **553 行逐字节一致**（8 个总哈希 +
15 个 `SEG` + 457 行逐帧哈希 + 全部证据行），零像素变化——`hasValue` 引擎不调用，
连 Flash 都没涨（`gc-sections` 收掉了未引用的符号）。RAM 48588 B、Flash 377518 B
（都与上轮相同），COM4 `loop=68 fps flush=29 fps fail=0 drop=0`。

新增 `native-check/entry_save.cpp`（+`build_save.bat`），12 条断言跑在**正常固件的
那棵树**上（49 个项）：分流统计（存 19 / 不存 30）、往返恒等、可写性、无值项拒写、
单选子项“写回即改组”的反面证据、复选组位图往返、全树快照→改乱→恢复、空指针。
反向一次：把单选子项改判成“有值” → `value.identity` 与 `save.restore` 双双 FAIL
（`mismatch=1 first='THEME'`），改回后 12 条全过。

---

## 2026-12-13 引擎自己该守住的不变量（重复 init / 空层 / 空槽）

前面几轮补的都是“应用写错了会怎样”，这一轮换个角度问：**引擎自己的契约守住了吗**。
`tact_ui_init` 说“重复调用等价于冷启动”、`pushLevel` 说“进一层列表”、`cur()` 说
“当前行”——这三条以前都没有兜底，五个误用场景里有四个直接把 ESP32 打重启。

1. **模型池计数器由引擎清零**（`g_nitems/g_nleaves/g_nswsprings`）。以前只有 demo
   的 `buildModel` 顺手清，第三方漏了那一行，第二次 init 就接着上次的数量往下建：
   二十次之后项池撑满（实测 `items=10→56`、`fault=5`），屏上一整棵树变成同一行，
   而且故障位只在撑爆那一刻才亮。现在引擎在调 `buildModel` 之前清，契约才成立。
2. **`pushLevel` 拒绝零行的层**。空分组（`group("X", 0, 0)`）以前能进层：`cur()` 取
   `items[0]` 是空指针，下一帧 `tact_update` 就崩。现在表现为“按 OK 没反应”，
   与一行空白行同款；`confirm()` 的图标页分支也改成按 `pushLevel` 的返回值决定，
   否则会落在“根层的列表”（深度 0、8 行）上，看起来像打开了主菜单。
3. **`confirm()` 不在入口处按 `cur()` 为空整条挡掉**，只在真正解引用它的分支（列表
   页、对话框）判。以前运行期把根表某一格清掉，连主页按 OK 都进不去图标页。
4. **图标页**：格子数与导航上限都用 `ROOT_COUNT`（原来绘制与输入各写死一个 8，
   改一个忘一个就是“光标能走到空格上”）；空槽不画框、按 OK 什么都不做；
   `iconOn(nullptr)` 返回 `false`（应用侧 `iconOn(n)` 往往直接丢 `g_root[n]` 进来）。
5. **空槽挂 `noopAct`**：空行是 `K_ACT`，按下本该走 `runAct()`，没带函数就落到
   `TactApp.onAct`——引擎自动补出来的空行去喊“我这行被按了”，应用只能看到一个
   `n == ""` 的项。挂一个空函数，“空槽按了没事”这句话才真的成立。
6. **叶子表/子表的第二道与第三道**：`addLeaf(nullptr)` 记 `MF_LEAVES` 而不是静默
   丢弃（静默跳过会让调用方以为这一行已经在表里）；`resetAll` 与 `updateFeedback`
   遍历时再判一次空；绕开 `newAcc()` 手写的展开组子表，在 `normalizeRadios` 里补
   同一套空子项（顶成空复选行 + `MF_ACCCOUNT`）。

验收：8 个哈希 + 15 个 `SEG` + 全部证据行与 `git HEAD` 基线**553 行逐字节一致**
（零像素变化，探针证据行也一条没错位）。新增 `native-check/entry_guard.cpp`：
六个段各跑独立进程，修前 `reinit` 池满、`emptygrp/rootnull/nullleaf/nullacc` 四段
段错误 139，修后六段 ALL OK。反向把六处修复逐一退回，对应断言全部 FAIL
（`emptygrp` 与 `rootnull` 退回后重新变成 139）。RAM 48588 B（不变，只有代码）、
Flash 377248 → 377518 B（+270），COM4 `loop=68 fps fail=0 drop=0`。

## 2026-12-13 少接一个钩子 / 数组长度写错，都不再是事故

上一轮修的是“菜单数组里少填一格”，这一轮把同一类问题推到**另外两个必写的地方**：
内容接缝（23 个函数指针）和“指针 + 长度”这种双参数（数组长度写错 = 越界读）。
两者都不是崩溃在某一行，而是“看起来能用、翻到那一页才炸”或者“读出来是别人的
内存”。

### 1. 钩子少接一个 → 以前是空指针调用，现在是缺省行为

23 个字段里只有 6 个（`changed`/`restored`/`groupClosed`/`onAct`/`dlgResult`/
`dlgContent`）判过空，其余 18 个（`buildModel`/`init`/`motion`/`brightness`/
`invert`/`calm`/`autoSleep`/`iconOn`/`drawHome`/`drawIcon`/`widgetCount`/
`drawWidget`/`widgetAnchor`/`dataTick`/`temp`/`loadContent`/`syncDone`）是直接
调用。文档写着“引擎每帧经这张表读内容”，没写“必须全填”——别人少填一个
`drawIcon`，开机第一屏进图标页就是一次重启。

现在全部逐处判空，缺省值定成“最不误导人的那种”：

| 钩子 | 缺省 |
| --- | --- |
| `buildModel` | 菜单树为空 + `MF_HOOK(1024)`（唯一记故障位的：这个缺了确实没东西可显示） |
| `motion` / `brightness` | 50 / 100（= demo 的出厂值 / 满对比度） |
| `invert` `calm` `autoSleep` `iconOn` | false（不反相 / 留回弹 / 不擅自熄屏 / 图标画灭态） |
| `drawHome` `drawIcon` `drawWidget` `loadContent` | 该内容留黑，卡片框/转场/光标照常 |
| `widgetCount` / `widgetAnchor` | 1 屏 / 屏幕中心 |
| `temp` | 空串 |
| `init` `dataTick` `syncDone` + 五个回调 | 事件丢掉 |

判空只加在空指针分支上（demo 全填，所以走的还是原来那条），所以**零像素变化**：
`git show HEAD:` 基线 553 行（含 457 行逐帧哈希）归一换行后逐字节一致。

顺手修掉一个只有“没人接班”时才出现的残留：`g_shownLoad` 以前只在下一个 toast
出现时（`toastLeft > 0`）才清，于是 `syncDone` 留空的那次加载框收完后它会一直
挂着。改成“卡片彻底不画了（`!floatActive()`）就清”，清的那一帧卡片本来就不画，
所以也不影响像素。

### 2. TACT_APP 改成具名赋值

`const TactApp TACT_APP = {buildModel, appInit, ...}` 是 23 个同类型函数指针。
中间写反两个（`invert` 与 `calm`、`drawHome` 与 `dataTick`…）编译器一句不响，
症状是“某一页显示了隔壁钩子的内容”。现在 demo 改成：

```cpp
constexpr TactApp makeApp()
{
  TactApp a{};               // 全空 = 全部走缺省
  a.buildModel = buildModel;
  ...
  return a;
}
const TactApp TACT_APP = makeApp();
```

写错名字当场编译失败，漏填一格不再是错（= 缺省）。`constexpr` 保证仍是常量
初始化：`nm` 里 `TACT_APP` 仍在 `.rodata`，RAM 只涨了 8 B（来自别处的局部变量），
没有加 `init_array`。`static_assert(sizeof == 23 * sizeof(void*))` 保留，加字段
时仍然会“钉”一下。

### 3. 数组长度改由编译器数

`opts(n, list, 20)` 而 `list` 只有 3 项 = 越界读，而且运行时查不出来：那个 20
本身是完全合法的数字。新增一组数组重载：

```cpp
static const char *modeOpts[3] = {"AUTO", "MANUAL", "NIGHT"};
Item *mode = tact::opts("MODE", modeOpts);           // optc = 3，由 N 推出
Item *g = tact::radioGroup("THEME", sub, names, vals, 1); // 三个数组必须同长
```

`radioGroup` 的长度不一致是 `static_assert`（带中文提示），不会生成一个会踩内存
的调用。参数类型是**数组的引用**——所以 `opts("M", {"A","B"})` 这种花括号列表
编译失败：那是临时数组，出了这一行就销毁，而 `Item` 只存指针。这条是刻意的，
不是漏写重载（试过：加 `const` 元素引用时花括号列表能编过，指针悬空）。

demo 顺势用上：`opts("MODE", modeOpts)`、`radioGroup("THEME", themeSub,
themeNames, themeVals, 1)`。`themeVals` 的 `const` 去掉了（重载要求数组变量）。

### 验证

- **PC 端新增两个残缺应用**（固件里造不出来：自检树是完整 demo，23 个钩子全接）：
  `native-check/entry_hooks.cpp` 编成 `hooks_min.exe`（只填 buildModel + init）
  与 `hooks_none.exe`（一个都不填）。跑主页 → 图标页 → 三个列表（数值面板 /
  选项滚轮 / SYNC 加载框 / 通用对话框 / 无函数动作行）→ 小组件页，13 + 11 项断言全过。
- **反向验证**：把 `if (TACT_APP.buildModel)` 与 `if (TACT_APP.drawHome)` 两处判空
  去掉 → `hooks_none` 与 `hooks_min` **双双段错误（139）**，恢复后 ALL OK。
- **编译期拦截**：长度不一致的 `radioGroup` → `static_assert` 报错；花括号列表的
  `opts` → `C2665 没有重载函数可以转换所有参数类型`。
- 固件：553 行逐字节一致（零像素）。`sizeof(Item)` 不变，RAM 48580 → **48588** B
  （+8），Flash 376822 → **377248** B（+426，判空分支），COM4
  `loop=68 fps flush=29 fps fail=0 drop=0`。

## 2026-12-13 误用兜底：空槽不再把设备搞重启（+ 三处构造期归一）

前几轮补的是**扩展性**（别人能加什么），这轮补的是**误用代价**——别人写错一行，
设备是重启还是画错一行？自检固件永远摆得对，所以这些路径在固件里一条都走不到，
全部在 PC 端造（`native-check/entry_null.cpp`，四个段：list/acc/opt/api）。

### 1. 列表空槽：段错误 → 空白行 + 故障位

`Item *root[8] = {a, b, c};` 剩下五格 `nullptr` 是最常见的误用（静态数组零初始化，
编译器不提醒）。此前 `drawListLevel` 第一行就 `m->kidOf` 空解引用，`rowY` /
`rowShown` / `rowHT` / `topCount` / `visCount` / 光标移动 / `confirm()` 七条路径
同样。现在两层：

- `tact_ui_init` 在 `buildModel` 之后调 `fillNulls()`：根表与各普通组的空槽填成
  `g_nullSlot`（空标题 `K_ACT`，按 OK 无反应），置 `MF_NULLITEM`（512）；
- inline 与绘制/输入层同时判空，防“init 之后被改坏”的那条路。

为什么填 `K_ACT` 而不是 `K_OFF` / `K_INFO`：前者按下会睡眠、后者会弹一张空 toast，
两个都比“什么都不发生”更误导。

### 2. 展开组空子项：构造期空解引用

`newAcc` 里 `sub[k]` 为空时原来只 `continue`，但 `subCount` 不减，`accOns` /
`accSel` / 绘制随后照样遍历到它；k>0 时“嗅首项判单选组”还直接读 `sub[0]->kind`。
现在空槽顶成 `g_nullKid[k]`（空 `K_CHECK`，按 kidIdx 一一对应——**不能共用**一个
对象，否则后一个槽的 kidIdx 会覆盖前一个），写回数组，置 `MF_ACCCOUNT`。
`selectRadio` / `accOns` / `accSel` 也加了判空。

### 3. 空表配正数项数

`group("X", nullptr, 5)` 进层后遍历空指针数组；`acc("X", nullptr, 3)` 数得出来却
一行没有。两处都归一成空组 + `MF_ACCCOUNT`；`pushLevel()` 再兜一次（给“应用手写
sub/count”的路径）。

### 4. 三处“静默变成别的东西”的构造期参数

- `num()` 的 `vstep`：`uint8_t` → `int16_t`。0..999 域里 `step = 500` 以前被截成
  244，且不报错。`sizeof(Item)` 仍 104（被省下的 padding 吸收）。
- `time()`：构造期夹 `0..23 / 0..59`。以前 25:70 会一路画上屏，`resetAll()` 复位的
  也是这个非法值——`setTime` 夹、构造不夹是两套规矩。
- `drawOptsPanel`：`opts[it->i]` 没有夹下标（列表行那边一直夹），应用把 `i` 写坏
  就是一次野读。

### 验收

- **零像素变化**：`git show HEAD:tools/selftest_capture_latest.txt` 与本次采集在
  归一换行后 **553 行逐字节一致**（含 457 行逐帧哈希、8 个总哈希、15 个 `SEG`、
  全部证据行）。`ALL/TAIL/.../ACT` 一个都没变。
- **反向验证**：修前 `null.exe list` 与 `null.exe acc` 都是段错误（退出码 139）；
  修后四条构造期断言全 PASS。再把 `vstep` 退回 `uint8_t`、去掉 `time` 夹取与
  `newGroup` 归一、去掉 `MF_NULLITEM` → **4 条 FAIL**，恢复后 ALL OK。
- **资源**：RAM 47956 → **48580** B（+624 = `g_nullSlot` 104 + `g_nullKid[5]` 520），
  Flash 376356 → **376822** B（+466），COM4 `loop=68 fps fail=0 drop=0`。
  `sizeof(Item)` 仍 104 B（`g_items` = 5824 = 56×104，`riscv32-esp-elf-nm -S` 实测）。

**没做的**：把空槽升级成“运行时压缩数组”。压缩要改 `Level.count` 与根表长度的
存法，会让“应用持有数组”这个前提变复杂；填一行空白已经够“不崩、查得出”。

## 2026-12-13 按“给别人用的库”补四个缺口：动作行 / 取值域 / 复选组位图 / 邻接校验

用户明确了这个库的终点是**给别人、别的 agent 直接用的通用 UI 库**，不是“自己项目
里跑得漂亮的一套 UI”。按这个标准重新审了一遍，结论是：模型层与回调层已经收干净
（单一出口 `commit()`、单写入路径、`value/setValue`、`restored` 独立），剩下的问题
全在**扩展性**——加一种行要改引擎、值域写死、复选组存了没法读回来、布局摆错只能
靠肉眼。这轮把这四处补上，再加一个移动端看不见、但没有就会咬人的小语义修正。

### 1. 动作行 `K_ACT`：行行为从“封闭枚举”变成“开放钩子”

之前十个 kind 的行为全硬编码在 `tact_shell_input.cpp` 的 if-else 链里，应用想加一行
“按 OK 执行我的函数”只能改内核。现在：

- `Item::act`（`void (*)(Item *)`，可为空）+ `tact::action(n, fn)`；
- 列表页与图标页的 OK 都认 `K_ACT`：调 `runAct(it)` —— 项自带函数优先，没带才落到
  `TactApp.onAct`（新增第 23 个字段，**追加在表末尾**，见 `tact_app.h` 的追加式约定）；
- 不换层、不动光标、不弹固定文案、不参与 `resetAll`；行右侧画 `>`，与分组/提示行
  同一个视觉提示；
- `acc()` 的子项只接受 `K_CHECK`/`K_RADIO`，别的 kind（包括 `K_ACT`）挂进去置
  `MF_ACCMIX` —— 它们没有勾选态可报，展开出来就是几行点了没反应的行。

demo 在**正常固件**的 SYSTEM 末尾挂了 `BEEP`（`appBeep` → `tact_notify`）。自检
固件的树是冻结的，所以只在 `#if TACT_SELFTEST` 里建两个“只挂不上屏”的项
（一个带函数、一个不带）供 ACT 段验分派与兜底。

### 2. 数值行取值域可配：`num(n, v, min, max, step)`

`setNum` 原本写死 `clampi(v, 0, 100)`，面板步进写死 5。想做 0..30 的音量、0..999 的
阈值，只能改内核。现在域落在 `Item` 上（`vmin/vmax/vstep`）：

- `setNum` 按项自己的域夹取；面板按键按 `vstep` 步进（不再另抄一遍 clampi）；
- 进度条目标改成 `100*(v-min)/(max-min)` 的归一值 —— 默认域 0..100 时这个式子的
  结果与 `(float)v` **逐位相等**（整数结果在 float 里可精确表示），所以冻结画面
  一个像素都不动；
- 约束 `0 <= min < max <= 999`（面板只有 3 个滚动数字槽，画不出 4 位数）+ `step >= 1`，
  违反置 `MF_NUMRANGE` 并退回默认域（不建一个“按下键屏上缺一位”的项）；构造初值
  也夹进域内。

### 3. 选项滚轮去掉 3 项上限

`Item::opts` 从 `const char *opts[3]` 改成 `const char **opts` 指针：项数由 `optc`
给出，上限 `CAP_OPTS = 12` 只作护栏。绘制端本来就按 `optc` 循环、靠裁剪带切掉
超出 3 行的部分，所以不用改一行绘制代码。

**新增契约**：文字数组必须长期有效（`static` 或字面量），引擎只存指针不复制。
空表/非法项数时挂一张静态空串表（绘制端会读 `opts[0]`，空指针就是一次空解引用）。

### 4. 复选组 `bits/setBits`：存得下，也读得回来

`value(复选组)` 只给“勾了几项”——勾 AC 与勾 BC 数量相同、组合不同，落盘等于丢组合，
`setValue` 也无法反向恢复。新增第二对：

- `bits(g)` / `bitsOf(g, i)` / `setBits(g, b)` / `setBitsQuiet(g, b)`；
- `setBits` 只动 `K_CHECK` 子项，整组写完**只回调一次**且报的是组本身（“整组换了
  一份状态”，不是某一行被点了一下）；单选组一律返回 `0`（互斥归 `setIndex`）；
- 开机恢复配对：`setBitsQuiet` + `restoreDone()`。

### 5. 单独放的 `K_RADIO` 允许取消

组内单选不允许空（按已选项不算变化），但**单独放**的单选行没有组可互斥，从前
`setOn(r, false)` 恒返回 `0`，`setValue(r, 0)` 永远回不来，存档恢复会卡死在这一项。
现在按 `kidOf` 分流：有组就互斥，没组就退化成复选语义（可取消）。

### 6. `groupClosed` 的 `changed` 改成脏标记

原来比较“进组时的位图快照 vs 收起时的值”。问题是 A→B→A 回到原值时快照相同、报
“没改过”，可用户确实动过。现在 `commit()` 里按“父项回指”置 `g_accDirty`（组内任何
一次真实提交），收起落定时报它。顺带删掉 `accOnBits` 与 `CAP_ACC_KIDS <= 8` 的
`static_assert`（位图不再参与比较，那个约束没有理由了）。

### 7. 邻接校验：布局摆错不再只能靠眼睛

展开组的行位置按“父项下标 +1”算，所以子项**必须真的紧跟在父项后面**排在同一个
`items` 数组里。`put()` 代管这条约束，但应用也能自己手摆数组——摆错不崩，只是
展开后错位。新增 `verifyAdjacency()`：在每次 `tact_ui_init` 末尾从 `g_root` 递归走
一遍全部可达列表（普通组的子表是另一层，递归进去），摆错置 `MF_ADJACENT`。
只读、不写，摆对了就是空转。`g_modelFault` 因此从 `uint8_t` 加宽到 `uint16_t`。

### 影响面与验收

**像素**：`ALL/TAIL/FALL/WALL/TALL/DALL/AALL/RALL`、15 个 `SEG`、`TOAST`、`MSG`
与上一版逐字节相同 —— 这轮同样没有动一个像素。采集只多出最后一行：

```
ACT:OK(act=0->2,n=0,1,1,1,v=0,bits=5->6,c=2,set=0,1,rest=5,fault=0)
```

**反向验证**（两次，都确认真会失败）：

1. 固件：把 `runAct` 的 `TACT_APP.onAct` 兜底改成 `if (0 && ...)` → 该行变
   `ACT:FAIL(act=0->1,...)`，其余项不受影响；
2. PC：把列表页的 `runAct(it)` 注释掉、`verifyAdjacency()` 清空 → `act.notify`、
   `act.text`、`acc.adjacent` 三项 FAIL（`ALL OK` 变 `3 failures`），改回后恢复。

**PC 端新增 `native-check/entry_api.cpp`**（`build_api.bat`）。为什么不在固件里验按键
路由：自检固件的菜单树是冻结的，挂一行动作行就改像素基线。PC 端跑的是**正常固件**
的树，SYSTEM 末尾真的挂着 BEEP，于是能端到端验：光标走到 `K_ACT` 行 → 按 OK →
层级/光标不动 → 通知入队（`g_tqN +1`）→ 下一帧 toast 文案是 `BEEP`。另外三项
（数值域夹取、非法域故障位、邻接故障位）在固件里造不出来，也在这里验。

**资源**：`sizeof(Item)` 仍是 104 B（`opts` 由 3 槽内联数组改指针腾出的 8 B 正好被
`vmin/vmax/vstep` + `act` 吃掉，实测 `g_items` = 5824 B = 56 × 104）；项池实占
48 → 49（`CAP_ITEMS` 断言的实测下界同步到 49）。RAM 47940 → 47956 B（+16）、
Flash 375746 → 376356 B（+610），COM4 `loop=68 fps fail=0 drop=0`。

## 2026-12-13 单选/复选改为“退出组时反馈”：新增 groupClosed 钩子

用户提出：逐项弹 toast 是不是该改成退出时反馈。判断是**该改**，而且不是审美问题：

- **toast 是模态的**：`toastBlocking()` 期间 `tact_key_down` 把按键全部吞掉，选一项
  就有 1.2 s 连按都按不动；
- **队列会积压**：4 条 × 1.2 s，连选三项是五秒钟的“迟到回放”，回放时用户早就不在
  那一行了；
- **dim 把被反馈的对象盖住**：弹窗时背景压暗，刚选中那一行正好看不见；
- 语义上单选组的结果本来就是“组里最终选了哪个”，逐项报等于把中间状态当成结果。

但要做对，前提是**库得有“离开”事件** —— 之前 BACK 退层、收起展开组，应用完全收不
到任何通知。所以这轮的主角不是 toast 文案，是把 `g_accOpen` 的四条退出路径收口。

- **`openGroup()` / `closeGroup(bool report)`**（`tact_menu.cpp`）取代直接写
  `g_accOpen`：BACK 收起、睡眠、`pushLevel`、`popLevel` 四处全部走它们。收起时顺手
  把光标落回父行（从前只有 BACK 那条路做了这件事）。
- **`TactApp::groupClosed(g, changed)`**：在五根行高弹簧**归零那一帧**调（约 BACK 后
  .2 s），`changed` 由引擎比较得出——进组时记一份组内 `on` 的位图快照
  （`accOnBits`，`CAP_ACC_KIDS = 5 < 8` 所以一个 `uint8_t` 够），收起时与当前值比。
  单选组归一后恒一位、复选组按勾选数，**一份代码两种组都适用**。
  （**下一轮已改**：快照比较改成脏标记，A→B→A 也报“改过”；`accOnBits` 已删除。）
- **时机为什么不能提前**：按键那一帧弹，toast 会盖住收起动画，而且立刻变模态把
  BACK 的余韵也吞掉。判据同时看 `accRows[k].x` 与 `.v`：弹簧过零附近 `x` 已经很小
  但 `v` 还在，那一帧画面仍在动。
- **快照作废路径**：同一趟里再展开别的组（`openGroup`）、换层/睡眠（`closeGroup`
  的 `!g_accOpen` 分支）、`resetAll()` 都会清掉待汇报标记。特别是“收起后还没落定就
  换层”——`accRows` 已被换层清零，下一帧就会误判“落定”并发一条属于上一层的提示。
- **demo 提示策略拆分**（`appChanged` 里按 kind 分，不再是单选/复选一刀切）：
  `K_SWITCH` 即时弹（按一下就是一个完整动作）；`K_CHECK/K_RADIO` 交给
  `appGroupClosed`（`groupText()`：单选报“组名 选中项名字”、复选报“组名 勾/总”）；
  数值/选项/时间什么都不弹（连续调参会连弹十几条）。

**哈希**：`ALL/TAIL/FALL/WALL/TALL/DALL/AALL/RALL`、15 个 `SEG`、`TOAST` 与上一版
逐字节相同 —— 这轮没有动一个像素。采集只多出最后一行：

```
GROUP:OK(atBack=0,n=1,2,ch=1,1,txt=THEME DARK|ALERTS 2/5)
```

`atBack=0` 是按键那一帧的计数（必须是 0）；`n=1,2` 是两次退出的累计次数；`ch=1,1`
是其中“真的改过”的次数（第二次进去什么都不选就退出）；`txt` 压单选与复选两条文案
分支。**反向跑过一次**：把 BACK 的 `closeGroup(true)` 改成 `(false)`，该行变成
`GROUP:FAIL(atBack=0,n=0,0,ch=0,0,...)`，确认不是空转。

**资源**：`sizeof(TactApp)` 21 → 22 个指针，RAM 47916 → 47940 B（+24）、Flash
375070 → 375746 B（+676），COM4 `loop=68~70 fps fail=0 drop=0`。

## 2026-12-13 toast 首次弹出：宽度不再从 0 缓动（修“横向先缩到中间再张开”）

用户反馈：第一次从光标卡片变成 toast 时，如果两者宽度差得多，水平方向会很慢、
像“光标移到中间再向两边展开”，从第二条起就正常。

**成因**：`g_toastW` 初值 0，而两个入口只有 `say()`（cold）会把它设成目标值。
`tact_notify()` 走的是队列路径，`popToast(false)` 不设宽度，于是弹出后
`updateToastTimers` 从 0 开始缓动（`g_toastW += (tw - g_toastW) * dt*12`）。
而卡片四边的**水平目标就是由它算出来的**（`updateFocusTarget`：`64-tw/2` 与 `tw`），
等于目标自己从中心往外长，四边去追一个移动目标 —— 观感就是横向先缩到中间再张开、
比纵向慢一截。第二条起 `g_toastW` 已是上一条的宽度，位移很小，所以看不出来。

**改法**：宽度缓动只为“卡片已经开在屏上、只是换下一条文字”服务。判据用上一帧真正
画出来的 `toast.x`（> .9 才是完整开着），其余情况（cold、已收完、正在收拢）直接
取目标宽度。顺带给 `toastWidth()` 加 128 上限：47 字节文本能算出 300px 卡片，
四边跑到屏幕外（x 为负）。

**验证**：新增 PC 端 `native-check/entry_toast.cpp`（`build_toast.bat`）逐帧打印
卡片四边与缓动宽度。修复前第一条 `toastW` 15→29→40→…，卡片宽度 100→67→78
（先缩后张）；修复后第一帧即为 86，宽度 100→87 单调收敛。连续两条排队的情形
（卡片仍开着）仍是缓动过渡：`toastW` 32→47→60→…，卡片 32→107 单向伸长、高度不动。

自检新增最后一段 `TOASTW`（跑在 `FAULT` 之后，不碰任何像素）：

```
TOASTW:OK(w=750,tw=750)
```

判据是“弹出那一帧的宽度已等于目标”（探针 `o[3]/o[4]`，十分之一像素）。把
`tact_card.cpp` 的条件临时退回 `if (cold)` 重跑，该行变成
`TOASTW:FAIL(w=318,tw=750)`，说明这条自检不是空转。

**哈希**：`ALL/TAIL/FALL/WALL/TALL/DALL/AALL/RALL`、15 个 `SEG`、`TOAST` 与上一版
逐字节相同（自检里的 toast 每段都从 `say()` 或卡片仍开着时接续，走不到这条路径）。
采集只多出 `TOASTW:` 一行，采集脚本收尾标记相应改为 `TOASTW:`。

**资源**：RAM 47916 B（不变）、Flash 375070 → 375128 B（+58），COM4
`loop=68~70 fps fail=0 drop=0`。

## 2026-12-13 单选视觉与回调提示：父行去计数、圆心生长、复选/单选弹 toast

三条用户可见的改动，第一次动了单选那一段的像素（`RSEG`/`RALL`），其余八段
（`ALL/TAIL/FALL/WALL/TALL/DALL/AALL/SET/RADIO`）与 15 个 `SEG` 逐字节不变。

- **单选组父行不再写数字**：`accCount()` 对单选组返回空串（从前是“第几项/总数”）。
  选中态在圆环上本来就看得见，右边留给展开箭头；而且“2/3”容易和 `value()`
  的语义值（10/20/30）混。复选组仍是“已勾选/总数”，一个像素没动。
- **圆心有了和复选同一条生长曲线**：从前只在 `c > .5` 时硬切出 3×3；现在
  `z = JR(5*c)`、从 1px 涨满到 5px（环内净空正好 5×5，上限收到 `c=1`，
  再大会和环边粘成一坨）。`c=0.5` 时仍是 3×3，和旧版在同一时刻同尺寸。
- **卡片接管选中行时补上 `K_RADIO`**：展开/收起期间选中行由 `drawExpandCard`
  绘制、`drawList` 跳过它，而那张“要补画右侧信息”的类型表里原来没有 `K_RADIO`，
  于是选中的那一行在开合途中圆环会整个消失几百毫秒（`K_CHECK` 早就有，单选漏了）。
- **demo：单选/复选变化时弹 toast**（`appChanged` → `tact_notify`）。文案由
  `changeText()` 统一生成：`key:值`（key 取 `user`，没挂就退回 `n`，字库只有大写
  所以转成大写），单选子项再带 `序号/总数`，例如 `THEME:20 2/3`、`TEMP:1`。
  顺便把“回调里读什么”演示成一行：名字来自 `user`、值来自 `tact::value()`。
  自检固件里这条 toast 是关掉的（`#if !TACT_SELFTEST`）——它会在后续若干帧盖住
  画面，冻结哈希就不再是纯绘制结果；文案本身改由 `MSG` 行校验，只格式化不上屏。

**哈希**：`RSEG` 九段与 `RALL`（`C41F596B` → `C0B95A7B`）按预期变化，其余全部不变。

```
MSG:OK(THEME:10 1/3|BRIGHT:55)
FAULT:OK(put=1,items=1,spring=1,keep=1,keepAll=1,two=1,msg=1,fault=69)
```

**资源**：RAM 47884 → 47916 B（`changeText` 的 24 B 静态缓冲 + 对齐），
Flash 374352 → 375070 B，COM4 `loop=68~69 fps fail=0 drop=0`。

## 2026-12-13 修四处真问题：溢出兜底、恢复信号、put 边界、双写路径

上一轮“库化”之后做了一次自查，发现自己留下的四个问题——其中两个是上轮 P0 只
治了表面（故障位可见了，但兜底动作本身还在破坏数据）。本轮全是修，不加功能。

- **溢出兜底不再踩坏合法项**：`mk()` 池满时返回独立的垃圾桶槽 `g_faultItem`
  （从前返回 `&g_items[CAP_ITEMS-1]`，调用方接着写 `v/on/a/b`，等于把最后一个
  合法项的值改成了溢出项的值——屏上“某个设置自己变了”，重启又好了）。
  `newSw()` 弹簧池满时用备用弹簧 `g_faultA/g_faultB`（从前指向池内最后一槽，
  两行赋值会把那个开关的动画清零）。代价 106 B 静态 RAM。
- **恢复与复位分成两个信号**：`restoreDone()` 改调 `restored()` 钩子
  （`TactApp` 加 1 个指针，`static_assert` 20→21）。从前两者共用
  `changed(nullptr)`，应用分不开“把出厂值写回存储”和“刚从存储装好、不能回写”，
  只能二选一：复位不落盘，或每次开机擦一次 flash。
- **`put()` 有了容量边界**：新增 `put(arr, n, cap, it)` 与数组模板重载，
  容量由编译器算（`Item *a[7]` 就是 7）。放不下置 `MF_PUT(64)` 并一个都不写
  （半放会留下“父项没有子项”的残局，比少一行更难查）。demo 的
  `g_displaySub[7]`/`g_soundSub[9]` 恰好顶满，多一行从前就是静默写坏隔壁数组。
- **模型写入只剩一条路**：`tact_shell_input.cpp` 五处直写（时间页、选项滚轮、
  数值面板、列表开关/复选、图标页开关）全部改成 `setTime/setOpt/setNum/setOn`，
  并抽出 `setTime()` 让 `itemSetValue` 的 `K_TIME` 分支也复用它。删掉重复的
  `clampi(0,100)`。上轮注释里“程序设与用户点同一条路”当时只对 K_RADIO 成立，
  这轮才真的对所有控件成立。
- **零碎**：`MF_ACC` 拆成 `MF_ACCCOUNT(8)` / `MF_ACCMIX(32)`，诊断能区分
  “子项超上限”和“check/radio 混用”；`radioGroup` 先判 `cnt` 再建（从前先建满
  再截断，多出的项白占项池与叶子表）；删掉从未被赋值的 `Item::defi`（`resetAll`
  的 `K_OPTS` 分支靠“0 恰好等于构造值”在工作，现改为显式 `i = 0`）；
  `g_changes` 进 `#if TACT_SELFTEST`。

**哈希**：`ALL/TAIL/FALL/WALL/TALL/DALL/AALL/RALL` 与 15 个 `SEG` 全部与上一版
逐字节相同——这轮没动一个像素。`SET` 行按新语义更新（`cb=2,5,5`、`r=1`、
`app=5`：`restoreDone` 不再产生 `changed`），并新增最后一段 `FAULT`：

```
SET:OK(w=1,0,1,1,q=1,1,cb=2,5,5,r=1,sel=0,v=10,10,0,55,fault=0,app=5)
FAULT:OK(put=1,items=1,spring=1,keep=1,keepAll=1,two=1,fault=69)
```

`FAULT` 段直接验证兜底：`put` 放不下时一个不写、项池溢出后第 56 项的值不变、
弹簧池溢出后 `a/b` 仍是两根不同弹簧，`fault` 必须正好 `69`（1+4+64）。

**资源**：`sizeof(Item)` 108 → 104 B（删 `defi`），RAM 47908 → 47884 B
（垃圾桶槽 + 备用弹簧 − 删除的字段 + 新钩子），Flash 373718 → 374352 B。
COM4 `loop=70 fps fail=0 drop=0`。

## 2026-12-13 统一值访问器 + 语义值 + put/user

把“每个 kind 一套读写”收成“所有 kind 一对函数”，这是从“应用私有框架”往
“通用库”靠的那一步。纯新增，绘制路径一个字节没动。

- **`tact::value(it)` / `setValue(it, v)` / `setValueQuiet`**：开关/复选 → 0/1；
  单选子项 → 语义值；单选组 → 当前选中项的值；数值 → `v`；选项 → `i`；
  时间 → `h*60+m`；复选组 → 已勾数量。两条不变量写进自检：`value(组) ==
  value(选中子项)`、`setValue(x, value(x))` 恒为 0。
- **单选组语义值**：`radioGroup(n, sub, labels, vals, cnt, defIdx)` 新重载，
  `Item` 加 `const int *vals`。值不再是“第几项”，插一项不会让旧存档指错人。
- **`Item::user`（`const void *`）**：应用侧的稳定身份，引擎完全不碰。`n` 是
  显示文案，改文案就把 NVS key 弄坏了。于是回调只剩一行
  `save(it->user, tact::value(it))`。
- **`tact::put(arr, n, it)`**：父项 + 全部子项按顺序追加，“子项紧跟父项”这条
  布局约束从应用侧移进库。demo 的 DISPLAY / SOUND 已改用它（生成的数组逐格相同）。
- **哈希**：`ALL/TAIL/FALL/WALL/TALL/DALL/AALL/RALL` 与 15 个 `SEG` **全部零变化**，
  548 行采集只有 `SET:` 一行内容变了（新增 `v=10,10,0,55` 三个探针）。
- `sizeof(Item)` 100 → 108 B，RAM 47452 → 47908 B（+456），Flash 373492 → 373718 B，
  `loop=70 fps fail=0 drop=0`。

## 2026-12-13 写回门面 + 模型故障位

- **新增写回 API**：`tact::setOn/setNum/setOpt/setIndex`（走 `commit()`，与用户
  按键同一套模型变更）、`set*Quiet` + `restoreDone()`（批量恢复只报一次
  `changed(nullptr)`）、`getIndex()`、`radioGroup()`。
- **模型故障位**：`mk/newSw/newAcc/newOpts/addLeaf` 溢出不再静默复用末槽，
  置 `MF_*` 位，`tact::modelFault()` 可查。以前池满会让两项共用一个 Item。
- **单选组不变式**：`normalizeRadios()` 保证组内恒有一项 `on`（init 与 resetAll 后）。
- **结构防错**：`sizeof(TactApp)` 断言（按位置初始化，错位不会报错）；`ROOT_COUNT`
  收口三处 `lvl().count = 8`；`commit()` 的计数只在自检固件累加。
- **哈希**：`ALL/TAIL/FALL/WALL/TALL/DALL/AALL/RALL` **全部零变化**（逐字节相同），
  只新增 `SET:` 行。
- RAM 47452 B、Flash 373492 B，`loop=70 fps fail=0 drop=0`。

## 2026-12-13 单选组 K_RADIO

- `K_RADIO`：与 `K_CHECK` 同布局（9×9），面换成圆环 + 圆心点，复用开关的
  `on/defv` 与 a/b 弹簧。放进 `acc()` 即单选组，组内互斥、不可为空，父行计数报
  "第几项/总数"。
- `TactApp.changed(const Item*)` 收口为唯一出口 `commit()`：共 7 个提交点
  （开关/复选/单选/OPTS/NUM/TIME/整批复位）。
- **哈希**：`ALL/TAIL/FALL/WALL/TALL/DALL/AALL` 不变（主脚本从不进 DISPLAY 列表）；
  `RALL` 为新增段。
- 容量实测后上调：items 56、leaves 44、开关弹簧 32、弹簧 96。

## 2026-12-13 展开组收尾三项

- 删 `arrow` 弹簧，`>` 固定在 `x+116`（原来是"光标落到标题行箭头右跑 4px"）。
- 引导条 `x+5 → x+6`，与标题文字首列同列；**只挪线，行内容不动**。
- 展开组去掉密度淡入（单色屏上的淡入是有序抖动，整组字在闪雪花）；五根行高
  弹簧改同一组参数 → 整块由一条水平直边推出，不再逐行参差。
- **哈希**：`ALL/FALL/DALL/AALL` 变（都扫过"选中行是组"的帧，差异是 `>` 少了
  4px 位移）；`TAIL/WALL/TALL` 回到基线。

## 2026-12-13 展开组开合同帧 + 光标锁子项

- `g_accOpen` 一变，当帧就写 `cam.t`（开：父行置顶；合：被 clamp 拉回），子项高度
  同帧起跳——整屏下滑和子项长出是同一个动作，不再是"先长完再滚"的两段式。
- 展开期间光标关在子项区间内（`kidOf == g_accOpen`），UP 顶到第一项就轻推，
  回不到标题行；回父行只能 BACK。
- 卡片走**静止目标几何**（`rowYT + cam.t`），`camGlide` 只换 cam 自己的参数。
  **教训**：卡片去追一个本身在动的目标 → 落后十几像素"发飘"。
- `ACC` 探针加 `spread`（五根行高散布，必须恒 0）。**教训**：弹簧会过冲，
  min/max 初值不能假设 0..1，否则 1.022 的过冲会被当成上界。

## 2026-12-12 展开式分组 K_ACC + 复选行 K_CHECK

- 子项在父行下方原地长出（不换层），父行右侧显示 `n/5`，组外行压暗到 40%，
  左侧引导条随子项高度累加（上限 48px）。
- 三行子窗 + `accScroll`；父行置顶；子项缩进（文字 `x+14`、勾选框 `x+112`、
  卡片左边界 9）。
- `SEG:A_*` 为新增段；`ALL/TAIL/FALL/WALL/TALL/DALL` 不变。
