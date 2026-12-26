//
// update 相位：原来 tact_update 一个函数 300 行，把提示队列、按键、焦点目标、
// 页面目标、采样、反馈和积分混在一起。这里按执行顺序拆成命名相位，函数体是
// 原语句的逐字搬移，调用顺序与原来完全一致，所以逐帧输出不变（自检哈希可验证）。
//

#include "tact_internal.h"

namespace tacti {

// 相位 1：提示读秒、队列消费、卡片宽度缓动。
static void updateToastTimers(float dt)
{
  // 先推进读秒再判断是否切换：否则“读完”那一帧 toast.t 会先被置 0、
  // 下一帧 popToast 又把它拉回 1，弹簧目标出现一帧毛刺。
  if (toastLeft > 0.f)
    toastLeft -= dt;
  if (scrollLeft > 0.f)
    scrollLeft -= dt;

  // toast 队列：当前条读完（toastLeft 归零）后，若有下一条则平滑换文字；
  // 否则让 toast.t 归零，弹簧自然关闭。SC_SLEEP/BOOT 期间不消费队列。
  bool queued = false;
  tact_crit_enter();
  queued = g_tqN > 0;
  tact_crit_exit();
  if (toastLeft <= 0.f && queued && screen != SC_SLEEP && screen != SC_BOOT && !errLook &&
      dlg.t == 0.f && ld.t == 0.f && loading <= 0.f)
    popToast(false);
  // toast 卡片宽度的直接缓动（不用弹簧），让连续提示的字符宽度平滑过渡。
  const float twTarget = toastWidth(toastText, toastIcon);
  g_toastW += (twTarget - g_toastW) * clamp01(dt * 12.f);
}

// 相位 2：按键连发、启动转场、自动睡眠、长按充能。
static void updateInput(float dt)
{
  for (int k = 0; k < TACT_KEY_COUNT; k++)
  {
    KeyState &d = g_keys[k];
    if (!d.active)
      continue;
    d.t += dt;
    if (d.used)
      continue;
    idle = 0;
    // 按键在 toast 出现前已按住时，连发与长按睡眠都要暂停，不能穿透到背景。
    if (toastBlocking())
      continue;
    if ((k == TACT_UP || k == TACT_DOWN) && d.t >= d.next)
    {
      step(k == TACT_UP ? -1 : 1);
      d.next += d.t > 1.2f ? .05f : .11f;
    }
    if (k == TACT_BACK && screen == SC_HOME && d.t > .7f)
    {
      d.used = true;
      press.t = 0;
      sleepNow();
    }
  }
  if (screen == SC_BOOT && clockT > .55f)
    screen = SC_HOME;
  // 空闲阈值 sleepSec（运行期可调，初值 TACT_SLEEP_SEC 默认 40s）；变暗阈值 dimSec 在
  // tact_present() 里判，不看本钩子。<=0 表示关闭自动熄屏。
  // 缺省（没接 autoSleep）：不自动熄屏。判空放最后，短路的次序与从前一样，
  // 钩子的调用频率也不变（只在“真的该睡”的那一帧问一次）。
  if (screen != SC_SLEEP && screen != SC_BOOT && sleepSec > 0.f && idle > sleepSec && TACT_APP.autoSleep &&
      TACT_APP.autoSleep())
    sleepNow(); // AUTO SLEEP
  if (holding)
  {
    charge = min(1.f, charge + dt / .9f);
    if (charge >= 1.f)
    {
      holding = false;
      charge = 0.f;
      if (g_keys[TACT_OK].active)
        g_keys[TACT_OK].used = true;
      resetAll();
      press.t = 0;
      press.v -= 8;
      say("RESET DONE", true);
    }
  }
  else
    charge = max(0.f, charge - dt / .9f);
}

// 相位 3：列表滚动跟随 + 光标四边目标（浮窗时覆盖为卡片矩形）。
static void updateFocusTarget(Item *it, bool plain)
{
  if (screen == SC_LIST)
  {
    const float prevCam = lvl().cam.t;
    // 展开组会把下方行整体推下去，滚动目标必须用累计行高，不能再用 sel*16。
    // 开合与子项长高**同一帧**开始（参考稿里 cam.t 与 kid.o.t 每帧一起写）：
    // 页面下滑和复选框从父行里长出来是同一个动作，不是先长完再滚。
    // 收起的反向同理——判据只取 g_accOpen，不看子项行高走到哪了。
    if (g_accOpen)
    {
      // 父行滚到顶，子项占满其余高度（参考稿：L.cam.t = yOf(grp)）。
      // 否则 5 个子项会直接排出屏外，屏上只剩一行半。
      int gi = 0;
      for (int i = 0; i < lvl().count; i++)
        if (lvl().items[i] == g_accOpen)
        {
          gi = i;
          break;
        }
      lvl().cam.t = rowYT(lvl(), gi);
    }
    else
    {
      // 普通列表（含展开组刚收起的那一帧）：光标始终留在屏内。
      const float top = rowYT(lvl(), lvl().sel);
      if (top < lvl().cam.t)
        lvl().cam.t = top;
      if (top + 16.f > lvl().cam.t + 64.f)
        lvl().cam.t = top - 48.f;
    }
    // 行数不足一屏时不能滚出空白（参考稿最后一步 clamp）。高度一律取目标几何：
    // 用正在生长的动画行高会让上限跟着抬，cam.t 被一段段夹着往上爬，
    // 整屏看起来就是在追着布局跑。
    const float total = rowYT(lvl(), lvl().count);
    lvl().cam.t = clampf(lvl().cam.t, 0.f, max(0.f, total - 64.f));
    // 相机目标一次跳超过一格，只可能是展开组开合（整段布局跳变）。
    // 这属于“整屏换位”，用列表滚动的 .28/.55 会冲过头 3~4px 再晃四十多帧，
    // 肉眼就是“整页在抖”。改用参考稿的近临界阻尼 .36/.76 一次滑到位。
    if (fabsf(lvl().cam.t - prevCam) > 16.5f)
      camGlide = true;
    // 到位（吸附后 x==t、v==0）才交还给列表滚动的手感。中途交还时速度还很大，
    // 会被 .55 阻尼再推过头 0.7px、多晃十几帧。
    if (camGlide && lvl().cam.x == lvl().cam.t && lvl().cam.v == 0.f)
      camGlide = false;
    lvl().cam.response = camGlide ? GLIDE_RESP : SCROLL_RESP;
    lvl().cam.damping = camGlide ? GLIDE_DAMP : SCROLL_DAMP;
  }
  const PageDesc &pg = PAGES[screen];
  R target = pg.anchor(it);
  float resp = pg.resp;
  if (expand.x > .05f)
    resp = SLOW;
  // 光标手感与普通列表**完全一致**：相机滑行（camGlide）只换 cam 自己的参数，
  // 不要牵连卡片四边。曾经在滑行期间把卡片也换成 GLIDE_RESP/GLIDE_DAMP，
  // 卡片就跟着相机慢慢挪，整段开合都在滑——读起来是“光标发飘”。
  // 换“跟着动画行取位”同样不行：卡片去追一个本身在动的目标，落后得更明显。

  // demo 的做法：浮窗卡片就是光标框本身。弹出时把光标四边的目标设成卡片矩形，
  // 关闭时目标回到原光标，四边弹簧自然带回与对话框一致的回弹，且不会有第二张卡。
  // toast 和 SYNC 加载框共用这条通道，只是形态尺寸不同。
  if (toastLeft > 0.f)
  {
    // 目标矩形必须落在绘制端真正使用的整数像素上。原来直接用 64-tw/2、
    // 32-th/2：宽高奇数时会停在 x.5 上，弹簧收尾的亚像素残差一越过 .5，
    // 描边就在相邻两个像素间回跳一次（进/出各一次）。这里先取整再作为
    // 目标，静止时的渲染结果完全不变，只是把取整提前到了目标上。
    const int twi = JR(g_toastW), thi = JR(cardH());
    const int txi = JR(64.f - g_toastW / 2.f), tyi = JR(32.f - cardH() / 2.f);
    target = makeR((float)txi, (float)tyi, (float)twi, (float)thi);
    resp = .32f; // 与对话框/页面切换同速
  }
  else if (loading > 0.f)
  {
    target = loadBoxRect(false); // 宽度按 K_SYNC 标题文字自适应（最小 56，居中）
    resp = .32f;
  }
  else if (toast.x > CARD_DRAW_MIN)
    resp = .32f; // 关闭回弹期间也保持同速

  const float next[4] = {target.x, target.x + target.w, target.y, target.y + target.h};
  if (!g_hasLastTarget || fabsf(next[0] - lastTarget[0]) > .5f || fabsf(next[1] - lastTarget[1]) > .5f ||
      fabsf(next[2] - lastTarget[2]) > .5f || fabsf(next[3] - lastTarget[3]) > .5f)
  {
    auto pair = [&](Spring &lo, Spring &hi, int base) {
      const float move = g_hasLastTarget ? (next[base] + next[base + 1] - lastTarget[base] - lastTarget[base + 1]) / 2.f : 0.f;
      Spring *lead = 0;
      if (!(fabsf(move) < .5f || plain))
        lead = move > 0.f ? &hi : &lo;
      lo.lead = lead == &lo ? .72f : (lead ? 1.3f : 1.f);
      hi.lead = lead == &hi ? .72f : (lead ? 1.3f : 1.f);
    };
    pair(card.lo, card.hi, 0);
    pair(card.tp, card.bt, 2);
    for (int i = 0; i < 4; i++)
      lastTarget[i] = next[i];
    g_hasLastTarget = true;
  }
  if (snapFocus)
  {
    snapFocus = false;
    card.lo.x = next[0];
    card.hi.x = next[1];
    card.tp.x = next[2];
    card.bt.x = next[3];
    card.lo.v = card.hi.v = card.tp.v = card.bt.v = 0;
  }
  // demo：浮窗期间四边同速，不启用 lead 的快慢差，否则横向一边拖后腿、
  // 看起来横向比纵向慢一截。只有普通光标移动才用 lead 做“带头/拖尾”。
  const bool uniform = plain || floatActive();
  // 浮窗展开期间上下边用临界阻尼：加载框(35px)变 toast(19px)时不会过冲
  // 来回抖两下；关闭阶段恢复 BOUNCY，回到原光标时仍保留回弹。
  // 滑行期间四边同用 GLIDE_DAMP（= 相机的阻尼），上下左右一起平移到新位置。
  const Dock d = {next[0], next[1], next[2], next[3], resp,
                  floatOpen() ? 1.f : BOUNCY, uniform};
  card.dockTo(d);
}

// 相位 4：页面/面板/缩放各弹簧目标。
static void updateSceneTargets(float dt, bool plain)
{
  const uint8_t pf = PAGES[screen].flags;
  fill.t = ((pf & PG_NOFILL) || holding || charge > 0.f) ? 0.f : 1.f;
  page.t = ((screen == SC_CHART && chartFromMenu) || (pf & PG_SLIDE)) ? 1.f : 0.f;
  since += dt;
  for (int r = 0; r < 4; r++)
  {
    pageRows[r].t = page.t;
    pageRows[r].response = plain ? SLOW : .32f + r * .04f;
  }
  // cam.t 只由上面的 screen==SC_LIST 跟随选中行逻辑修改，不要在这里重置。
  expand.t = (pf & PG_EXPAND) ? 1.f : 0.f;
  segX.t = (float)SEG[seg];
  dlg.t = (pf & PG_DIALOG) ? 1.f : 0.f;
  chartPos.t = (screen == SC_CHART && !chartFromMenu) ? 1.f : 0.f;

  const bool opening = inSub();
  if (opening && g_lastZoomT == 0.f)
    for (int r = 0; r < 4; r++)
      rowS[r].x = rowS[r].v = .45f;
  zoom.t = opening ? 1.f : 0.f;
  g_lastZoomT = zoom.t;
  // 进入子页面仍是 .32；退回主菜单（图标页）放慢一点到 .36。
  zoom.response = opening ? .32f : .36f;
  zoom.damping = opening ? .9f : .62f;
  for (int r = 0; r < 4; r++)
  {
    rowS[r].t = opening ? 1.f : .6f;
    rowS[r].response = opening ? .32f + r * .035f : .24f;
    rowS[r].damping = opening ? .58f : 1.f;
  }
  pageA.t = (float)pick;
  menu.t = (float)iconPage(pick);
  // 层间滑动结束（或已经离开列表页）就撤掉同时绘制的那一层。
  if (nestOther >= 0 && (screen != SC_LIST || nestRows[3].x >= .999f))
    nestOther = -1;
  // 位移要等四行弹簧真正静止才停：只按 x>=.999 收尾会把弹簧尾部提前清零
  // （将来若调低阻尼，回弹的最高点也会被这一刀剪掉）。
  if (nestFlying)
  {
    if (screen != SC_LIST)
      nestFlying = false; // 半路离开列表页：别把滑行状态带进下一次进层
    else
    {
      bool settled = true;
      for (int r = 0; r < 4 && settled; r++)
        if (fabsf(nestRows[r].x - 1.f) >= .002f || fabsf(nestRows[r].v) >= .02f)
          settled = false;
      if (settled)
        nestFlying = false;
    }
  }
  // 屏间滑动：落位（或已离开小组件屏，如半路 BACK 回主页）就撤掉同时画的旧屏。
  // 门限与 nestRows 同款：位移要等弹簧真正静止才停，回弹尾段不被提前剪掉。
  if (widgetFlying)
  {
    const bool settled = screen == SC_CHART &&
                         fabsf(widgetPos.x - 1.f) < .002f && fabsf(widgetPos.v) < .02f;
    if (settled || screen != SC_CHART)
    {
      widgetFlying = false;
      widgetPos.x = widgetPos.v = widgetPos.t = 0;
    }
  }
}

// 相位 5：采样与 SYNC 加载状态机。
static void updateSampling(float dt, Item *it)
{
  // 采样数据推进（移位/取新值/主页大数字滚动）属于应用内容，经 dataTick 调用。
  if (TACT_APP.dataTick) // 可选：应用的数据推进
    TACT_APP.dataTick(dt);
  if (loading > 0.f)
  {
    loading -= dt;
    if (loading <= 0.f)
    {
      loading = 0;
      ld.x = ld.t = ld.v = 0;
      // 加载框结束后，toast 从加载框的位置接续形变（而不是重新从光标起弹）。
      // 具体提示文案/成功判定由应用侧 syncDone 决定。
      if (TACT_APP.syncDone) // 可选：SYNC 加载完成后的提示
        TACT_APP.syncDone();
    }
  }
  // 加载框和 toast 共用同一个光标形变：有加载框时记住形态，收起期间继续按它画。
  if (loading > 0.f)
    g_shownLoad = true;
  ld.t = loading > 0.f ? 1.f : 0.f;
  // 加载框彻底收完后清掉“这一帧画加载内容”的标记。以前只在下一个 toast 出现时
  // （toastLeft > 0）才清，于是 app 没接 syncDone —— 没人接班的那次 —— 它会一直
  // 挂着。清在 floatActive() 之后：收起尾段还要按加载内容画，尾段结束卡片已不画。
  if (loading <= 0.f && !floatActive())
  {
    g_shownLoad = false;
    loadItem = 0; // 卡片彻底收起后释放：tact_load_title/width 回到未加载态（""/56）
  }
  spin += dt;
  if (it && it->kind == K_OPTS)
    wheel.t = (float)it->i;
  show.t = (screen == SC_BOOT || screen == SC_SLEEP) ? 0.f : 1.f;
  // 进度条按项的取值域归一成 0..100：默认域 0..100 时 100*(v-0)/(100-0) 与 v
  // 逐位相等（整数结果在 float 里可精确表示），所以冻结画面一个像素都不动；
  // 换了 min/max 之后条长也仍然是对的。
  bar.t = (it && it->kind == K_NUM)
              ? 100.f * (float)(it->v - it->vmin) / (float)(it->vmax - it->vmin)
              : 0.f;
  // 面板开着时值被程序改了（写入门面 / 恢复存档 / 别的任务同步）：显示槽位要跟着
  // 滚。否则屏上还是旧数字，而 drawNumPanel 的居中宽度已经按新值算过——整串
  // 半格错位，直到用户自己按一下上下键才对齐。值没变是空操作，每帧调无副作用。
  if (screen == SC_PANEL && it && it->kind == K_NUM)
    setDigitsFollow(it->v, it->dec);
}

// 相位 6：开关弹簧、瞬时反馈目标、浮窗进度目标、吸附放宽。
static void updateFeedback(bool plain)
{
  for (int i = 0; i < g_nleaves; i++)
  {
    Item *m = g_leaves[i];
    if (!m || !m->a || !m->b)
      // 叶子表里出现空指针（addLeaf 已挡，这里是第二道）；b 单独判一次——
      // 裸项/手工项可能只挂了一根弹簧，下面 m->b->response 一样会崩。
      continue;
    if (m->a->t != (m->on ? 1.f : 0.f))
    {
      m->a->response = MOVE * (plain ? 1.f : (m->on ? 1.35f : .7f));
      m->b->response = MOVE * (plain ? 1.f : (m->on ? .7f : 1.35f));
    }
    m->a->t = m->b->t = m->on ? 1.f : 0.f;
  }
  press.response = press.t ? .1f : .24f;
  press.damping = press.t ? 1.f : .45f;
  Item *it = cur();
  // 展开组：五根子项高度弹簧用**同一组参数**，整组就是一个等高块，从父行下沿
  // 整片抽出来。参考稿是逐行错开（.32 + j*.04），每行进度不同，同一条揭示线在屏上
  // 变成阶梯，每行留着半截高度不同的字，1bpp 屏上像乱码；同步后揭示边是一条直边。
  // 收起用更快的 .19 且无回弹，让文字在光标落回父行之前就让出位置。
  // dimS 与它们同步，组外行退到 40% 密度。
  Item *g = g_accOpen;
  for (int k = 0; k < CAP_ACC_KIDS; k++)
  {
    const bool on = g && k < g->subCount;
    accRows[k].t = on ? 1.f : 0.f;
    accRows[k].response = on ? .34f : .19f;
    accRows[k].damping = on ? .76f : 1.f;
  }
  dimS.t = g ? 1.f : 0.f;
  // 收起落定：BACK 只是把 g_accOpen 清零，整组还要缩 .2s 左右才回到父行。等五根
  // 行高弹簧真的停下，才有资格回答“这一趟改没改”并汇报——在按键那一帧报，
  // toast 会盖住收起动画、立刻变模态把 BACK 的余韵吞掉。
  // 判据同时看 x 与 |v|：弹簧过零附近 x 已经很小但 v 还在（收起时 v 为负）。
  const bool accRowsSettled = [&]() {
    for (int k = 0; k < CAP_ACC_KIDS; k++)
      if (fabsf(accRows[k].x) > .02f || fabsf(accRows[k].v) > .02f)
        return false;
    return true;
  }();
  if (g_accLeaving && !g && accRowsSettled)
  {
    Item *gone = g_accLeaving;
    g_accLeaving = 0; // 先清再回调：回调里再展开别的组也不会被这一次覆盖
    if (TACT_APP.groupClosed)
      TACT_APP.groupClosed(gone, g_accDirty != 0);
    g_accDirty = 0;
  }
  // closeGroup(false)（睡眠/换层）不汇报，但行高缩完仍要释放视觉活动组，
  // 否则同一列表里别的 K_ACC 会继续共用/借用这批弹簧的残量。
  if (!g && !g_accLeaving && g_accAnim && accRowsSettled)
    g_accAnim = 0;
  // 子窗滚动：光标越出 3 行窗口就跟着走，与参考稿的 ks 弹簧同步。
  if (g && it && it->kidOf)
  {
    const float j = (float)it->kidIdx;
    if (j < accScroll.t)
      accScroll.t = j;
    if (j > accScroll.t + 2.f)
      accScroll.t = j - 2.f;
    accScroll.t = clampf(accScroll.t, 0.f, max(0.f, (float)g->subCount - 3.f));
  }
  else if (!g)
    // 收起后子窗必须回到第 0 行，否则下一组展开时会接着上一个组的滚动位置。
    accScroll.t = 0.f;
  // 滚动条：展开时按子项窗口算，收起时按顶层行数（参考稿的 kn / nTop）。
  const int nTop = topCount(lvl());
  const int kn = g ? g->subCount : 0;
  thumb.t = g ? (it && it->kidOf && kn > 1 ? (float)it->kidIdx / (float)(kn - 1) : 0.f)
              : (nTop > 4 ? (float)lvl().sel / (float)(nTop - 1) : 0.f);
  thumbShow.t = (screen == SC_LIST && (g ? kn > 3 : nTop > 4) && scrollLeft > 0.f) ? 1.f : 0.f;
  tick.t = (toast.x > .8f && toastIcon) ? 1.f : 0.f;
  // 对话框变体图标：卡片展开到 70% 后起划；关闭时 dlg 回落，图标随内容反向擦除。
  dlgTick.t = (screen == SC_DIALOG && dlg.x > .7f) ? 1.f : 0.f;
  // 形变进度同时服务于 toast 和 SYNC 加载框：两者都是光标卡片的一种形态。
  toast.t = floatOpen() ? 1.f : 0.f;
  if (toastLeft > 0.f)
  {
    g_shownLoad = false;
    if (loading <= 0.f)
      loadItem = 0; // 新 toast 接班：加载内容不再绘制，释放旧标题
  }
  // 关闭阶段填充弹簧要赶在卡片收拢前聚成实心白：展开时 1.3x 的慢弹簧负责
  // “白碎成点阵”的长过程；回去若同样慢，toast.x 越过 .35 让位时密度才三成，
  // 看起来是硬切。关闭时用更快的响应，让反向聚白在卡片明显可见时就完成。
  toastMix.response = toast.t > 0.f ? .32f : .12f;
  toastMix.t = toast.t;

  // 浮窗期间（含收起回弹）光标四边按像素取整显示，临时放宽吸附，
  // 结束后恢复 1，避免影响其它页面跳转的动效。
  const float edgeSnap = floatActive() ? 5.f : 1.f;
  card.lo.snapMul = card.hi.snapMul = card.tp.snapMul = card.bt.snapMul = edgeSnap;
}

} // namespace tacti

using namespace tacti;

void tact_update(float dt)
{
  // 与 HTML 的 requestAnimationFrame 一致：dt 上限 33ms。
  if (dt < 0.f)
    dt = 0.f;
  if (dt > 0.033f)
    dt = 0.033f;
  clockT += dt;
  idle += dt;

  // HTML 没有"普通曲线对比"复选框，plain 只由 CALM 决定。
  const bool plain = TACT_APP.calm && TACT_APP.calm(); // 缺省：保留回弹
  updateToastTimers(dt);
  updateInput(dt);
  Item *it = cur();
  updateFocusTarget(it, plain);
  updateSceneTargets(dt, plain);
  updateSampling(dt, it);
  updateFeedback(plain);
  integrateSprings(dt, plain);
}