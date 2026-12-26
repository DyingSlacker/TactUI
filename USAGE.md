# TactUI 库使用文档

128×64 单色 OLED 的弹簧动效 UI 库。四个按键（UP/DOWN/OK/BACK）驱动主页、
图标菜单、嵌套列表、数值/选项/时间面板、对话框、通知卡片与多屏纯显示小组件；
全部动画由传入的 `dt` 积分，内核不读墙上时钟、不碰硬件、不用堆。

| 库 | 内容 | 依赖 |
| --- | --- | --- |
| `lib/TactUI` | 硬件无关内核：弹簧、像素原语、卡片/toast、导航、转场、模型构造器 | 仅 C++ 标准库 |
| `lib/TactUI_Arduino` | ESP32-C3 平台层：`tact::begin/tick/setInput`、SSD1306 异步刷屏、按键消抖 | Arduino + espressif32 |

换项目 = 换一份应用内容文件（见 §5），引擎不动。设计哲学、工程结构与自检基线见
[README.md](README.md)，版本变更摘要见 [CHANGELOG.md](CHANGELOG.md)。

## 目录

§1 快速开始 ／ §2 硬件配置 ／ §3 自定义输入 ／ §4 菜单模型 ／ §5 内容接缝（含 5.1 选项回调）
／ §6 多屏纯显示小组件 ／ §7 通知与多线程 ／ §8 内核 API 与移植契约 ／ §9 确定性与自检

（§4 是查得最多的一节：构造器、值域、步进、单选/复选、展开组、存档读写的规矩都在那里。）

## 1. 快速开始

把两个库目录放进项目的 `lib/`，PlatformIO LDF 自动发现，无需 `lib_deps`。

```cpp
#include "tact.h"                      // 一个头文件拿到全部便捷 API
void setup() { Serial.begin(115200); tact::begin(); tact_ui_init(); }
void loop()  { tact::tick(); }
```

默认即参考接线（SDA=8 / SCL=9 / 1 MHz / 0x3C，UP=3 / DOWN=4 / OK=5 / BACK=6，
低有效 + 内部上拉），跑起完整 demo UI。`tact::begin()` 必须在 `tact_ui_init()`
之前；`tact::tick()` 内部完成真实 dt、按键轮询、update/draw/present、脏页差分送屏。

完整 demo 内容（菜单树/页面/数据）在 `src/demo_app.cpp`，它定义了引擎需要的
`const TactApp TACT_APP` 函数表。自建应用时复制该文件、按 §5 替换内容即可，
引擎和平台层不用动。

## 2. 硬件配置（`tact::Config`）

```cpp
tact::Config cfg;
cfg.sda = 4; cfg.scl = 5; cfg.i2cClock = 400000UL; cfg.oledAddr = 0x3C;
cfg.pinUp = 10; cfg.pinDown = 11; cfg.pinOk = 12; cfg.pinBack = 13;
tact::begin(cfg);
```

| 字段 | 默认 | 说明 |
| --- | --- | --- |
| `sda` / `scl` | 8 / 9 | I2C 引脚（可被 build_flags 的 `TACT_OLED_SDA/SCL` 改默认） |
| `i2cClock` | 1000000 | I2C 时钟（`TACT_I2C_CLOCK` 同上） |
| `oledAddr` | 0x3C | SSD1306 地址 |
| `pinUp/Down/Ok/Back` | 3/4/5/6 | 按键 GPIO，低有效 + 内部上拉；**设 -1 禁用该键**，改由 `setInput` 注入 |
| `frameLockEnabled` | false（`TACT_FRAME_LOCK`） | 锁帧总开关；false = 全速运行（历史行为） |
| `frameLockFps` | 60（`TACT_FRAME_LOCK_FPS`） | 锁帧目标帧率 1..1000；`0` 也视为关闭 |

### 锁帧（frame lock，可选）

锁帧只改变 `update/draw/present` 的调用频率，`dt` 仍取真实经过时间，所以动画速度与
轨迹不变，只是渲染/入队次数变少。注意目标帧率低于约 30 fps 时会撞上内核 `dt` 截断
（33 ms）上限，动画会略慢于真实时间。编译期可用 `-DTACT_FRAME_LOCK=1 -DTACT_FRAME_LOCK_FPS=60`
设置默认值，也可在运行期随时切换：`tact::setFrameLock(true, 75)` / `tact::setFrameLock(false, 0)`。

```cpp
tact::Config cfg;
cfg.frameLockEnabled = true;   // 打开锁帧
cfg.frameLockFps = 60;         // 目标 60 fps
tact::begin(cfg);
```

`tact::begin()` 可重复调用：先拆旧刷屏流水线再按新配置重新初始化。
兼容入口 `tact_port_begin()/tact_port_tick()` 等价于默认配置的 `begin()/tick()`。

## 3. 自定义输入（`tact::setInput`）

注册的回调每帧在 GPIO 按键轮询的同一位置被调用，在其中注入按键沿即可；
消抖/长按逻辑由调用方负责。可与 GPIO 按键并存，也可把按键引脚全设 -1 完全替代。
传 `nullptr` 取消注册。

```cpp
void encoderPoll() {
  int d = readEncoder();                              // 自己的编码器读取
  if (d > 0) { tact_key_down(TACT_DOWN); tact_key_up(TACT_DOWN); }
  if (d < 0) { tact_key_down(TACT_UP);   tact_key_up(TACT_UP); }
  if (buttonPressed()) { tact_key_down(TACT_OK); tact_key_up(TACT_OK); }
}
// setup()：tact::begin(cfg); tact::setInput(encoderPoll); tact_ui_init();
```

**按键语义**（注入沿即自动获得）：

| 键 | 生效沿 | 行为 |
| --- | --- | --- |
| UP / DOWN | 按下沿 | 导航，按住自动连发（先慢后快） |
| OK / BACK | 松开沿 | 确认 / 返回（支持长按判定） |
| BACK 长按（主页） | 按住 >0.7 s | 睡眠 |
| OK 长按（K_HOLD 行） | 按住充能满 | 恢复出厂（`resetAll`） |

## 4. 菜单模型（`tact_model.h`）

公共构造器从静态池分配，**只能在 `buildModel` 钩子内调用**：

```cpp
tact::Item *bright = tact::num("BRIGHTNESS", 80);
tact::Item *inv    = tact::sw("INVERT", false);
tact::Item *sub[]  = { bright, inv };
tact::Item *disp   = tact::group("DISPLAY", sub, 2);
tact::leaf(bright); tact::leaf(inv);   // 开关/数值行必须进叶子表，弹簧才跟随
```

| 构造器 | 类型 | 交互 |
| --- | --- | --- |
| `item(n, k)` | 任意 | 通用入口 |
| `num(n, v, min=0, max=100, step=5)` | `K_NUM` | 数值面板。**取值域可配**：面板按 `step` 步进、进度条按 `(v-min)/(max-min)` 归一、`setNum` 按同一范围夹取。约束 `0 <= min < max <= 999`（整数三位），非法域置 `MF_NUMRANGE` 并退回默认 |
| `fnum(n, v, min, max, step, dec)` | `K_NUM` | **定点小数行**：样式、面板、步进、夹取、存档与 `num()` 完全相同，只是显示时多一个小数点。`v/min/max/step` 都是**放大 10^dec 倍**的整数：`fnum("TEMP", 246, 200, 300, 10, 1)` 屏上显示 `24.6`，`value()` 返回 `246`。`dec ∈ 0..2`；放大后总字符数超过面板槽位（5）或 `dec` 非法 → 退回整数显示并置 `MF_NUMRANGE` |
| `sw(n, on)` | `K_SWITCH` | 开关 + 通知 |
| `opts(n, options, cnt)` | `K_OPTS` | 选项滚轮，**项数不设 3 项上限**（上限 `CAP_OPTS = 12` 只是防误传）。文字数组**必须长期有效**（`static` 或字面量数组）：引擎只存指针、不复制 |
| `time(n, h, m)` | `K_TIME` | 时/分两段调整 |
| `group(n, sub, cnt)` | `K_GROUP` | 进入子列表（嵌套最多 4 层） |
| `acc(n, sub, cnt)` | `K_ACC` | 展开式分组：子项在父行下方原地长出，**子项须紧跟父项放进同一 items 数组**；上限 5 项 |
| `check(n, on)` | `K_CHECK` | 复选行（9×9 方框 + 中心实心块，选中时中心块从 1px 涨满到 5px）；引擎不自动弹提示 |
| `radio(n, on)` | `K_RADIO` | 单选行（9×9 圆环 + 圆心点，圆心走同一条生长曲线）。放进 `acc()` 即成单选组：组内互斥、恒有且只有一项选中，**父行不显示计数**；按已选项不取消、不回调。**单独放**（不在组里）时没有组可互斥，语义退化成复选：再按一次可以取消，`setOn(r, false)` 也生效 |
| `radioGroup(n, sub, labels, vals, cnt, defIdx)` | — | 带**语义值**的重载：`vals[i]` 是第 i 项的值（落盘/上报用这个，不用下标）。往组里插一项不会让旧存档指错人 |
| `radioGroup(n, sub, labels, cnt, defIdx)` | — | 单选组快捷构造：一次建好 `cnt` 个 `radio()` + 父 `acc()`，并**自动** `leaf()` 各子项；`defIdx` 是默认选中项（越界/负数落到第一项）。`sub` 由调用方提供，子项仍须紧跟父项放进 items 数组 |
| `action(n, fn)` | `K_ACT` | **动作行**：按 OK 直接调 `fn(it)`（`fn` 为空则落到 `TactApp.onAct`）。不换层、不弹固定文案、不参与 `resetAll`，行右侧画 `>` 表示“按下去会发生点什么”（接了 `TactApp.rowValue` 且返回非空时改为右对齐状态文本）。这是应用往菜单里挂“命令”的口子，不用改动引擎 |
| `dialog(title, body, kind, ok=0, cancel=0)` | `K_DIALOG` | 确认对话框（变体见下） |
| `leaf(it)` | — | 登记叶子（重置时按默认值复位） |

