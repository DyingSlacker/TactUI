//
// 通用模型机制（构造器/池）、动态字符串、滚动槽位、导航层级栈与页面描述表。
// 具体菜单树由应用侧 buildModel 调用这里的构造器搭建（见 src/demo_app.cpp）。
//

#include "tact_internal.h"

namespace tacti {

// ---------------------------------------------------------------------------
// 菜单模型构造器（通用机制；模型池只被这些构造器触碰）
// ---------------------------------------------------------------------------
static Item g_items[CAP_ITEMS];
int g_nitems = 0;
// 溢出的项统一扔进这个垃圾桶槽，**不再复用池里的最后一槽**：从前的写法里，
// 调用方拿到最后一槽后会继续写 v/on/a/b，等于把第 CAP_ITEMS 个合法项的值
// 改成了溢出项的值（屏上是“某一项自己变了”，断电重启又好了，极难查）。
// 溢出的项彼此仍然共用这一个槽（除非给每项单独分配内存），但已有项不再受害。
static Item g_faultItem;
// 开关弹簧的备用池 g_faultA/g_faultB 定义在 tact_state.cpp：它们要进积分表
// （见 tact_internal.h 的声明），static 在这里就注册不了。
// 选项表兜底：绘制端会读 opts[0]，空表时挂这张内含空串的静态表。
// mk() 里就挂上，所以用 tact::item(n, K_OPTS) 绕过 newOpts 也不会空解引用。
static const char *kEmptyOpts[1] = {""};
// 空槽兜底项。两类空槽必须用不同的对象：
//   · g_nullSlot   —— 列表里没填的槽（根表/普通组），fillNulls 填进去；
//   · g_nullKid[]  —— 展开组子项数组里的空槽，按 kidIdx 一一对应（共享一个会被
//                     后一个槽的 kidIdx 覆盖，也会被 fillNulls 重置掉 kidOf）。
// 两者都用 K_ACT/K_CHECK 这类“按了没事”的行，而不是 K_OFF（会睡眠）或
// K_INFO（会弹空 toast）：空行不做事，是最不容易误导人的表现。
static Item g_nullSlot;
static Item g_nullKid[CAP_ACC_KIDS];
// 空槽专用的“什么都不做”。空槽是 K_ACT，按 OK 会走 runAct()，而 act 为空时
// 会落到应用的 TactApp.onAct——一个引擎自动补出来的空行去通知“我这行被按了”，
// 应用既没法处理（n 是空串、user 是空指针）也没法干净地忽略。挂一个空函数，
// 让“空槽按了没事”这句话真正成立。
static void noopAct(Item *) {}

Item *mk(const char *n, Kind k)
{
  // 容量保护：static_assert 已保证当前模型不越界，这里防后续扩展时悄悄踩坏相邻静态数据。
  Item *it;
  if (g_nitems >= CAP_ITEMS)
  {
    g_modelFault |= MF_ITEMS;
    it = &g_faultItem;
  }
  else
    it = &g_items[g_nitems++];
  // 池槽位复用：先清掉上一轮 buildModel 的残留字段（info/v/on/a/b/sub 等），
  // 否则重复 tact_ui_init() 且模型结构变化时旧值会漏进新项。
  *it = Item();
  it->n = n;
  it->kind = k;
  // 不经过 newOpts 的 K_OPTS（tact::item(n, K_OPTS)）也要有可读的文字表。
  if (k == K_OPTS)
  {
    it->opts = kEmptyOpts;
    it->optc = 1;
  }
  return it;
}
Item *newNum(const char *n, int v, int min, int max, int step)
{
  Item *it = mk(n, K_NUM);
  // 取值域：面板只有 3 个滚动数字槽，画不出 4 位数；进度条按 (v-min)/(max-min)
  // 归一。非法域退回默认 0..100/5 并记一笔 —— 建一个“按下键屏上会缺一位”的项
  // 比拒绝更糟，至少它还能跑。
  if (min < 0 || max > 999 || min >= max || step < 1 || step > max - min)
    g_modelFault |= MF_NUMRANGE;
  else
  {
    it->vmin = (int16_t)min;
    it->vmax = (int16_t)max;
    it->vstep = (int16_t)step; // 与 vmin/vmax 同宽：500 这种合法步长不能再被截成 244
  }
  // 初值夹进域内：否则开机第一帧进度条就顶到边界、面板第一步跳到别的数。
  it->v = it->defv = clampi(v, it->vmin, it->vmax);
  it->hasDef = true;
  return it;
}

// 放大后要占几个字符（含负号与小数点），用来判断面板槽位够不够。
static int numChars(int v, int dec)
{
  const int a = v < 0 ? -v : v;
  int unit = 1;
  for (int i = 0; i < dec; i++)
    unit *= 10;
  int d = 1; // 整数部分的位数（不是放大值的位数：9999 放大 10 倍是 999.9，整数 3 位）
  for (int t = a / unit / 10; t > 0; t /= 10)
    d++;
  return d + (v < 0 ? 1 : 0) + (dec > 0 ? 1 + dec : 0);
}

Item *newFnum(const char *n, int v, int min, int max, int step, int dec)
{
  Item *it = mk(n, K_NUM);
  // 校验由 fnum 自己做，**不复用 newNum 的 999 上限**：那是“整数三位”的约定，
  // 而放大后的整数域本来就可以到 9999（dec=1 时显示 999.9，正好 5 位）。
  // 判据只有一条：显示字符串放得进面板槽位。
  // vmin/vmax/vstep 存在 int16_t 字段里：dec=0 时 40000 仍是 5 字符，能通过
  // 槽位检查却会在写入时回绕成负数，所以同时挡 int16 范围。
  const bool bad = dec < 0 || dec > 2 || min >= max || min < -32768 || max > 32767 ||
                   step < 1 || step > 32767 || step > max - min ||
                   numChars(min, dec) > CAP_NUM_SLOTS ||
                   numChars(max, dec) > CAP_NUM_SLOTS;
  if (bad)
  {
    // 退回整数模式 + num() 的默认域（0..100/5），**值会一起夹进去**：
    // fnum("X", 246, 0, 99999, 10, 1) 退回后屏上是 100，不是 24.6，也不是 246 ——
    // 域和值是一起换掉的，所以别指望“数字还认得出来”。能查的是故障位 MF_NUMRANGE；
    // 为什么不只夹值：值得留在屏上的前提是“域里放得下”，而这个项恰恰是域放不下。
    // 唯一不能接受的是缺最高位（缺位的项肉眼极难发现），所以宁可变整数。
    g_modelFault |= MF_NUMRANGE;
    dec = 0;
    it->vmin = 0;
    it->vmax = 100;
    it->vstep = 5;
  }
  else
  {
    it->vmin = (int16_t)min;
    it->vmax = (int16_t)max;
    it->vstep = (int16_t)step;
  }
  it->dec = (uint8_t)dec;
  it->v = it->defv = clampi(v, it->vmin, it->vmax);
  it->hasDef = true;
  return it;
}
Item *newSw(const char *n, bool on)
{
  Item *it = mk(n, K_SWITCH);
  it->on = on;
  it->hasDef = true;
  it->defv = on ? 1 : 0;
  if (g_nswsprings + 2 <= CAP_SWITCH_SPRINGS)
  {
    it->a = &g_switchSprings[g_nswsprings++];
    it->b = &g_switchSprings[g_nswsprings++];
  }
  else
  {
    // 容量保护：溢出项共用备用弹簧，切一个会让其它溢出项同步动（它们本来就是
    // 一组的错），但**不会重置最后一根合法弹簧**。从前这里指向池内最后一槽，
    // 下面两行赋值会把那个开关的动画清零，看起来是“某个开关自己弹了一下”。
    it->a = &g_faultA;
    it->b = &g_faultB;
    g_modelFault |= MF_SWSPRING;
  }
  *it->a = Spring(on ? 1.f : 0.f, MOVE, BOUNCY);
  *it->b = Spring(on ? 1.f : 0.f, MOVE, BOUNCY);
  return it;
}
Item *newOpts(const char *n, const char *const *opts, int cnt)
{
  // 文字表按指针存（调用方保证数组长期有效），所以不再有“固定 3 槽”的上限，
  // 也不用逐项拷进 Item。空表/非法项数时挂一张内含空串的静态表：绘制端会读
  // opts[0]，挂空指针就是一次空解引用。
  if (!opts || cnt < 1)
  {
    g_modelFault |= MF_OPTS;
    opts = kEmptyOpts;
    cnt = 1;
  }
  else if (cnt > CAP_OPTS)
  {
    // 超上限只截断（保留前 CAP_OPTS 项），不整表丢掉：宁可少几项也别让这一行
    // 变成空串，那看起来是“构造器完全没生效”。
    g_modelFault |= MF_OPTS;
    cnt = CAP_OPTS;
  }
  Item *it = mk(n, K_OPTS);
  it->opts = opts;
  it->optc = cnt;
  it->hasDef = true;
  return it;
}
Item *newTime(const char *n, int h, int m)
{
  Item *it = mk(n, K_TIME);
  // 构造期就夹进合法范围：不夹的话 25:70 会一路画到屏上，resetAll 复位的也是
  // 这个非法值。setTime 夹、构造不夹是两套规矩，应用会以为哪边都行。
  h = clampi(h, 0, 23);
  m = clampi(m, 0, 59);
  it->time[0] = it->deftime[0] = h;
  it->time[1] = it->deftime[1] = m;
  return it;
}
Item *newGroup(const char *n, Item **sub, int cnt)
{
  Item *it = mk(n, K_GROUP);
  // 空表配正数项数 = 进层时遍历空指针数组，第一行就崩。归一成空组：
  // 屏上是一个按了没反应的分组，配合 MF_ACCCOUNT 能查出来。
  if (cnt > 0 && !sub)
  {
    g_modelFault |= MF_ACCCOUNT;
    cnt = 0;
  }
  if (cnt < 0)
    cnt = 0;
  it->sub = sub;
  it->subCount = cnt;
  return it;
}
// 展开式分组：子项必须是**紧随父项**的同一数组元素（见 tact_model.h 的约定）。
// 这里只回填 kidOf/kidIdx，让绘制端能按“父项下标 +1 + kidIdx”算出子行位置。
Item *newAcc(const char *n, Item **sub, int cnt)
{
  Item *it = mk(n, K_ACC);
  if (cnt < 0 || cnt > CAP_ACC_KIDS)
    g_modelFault |= MF_ACCCOUNT; // 高度弹簧按 kidIdx 索引，越界会踩到 dimS
  cnt = clampi(cnt, 0, CAP_ACC_KIDS);
  // 空表配正数项数：subCount 留着正数却让 sub 是空指针，展开时“数得出来、
  // 一行也没有”，还会让 put() 往数组里塞 cnt 个空指针。归一成空组。
  if (cnt > 0 && !sub)
  {
    g_modelFault |= MF_ACCCOUNT;
    cnt = 0;
  }
  it->sub = sub;
  it->subCount = cnt;
  // 子项数组里可能有空槽（应用漏初始化）。空槽不能留着：accOns/accSel/绘制/
  // 互斥四条路径都直接解引用 sub[i]，而“嗅首项判单选组”还要读 sub[0]。
  // 顶成 g_nullKid[k] 并写回数组，让后面所有遍历看到同一份数据。
  Item *first = 0;
  for (int k = 0; k < cnt; k++)
  {
    if (!sub[k])
    {
      g_modelFault |= MF_ACCCOUNT;
      g_nullKid[k] = Item();
      g_nullKid[k].n = "";
      g_nullKid[k].kind = K_CHECK; // 展开组只接受勾选行，空槽也装成复选行
      sub[k] = &g_nullKid[k];
    }
    // 子项只允许两种“有勾选态的行”：复选（K_CHECK）与单选（K_RADIO）。
    // 别的 kind 挂进来没有勾选态可报（accOns/accSel 会恒报 0/空），展开出来
    // 就是几行点了没反应的行；混用 check/radio 还会让“单选互斥”把复选勾清掉。
    // 两种都算“这组构造得不合语义”，构造期就记一笔（同一个故障位）。
    if (!first)
      first = sub[k];
    if (sub[k]->kind != K_CHECK && sub[k]->kind != K_RADIO)
      g_modelFault |= MF_ACCMIX;
    if (k > 0 && sub[k]->kind != first->kind)
      g_modelFault |= MF_ACCMIX;
    sub[k]->kidOf = it;
    sub[k]->kidIdx = (uint8_t)k;
  }
  return it;
}
// 复选行复用开关的 on/defv 与 a/b 弹簧，只换面（见 drawCheck）。
Item *newCheck(const char *n, bool on)
{
  Item *it = newSw(n, on);
  it->kind = K_CHECK;
  return it;
}
// 单选行与复选行共用 on/defv 与 a/b 弹簧（面不同：圆环 vs 方框）。
Item *newRadio(const char *n, bool on)
{
  Item *it = newSw(n, on);
  it->kind = K_RADIO;
  return it;
}
// 动作行：不占弹簧、不进叶子表（没有值可复位），只带一个函数指针。
Item *newAct(const char *n, void (*fn)(Item *))
{
  Item *it = mk(n, K_ACT);
  it->act = fn;
  return it;
}
// 单选互斥：把选中态搬到 it 上。只改模型、不回调——用户按键（confirm 的 K_RADIO
// 分支）与程序设值（tact::setIndex）共用这一份，两条路径的动画和回调才一致。
// 只清同组的 K_RADIO：混组（check + radio）里复选勾不会被“互斥”误清。
// 组类型由 accRadio 嗅首项判定，全是 radio 的组怎么调整顺序都还是单选组；
// 真正的危险是混用，那条已在 newAcc 里记 MF_ACCMIX。
void selectRadio(Item *it)
{
  if (!it)
    return;
  if (it->kidOf)
    for (int k = 0; k < it->kidOf->subCount; k++)
      if (it->kidOf->sub[k] && it->kidOf->sub[k]->kind == K_RADIO)
        it->kidOf->sub[k]->on = false;
  it->on = true;
}
// 展开组布局校验。展开组的行位置是按“父项下标 + 1 + kidIdx”算出来的，所以子项
// 必须真的按这个顺序排在同一个 items 数组里。这条约束由 put() 代管，但应用也能
// 自己手摆数组——摆错的表现是“展开后子项错位/整组不出现”，不崩、难看出来。
// 这里从 g_root 递归走一遍全部可达列表（普通组的子表是另一层，递归进去），
// 只读不写，摆错就置 MF_ADJACENT。depth 上限防止用户把 sub 连成环时死循环。
static void verifyList(Item **items, int count, int depth)
{
  if (!items || count <= 0 || depth > LEVEL_MAX)
    return;
  for (int i = 0; i < count; i++)
  {
    Item *it = items[i];
    if (!it)
      continue;
    if (it->kind == K_ACC)
    {
      const int need = it->subCount;
      if (need > 0 && (i + need >= count || !it->sub))
        g_modelFault |= MF_ADJACENT;
      else
        for (int k = 0; k < need; k++)
          if (items[i + 1 + k] != it->sub[k])
            g_modelFault |= MF_ADJACENT;
    }
    else if (it->kind == K_GROUP)
      verifyList(it->sub, it->subCount, depth + 1);
  }
}
void verifyAdjacency()
{
  verifyList(g_root, ROOT_COUNT, 0);
}

// 空槽兜底（见 tact_internal.h）。根表和各普通组的子表都填：展开组的子表由
// newAcc 负责，这里不碰——它的空槽已经被替换成真项，且顺序必须保持“紧跟父项”。
// 填的是同一个 g_nullSlot（多个空槽共享一行空白），只用它不崩、能读；
// 它的 kidOf/kidIdx 恒为 0，所以不会被当成某个展开组的子项。
static void fillNullSlots(Item **items, int count, int depth)
{
  if (!items || count <= 0 || depth > LEVEL_MAX)
    return;
  for (int i = 0; i < count; i++)
  {
    if (!items[i])
    {
      g_modelFault |= MF_NULLITEM;
      items[i] = &g_nullSlot;
      continue;
    }
    if (items[i]->kind == K_GROUP)
      fillNullSlots(items[i]->sub, items[i]->subCount, depth + 1);
  }
}
void fillNulls()
{
  g_nullSlot = Item();
  g_nullSlot.n = "";
  g_nullSlot.kind = K_ACT;
  g_nullSlot.act = noopAct; // 按下 OK 什么也不发生，也不打扰 TactApp.onAct
  fillNullSlots(g_root, ROOT_COUNT, 0);
}

// 单选组不变式：组内恒有且只有一项 on。归一化只在下标最小者上保留，全关则落到
// 第一项（单选不允许空）。demo 的 THEME 恰好一项 → 这里不改任何东西。
void normalizeRadios()
{
  for (int i = 0; i < g_nitems; i++)
  {
    Item *g = &g_items[i];
    if (g->kind != K_ACC)
      continue;
    // 先补空子项：newAcc 在建的时候就填过一遍，但 tact::item(n, K_ACC) + 自己的
    // 子表可以绕开它。行为保持一致——顶成空白复选行并写回数组，别让 accOns /
    // accSel / 位图存取各自去猜一个空指针该怎么算。
    if (g->sub)
      for (int k = 0; k < g->subCount && k < CAP_ACC_KIDS; k++)
        if (!g->sub[k])
        {
          g_modelFault |= MF_ACCCOUNT;
          g_nullKid[k] = Item();
          g_nullKid[k].n = "";
          g_nullKid[k].kind = K_CHECK;
          g_nullKid[k].kidOf = g;
          g_nullKid[k].kidIdx = (uint8_t)k;
          g->sub[k] = &g_nullKid[k];
        }
    if (!accRadio(g))
      continue;
    int keep = -1;
    for (int k = 0; k < g->subCount; k++)
    {
      if (!g->sub[k] || !g->sub[k]->on) // 手写的 sub 表可能带空槽
        continue;
      if (keep < 0)
        keep = k;
      else
        g->sub[k]->on = false;
    }
    if (keep < 0 && g->sub[0])
      g->sub[0]->on = true;
  }
}
const char *accCount(const Item *g)
{
  // 空指针/空组返回空串：绘制端照旧 width()+text()，空串自然不落一个像素。
  if (!g || g->subCount <= 0)
    return "";
  // 复选组报“已勾选/总数”。单选组不报数字：组内恒有一个勾、圆环上已经看得见，
  // 右边直接留给展开箭头；而且“第几项”容易跟 value() 的语义值（10/20/30）混。
  // 返回空串而不是 nullptr：绘制端照旧 width()+text()，空串自然不落一个像素。
  if (accRadio(g))
    return "";
  char *p = scratch<ScratchId::ACC, 8>();
  snprintf(p, 8, "%d/%d", accOns(g), g->subCount);
  return p;
}
Item *newDlg(const char *title, const char *body, int kind, const char *ok, const char *cancel)
{
  Item *it = mk(title, K_DIALOG);
  it->info = body;
  it->dlgKind = (uint8_t)kind;
  it->btnOk = ok ? ok : "OK";
  if (cancel)
    it->btnCancel = cancel;
  else if (kind == TACT_DLG_ASK)
    it->btnCancel = "CANCEL"; // 询问默认两键；其余变体默认单键
  return it;
}
void addLeaf(Item *it)
{
  // 空指针不能进表：resetAll / updateFeedback 逐项解引用它（tact::leaf(0) 是
  // 公开 API，撞在“下一次复位”或“下一帧开关弹簧”上）。静默跳过不是好答案——
  // 调用方会以为这一行已经在表里了，记一笔 MF_LEAVES 让它查得出。
  if (!it)
  {
    g_modelFault |= MF_LEAVES;
    return;
  }
  if (g_nleaves >= CAP_LEAVES)
  {
    // 进不了叶子表 = 弹簧不跟随 on 变化、resetAll 也不会复位它。
    g_modelFault |= MF_LEAVES;
    return;
  }
  g_leaves[g_nleaves++] = it;
}

// 唯一的回调出口：先计数（自检据此验证“一次变化只回调一次”），再交给应用。
// 放在模型侧而不是绘制侧，是为了保证“回调发生时模型已经是新值，但屏幕还是旧帧”：
// 应用可以在这里同步写 NVS / 下发外设，而要让用户看见提示得走 tact_notify()
// （入队，由 update 在下一帧展开），不能在这里直接 say()，否则会重入输入阶段。
void commit(Item *it)
{
#if TACT_SELFTEST
  g_changeCalls++; // 自检计数器：不该进正式固件的热路径
#endif
  // 展开组内的提交一律记脏：groupClosed 的 changed 就是“这一趟有没有真的改过”。
  // 判定用“父项回指”而不是“下标范围”：同一帧内换组/换层也不会记到别的组头上。
  //   · 子项：it->kidOf 指回展开中的组；
  //   · 整批写（setBits）：it 就是组本身。
  if (g_accOpen && it && (it == g_accOpen || it->kidOf == g_accOpen))
    g_accDirty = 1;
  if (TACT_APP.changed)
    TACT_APP.changed(it);
}

// 动作行分派：项自带的函数优先，其次应用的集中钩子。在输入相位同步调用，
// 与 commit() 同一套规矩（不要改模型/光标/层级；要提示用户走 tact_notify）。
// 两个都没挂就什么也不发生——这是“忘了传函数”的唯一表现，不崩、不占屏。
void runAct(Item *it)
{
  if (!it)
    return;
  if (it->act)
  {
    it->act(it);
    return;
  }
  if (TACT_APP.onAct)
    TACT_APP.onAct(it);
}

// 批量恢复的收尾。刻意不走 commit(0)：那个信号已经被 resetAll 占用，语义是
// “回到出厂值，请写回存储”；这里是“刚从存储装好，别再写回去”。两者合成一个
// 信号时，应用要么复位不落盘（重启又回来），要么每次开机擦一次 flash。
void notifyRestored()
{
  if (TACT_APP.restored)
    TACT_APP.restored();
}

void resetAll()
{
  for (int k = 0; k < g_nleaves; k++)
  {
    Item *it = g_leaves[k];
    if (!it) // 应用直接写了 g_leaves（addLeaf 已挡空，这里是第二道）
      continue;
    if (it->kind == K_TIME)
    {
      it->time[0] = it->deftime[0];
      it->time[1] = it->deftime[1];
      continue;
    }
    if (!it->hasDef)
      continue;
    if (it->kind == K_OPTS)
      it->i = 0; // 选项没有初值参数，构造值恒为 0（原 defi 从未被赋值，已删除）
    else if (it->kind == K_NUM)
      it->v = it->defv;
    else if (it->kind == K_SWITCH || it->kind == K_CHECK || it->kind == K_RADIO)
      it->on = it->defv != 0;
  }
  // 复位后单选组可能变成“两项都 on”或“全 off”（默认值配错就会这样），兜一层。
  normalizeRadios();
  // 整批复位只报一次（it = 0）：应用要重读的是“全部设置”，逐项回报没有意义。
  // 待汇报的收起组也一并作废：这一趟改没改已经被整批变化覆盖，再报一次是噪音。
  g_accLeaving = 0;
  g_accDirty = 0;
  commit(0);
}

// ---------------------------------------------------------------------------
// 写入门面：程序改值必须和用户按键走同一条模型变更路径，否则会出现
// “程序设的值不动画、不回调，用户点的值才动”的两套行为。
// notify = false 只改模型不回调，供冷启动批量恢复；收尾由 restoreDone()
// 发 restored()，与 resetAll 的 commit(0)（“整批复位，请写回存储”）刻意区分。
// ---------------------------------------------------------------------------
bool setOn(Item *it, bool on, bool notify)
{
  if (!it)
    return false;
  if (it->kind == K_RADIO)
  {
    // 组内：不允许空（单选组恒有一项选中），已经是它就不算变化——与按 OK
    // 落在已选项上是同一判据。
    if (it->kidOf)
    {
      if (!on || it->on)
        return false;
      selectRadio(it);
      if (notify)
        commit(it);
      return true;
    }
    // 单独放的单选行没有“组”可互斥，语义退化成复选：允许取消。否则
    // setValue(r, 0)/setOn(r, false) 永远回不来，存档恢复会被卡死在这一项上。
    if (it->on == on)
      return false;
    it->on = on;
    if (notify)
      commit(it);
    return true;
  }
  if (it->kind != K_SWITCH && it->kind != K_CHECK)
    return false;
  if (it->on == on)
    return false;
  it->on = on;
  if (notify)
    commit(it);
  return true;
}
bool setNum(Item *it, int v, bool notify)
{
  if (!it || it->kind != K_NUM)
    return false;
  v = clampi(v, it->vmin, it->vmax); // 与数值面板同一范围（步进是面板的手感，不是模型约束）
  if (it->v == v)
    return false;
  it->v = v;
  if (notify)
    commit(it);
  return true;
}
bool setOpt(Item *it, int i, bool notify)
{
  if (!it || it->kind != K_OPTS || i < 0 || i >= it->optc)
    return false;
  if (it->i == i)
    return false;
  it->i = i;
  if (notify)
    commit(it);
  return true;
}
bool setIndex(Item *g, int i, bool notify)
{
  if (!g || g->kind != K_ACC || !accRadio(g) || i < 0 || i >= g->subCount)
    return false;
  if (!g->sub[i] || g->sub[i]->kind != K_RADIO || g->sub[i]->on) // 空/非单选项：不猜、不改
    return false;
  selectRadio(g->sub[i]);
  if (notify)
    commit(g->sub[i]);
  return true;
}
bool setTime(Item *it, int h, int m, bool notify)
{
  if (!it || it->kind != K_TIME)
    return false;
  h = clampi(h, 0, 23);
  m = clampi(m, 0, 59);
  if (it->time[0] == h && it->time[1] == m)
    return false;
  it->time[0] = h;
  it->time[1] = m;
  if (notify)
    commit(it);
  return true;
}

// 复选组的位图存取。为什么需要：value(复选组) 只能给出“勾了几项”，勾 AC 与勾 BC
// 数量相同但组合不同，落盘后无法还原。位图才是复选组完整的状态。
int accBits(const Item *g)
{
  int b = 0;
  if (!g || !g->sub)
    return 0;
  for (int i = 0; i < g->subCount && i < 31; i++)
    if (g->sub[i] && g->sub[i]->on)
      b |= (1 << i);
  return b;
}
int accBitOf(const Item *g, int i)
{
  if (!g || !g->sub || i < 0 || i >= g->subCount)
    return 0;
  return (g->sub[i] && g->sub[i]->on) ? 1 : 0;
}
// 整组按位图写一次。只动 K_CHECK 子项（单选组的互斥归 setIndex），末尾只回调
// 一次、且报的是组本身（这是“整组换了一份状态”，不是某一行被点了一下）。
bool setAccBits(Item *g, int b, bool notify)
{
  if (!g || g->kind != K_ACC || accRadio(g) || g->subCount < 1)
    return false;
  bool got = false;
  for (int i = 0; i < g->subCount && i < 31; i++)
  {
    // 只写复选行。混组（check + radio）在 newAcc 里已置 MF_ACCMIX，这里跳过
    // 非 K_CHECK 子项，免得把单选行的“互斥不变式”从旁边绕过去一半。
    if (!g->sub[i] || g->sub[i]->kind != K_CHECK)
      continue;
    const bool on = ((b >> i) & 1) != 0;
    if (g->sub[i]->on == on)
      continue;
    g->sub[i]->on = on;
    got = true;
  }
  if (got && notify)
    commit(g);
  return got;
}

// ---------------------------------------------------------------------------
// 统一值访问器：所有控件用同一对函数读写“当前值”，应用侧不再按 kind 分支。
// 开关/复选 → 0/1；单选子项 → 语义值（组给了 vals 就用表里的，否则是下标）；
// 单选组 → 当前选中项的值；数值 → v；选项 → 下标；时间 → 小时*60+分钟；
// 复选组 → 已勾数量（只读：没有“把数量设成 3”这种语义，setValue 对它返回 false）。
// 不变量：value(组) == value(当前选中的子项)；setValue(x, value(x)) 恒为 false。
// ---------------------------------------------------------------------------
int itemValue(const Item *it)
{
  if (!it)
    return 0;
  switch (it->kind)
  {
  case K_SWITCH:
  case K_CHECK:
    return it->on ? 1 : 0;
  case K_RADIO:
    // 子项：组里有值表就用表里的数，否则回落到组内下标（与 getIndex 同值）。
    if (it->kidOf)
      return it->kidOf->vals ? it->kidOf->vals[it->kidIdx] : (int)it->kidIdx;
    return it->on ? 1 : 0;
  case K_NUM:
    return it->v;
  case K_OPTS:
    return it->i;
  case K_TIME:
    return it->time[0] * 60 + it->time[1];
  case K_ACC:
    if (accRadio(it))
    {
      const int s = accSel(it);
      return s < 0 ? 0 : itemValue(it->sub[s]);
    }
    return accOns(it); // 复选组：读“已勾几项”
  default:
    return 0;
  }
}

bool itemHasValue(const Item *it)
{
  if (!it)
    return false;
  switch (it->kind)
  {
  case K_SWITCH:
  case K_CHECK:
  case K_NUM:
  case K_OPTS:
  case K_TIME:
    return true;
  case K_RADIO:
    // 组内子项的 value() 是“它是哪个选项”（语义值 10/20/30），不是“它自己的
    // 状态”：读出来再写回去等于“选中我”，未选中的子项会被真的选中并回调一次。
    // 所以子项不单独存档，只存组。单独放的单选行没有组，语义退化成开关（0/1）。
    return it->kidOf == 0;
  case K_ACC:
    // 复选组的 value() 只是“勾了几项”（够显示、不够落盘），真正的结果是位图；
    // 单选组的值就是选中项的值，可以按单值存取。
    return accRadio(it);
  default:
    return false; // 分组/动作/同步/对话框/信息行：按 OK 换层或做事，没有值
  }
}

bool itemSetValue(Item *it, int v, bool notify)
{
  if (!it)
    return false;
  switch (it->kind)
  {
  case K_SWITCH:
  case K_CHECK:
  case K_RADIO:
    // 单选子项：v 非 0 就是“选中我”（组不允许空，所以 v == 0 一律拒绝）。
    return setOn(it, v != 0, notify);
  case K_ACC:
  {
    // 单选组：按“值”定位到子项，互斥搬动与 setIndex 共用同一份实现。
    if (!accRadio(it))
      return false;
    for (int i = 0; i < it->subCount; i++)
      if (itemValue(it->sub[i]) == v)
        return setIndex(it, i, notify);
    return false; // 值不在表里：不猜、不改
  }
  case K_NUM:
    return setNum(it, v, notify);
  case K_OPTS:
    return setOpt(it, v, notify);
  case K_TIME:
    // “值”就是当天分钟数：0..23*60+59。越界不猜，交给调用方修正。
    if (v < 0 || v > 23 * 60 + 59)
      return false;
    return setTime(it, v / 60, v % 60, notify);
  default:
    return false;
  }
}

// ---------------------------------------------------------------------------
// 导航层级栈与层间滑动
// ---------------------------------------------------------------------------
void startNest(int dir, int other)
{
  for (int r = 0; r < 4; r++)
  {
    nestRows[r].x = 0.f;
    nestRows[r].v = 0.f;
  }
  nestDir = dir;
  nestOther = other;
  nestFlying = true;
}

// 某一行在层间滑动里当前的水平位移。mode>0 是进来的那层，mode<0 是出去的那层。
float nestDx(int row, int mode)
{
  if (mode == 0)
    return 0.f;
  const float q = nestRows[clampi(row, 0, 3)].x;
  return mode > 0 ? (1.f - q) * 128.f * (float)nestDir : -q * 128.f * (float)nestDir;
}

// 展开组开合的唯一入口。直接写 g_accOpen 的三处（BACK、睡眠、换层）都改成调
// 这两个函数：快照只在进组时记一次，退出时才能回答“这一趟改没改”。
void openGroup(Item *g)
{
  g_accOpen = g;
  g_accAnim = g; // 共享行高弹簧只属于当前这组（或刚收起、还没缩完的那组）
  g_accLeaving = 0; // 上一个组还没落定就被换掉：它的汇报作废，别在下一次收起时错发
  g_accDirty = 0;   // 这一趟从头记：“组内有没有发生过提交”
}

void closeGroup(bool report)
{
  // 已经收起了，但上一个组可能还在等落定。换层/睡眠/复位都要把它作废：那个组的
  // 行高弹簧已经被清零，下一帧就会“落定”，误报一条属于上一层的提示。
  if (!g_accOpen)
  {
    g_accLeaving = 0;
    if (!report)
      g_accDirty = 0;
    return;
  }
  // 光标落回父行：否则焦点留在已经缩没的子项上，列表滚到看不见的位置。
  for (int i = 0; i < lvl().count; i++)
    if (lvl().items[i] == g_accOpen)
    {
      lvl().sel = i;
      break;
    }
  Item *closed = g_accOpen;
  g_accLeaving = report ? closed : 0;
  g_accAnim = closed; // 收起动画期间仍归这组，缩完由 updateFeedback 清掉
  g_accOpen = 0;
  if (!report)
    g_accDirty = 0;
  // 收起只清“逻辑展开态”：子项行高由 accRows 的弹簧自己缩回 0，绘制端按行高
  // 判断可见性，所以整组是缩回去的、不是一帧闪没。子窗滚动目标同帧归零。
  accScroll.t = 0.f;
}

bool pushLevel(Item **items, int count)
{
  if (g_depth + 1 >= LEVEL_MAX)
    return false;
  // 进层前再兜一次空表：newGroup 已经归一，这里是给“应用手写 sub/Count”的保险。
  if (count > 0 && !items)
  {
    g_modelFault |= MF_ACCCOUNT;
    count = 0;
  }
  // 零行的层不进入：空列表没有可框的焦点，cur() 也就无从取值——返回空指针会把
  // update/draw 一整条链的空解引用都引出来（ESP32 上就是重启）。表现是“按 OK
  // 没反应”，和一行空白行同款，但不会崩。newGroup 把“空表 + 正数项数”归一成
  // 0 之后正好走这里，所以空分组从“构造期崩”变成“按下去不动”也是这条。
  if (count <= 0)
    return false;
  closeGroup(false); // 换层必须收起展开组：新层的 items 里没有它的子项
  camGlide = false;  // 新层的 cam 是全新弹簧，滑行模式不继承
  Level &n = g_levels[++g_depth];
  n.items = items;
  n.count = count;
  n.sel = 0;
  n.cam = Spring(0, SCROLL_RESP, SCROLL_DAMP);
  return true;
}

void popLevel()
{
  closeGroup(false);
  accScroll.reset(0.f);
  camGlide = false;
  if (g_depth > 0)
    --g_depth;
}

// ---------------------------------------------------------------------------
// 动态字符串辅助（JS 里的字符串拼接）
// ---------------------------------------------------------------------------
// 轮转缓冲 scratch<Id,N> 模板见 tact_internal.h（引擎与应用侧共用）。
const char *msg2(const char *a, const char *b)
{
  char *p = scratch<ScratchId::MSG2, 32>();
  snprintf(p, 32, "%s%s", a, b);
  return p;
}
const char *intStr(int v)
{
  char *p = scratch<ScratchId::INTSTR, 12>();
  snprintf(p, 12, "%d", v);
  return p;
}
const char *numStr(int v, int dec)
{
  char *p = scratch<ScratchId::INTSTR, 12>(); // 与 intStr 共用槽位：调用次数/轮转顺序不变
  if (dec <= 0)
  {
    // dec=0 必须与 intStr 完全一致——整数行一个像素都不能变。
    snprintf(p, 12, "%d", v);
    return p;
  }
  // 按绝对值拆：C 的除法向零取整，-246/10 = -24 而 -246%10 = -6，
  // 直接拼会得到 "-24.-6"。域被夹在 ±99999 内，不会碰到 INT_MIN 的溢出。
  const int a = v < 0 ? -v : v;
  int unit = 1;
  for (int i = 0; i < dec; i++)
    unit *= 10;
  const int ip = a / unit, fp = a % unit;
  if (dec == 1)
    snprintf(p, 12, "%s%d.%d", v < 0 ? "-" : "", ip, fp);
  else
    snprintf(p, 12, "%s%d.%02d", v < 0 ? "-" : "", ip, fp); // 0.05 要显示 0.05
  return p;
}

const char *pad2(int v)
{
  char *p = scratch<ScratchId::PAD2, 4>();
  snprintf(p, 4, "%02d", v);
  return p;
}
const char *charStr(char c)
{
  char *p = scratch<ScratchId::CHARSTR, 2>();
  p[0] = c;
  p[1] = 0;
  return p;
}
const char *clockText(const int t[2])
{
  char *p = scratch<ScratchId::CLOCKTEXT, 16>();
  snprintf(p, 16, "%02d:%02d", t[0], t[1]);
  return p;
}

// 数值面板 / 主页大数字共用的滚动槽位更新：逐字符比较，只有变化的位滚动。
// 两者字段完全相同（同一个 Slot 类型），用模板统一循环体；取字符方式由 charAt 决定
// （数值面板从低位反向取，主页温度从左到右），两个调用点的顺序和赋值不变。
template <class SlotT, int N, class GetChar>
static void setSlotChars(SlotT (&o)[N], int dir, GetChar charAt)
{
  for (int i = 0; i < N; i++)
  {
    const char c = charAt(i);
    SlotT &s = o[i];
    if (!dir)
    {
      s.now = s.old = c;
      s.s.x = s.s.v = 0;
    }
    else if (c != s.now)
    {
      s.old = s.now;
      s.now = c;
      s.dir = dir;
      s.s.x = (float)dir;
      s.s.v = 0;
    }
  }
}

// 槽位占宽：见 tact_internal.h 的说明（空格 + 旧字符滚出时保留旧占宽）。
float numSlotW(const Slot &o)
{
  if (o.now == '.')
    return 9.f;
  if (o.now != ' ')
    return 18.f;
  return (o.old != ' ' && fabsf(o.s.x) > .02f) ? (o.old == '.' ? 9.f : 18.f) : 0.f;
}

// 上一次 setDigits 记下的**字符串**宽度（-1 = 还没有基准）。
// 为什么不用“槽位当前占宽”：滚出中的旧字符在那几帧里仍占着位置，于是刚跨过
// 位数边界时再按一下（99->98）会被误判成“又变宽了”，多补 9px —— 连续按键时
// 偶尔看到位移动画触发两次，就是这个。按字符串宽度比较只认真正变化的位数。
static float g_numW = -1.f;
// 上一次 setDigits 记下的值：面板开着时程序改了值也能发现（见 setDigitsFollow）
static int g_numV = -1;

void setDigits(int v, int dec, int dir)
{
  const char *s = numStr(v, dec);
  g_numV = v;
  const int len = (int)strlen(s);

  int dots = 0;
  for (const char *q = s; q && *q; q++)
    if (*q == '.')
      dots++;
  const float wvNew = width(s, 3.f) - 9.f * (float)dots;

  if (!dir)
  {
    numSlide.x = numSlide.v = 0; // 打开面板：整串从静态开始，不带着上一次的滑移
    g_numW = wvNew;
  }
  else if (g_numW >= 0.f && fabsf(wvNew - g_numW) > .5f)
  {
    // 位数变了才有“重新居中”：R = 64 + wv/2，wv 差 18 就是 R 差 9。
    // 把差值取反给弹簧当初值 → 这一帧的布局与旧的一模一样（连续），随后弹回 0。
    numSlide.x += (g_numW - wvNew) * .5f;
    numSlide.v = 0;
    g_numW = wvNew;
  }
  else
    g_numW = wvNew;

  setSlotChars(slots, dir, [&](int p) { return p < len ? s[len - 1 - p] : ' '; });
}

// 面板开着时值被程序改了：按新值重新摆槽位，方向按大小定（与按上下键同一条路径）。
// 值没变就是空操作——每帧调也不会打断正在进行的滚动（setDigits 逐字符比较）。
void setDigitsFollow(int v, int dec)
{
  if (v == g_numV)
    return;
  setDigits(v, dec, v > g_numV ? 1 : -1);
}

// 主页温度采样更新：逐字符比较，变化的位滚动。dir 由采样升降决定。
// 温度字符串来自应用侧（TACT_APP.temp），槽位机制本身是通用的。
void setHomeTemp(int dir)
{
  const char *s = TACT_APP.temp ? TACT_APP.temp() : ""; // 缺省：空串（槽位全空格）
  setSlotChars(hslots, dir, [&](int i) { return s[i] ? s[i] : ' '; });
}

// ---------------------------------------------------------------------------
// 页面描述表
// ---------------------------------------------------------------------------
static void leaveList();

static R anchorBoot(Item *) { return clockT < .25f ? makeR(63, 31, 2, 2) : makeR(14, 31, 100, 2); }
static R anchorSleep(Item *) { return clockT < .22f ? makeR(14, 31, 100, 2) : makeR(63, 31, 2, 2); }
static R anchorHome(Item *) { return makeR(8, 55, 70, 3); }
static R anchorIcons(Item *) { return makeR((float)(2 + (pick % 4) * 32), 15.f, 28.f, 26.f); }
static R anchorListAt(const Level &L, Item *it)
{
  if (!it) // 列表层里出现空指针（应用运行期改了 items）：给一个 2×2 的框，不崩
    return makeR(1, 1, 2, 2);
  // 卡片目标用**目标几何**（rowYT + cam.t）：卡片先到、内容随后跟上，是列表
  // 一贯的手感（参考稿的 hT + cam.t + ks.t 同理）。展开组的相机目标在同一帧
  // 就算成“父行置顶”，所以整组开合看起来是页面滑动与子项长高同一个动作。
  // 试过开合途中改用动画几何（rowY + cam.x）：卡片目标本身在动，卡片要追一个
  // 追不上的目标，整段开合都在慢慢滑，读起来是“光标发飘”，比包住字重要得多。
  // 子项再缩进 8px：卡片左边落在 9，和列表里子项文字 x+14 的缩进对上
  // （参考稿的 target[0]=it.kid?9:1）。
  const float row = rowYT(L, L.sel) - L.cam.t + 1.f - (it->kidOf ? accScroll.t * 16.f : 0.f);
  return makeR(it->kidOf ? 9.f : 1.f, row, width(it->n) + 12.f, 13.f);
}
static R anchorList(Item *it) { return anchorListAt(lvl(), it); }
static R anchorPanel(Item *) { return makeR(2, 2, 122, 58); }
static R anchorDialog(Item *it)
{
  // 与 dlgBody 按钮框同步：卡片 y=6 + 32 = 38。
  if (!it) // 对话框项丢了（运行期换树）：退回单键的位置
    return makeR(40, 38, 48, 15);
  if (!it->btnCancel)
    return makeR(40, 38, 48, 15); // 单键居中
  return makeR((float)choice == 0 ? 14.f : 70.f, 38.f, choice == 0 ? 48.f : 44.f, 15.f);
}
static R anchorWidget(Item *)
{
  // 缺省锚点：屏幕中心。光标卡片于是停在正中，不会因为少接一个钩子而飞到角上。
  return TACT_APP.widgetAnchor ? TACT_APP.widgetAnchor(g_widget) : makeR(63, 31, 2, 2);
}

// 顺序必须与 Screen 枚举一致（SC_BOOT ... SC_SLEEP）。
// parent 把原来 goBack() 里写死的上级关系变成数据；onLeave 承载离开页面的
// 副作用（列表页要把当前卡片位置作为缩放起点）。SC_CHART 的上级取决于
// chartFromMenu，仍在 goBack() 里特判。
extern const PageDesc PAGES[] = {
    {anchorBoot, 0, MOVE, SC_COUNT, 0},                                                    // SC_BOOT
    {anchorHome, 0, MOVE, SC_COUNT, 0},                                                    // SC_HOME
    {anchorWidget, 0, MOVE, SC_HOME, 0},                                                   // SC_CHART
    {anchorIcons, PG_SLIDE, MOVE, SC_HOME, 0},                                             // SC_ICONS
    {anchorList, PG_SUB | PG_SLIDE, MOVE, SC_ICONS, leaveList},                            // SC_LIST
    {anchorPanel, PG_SUB | PG_SLIDE | PG_EXPAND | PG_NOFILL, SLOW, SC_LIST, 0},            // SC_PANEL
    {anchorDialog, PG_SUB | PG_SLIDE | PG_DIALOG, MOVE, SC_LIST, 0},                       // SC_DIALOG
    {anchorPanel, PG_SUB | PG_SLIDE | PG_EXPAND | PG_NOFILL, SLOW, SC_LIST, 0},            // SC_TIME
    {anchorSleep, 0, MOVE, SC_COUNT, 0},                                                   // SC_SLEEP
};
static_assert(sizeof(PAGES) / sizeof(PAGES[0]) == SC_COUNT, "PAGES 必须覆盖全部 Screen");

// 从列表页退回图标页：把当前卡片位置作为缩放起点，避免先闪一下再归位。
static void leaveList()
{
  subRect = focusRect();
  snapFocus = true;
  // 离开列表页时作废还没落定的组收起汇报：否则 toast 会在图标页冒出来。
  g_accLeaving = 0;
  g_accDirty = 0;
}

} // namespace tacti