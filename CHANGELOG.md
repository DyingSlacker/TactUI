# CHANGELOG

按时间倒序。每条记录"改了什么、影响了哪几段哈希、为什么"，与
`tools/selftest_capture_latest.txt` 的基线配套。更早的天级明细见
`.workbuddy/memory/YYYY-MM-DD.md`。

基线判定规则：纯重构要求 `ALL` + 全部 `SEG` + `TAIL` 逐项一致；功能/视觉改动
必须写明哪几段变了以及原因。基线值不接受"只更新 ALL"。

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