**数组重载（推荐）**：`opts(n, tab)`、`group(n, sub)`、`acc(n, sub)`、
`radioGroup(n, sub, labels[, vals], defIdx)` 另有一组“项数由数组长度推出来”的
重载。为什么要有：项数写得比数组长就是越界读（绘制、取值、面板滚动都会踩），
而运行时查不出来——那个多写的数本身是合法的。重载让编译器替你数，
`radioGroup` 的三个数组长度不一致会直接编译失败（`static_assert`）。

参数类型是“数组的引用”，所以**只能传数组变量**；`opts("M", {"A","B"})` 这种
花括号列表会编译失败——那是临时数组，出了这一行就销毁，而引擎存的是它的地址。
返回 `TactApp` 时也一样，顺序都无所谓。

其余类型用 `item()`：`K_HOLD` 长按恢复出厂、`K_SYNC` 加载框（标题取行文案、窗口随文字
自适应，结束调 `syncDone`）、
`K_INFO` 弹通知（文案取 `it->info`，图标取 `it->icon`）、`K_OFF` 睡眠、
`K_CHART` 缩放进入小组件 `chartWidget()` 指定的屏（缺省第 0 屏）。

**对话框变体**（`dialog()` 的 `kind` 取 `TactDlgKind`，见 `tact_ui.h`）：

| kind | 图标（动画划出） | 默认按钮 |
| --- | --- | --- |
| `TACT_DLG_ASK` | 问号 | 两键 `[CANCEL, OK]` |
| `TACT_DLG_DONE` | 对勾 | 单键 `OK` |
| `TACT_DLG_WARN` | 1px 空心三角 | 单键 `OK` |
| `TACT_DLG_ERROR` | 叉 | 单键 `OK` |

"标题"就是 `title`（同时作为列表行名）；`body` 是分隔线下的正文。
`ok` 为空按 `"OK"`，`cancel` 为空时 ASK 给 `"CANCEL"`、其它变体为单键。
引擎统一排版（图标槽 + 标题 + 分隔线 + 正文 + 按钮），确认结果经
`TactApp.dlgResult(it, choice)` 回调（左键 0、右键 1；BACK 取消不回调）。
需要完全自定义内容时再填 `TactApp.dlgContent`（非空即接管）。

`Item` 常用字段：`n` 名称、`info` 提示文案/对话框正文、`icon` 通知图标
（`TactToastIcon`，仅 `K_INFO` 生效，见 §7）、`v` 数值、`on` 开关态、
`sub/subCount` 子表、`dlgKind` 对话框变体、`btnOk/btnCancel` 按钮标签、
`kidOf/kidIdx` 展开组子项回指（`acc()` 自动回填，普通行为 0）。
`resetAll`（长按 RESET / ERASE 对话框）按 `defv/deftime/defi` 复位。

**展开组**（`acc` + `check`）：父行原地展开，不换层。子项必须**紧随父项**放在
同一个 items 数组里（如 `{VOLUME, KEY TONE, ALERTS, TEMP, ..., UPDATE, VIBRATE}`，
子项紧跟父项、后面的普通行排在子项之后，`count` 计入全部行），
`acc()` 会回填 `kidOf/kidIdx`。父行右侧的计数**只有复选组有**（“已勾选/总数”）：
单选组的选中态在圆环上本来就看得见，再写个“2/3”既多余、又容易和 `value()`
返回的语义值（10/20/30）混。想拿单选组的序号用 `getIndex()`，拿值用 `value()`。
展开时五根子项高度弹簧用**同一组参数**（响应 `.34`、
阻尼 `.76`），整组是一个等高块，被一条水平直边从父行下沿“推”出来：裁剪带下界
取父行下沿、上界取 `行顶 + 16*k`，各行等高且行距正好等于这个高度，五条带首尾相接，
所以揭示边是一条直线，不是逐行参差的阶梯。组外行压暗到 40% 密度；父行右侧从
`>` 变成 5 点 `v`（复选组同时显示 `n/5`，`/` 已在 5×7 字库内；单选组不报数字），
左侧画引导条（长度随子项高度累加，上限 48px）；光标直接落到第一个子项，
BACK 收起并回到父行。收起用 `.19`
临界阻尼，子项行高在光标落回父行前归零。同一时刻只展开一个组（`g_accOpen`）。
父行文字仍是 `x+6`（与普通行同一条左基线），**引导条画在 `x+6`**——和文字首列
同一列，竖着长在标题文字正下方；它原本是 `x+5`，挂在字形左缘外面一像素，看起来
是“线比标题偏左”，所以单独右移 1px。只是这根线动，行内容与右侧 `n/5`、`>` 都不动。

展开期间的几何规则（与参考稿一致，缺一条就会“跟 demo 不一样”或“动画看着怪”）：

1. **父行置顶**：`cam.t = rowYT(父行)`，子项占满其余高度。只保证“选中行可见”
   的话 5 个子项会排出屏外，屏上只剩一行半。
2. **3 行子窗**：子项多于 3 个时 `accScroll`（响应 `.3`、阻尼 `.76`）跟随光标，
   光标越出窗口就整体上移到 `j-2`，滚动条按子项进度显示。
3. **子项缩进**：子项行文字 `x+14`、复选框 `x+112`，焦点卡片左边界落在 `9`
   （普通行是 `1`），所以卡片只包住子项文字而不是整行。父行文字与普通行同基点
   `x+6`，只有引导条对齐到这一列（见上）。
   - **`>` 位置固定**：右侧箭头一律画在 `x+116`（卡片里是 `116.f`），不随光标
     右移。曾经用一根 `arrow` 弹簧把选中行的 `>` 推 4px（`arrow.x*4`），读起来
     是“光标一落到标题行箭头就往右跑”，已整根删除（`tact_state` /
     `tact_internal` / `tact_api` / `tact_config` 里的注册一并清掉，实际注册
     弹簧 82 → 81）。
4. **两套几何不能混用**（这条最容易踩）：`rowY`（+`cam.x`+`accScroll.x`）是
   **绘制**用的动画值，`rowYT`（+`cam.t`+`accScroll.t`）是**目标**值，子项在
   目标几何里只有 0 / 16 两档。相机目标、滚动上限、焦点锚点用目标值；一切
   画到屏上的 y 用动画值（含 `drawExpandCard` 里那行选中行文字）。
   - 相机上限误用动画值 → 子项每长高一点上限就抬一点，`cam.t` 被夹着一点点
     往上爬，整屏像在追着布局跑。
   - 焦点卡片误用动画值 → 卡片去追一个自己也在动的行，追过 4px 再被拉回。
   - 绘制误用目标值 → 选中行比上下邻居先到 32px，屏幕直接裂开一行。
5. **相机滑行**：相机目标一次跳超过一格（只可能是展开组开合）时，`camGlide`
   把相机临时换成近临界阻尼 `GLIDE_RESP/GLIDE_DAMP`（`.36/.76`）一次滑到位，
   吸附后交还给列表滚动的 `.28/.55`。用列表那档手感走 32px 会冲过头 3~4px、
   晃四十多帧。**只换 cam 自己的参数**：卡片四边一律保持列表常态的
   `MOVE/BOUNCY` + lead，不然光标会跟着相机慢慢挪，整段开合都在滑（“发飘”）。
6. **开合与滚动同帧**（参考稿里 `L.cam.t` 与 `kid.o.t` 每帧一起写）：`g_accOpen`
   一变，`cam.t` 当帧就按新布局写值（开：父行顶部 `rowYT(父行)`；合：普通列表
   规则，此时 `rowYT` 已把子项按 0 高算，于是 `clamp` 把 `cam.t` 拉回原位），
   子项高度弹簧同帧起跳——整屏下滑和复选框从父行里长出来是**同一个动作**。
   相机目标是整段跳变，靠 §5 的 `camGlide` 一次滑到位（32px）。
   - 不要再拆成“先长完再滚”的两段式：滚动比子项晚十几帧，看屏上是两个动作。
   - 卡片仍走**目标**几何（`rowYT + cam.t`，见 `anchorListAt`）：目标静止，
     卡片 5 帧内到位，之后等内容和相机追上来。试过开合途中改成动画几何
     （`rowY + cam.x`）：卡片去追一个本身在动的目标，落后十几像素、整段开合
     都在慢慢滑，读起来就是“光标发飘”。这比白卡先行十几像素难受得多。
7. **展开期间光标关在子项里**：参考稿 `visIdx` 在 `grp` 展开时只返回该组的
   kids，所以按 UP 顶到第一个子项就边缘轻推，回不到标题行；要回父行只能按
   BACK（先收起，再把光标送回父行）。`step()` 用 `kidOf == g_accOpen` 求子项
   区间 `[lo, lo+subCount)`，区间外一律轻推。
8. **可见性只看行高**：子项画不画由 `accRows[k].x < .02f` 决定，**不能**看
   `g_accOpen`——BACK 会立刻把它清零，那样整组子项会在一帧里闪没。组外行的
   压暗用 `dimS` 的动画值（不用 `g_accOpen`），否则收起瞬间会看到密度跳变。
