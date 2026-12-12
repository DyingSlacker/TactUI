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
// 开关弹簧的备用池：溢出项共用它们（a/b 仍是两根，前导/跟随的相位差保住）。
static Spring g_faultA, g_faultB;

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
  return it;
}
Item *newNum(const char *n, int v)
{
  Item *it = mk(n, K_NUM);
  it->v = it->defv = v;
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
Item *newOpts(const char *n, const char **opts, int cnt)
{
  Item *it = mk(n, K_OPTS);
  if (cnt < 0 || cnt > 3)
    g_modelFault |= MF_OPTS; // opts 固定 3 槽，公共 API 传入越界值会踩坏相邻字段
  cnt = clampi(cnt, 0, 3);
  it->optc = cnt;
  for (int i = 0; i < cnt; i++)
    it->opts[i] = opts[i];
  it->hasDef = true;
  return it;
}
Item *newTime(const char *n, int h, int m)
{
  Item *it = mk(n, K_TIME);
  it->time[0] = it->deftime[0] = h;
  it->time[1] = it->deftime[1] = m;
  return it;
}
Item *newGroup(const char *n, Item **sub, int cnt)
{
  Item *it = mk(n, K_GROUP);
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
  it->sub = sub;
  it->subCount = cnt;
  for (int k = 0; k < cnt; k++)
  {
    // 组类型按首项嗅探（accRadio），组内混用 check/radio 会让“单选互斥”
    // 把复选勾一起清掉。这种组没有合理解释，构造期就记一笔。
    if (k > 0 && sub[k]->kind != sub[0]->kind)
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
      if (it->kidOf->sub[k]->kind == K_RADIO)
        it->kidOf->sub[k]->on = false;
  it->on = true;
}
// 单选组不变式：组内恒有且只有一项 on。归一化只在下标最小者上保留，全关则落到
// 第一项（单选不允许空）。demo 的 THEME 恰好一项 → 这里不改任何东西。
void normalizeRadios()
{
  for (int i = 0; i < g_nitems; i++)
  {
    Item *g = &g_items[i];
    if (g->kind != K_ACC || !accRadio(g))
      continue;
    int keep = -1;
    for (int k = 0; k < g->subCount; k++)
    {
      if (!g->sub[k]->on)
        continue;
      if (keep < 0)
        keep = k;
      else
        g->sub[k]->on = false;
    }
    if (keep < 0)
      g->sub[0]->on = true;
  }
}
const char *accCount(const Item *g)
{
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
  if (TACT_APP.changed)
    TACT_APP.changed(it);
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
  commit(0);
}

// ---------------------------------------------------------------------------
// 写入门面：程序改值必须和用户按键走同一条模型变更路径，否则会出现
// “程序设的值不动画、不回调，用户点的值才动”的两套行为。
// notify = false 只改模型不回调，供冷启动批量恢复；末尾由 restoreDone()
// 统一走一次 commit(0)（与 resetAll 的“整批变化”是同一个语义）。
// ---------------------------------------------------------------------------
bool setOn(Item *it, bool on, bool notify)
{
  if (!it)
    return false;
  if (it->kind == K_RADIO)
  {
    // 单选组不允许空；已经是它就不算变化（与按 OK 落在已选项上同一判据）。
    if (!on || it->on)
      return false;
    selectRadio(it);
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
  v = clampi(v, 0, 100); // 与数值面板同一范围（步进 5 是面板的手感，不是模型约束）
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
  if (g->sub[i]->on)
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
  g_accLeaving = 0; // 上一个组还没落定就被换掉：它的汇报作废，别在下一次收起时错发
  g_accSnap = g ? accOnBits(g) : 0;
}

void closeGroup(bool report)
{
  // 已经收起了，但上一个组可能还在等落定。换层/睡眠/复位都要把它作废：那个组的
  // 行高弹簧已经被清零，下一帧就会“落定”，误报一条属于上一层的提示。
  if (!g_accOpen)
  {
    g_accLeaving = 0;
    return;
  }
  // 光标落回父行：否则焦点留在已经缩没的子项上，列表滚到看不见的位置。
  for (int i = 0; i < lvl().count; i++)
    if (lvl().items[i] == g_accOpen)
    {
      lvl().sel = i;
      break;
    }
  g_accLeaving = report ? g_accOpen : 0;
  g_accOpen = 0;
  // 收起只清“逻辑展开态”：子项行高由 accRows 的弹簧自己缩回 0，绘制端按行高
  // 判断可见性，所以整组是缩回去的、不是一帧闪没。子窗滚动目标同帧归零。
  accScroll.t = 0.f;
}

bool pushLevel(Item **items, int count)
{
  if (g_depth + 1 >= LEVEL_MAX)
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

void setDigits(int v, int dir)
{
  char str[8];
  snprintf(str, sizeof(str), "%d", v);
  const int len = (int)strlen(str);
  setSlotChars(slots, dir, [&](int p) { return p < len ? str[len - 1 - p] : ' '; });
}

// 主页温度采样更新：逐字符比较，变化的位滚动。dir 由采样升降决定。
// 温度字符串来自应用侧（TACT_APP.temp），槽位机制本身是通用的。
void setHomeTemp(int dir)
{
  const char *s = TACT_APP.temp();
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
  if (!it->btnCancel)
    return makeR(40, 38, 48, 15); // 单键居中
  return makeR((float)choice == 0 ? 14.f : 70.f, 38.f, choice == 0 ? 48.f : 44.f, 15.f);
}
static R anchorWidget(Item *) { return TACT_APP.widgetAnchor(g_widget); }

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
}

} // namespace tacti