9. **不要给开合加密度淡入**：子项文字/复选框一律画满，父行的 `v`/引导条/`>`
   在 `accProg` 跨过半程时整体硬切。单色屏上的“淡入”就是有序抖动点阵，开合途中
   整组字都在闪雪花、半截字还叠着麻点，比硬切脏得多（参考稿的
   `text(m.n, x+14+on, y+4+on, 1, 1)` 本来就没有这一层）。

**容量**（静态分配）：根图标 `ROOT_COUNT` = 10（启用补字库时含第 10 格“中文测试”；
`TACT_CJK_FONT=0` 时为 9；每页 4 格，共 3 页，页数与指示器行程自动跟随，末页不足
4 项整行居中）、菜单项池 80（实 71，`sizeof(Item)` = 168 B、池共 13440 B；实测见
`native-check/count.exe` 的 `sizeof(Item)` 行）、
叶子 64（实 55）、开关弹簧 56（实 48）、通用弹簧 128（实注册 116，留 12）、嵌套 4 层、
展开组子项 5。关闭补字库时实际用量为根图标 9 / 项 52 / 叶子 40 / 开关弹簧 30 /
弹簧 98。超限**不再静默**：构造器、`addLeaf()`、`put()` 溢出时置 `MF_*`，
`tact::modelFault()` 非 0 就说明这棵菜单树已经和代码意图不一致了。

故障位（`g_modelFault` 已加宽到 `uint16_t`）：`1` 项池满 /
`2` 叶子表满（含 `tact::leaf(nullptr)`：空指针不进表，记一笔让调用方查得出）/
`4` 开关弹簧池满 / `8` 展开组构造非法 / `16` 选项数非法（<1 或 >`CAP_OPTS`）/
`32` 展开组混用（check + radio）/ `64` `put()` 容量不足 /
`128` **展开组子项没紧跟父项**（`verifyAdjacency()` 在每次 `tact_ui_init` 末尾
递归走一遍全部可达列表；摆错只会“展开后错位”，不崩，所以必须显式查）/
`256` 数值行取值域非法（已退回默认 0..100/5）/
`512` 列表里有空槽（`nullptr`，已填成一行空白动作行）/
`1024` 内容接缝缺必填钩子（`TactApp.buildModel` 为空，菜单树根本没建）。

关键是溢出的**兜底不再踩别人**：项池满时后续项落到一个独立的垃圾桶槽（从前复用
池内最后一槽，调用方接着写 `v/on`，等于把最后一个合法项的值改成了溢出项的值——
屏上是“某个设置自己变了”，断电重启又好了）；开关弹簧池满时用两根备用弹簧（从前
指向池内最后一槽，赋值会把那个开关的动画清零）。扩菜单前先跑
`native-check/entry_count.exe` 实测，再回填 `CAP_*` 与四个 `static_assert`。

### 空槽与误用兜底：写错一行，设备不会重启

`Item *root[8] = {a, b, c};` 剩下五格是 `nullptr` —— 静态数组默认零初始化，
编译器不会提醒。这类“少填一格”在绘制端是每一行一次空解引用，ESP32 上就是一次
重启，串口里只有一段 backtrace。现在三层兜住：

| 位置 | 表现 | 故障位 |
| --- | --- | --- |
| 根表 / 普通组子表里的空槽 | `tact_ui_init` 末尾填成一行空白动作行（`K_ACT`，按 OK 无反应，**也不会惊动 `TactApp.onAct`**），光标能经过 | `512` |
| 展开组子项数组里的空槽 | `newAcc()` 顶成空复选行（按 `kidIdx` 各占一个）并写回数组；绕开 `newAcc()` 手写的子表在 `tact_ui_init` 里补同一套 | `8` |
| 普通组 `sub == nullptr` 但 `cnt > 0`，或 `cnt == 0` | 归一成空组，并且**进不去**：按 OK 没反应（零行的层没有可框的行，`cur()` 也就没有值可取） | `8` |

为什么填 `K_ACT` 而不是 `K_OFF` 或 `K_INFO`：前者按下会睡眠、后者会弹一张空
toast，都比“什么都不发生”更误导人。空槽还挂了一个**空函数**：空行是 `K_ACT`，
按下本该走 `runAct()`，而它没带函数时会落到 `TactApp.onAct` —— 引擎自动补出来的
空行去喊“我这行被按了”，应用只能看到一个 `n == ""` 的项，既处理不了也忽略不干净。

代价是 1008 B 静态 RAM（一个空槽项 168 B +
五个空子项槽 840 B），换来“误用不重启”。

构造期还顺手归一了三处以前会“静默变成别的东西”的参数：

- `num()` 的步长：`vstep` 是 `int16_t`，`0..999` 域里 `step = 500` 不再被截成 244；
- `time()` 的时分：构造期夹进 `0..23 / 0..59`（以前 `25:70` 会一路画上屏，
  `resetAll()` 复位的也是这个非法值）；
- `group()` / `acc()` 的空表配正数项数：归一成空组，并置故障位。

### 另外三类“写错一行”的兜底

上面那一组是**构造期**的兜底；下面这三处是**运行期**的，都是“模型被动过之后
引擎还得活着”：

| 场景 | 以前 | 现在 |
| --- | --- | --- |
| 裸项：`tact::item(n, K_SWITCH / K_CHECK / K_RADIO)` 直接放进列表 | 绘制端读 `m->a->x`，空指针 → 重启 | 按 `on` 画静止态（真实的开/关，只是没有过渡动画）。要动画请用 `sw()/check()/radio()`，它们会分配弹簧并进叶子表 |
| 运行期把当前行清空（面板 / 时间页 / 对话框里 `lvl().items[sel] = 0`） | `step()` 直接解引用 `cur()` → 重启 | 三个分支入口判空，按键变成“没反应”（draw/update 早就判过空，漏的是按键路径） |
| 图标位放了 `K_NUM / K_OPTS / K_TIME / K_ACC`（图标页没有列表行可进） | 按下去弹一条 `NAME ON`，其实什么都没发生 | 只有 `setOn()` 真的改了值才弹提示、才做图标弹跳 |

裸项为什么不去补弹簧：补了也**不会动**——开关动画靠叶子表每帧写 `a->t`，
没 `leaf()` 过的项没人推它。所以“按模型值静止”是唯一诚实的画法；想要动画就
老老实实用构造器（它们会自动 `leaf()`，`radioGroup()` 连这一步都代管了）。

### 弹簧注册表：满了会静默丢动画

`CAP_SPRINGS` 是“被积分的弹簧”的静态上限。以前满了 `addSpring()` 直接 return：
那根弹簧从此不被积分，**模型值照改、屏上不动**——表现和“按键坏了”一模一样，
而且只在你比 demo 多加了几行时才出现。现在两件事一起改：

- 满了置 `MF_SPRINGS`（`2048`），`tact::modelFault()` 查得出来；
- 上限 128：demo 实测注册 116 根（含应用侧 3 根演示旋钮与 `g_faultA/g_faultB`
  两根备用），留 12 根余量给应用加行；关闭补字库时 98 根。旧上限 112 不够容纳
  启用补字库后的菜单（116 根）。

加行之后如果 `modelFault()` 报 2048，去 `tact_config.h` 加 `CAP_SPRINGS`（每根
占 4 B 指针），别去查按键。

## 5. 内容接缝（`TactApp`）

引擎不含任何具体内容，每帧经应用侧定义的 `const tacti::TactApp TACT_APP`
函数指针表读取。完整自定义应用包含 `tact_internal.h`（与 `src/demo_app.cpp`
相同），即可使用绘制原语、`g_root`、`say()` 与共享状态；只用默认 demo 内容则
无需接触它。

**怎么填这张表：用名字，不用位置。**

```cpp
constexpr TactApp makeApp()
{
  TactApp a{};                  // 全空 = 全部走缺省
  a.buildModel = buildModel;    // 只填自己用得到的
  a.changed    = appChanged;
  return a;
}
const TactApp TACT_APP = makeApp();
```

按位置的列表（`{buildModel, appInit, ...}`）也能编过，但把两个同类型钩子写反时
编译器一句不响，症状是“某一页显示了隔壁钩子的内容”，翻到那一页才发现。具名赋值
把这类错变成编译错误；`constexpr` 保证这张表仍是常量初始化（留在 flash、不占
RAM、没有运行时初始化代码）。加字段时同步改 `tact_app.h` 末尾的字段数断言即可。

| 组 | 钩子 | 职责 |
| --- | --- | --- |
| 模型 | `buildModel()` | 调构造器搭菜单树、填 `g_root[0..ROOT_COUNT-1]`（开补字库 10 格 / 关 9 格）、`leaf()` 登记 |
| | `init()` | 冷启动数据复位（每次 `tact_ui_init` 调用） |
| 设置 | `motion()` / `brightness()` | 0..100：全局动效速度 / 送屏对比度 |
| | `invert()` / `calm()` | 送屏反相 / 临界阻尼（关回弹） |
| | `autoSleep()` | 空闲超 `sleepSec`（初值 `TACT_SLEEP_SEC` 默认 40 s，运行期可调）后每帧询问“当前允许自动睡眠吗”；应用忙（如长按 PTT）返回 `false` |
| | `iconOn(n)` | 第 n 个图标的开关态 |
| 动态内容 | `rowLabel(it)` | 行标题/图标名/面板与对话框标题/toast 标题的动态文案；返回 `nullptr` 回退 `Item::n`（见 §5.2） |
| | `rowValue(it)` | `K_ACT`/`K_INFO` 列表行右侧状态文本（右对齐，替代 `>`）；返回 `nullptr` 维持 `>` |
| 页面 | `drawHome(density)` | 主页内容 |
| | `drawIcon(n, x, y, t, on)` | 第 n 个图标画笔，`t` 为 0..1 动效进度 |
| 小组件 | `widgetCount()` / `drawWidget(i, density)` / `widgetAnchor(i)` / `chartWidget()` | 见 §6 |
| 数据 | `dataTick(dt)` | 每帧推进应用数据 |
| | `temp()` | 主页大数字字符串（4 个滚动槽位，如 "24.6"） |
| 浮窗 | `dlgContent(x, y)` / `loadContent(x, y)` | 对话框（可空：非空接管内容）/ SYNC 加载框内容（x,y 为内容原点；标题/宽度取 K_SYNC 文案自适应，XOR 叠画在白→黑填充上，见下） |
| | `dlgResult(it, choice)` | 对话框确认回调（左键 0 / 右键 1；BACK 取消不调用） |
| | `syncDone()` | 加载结束提示（通常调 `sayFrom/say`） |
| 回调 | `changed(it)` / `restored()` | 值真变了 / 冷启动批量恢复收尾（见下节） |
| | `groupClosed(g, changed)` | 展开组收起**落定**后（约 BACK 后 .2s），`changed` 是“这一趟组内有没有发生过提交”（脏标记，A→B→A 也算改过） |
| | `onAct(it)` | `K_ACT` 动作行的集中兜底：项自己没带函数时才走到这里（统一打日志/上报/按 `user` 分派） |

设置类钩子直接返回自己菜单项的值即可（demo：`return g_motion->v;`）。

**SYNC 加载框（`K_SYNC`）**：标题取该行显示文案（`Item::n`，`rowLabel` 可动态覆盖），
窗口宽度由引擎按 `textWidth(标题)+11`（左右各 5px 内边距 + 行末 1px 格宽）自适应，
取偶数并夹到 `[56,128]`，始终以 x=64 居中，高度固定 35。自定义 `loadContent(x, y)`
里用 `tact::loadTitle()` / `tact::loadWidth()` 取标题与宽度即可随标题伸缩。卡片与 toast
共用白→黑抖动填充（`toastMix`）：进入时先铺白再碎成点阵退黑，关闭时反向聚白，因此回调
内容必须用 XOR（`text/rect` 的 `mode=2`）叠画，白底时呈黑字、黑底时呈白字；
`loadContent` 留空时只画卡片框与填充。

**每个钩子都可以不填**，缺省行为如下（都不会崩）：

| 字段 | 留空时 |
| --- | --- |
| `buildModel` | 菜单树是空的，屏上一片黑；唯一记故障位的（`MF_HOOK = 1024`） |
| `init` / `dataTick` / `syncDone` / `dlgResult` / `changed` / `restored` / `groupClosed` / `onAct` | 事件直接丢掉（不报错、不排队） |
| `motion` / `brightness` | 50（库的默认手感）/ 100（满对比度） |
| `invert` / `calm` / `autoSleep` / `iconOn` | `false`（不反相 / 保留回弹 / 不擅自熄屏 / 图标画“灭”态） |
| `rowLabel` / `rowValue` | 空指针：显示 `Item::n` / `K_ACT`、`K_INFO` 行右侧画 `>`（与旧版逐像素一致） |
| `drawHome` / `drawIcon` / `drawWidget` / `loadContent` | 该内容留黑；卡片框、转场、光标、进度条照常（加载框仍画白→黑填充） |
| `widgetCount` / `widgetAnchor` | 只有 1 屏（翻不过去）/ 屏幕中心 |
| `chartWidget` | 0（`K_CHART` 落第 0 屏） |
| `temp` | 空串（主页温度槽位全是空格） |
| `dlgContent` | 用引擎的通用对话框布局（`Item` 的 `dlgKind`/按钮标签） |

## 5.1 选项回调：状态在模型上，回调只做副作用

所有设置只有一份真相——`Item` 上的 `on / v / i / time`。引擎在**提交点**（值已经
写进模型、屏幕还是旧帧）调一次 `changed(it)`，全引擎只有 `commit()` 这一个出口。
三种需求分工明确：

| 需求 | 走哪条路 |
| --- | --- |
| 每帧都要用的值（动效速度、对比度、反相、图标开关…） | 读值钩子 `motion()/brightness()/invert()/calm()/autoSleep()/iconOn()`，引擎每帧拉一次 |
| “发生了变化”这件事（写 NVS、下发外设、上报） | `changed(it)`，一次真正变化一次调用 |
| 要提示用户（单项开关） | 在 `changed` 里调 `tact_notify("SAVED", TACT_TOAST_CHECK)`（入队，下一帧 update 展开）。按一下就是一个完整动作，即时报最直接 |
| 要提示用户（单选/复选组） | **不要**在 `changed` 里弹：toast 是模态的（1.2 s 内按键全被吞），连选三项会被打断三次回放；而且“结果”本来是组里最终是什么。改用 `groupClosed(g, changed)`，退出组时汇总报一次。demo 的文案是 `THEME DARK` / `ALERTS 2/5`（见 `groupText()`） |
| 要提示用户（数值/选项/时间） | 什么都不弹：连续调参会连弹十几条，屏上本来就看得到 |

引擎侧保证：

1. **先写模型、再回调**，所以回调里读到的一定是新值；
2. **一次真正变化只调一次**：重复按同一项、数值在 0/100 上继续按、单选里按
   已选中项、选项在首尾继续推——都不算变化，都不调；
3. 在按键处理的**输入阶段同步**调用，一帧最多一次；
4. `it == nullptr` 表示**整批复位**（`resetAll()`：长按 RESET、ERASE 确认），
   应用按“重读全部设置”处理。

回调的调用点就是设置会被提交的那几处：开关/复选/单选（列表与图标页）、选项滚轮
（`step()` 的 `K_OPTS`）、数值面板（`K_NUM`）、时间两段（`K_TIME`）、整批复位。
想加新的可写状态，就在改完模型的下一行调 `commit(it)`，别在绘制/更新里补。

**回调里不要做的事**：改模型（会绕开 UI 的动画与弹簧）、改光标/层级、直接
`say()`/`popup()`（那是输入阶段重入）。要联动界面就改数据，让界面下一帧自己读；
要提示就走 `tact_notify()`。

demo 的 `appChanged` 只累加计数：`runRadioScript` 里整段只有两次真实选择，所以
引擎的 `g_changeCalls` 与应用侧计数都必须正好是 2（多一次 = 有重复回调，少一次 =
有变化被吞掉）。

### 展开组的“离开”信号：`groupClosed`

单选/复选组的结果本质是**这个组最终是什么**，不是每一次搬动。而 toast 是模态的
（`toastBlocking()` 期间按键全被吞），逐项弹会把连续调参切成一段段：

- 选三项 → 3 × 1.2 s 的“迟到回放”，回放时用户早就不在那一行了；
- 弹窗期间背景被压暗，刚选中那一行正好看不见。

所以引擎给了第二条路：`groupClosed(g, changed)`，在**整组收回到父行之后**调一次。

| 项 | 说明 |
| --- | --- |
| 触发点 | `closeGroup(true)`：BACK 收起展开组（睡眠/换层走 `closeGroup(false)`，不报） |
| 时机 | 五根行高弹簧归零那一帧（约 BACK 后 .2 s），**不是**按键那一帧——否则 toast 盖住收起动画、立刻变模态把 BACK 的余韵也吞掉 |
| `changed` | 引擎的**脏标记**：进组时清零，组内任何一次真实提交（`commit()` 里按“父项回指”判定）都会置位。进去看一眼又出来 = `false`；A→B→A 也是 `true`——用户确实动过，此时汇报“现在是什么”（回到 A）比“什么都没发生”更诚实。要“净变化”语义的应用自己比较 `groupClosed` 拿到的当前值 |
| 脏标记作废 | 同一趟里再展开别的组、换层、睡眠、`resetAll()` 都会把待汇报标记与脏标记清掉，不会错发到下一层 |

```cpp
static void appGroupClosed(const Item *g, bool changed)
{
  if (!changed) return;                    // 进去看一眼又出来：不打扰
  tact_notify(groupText(g), TACT_TOAST_CHECK);  // "THEME DARK" / "ALERTS 2/5"
}
```

`groupText()` 的分支：单选组报**选中项的名字**（这才是用户要的结果，`getIndex()` +
`g->sub[k]->n`），复选组报“已勾/总数”。默认 5×7 字库只有 `A-Z 0-9 - . : > / ?`，
所以 demo 的 `labelKey()` 对 ASCII 组名取 `user` 截 9 字符并转大写；启用补字库
（`TACT_CJK_FONT=1`）后，含非 ASCII 字节的文案按 UTF-8 码点整字拷贝（不截半个
汉字），中文组名可原样出现在提示里。

**不建议**把它做成“退出才生效”（暂存值 + 离开时提交）：那会把“模型唯一真相”换回
双份状态，而且 BACK 在这个 UI 里是“收起组”不是“取消”，语义对不上。这里只是**汇报**，
值在按下那一刻就已经改了、`changed(it)` 也已经调过了。

### 写回：程序改值走同一个出口

只有“读”是不够的——设置只有一份真相，读写必须对称。**修改模型只有一个入口**：
`tact::setOn / setNum / setOpt / setIndex / setValue`（内核侧同名函数），而按键处理
内部也调它们——列表开关、图标页开关、数值面板、选项滚轮、时间两段全都是
`setXxx(..., true)`，不再各写一遍 `it->on = ...; commit(it);`。于是判重、夹范围、
回调次数只有一份实现：在 `setOn` 里加的任何不变式，用户按键不会从旁边绕过去。
“程序设”和“用户点”的动画、回调次数因此完全相同。

| 需求 | 用法 |
| --- | --- |
| 从 NVS 恢复设置 | 逐项 `setXxxQuiet()` 静默写入（不回调），最后 `restoreDone()` 发一次 `restored()`（**不是** `changed(nullptr)`） |
| 响应外部事件改一项 | `setXxx()`；真的变了才返回 1 并回调一次 |
| 读当前值 | 直接读 `it->on / it->v / it->i`；单选组用 `tact::getIndex(group)`（-1 = 无选中） |

```cpp
// 冷启动：模型先按出厂值建好（defv 保持出厂值，ERASE 才复位得回去），
// 再把存的值静默盖上去，末尾统一报一次。
tact::setNumQuiet(g_bright, nvs.bright);
tact::setIndexQuiet(g_theme, nvs.theme);
tact::setOnQuiet(g_invert, nvs.invert);
tact::restoreDone();   // 一次 restored()：只重读，不要回写存储
```

`restored()` 与 `changed(nullptr)` 是**两个钩子**，别混：后者来自 `resetAll()`
（ERASE / 长按 RESET），应用该把出厂值写回存储；前者是刚把存储里的值装进来，
**绝不能回写**。合成一个信号时只能二选一——复位不落盘，或每次开机擦一次 flash。

**不要**把 NVS 的值当构造参数传给 `num()/sw()`：那样 `defv`（复位值）会一起变成
存的值，ERASE 会把“上次存的值”当“出厂值”复位回去，复位语义直接坏掉。

返回值语义：`1` = 值真的变了（已回调）；`0` = 类型不符 / 越界 / 值没变。
`setOn(radio 项, false)` 恒返回 0——单选组不允许空。

### 统一值访问器：所有控件同一张脸

按 `kind` 分支读写值是“应用私有框架”和“库”的分界线。`tact::value(it)` /
`tact::setValue(it, v)` 把所有“有值”的控件收成一对函数：

| 控件 | `value()` | `setValue()` |
| --- | --- | --- |
| 开关 / 复选 | 0 或 1 | `v != 0` 即置真 |
| 单选**子项** | 它的语义值（组没给值表时是组内下标）——这是**身份**不是状态 | `v != 0` 即选中本项 |
| 单选**组** | 当前选中项的值 | 按**语义值**选；表里没有就返回 0，不猜 |
| 数值 | `v` | 夹到该项的 `vmin..vmax`（`num()` 的第 3/4 个参数） |
| 选项 | 下标 | 下标，越界拒绝 |
| 时间 | `小时*60 + 分钟` | 同一个编码 |
| 复选组 | 已勾数量 | 不支持（“把数量设成 3”没有语义）——要整组读写用 `bits()/setBits()`，见下 |

两条可依赖的不变量（**对 `hasValue(x)` 为真的项**；单选子项是例外，见下一节）：

1. `value(组) == value(当前选中的那个子项)`；
2. `setValue(x, value(x))` 恒为 `0`——读出来再写回去不会多一次回调。

于是“用户改了哪一项就存哪一项”只剩一行：

```cpp
static void appChanged(const Item *it)
{
  if (!it) { reloadAll(); return; }        // 整批复位 / 冷启动恢复收尾
  saveSetting(it->user, tact::value(it));  // user 是构造时挂的稳定 key
}
```

`radioGroup` 的语义值重载把“值”和“下标”解耦：

```cpp
static int vals[3] = {10, 20, 30};         // 落盘存 10/20/30，不是 0/1/2
g_theme = tact::radioGroup("THEME", sub, labels, vals, 1); // 三个数组同长，编译器核对

tact::setValue(g_theme, 30);               // 按值选，不用记下标
tact::setValueQuiet(g_theme, nvs.theme);   // 恢复同理
```

上面这条是**单点**路径：回调进来时已经有一个 `it`，它一定有值。要遍历整棵树
批量落盘，先看下一节的 `hasValue()`。

`it->user` 是应用侧的稳定身份，引擎完全不碰它：`n` 是屏上文案，改文案就把存储
key 弄坏了。`put()` 代管“父项 + 全部子项按顺序摆进数组”，那条布局约束不必再手抄：

```cpp
int n = 0;
n = tact::put(g_sub, n, bright);   // 普通行占 1 格
n = tact::put(g_sub, n, theme);    // 父项 + 3 个子项，一次摆好
```

传**数组**时走模板重载，容量由编译器算出来（`g_sub[7]` 就是 7 格）；放不下时
一个都不写、置 `MF_PUT`，不会越界写相邻静态数组。传裸指针（堆上的动态数组）
要自己给容量：`put(arr, n, cap, it)`。

### 定点小数行：`fnum()`

`fnum()` 不是新控件，是 `num()` 的小数显示模式——**同一个 `kind`**。所以面板、步进、
进度条、夹取、`value/setValue`、`hasValue`、存档全部原样复用，只有“把 `v` 变成
字符串”那一步多一个小数点。

```cpp
tact::fnum("TEMP",   246, 200, 300, 10, 1);  // 20.0..30.0，每次 ±1.0，屏上 24.6
tact::fnum("OFFSET", -35, -50,  50,  5, 2);  // -0.50..0.50，每次 ±0.05
```

三条要记住的：

1. **值永远是整数**，按 `10^dec` 放大。`value(fn)` 给 `246` 而不是 `24.6`——落盘
   存 `int`、上报时自己除以 `10^dec`。用放大整数而不是 float：夹取/步进/判重/
   比较全是整数运算，没有累加误差（`0.1 * 3 != 0.3` 那类）。
2. **域按放大值给**。`max = 300` 表示 30.0。上限不是 `num()` 的 999，而是“显示
   字符串放得进 5 个槽位”：`dec=1` 时最大 `999.9`，`dec=2` 时最大 `99.99`。
   放不下就退回整数显示 + `MF_NUMRANGE`，不会建出“最高位被裁掉”的项。另因
   `vmin/vmax/vstep` 存在 `int16_t` 字段里，`min/max/step` 还必须落在 `-32768..32767`，
   否则同样置 `MF_NUMRANGE` 并退回默认域（`dec=0` 时 5 位整数如 40000 也在此列）。
3. **负号和小数点都处理了**。`-246` 拆成整数/小数若直接按 C 的整除取余，会得到
   `-24` 和 `-6` 拼成 `-24.-6`；引擎内部按绝对值拆再补符号。这条在
   `native-check/entry_fnum.cpp` 的 `fmt.table` 里有 18 个用例钉着（含 `-0.06`、
   `-2.46`、`0.05` 这类补零的）。

面板里小数点只占 9px（数字占 18px），否则 3 倍字号下 `24.6` 会被摊成 `2 4 . 6`。
整数行的每一位仍是 18px，所以**加了小数支持之后整数行一个像素都没变**。

面板里那串大字还有几处细节，都是“位数一变”、或者“从行里放大到中间”时才会露出来的：

- **负号退出不会压字**：`-0.05 -> 0.00` 时最左槽的字符变成空格。若槽宽直接按
  “现在是空格”算成 0，负号就会被画在左邻数字的同一 x 上（两者重合）。引擎在
  旧字符还在滚出的那几帧里保留它的占宽（`|q| > .02`），所以负号是“向上滚走 +
  跟着整串平移”，不会叠到数字身上。
- **位数变化整串滑过去**：`99 -> 100`、`-0.05 -> 0.00` 都会改变串宽，居中用的右缘
  会跳半个字符宽（9px）。这里有一个水平弹簧（`numSlide`）：`setDigits` 在变化那
  一刻给它一个“与旧布局完全对齐”的初值，随后弹回 0。第一帧与旧画面逐像素连续，
  之后约 0.3s 滑到位，不会瞬移。
- 小数点 4×4 落在基线以上 2px（行 37..40）。贴着基线（39..42）时，3 倍字号下看着
  像从数字身上掉下来的一块。
- **放大那一段和落定后的槽位是同一套推进**：面板展开分两段画（`e<.95` 整串滑向
  居中并放大，`e>.95` 换成逐位槽位）。字库的 `.` 按整格 `6k` 推进，而落定后是 9px
  窄槽 —— 两段各用一套的话，接缝那一帧点右边那几位会整体左跳一个字宽（实测
  `24.6` 的末位 `6` 跳 11px，同帧整串才该走 4px），看起来就是“放大到一半顿一下”。
  所以放大段也按 `numDotAdv(k) = 1.5k + 4.5` 逐字符排（`k=1` 是字库原样的 6px、
  `k=3` 是面板的 9px），小数点画成随 `k` 长的方块（`2×2 → 4×4`，两端与原样/槽位
  逐像素重合，中间连续）。整数行 `dots = 0` 仍走整串一次 `text()`，一个像素不动。
- **负号与个位同一套弹簧**：符号位在最左槽，而它出现/消失的那一帧个位必然也在滚
  （跨过 0 一定经过 `x.00` / `x.05`），两条滚动轨迹是并排摆给眼睛比较的。所以这一位
  不跟“高位慢半拍”排档，`response/damping` 与个位相同（`.24 / .52`）：同帧起滚、
  同帧到位、同样 14% 回弹 —— 负号不是数位，慢半拍反而像卡了一下。
- **值被程序改了也跟着滚**：面板开着时用 `tact::setNum()` 改值（同步远端、恢复存档），
  槽位以前不会动 —— 屏上还是旧数字，而居中宽度已经按新值算过，整串半格错位，
  直到用户自己按一下上下键才对齐。现在 `update` 每帧比一次模型值（`setDigitsFollow`），
  变了就按同一个 `setDigits` 滚过去，值没变是空操作、不打断正在进行的滚动。

### 遍历整棵树存档：先问 `hasValue()`

另一条路是**开机批量恢复、或定期把整棵树落盘**——这时没有 `it`，要自己走一遍
菜单。走之前必须区分“有单值的项”和“没有的”，否则存档里会多出一堆垃圾：

```cpp
for (每个可达的 it)
{
  if (tact::hasValue(it))
    save(it->user, tact::value(it));      // 开关/复选/数值/选项/时间/单选组
  else if (it->kind == K_ACC)
    save(it->user, tact::bits(it));       // 复选组：存位图
  // 其余（分组、动作行、同步行、对话框…）跳过
}
```

`hasValue(it)` 为 `false` 的项有三种，理由不一样：

| 项 | 为什么没有单值 |
| --- | --- |
| 分组、动作行、同步行、对话框、信息行、关闭行 | 它们“按 OK 换层或做事”，`value()` 给的 `0` 只是缺省。存下去，存档里就多出一条 `key=0` 的垃圾 |
| **单选组的子项** | `value()` 是“它是哪个选项”（10/20/30），**不是它的状态**。读出来再写回去等于“选中我”：遍历存档时若照写，恢复过程会把组一项项切过去，**最后一项赢**。单选只存组自己 |
| 复选组 | `value()` 只给“勾了几项”，组合丢了。存 `bits()` |

第二行不是理论：实测 `setValue(DARK, value(DARK))` 在一个**未选中**的子项上会真的
把它选中、还回调一次——看着是“读-写同一个值”，实际是“切组”。PC 端的
`entry_save.cpp` 里两条断言专门钉这件事：`radio.identity`（写回 3 个子项 = 改组 3 次）
和 `save.restore`（把子项也当“有值”时 → `mismatch=1 first='THEME'`）。

demo 的 `appChanged` 是单点回调，用不到 `hasValue`——走到那里的 `it` 一定有值。
需要它的是上面这种“整树遍历”。

### 复选组：`value()` 不够，要存位图

`value(复选组)` 只给“勾了几项”。**勾 AC 和勾 BC 数量相同、组合不同**，存一个
数量等于把组合丢了，`setValue()` 也无法反向恢复（它不知道要勾哪几项）。所以
复选组另有一对：

```cpp
int b = tact::bits(g_alerts);      // 位 i = g->sub[i]->on（demo 默认 TEMP+WIFI = 0b0101）
tact::setBits(g_alerts, b);        // 整组按位图写一次，末尾只回调一次（it = 组本身）
tact::bitsOf(g_alerts, 2);         // 单项查询：WIFI 是否勾上
```

落盘配对就成了：存 `bits(g)`，开机 `setBitsQuiet(g, b)` + `restoreDone()`。
单选组调 `setBits()` 一律返回 `0` —— 互斥由 `setIndex()` 负责，中间态位图对它
没有意义。`setBits` 只动 `K_CHECK` 子项，与 `setIndex` 一样“先整批写模型、
最后回调一次”。

### 动作行：把“按了 OK”交出去

`K_INFO` 是“显示一句固定文案”，`K_ACT` 是“执行我的代码”。后者是应用往菜单里
挂命令的口子，**不用改引擎**：

```cpp
static void onBeep(Item *it) { tact_notify(it->n, TACT_TOAST_CHECK); }

// 挂在 SYSTEM 列表末尾
g_systemSub[8] = tact::action("BEEP", onBeep);
```

也可以只传 `0`，让所有动作行落到 `TactApp.onAct` 一处集中分派（打日志、上报、
按 `it->user` 决定做什么）。**相位与规矩与 `changed()` 相同**：在按键处理的输入
阶段同步调用，所以这里不要改模型/光标/层级、不要 `say()`；要提示用户就
`tact_notify()` 入队。行右侧画 `>`，和分组/提示行同一个视觉提示；若接了
`TactApp.rowValue` 并在该行返回非空字符串，则右侧改画该状态文本（见 §5.2）。

### 5.2 动态行文案与右侧状态

`Item::n` / `info` 是静态文案，只在 `buildModel` 里设置一次。运行时值
（`WIFI: <SSID>`、`RECONNECT` 行的 `BUSY`/`OK`/`FAIL`）走两个只读钩子：

```cpp
static const char *rowLabel(const tact::Item *it)
{
  if (it == g_netName) return netLabel();   // 例如 "WIFI: HOME"；nullptr = 用 it->n
  return nullptr;
}
static const char *rowValue(const tact::Item *it)
{
  if (it == g_reconnect) return netBusy() ? "BUSY" : (netOk() ? "OK" : "FAIL");
  return nullptr;                            // 只对 K_ACT / K_INFO 生效
}
constexpr TactApp makeApp() { TactApp a{}; a.rowLabel = rowLabel; a.rowValue = rowValue; /*...*/ return a; }
```

- `rowLabel(it)`：绘制相位、行焦点卡片测宽与触发提示时调用（每帧每可见行至多
  一两次）；返回 `nullptr` 回退 `Item::n`，返回字符串则替换该标题（列表行含展开子项、
  图标页底栏选中名、面板/展开卡标题、对话框标题、开关与 `K_INFO` 的 toast 标题、
  行焦点卡片测宽）。**不影响** `info` 正文、`opts` 选项文字、对话框正文。
  字符串由应用持有（字面量或长期有效的缓冲；轮转缓冲也安全，指针只需活到下一次
  调用），引擎用完即弃、不复制也不改模型。
- `rowValue(it)`：只对列表里的 `K_ACT` / `K_INFO` 行生效，其它 kind 即使返回
  非空也被忽略（开关/数值/选项/展开组右侧已有自己的控件面）。非空时替代原来的
  `>`，右对齐到 x+121（与数值/选项右值同一条基线）。行宽预算：标签约 ≤15 个
  ASCII 字符时与 `BUSY`/`FAIL` 不冲突；超长标签请自行缩写（引擎不横向裁剪）。
- 两者都可为 `nullptr`：此时与旧版逐像素一致（冻结自检基线不变）。
- 需要动态选项列表（例如扫描到的 SSID）不在这两个钩子里：`opts` 是
  `const char *const *` + `optc` + 当前下标 `i`，请整表替换并在面板关闭时做，
  同步更新 `optc` 与夹好 `i`。

`TactApp.autoSleep()` 是**每帧询问**的谓词：空闲超过 `sleepSec`（初值 40 s，运行期可由
`tact::setSleepTiming()` 调整）后每帧调用，返回 `true` 才熄屏。应用忙时（长按 PTT 录音、OTA、播放提示音等）直接
返回 `false`：`return iconOn(g_autoSleep) && !voiceBusy();`。注意 `idle` 只在菜单
按键事件与 `tact_ui_init()` 时清零，忙完若希望重新计时，用 `tact::idleReset()`（或
`tact_idle_reset()`）清零；也可在 `autoSleep()` 里先调它再返回 `false`。

### 屏幕节能：变暗与自动熄屏（编译期默认 + 运行期可调）

空闲计时 `idle` 每帧累加 `dt`，任意菜单按键按下（未屏蔽时）、`tact_ui_init()`、
`tact_idle_reset()` 清零。变暗/熄屏阈值与变暗倍率在 `tact_config.h` 给编译期默认值，
运行期用 `tact::setSleepTiming()` 随时修改（设置页改完立即生效，下一帧起按新值判断）：

| 宏（默认） | 运行期读/写 | 行为 |
| --- | --- | --- |
| `TACT_DIM_SEC`（`20.0f` 秒） | `tact::dimSec()` / `setSleepTiming` 第 1 参 | `idle` 超过后 `tact_present()` 写入的对比度乘变暗倍率（屏幕变暗）。只看 `idle`，**不看** `autoSleep()`；`<=0` 关闭自动变暗 |
| `TACT_SLEEP_SEC`（`40.0f` 秒） | `tact::sleepSec()` / 第 2 参 | `idle` 超过后每帧询问 `autoSleep()`，返回 `true` 才进 `SC_SLEEP`（完全熄屏）；没接 `autoSleep()` 或 `<=0` 永不自动熄屏 |
| `TACT_DIM_LUM`（`0.35f`） | `tact::dimLum()` / 第 3 参 | 变暗时的亮度倍率（相对当前 `brightness()` 算出的对比度），夹到 `[0,1]` |

```cpp
// 运行期调整（例如设置页的“自动熄屏”选项）：15 s 变暗、60 s 熄屏，倍率 0.25
tact::setSleepTiming(15.f, 60.f, 0.25f);
float off = tact::sleepSec();                       // 读回当前值用于回显/存档
tact::setSleepTiming(TACT_DIM_SEC, TACT_SLEEP_SEC, TACT_DIM_LUM); // 恢复编译期默认（0 关闭）
```

```ini
; 只想改开机默认值：platformio.ini 的 build_flags 里覆盖
-DTACT_DIM_SEC=15.0f -DTACT_SLEEP_SEC=60.0f -DTACT_DIM_LUM=0.25f
```

- 三项属于配置不是动画状态：`tact_ui_init()` 不会重置，掉电后回到编译期默认；
  要记住用户设置由应用自己写 NVS/Preferences，在 `setup()` 里读回后调用 setter。
- 从非 UI 任务改也可以（简单 float 赋值），建议在按键回调/设置变更回调里调。
- 默认值与改动前硬编码（`20.f` / `0.35f` / `40.f`）逐像素一致。熄屏后任意键唤醒；
  首页长按 BACK 0.7 s 手动睡眠、`K_OFF` 行 `sleepNow()` 不受这两个阈值影响。

`K_ACT` 不能放进展开组（`acc()` 的子项只接受 `K_CHECK`/`K_RADIO`，混进别的
类型会置 `MF_ACCMIX`）。

**应用骨架**：

```cpp
#include "tact_internal.h"
namespace tacti {
// 不用自己清 g_nitems/g_nleaves/g_nswsprings：tact_ui_init 在调 buildModel 之前清
static void buildModel() { /* 构造 + 填 g_root + leaf() */ }
static void appInit()    { /* 数据冷启动 */ }
// ... 其余钩子 ...
constexpr TactApp makeApp()
{
  TactApp a{};              // 具名赋值：写错名字当场报错，漏填 = 走缺省
  a.buildModel = buildModel;
  a.init = appInit;
  a.motion = appMotion;
  a.brightness = appBrightness;
  a.changed = appChanged;
  // ... 其余钩子按需填；不填的都走缺省行为（见 §5 的缺省表）
  return a;
}
const TactApp TACT_APP = makeApp();
} // namespace tacti
```

**绘制原语速查**（坐标 float，内部取整；mode：0 清除 / 1 置位 / 2 异或）：

| 原语 | 说明 |
| --- | --- |
| `px(x, y, mode)` | 单像素 |
| `rect(x, y, w, h, mode=1, density=1)` | 填充矩形；density 为淡入淡出密度 |
| `frameRect(x, y, w, h)` | 描边矩形 |
| `text(s, x, y, k=1, mode=1, density=1)` | 5×7 ASCII 基础字库（42 个字形：`A-Z 0-9 - . : > / ?`；`TACT_CJK_FONT=1` 时小写 `a-z` 退到大写字形）+ 9×9 补字库（支持 UTF-8 BMP 中文/全角/半角/标点，精品點陣體9×9 共 12129 字形）。ASCII 每字符占 6·k、缺字按 6·k 推进不落墨（启用补字库时空格 3·k，关闭时 6·k）；补字按 BDF `DWIDTH` 推进（全角 10·k、净宽 9；半角 5·k、净宽 4）且整体上移 1px·k，缺字或关闭补字库时多字节字符占全角 10·k 且不落墨（表内含 U+FFFD，截断的 UTF-8 序列会画替换符） |
| `width(s, k=1)` | 文本像素宽：按 UTF-8 码点累加推进宽再减末尾 1 格（ASCII 6·k、启用补字库时空格 3·k、补字 `adv`·k、缺字 10·k） |
| `shadow(x, y, w, h)` / `dim()` | 卡片阴影 / 全屏压暗 |
| `place(ax, ay, r)` | 缩放转场的内容坐标位移（写 DX/DY） |

整页滑动走 `SLIDE_Y`（不被 `place()` 清零）；裁剪用 `clipL/clipR/clipTop/clipBottom`。
内部通知用 `say(text, icon=TACT_TOAST_NONE)`；线程安全入口见 §7。

**中文字库开关与排版测试菜单**：`TACT_CJK_FONT` 定义在 `tact_config.h`（默认 1），
工程里由 `platformio.ini` 显式传入 `-DTACT_CJK_FONT=1/0`；设为 0 时 `font_cjk.h`
整张表、二分查表与绘制分支都不参与编译，只保留 5×7 英文字库（`env:selftest`
即如此，以维持冻结的 ASCII 基线；`firmware.bin` 670304 B → 约 401 KB，省约
269 KB）。启用时 demo 根图标页第 10 格多出“中文测试”
菜单（关闭时不构建、不占池）：内含开关/数值/小数/选项/时间/单选组/复选组/信息/
对话框/动作行等共 18 项（10 个顶层行），文案混排中文、ASCII 与全角标点（包括 `WiFi 无线`、`USB 模式`
这类小写英文+中文混排，验证小写退到大写后无空档），用来目视检查列表居中、
右对齐、展开缩进、数值面板槽位与 toast 宽度。字形表由
`python tools/gen_font_cjk.py <BDF 路径>`（支持 `.gz`）重新生成；字形来自
精品點陣體9×9（BoutiqueBitmap9x9 v1.92，© 2020-2022《字言字語》Cen-cyun, Liu.
Luke Liu.；SIL OFL 1.1，保留字体名 `BoutiqueBitmap` / 精品點陣體 / 精品点阵体，
授权全文见仓库根 `OFL.txt`）。9×9 格常量 `TACT_CJK_CELL_W/H`、`TACT_CJK_FULL_ADV`
也在 `tact_config.h`，生成脚本会核对一致。`text()` 直接写帧缓冲（`textSpan`）、
开头按整段高度垂直裁剪早退、`wideGlyph()` 带 128 槽 RAM 缓存，中文页稳态
`tact_draw` 由 6.7 ms 降到约 1.5 ms（进页缩放 12.7 ms → 7.25 ms）。

## 6. 多屏纯显示小组件

主页往下翻是任意多屏纯显示页（曲线、仪表盘、电量……），只需三个钩子：

```cpp
int  myCount()              { return 2; }
void myDraw(int i, float d) { i == 0 ? drawChart() : drawPower(d); }
R    myAnchor(int i)        { return i == 0 ? makeR(117, lastY() - 2.f, 5, 5)
                                           : makeR(100, 32, 6, 12); }
```

- **导航**：主页 DOWN 进最近访问的一屏；屏间 DOWN/UP 逐屏翻，边界夹住 + 边缘轻推；
  第一屏 UP/OK/BACK 回主页。菜单 `K_CHART` 的缩放转场落 `chartWidget()` 指定的屏
  （缺省第 0 屏；返回值越界也夹回第 0 屏）。
- **转场**：主页⇄小组件与屏间翻页都是整页上下对滑（同款归一化弹簧手感）；
  滑动期间冻结上下导航，OK/BACK 不冻结。
- **焦点**：每屏必须给 `widgetAnchor(i)`——全局光标卡片附着其上，翻页时四边弹簧
  从旧屏锚点飞到新屏锚点。`density` 传给 `text/rect` 即可参与淡入淡出。

`widgetCount()=1` 时机制完全退化为原单页曲线，像素逐位不变。

### 大号读数：小数点只占半格

2 倍以上的大字（主页温度、展板读数）**不要**直接用 `text(str, x, y, k)` 画带小数点的串：
字库的 `.` 是 2×2 的墨迹，而 `text()` 按整格推进（6px × k），4 倍字号下就是“8px 的墨
占 24px 的格”——点两侧各多出一整格空白，`24.6` 读成 `24.  6`。

引擎侧同一条规矩早就存在于数值面板（`numSlotW()` 给点 9px，数字 18px）；大字号读数
在应用侧照抄即可，demo 的做法在 `src/demo_app.cpp` 的 `bigText()` / `bigWidth()`：

```cpp
// 推进宽度：数字/符号 6k，小数点 3k；点的墨迹贴住格左缘（左留 0、右留 k）——
// 这样两侧空白都正好等于数字之间的间距（数字墨宽 5k、推进 6k）。
static float bigAdv(char c, float k) { return (c == '.' ? 3.f : 6.f) * k; }
```

配套注意两点：

- 定位“读数后面紧跟的东西”（单位 `C`、行尾光标块）要用 `bigWidth()`，它和引擎
  `width()` 同口径（末字符不算右留白）。用 `width()` 会多算一格，块会飘出去 9px。
- 1 倍字号（列表行 `24.6`、曲线标题）保持 `text()` 不动：那里整格推进的空白只有
  1~2px，改了只是白动冻结基线。

## 7. 通知与多线程

```cpp
tact_notify("SYNCED", TACT_TOAST_CHECK); // 任意任务调用；第二参数是图标编号
```

第二参数为 `TactToastIcon` 枚举（`tact_ui.h`），0/1 与旧布尔兼容（`true`=对勾）：

| 值 | 图标 | 动画 |
| --- | --- | --- |
| `TACT_TOAST_NONE`(0) | 无 | — |
| `TACT_TOAST_CHECK`(1) | 对勾 | 7 段折线逐笔划出 |
| `TACT_TOAST_CROSS`(2) | 叉 | 两条对角线先后划出 |
| `TACT_TOAST_WARN`(3) | 警告 | 空心三角轮廓 + 感叹号 |
| `TACT_TOAST_PARTY`(4) | 烟花 | 8 方向粒子迸发 + 拖尾 |

所有图标共用同一条笔划弹簧：卡片展开到 80% 后起划、关闭时反向擦除，占文字
左侧 11px 槽位；越界编号按 NONE 处理。菜单项也可带图标：`K_INFO` 设
`it->icon = TACT_TOAST_PARTY;`，OK 即弹对应动画（demo 的 SYSTEM → TOAST
组就是四个这样的选项）。

文本复制入内部队列（4 条，逐条显示），截断到 47 字节；队列满返回 0 不阻塞。
**不要在 ISR 中调用**。

卡片宽度按当前文本算（`textWidth + 16`，带图标再 `+11`），上限压到 128（屏宽）：
文本填满 47 字节能算出 300px，四边会跑到屏幕外。宽度**只在“卡片已经开在屏上、
只是换下一条文字”时缓动**；本节第一条、上一条已收完、或正在收拢时直接落在目标值
——卡片四边的水平目标就是由这个宽度算出来的（`64 - w/2` 与 `w`），从 0 缓动过去
等于让目标自己从中心向两边长，观感是“横向先缩到中间再张开、比纵向慢一截”，
而且只在第一条或前后宽度差很大时才明显。多线程集成时重写弱钩子 `tact_crit_enter()/tact_crit_exit()`
保护队列（ESP32-C3 平台层已重写为 FreeRTOS 临界区）；单任务无需理会。

## 8. 内核 API 与移植契约

内核（`lib/TactUI`）不依赖 Arduino，公共 API 只有下面几个全局函数（`tact_ui.h`）：

| 函数 | 作用 |
| --- | --- |
| `tact_ui_init()` | 冷启动：初始化模型（含三个池计数器）、弹簧、采样缓冲；可重复调用（等价冷启动） |
| `tact_key_down(k)` / `tact_key_up(k)` | 按键按下/松开沿；越界键忽略，确认/返回在松开沿生效 |
| `tact_update(dt)` | 按真实秒数推进动画，`dt` 截断到 `[0, 33ms]` |
| `tact_draw()` | 重画内部帧缓冲（每像素 1 字节） |
| `tact_present(out, contrast)` | 打包成 1bpp page 布局的 `TACT_UI_FB_BYTES` 字节，并输出对比度 |
| `tact_notify(text, icon)` | 线程安全地排队一条外部通知 toast，由 `tact_update()` 逐个显示 |
| `tact_page()` | 当前底层页面（`TactPage`：BOOT/HOME/CHART/ICONS/LIST/PANEL/DIALOG/TIME/SLEEP）；toast/加载框等覆盖层不改变页面值，对话框/数值选项面板/时间编辑各算一页 |
| `tact_text_width(s, k)` | 文本像素宽（与 `text()`/`width()` 同口径，ASCII 6·k、启用补字库时空格 3·k、补字按 BDF `DWIDTH`、末尾减 1 格；空串/NULL = 0；k 可为小数） |
| `tact_load_title()` | SYNC 加载框标题：当前 `K_SYNC` 项显示文案（`rowLabel` 可覆盖）；未加载时 `""` |
| `tact_load_width()` | SYNC 加载框宽度（`textWidth(标题)+11` 取偶数，夹在 `[56,128]`；未加载时 56） |
| `tact_idle_reset()` | 清零菜单按键空闲计时（供 `autoSleep()` 判断或应用侧活动后重新计时） |
| `tact_set_sleep_timing(dimSec, sleepSec, lum)` | 运行期设置变暗/熄屏阈值（秒）与变暗倍率（0..1）；`<=0` 关闭对应行为，下一帧生效，`tact_ui_init()` 不重置 |
| `tact_dim_sec()` / `tact_sleep_sec()` / `tact_dim_lum()` | 读回当前生效的变暗阈值、熄屏阈值与变暗倍率 |

`tact.h` 另外包含 `tact_view.h`，提供同名 `tact::` 门面：
`tact::textWidth(s, k=1.f)`、`tact::loadTitle()` / `tact::loadWidth()`、`tact::page()`、
`tact::idleReset()`、`tact::setSleepTiming()` 与 `tact::dimSec()` / `tact::sleepSec()` /
`tact::dimLum()`；应用侧
（`drawHome`/`drawWidget` 等回调）做右对齐/居中、按页面暂停采样或差别刷新时
直接调用，不需要 `#include "tact_internal.h"`：

```cpp
const char *s = "ROOM 24.6 C";
text(s, 125 - tact::textWidth(s), 2);        // 右对齐，不再按字数估 x
if (tact::page() != TACT_PAGE_CHART) { /* 非曲线/小组件页：暂停 VU 采样 */ }
// 长按 PTT 进行中：tact::idleReset(); 或 autoSleep() 里 !busy
// 设置页改了自动熄屏时间：tact::setSleepTiming(15.f, 60.f, 0.35f);
```

固定调用顺序 `update → draw → present`；内核不读墙上时钟，同一按键脚本 + 固定
`dt` 在任何平台逐帧像素一致。平台层只需实现这个契约：

```cpp
tact_ui_init();                          // 冷启动，可重复调用
for (;;) {
  // 扫描输入，注入 tact_key_down()/tact_key_up() 沿（消抖自理）
  tact_update(dt_seconds);               // 内部截断到 [0, 0.033]，调用频率不限
  tact_draw();                           // 重画内部帧缓冲
  int contrast;
  uint8_t buf[TACT_UI_FB_BYTES];
  tact_present(buf, &contrast);          // 打包 + 对比度（亮度/闲置变暗）
  // 把 buf 送屏：U8g2 全缓冲格式，8 页 × 128 字节，每字节 8 行、LSB 在上
}
```

顺序固定 update → draw → present。`TactUI_Arduino` 只适配 ESP32-C3 + SSD1306
（raw Wire 1 MHz、异步刷屏流水线、失败自动降级同步），其它平台照契约自写即可。

## 9. 确定性与自检

内核不读墙上时钟、全静态分配，同一按键脚本 + 固定 dt 在任何平台上逐帧像素一致。
`-DTACT_SELFTEST=1`（`env:selftest`）编译**多段互相独立**的脚本化自检，逐帧对
送屏缓冲做 FNV-1a 哈希送串口：

| 脚本 | 输出 | 覆盖 |
| --- | --- | --- |
| 冻结脚本 `runSelftest()`（`src/selftest.cpp`） | `SEG` / `ALL` / `TAIL` / `LEVELS` | 主流程回归门（**已冻结，不要改**） |
| 特征脚本 `runFeatureScript()` | `FSEG` / `FALL` / `NEST` / `SWITCH` | 嵌套列表、层间滑动、选中行开关 |
| 小组件脚本 `runWidgetScript()` | `WSEG` / `WALL` / `WIDGET` | 多屏翻页（临时切 4 屏） |
| toast 图标脚本 `runToastIconScript()` | `TSEG` / `TALL` / `TOAST` | 四种图标 + 外部通知路径 |
| 对话框脚本 `runDialogScript()` | `DSEG` / `DALL` / `DIALOG` | 四种对话框变体 |
| 单选组脚本 `runRadioScript()` | `RSEG` / `RALL` / `RADIO` / `SET` | DISPLAY → THEME：展开、选中态从 LIGHT 搬到 DARK 再搬回、重复按同一项不回调、BACK 收起；`onsBad` 要求组内选中项数逐帧恒为 1（互斥），`cb` 必须是 `1,2,2`（两次真实变化各回调一次、第三次不回调），`app` 是应用侧计数，必须同为 2；收尾另跑写入门面（`SET`）：`setValue` 按语义值选（真变化返回 1、重复设同值返回 0）、`setOn/setNum` 各回调一次、两个 `Quiet` 不回调、`restoreDone()` **不产生 `changed`**（`cb` 必须 `2→5→5`）且 `restored()` 恰好一次（`r=1`）；`v` 要求组值与子项值相等（`10,10`）且开关/数值同源（`0,55`），`setValue(x, value(x))` 必须全部返回 0（自反），表里没有的值被拒绝，`fault` 必须为 0。最后一段 `FAULT` 验证兜底路径：`put` 放不下时一个不写（`put=1`）、项池溢出不再改最后一个合法项（`items=1,keep=1`）、弹簧池溢出后 `a/b` 仍是两根不同弹簧（`spring=1,two=1`），`fault` 必须是 `69`（=1+4+64）。`msg=1` 校验回调提示文案（`MSG` 行打印在 `FAULT` 之前，只格式化不上屏）：单选子项必须格式化出 `THEME:10 1/3`，普通项必须是 `BRIGHT:55` |
| 退出组脚本 `runGroupScript()` | `GROUP` | THEME → 展开、选 DARK、BACK；再展开、什么都不选、BACK。`atBack` 必须是 0（按键那一帧**不许**回调，否则 toast 会盖住收起动画）、`n` 必须是 `1,2`（两次退出各报一次）、`ch` 必须是 `1,1`（只有第一次真的改过）、文案必须是 `THEME DARK` 与 `ALERTS 2/5` |
| toast 宽度脚本 `runToastWidthScript()` | `TOASTW` | 卡片完全收完后弹一条明显更宽的：弹出那一帧的宽度必须**已经等于目标**（`w == tw`）。若宽度从旧值缓动，卡片四边的水平目标会自己从中心往外长，症状是横向先缩到中间再张开；判据直接比较探针的 `o[3]/o[4]`（十分之一像素） |
| 展开组脚本 `runAccScript()` | `ASEG` / `AALL` / `ACC` | SOUND → ALERTS：展开、逐行长出、复选切换、BACK 收起；`A_COLLAPSE` 段锁住收起动画，`closeFrames` 要求子项行高有中间过程（一帧闪没会判 FAIL）；`A_NOTITLE` 段在展开态按 UP，`parentHits` 必须为 0（光标回不到标题行）；`lag` 必须为 0（子项已长出一成而相机还没动 = 两段式）；`spread` 必须为 0（五根行高逐帧全等，把逐行错开加回来就会涨到几十上百） |

当前基线与比对规则见 [README.md](README.md)“像素等价比对自检”，每次基线变更的
逐次变更见 git log。加新功能时另写一段独立脚本验收，不要改冻结
脚本。
