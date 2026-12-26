//
// 按键语义：按下/松开沿、吞键路径、导航 step/confirm/goBack、睡眠/唤醒。
//

#include "tact_internal.h"

namespace tacti {

void sleepNow()
{
  screen = SC_SLEEP;
  clockT = 0;
  holding = false;
  charge = 0;
  toastLeft = 0;
  loading = 0;
  errLook = false; // 错误提示样式随消息走，睡眠时一并清除
  chartFromMenu = false;
  closeGroup(false); // 屏幕要黑了，收起动画的落定汇报没有意义（也会被黑屏吃掉）
  accScroll.reset(0.f);
  g_widget = g_widgetFrom = 0;
  widgetFlying = false;
  expand.x = expand.v = 0;
  g_lastZoomT = 0;
  Spring *q[] = {&toast, &toastMix, &dlg, &ld, &chartPos, &widgetPos, &zoom};
  for (int i = 0; i < (int)(sizeof(q) / sizeof(q[0])); i++)
    q[i]->x = q[i]->v = q[i]->t = 0;
}
static void wake()
{
  screen = SC_BOOT;
  clockT = 0;
  idle = 0;
}

// 图标页的缩放卡片还没落位时，它的落点就是当前 pick 的图标框。此时若
// UP/DOWN 改了 pick，落点会在同一帧里跳到另一个图标框（同页 32px，跨页
// 96px），menu/pageA 还会跟着滑到另一屏把整段返回动画盖掉——这就是
// “返回动画时快速按上下键就跳帧 / 第四个图标上返回动画被盖掉”的根因。
// 转场期间冻结图标页导航；OK/BACK 不冻结，快速连按 BACK 的半路交接照旧。
// 门限与 draw() 判定“缩放已结束、改画静态图标页”的条件逐字一致。
static bool iconsZoomBusy()
{
  return screen == SC_ICONS && (fabsf(zoom.x) >= .012f || fabsf(zoom.v) >= .25f);
}

// 小组件屏间翻页：归一化滑动弹簧（与 chartPos 同款手感），g_widgetFrom 记下
// 滑出的那一屏。焦点锚点随 g_widget 切到新屏，卡片四边弹簧自己飞过去。
static void startWidgetSlide(int to)
{
  g_widgetFrom = g_widget;
  g_widget = to;
  widgetPos.x = 0;
  widgetPos.v = 0;
  widgetPos.t = 1;
  widgetFlying = true;
}

void step(int dir)
{
  if (iconsZoomBusy())
    return;
  if (screen == SC_ICONS)
  {
    // 上限用根表长度而不是写死 8：图标格是按 ROOT_COUNT 铺的，两个数字各改一半
    // 就是“光标能走到空格上”（那格按 OK 没反应，但会占掉一次按键）。
    const int n = pick + dir;
    if (n < 0 || n >= ROOT_COUNT)
    {
      (dir > 0 ? card.lo : card.hi).v += dir * 130.f;
      return;
    }
    const bool flip = iconPage(n) != iconPage(pick);
    pick = n;
    since = 0;
    hop.v += 45;
    if (!flip)
      (dir > 0 ? card.hi : card.lo).v += dir * 60.f;
  }
  else if (screen == SC_LIST)
  {
    if (holding)
      return;
    int n = lvl().sel + dir;
    if (g_accOpen)
    {
      // 展开组展开期间光标被关在这组子项里（参考稿 visIdx：grp 展开时可见集
      // 只剩它的 kids）。顶到第一个/最后一个子项就边缘轻推，滚不回标题行；
      // 想回父行只能按 BACK——它会先收起再送光标。
      int lo = -1;
      for (int i = 0; i < lvl().count; i++)
        if (lvl().items[i] && lvl().items[i]->kidOf == g_accOpen)
        {
          lo = i;
          break;
        }
      if (lo < 0 || n < lo || n >= lo + g_accOpen->subCount)
      {
        (dir > 0 ? card.tp : card.bt).v += dir * 130.f;
        return;
      }
    }
    else
    {
      // 折叠组的子项不可见：逐格跳过隐藏行，光标不会落到“看不见的行”上。
      // 空槽（应用少填一格、init 之前就在这里）也跳过：光标不该停在
      // 一个解引用就会崩的槽上。
      while (n >= 0 && n < lvl().count && (!lvl().items[n] || !rowShown(lvl().items[n], 0)))
        n += dir;
      if (n < 0 || n >= lvl().count)
      {
        (dir > 0 ? card.tp : card.bt).v += dir * 130.f;
        return;
      }
    }
    lvl().sel = n;
    // 若面板正收起中（expand.t 已为 0，弹簧还在回落），不要硬清零：
    // 让弹簧继续平滑收起，和 zoom 转场一样只改目标、不打断当前轨迹。
    scrollLeft = .8f;
    (dir > 0 ? card.bt : card.tp).v += dir * 60.f;
  }
  else if (screen == SC_TIME)
  {
    Item *it = cur();
    // 运行期把当前行清空了（应用换了 items）：页面还在，但已经不知道在调谁。
    // 下面 it->time[seg] 是一次空解引用，所以这一条必须挡在入口（draw/update
    // 那些链都判过空，只有按键路径漏了）。
    if (!it)
      return;
    const int m = seg ? 60 : 24;
    const int nv = (it->time[seg] - dir + m) % m;
    // 走写入门面：与 tact::setValue(K_TIME) 共用同一份 setTime()。
    if (seg)
      setTime(it, it->time[0], nv, true);
    else
      setTime(it, nv, it->time[1], true);
    // 反馈落在卡片内的数字上（数字轻弹），不再抖动外框四边。
    timeDigit.v += dir * 34.f;
  }
  else if (screen == SC_CHART)
  {
    if (chartFromMenu)
    {
      // 菜单缩放进入的曲线页：保持原语义（UP 回图标页，DOWN 轻推）。
      if (dir < 0)
        screen = SC_ICONS;
      else
        nudge.v += 80;
    }
    else if (widgetFlying)
      return; // 屏间滑动中冻结上下导航（与 iconsZoomBusy 同款）
    else if (dir > 0)
    {
      // 小组件屏数缺省 1 屏：没接 widgetCount 就上不去，等效于“只有主页”
      if (g_widget + 1 < (TACT_APP.widgetCount ? TACT_APP.widgetCount() : 1))
        startWidgetSlide(g_widget + 1);
      else
        nudge.v += 80; // 最后一屏：夹住 + 边缘轻推
    }
    else if (g_widget > 0)
      startWidgetSlide(g_widget - 1);
    else
      screen = SC_HOME; // 第一屏 UP 回主页（chartPos 滑回）
  }
  else if (screen == SC_HOME && dir > 0)
  {
    screen = SC_CHART;
    chartFromMenu = false;
    // chartPos.t 由 screen 自动置 1，弹簧从当前值上滑；快速退出再进入时
    // 不再把 x/v 硬清零，避免页面从半途跳回底部重新滑入的顿挫。
  }
  else if (screen == SC_DIALOG)
  {
    Item *it = cur();
    if (!it) // 同上：当前行被清空，别去读它的按钮表
      return;
    const int maxc = it->btnCancel ? 1 : 0; // 单键对话框只有一个焦点
    const int n = choice + dir;
    if (n < 0 || n > maxc)
    {
      (dir > 0 ? card.lo : card.hi).v += dir * 130.f;
      return;
    }
    choice = n;
  }
  else if (screen == SC_PANEL)
  {
    Item *it = cur();
    // 面板开着但当前行没了（应用在运行期换了 items）：optc/步进都无处可读。
    // 从前这里连分支条件都写成 cur()->kind == K_OPTS，先把空指针解了。
    if (!it)
      return;
    if (it->kind == K_OPTS)
    {
      const int n = it->i + dir;
      if (n < 0 || n >= it->optc)
      {
        wheel.v += dir * 5;
        return;
      }
      // 走写入门面：越界/判重/回调与 tact::setOpt 同一份实现。
      setOpt(it, n, true);
      return;
    }
    // 步进与范围读项自己的域（num() 的 min/max/step）：写模型仍交给 setNum，
    // 判重与回调只有一份实现（从前这里另抄了一遍 clampi，两处范围一旦不同就会打架）。
    const int n = clampi(it->v - dir * it->vstep, it->vmin, it->vmax);
    if (n == it->v)
    {
      nudge.v += -dir * 90;
      return;
    }
    setDigits(n, it->dec, n > it->v ? 1 : -1);
    grip.v += 22;
    setNum(it, n, true);
  }
  else if (screen == SC_HOME)
    nudge.v += dir * 80;
}

static void confirm()
{
  Item *it = cur();
  // 不在入口处按 it 为空整条挡掉：HOME→图标页、面板/时间返回这些分支压根不用
  // “当前行”。只在真正解引用它的分支里判（列表页）。以前是一个入口守卫，
  // 结果运行期把根表某一格清掉之后，连主页按 OK 都进不去图标页。
  if (screen == SC_HOME)
  {
    screen = SC_ICONS;
    pick = 0;
    since = 0;
    // 从第二屏返回主页再进菜单时，menu 弹簧还停在上一屏目标 1，
    // 第二屏图标会以“已在中央”的状态出现。进入菜单时直接归零，
    // 让第一屏从右侧正常滑入。
    menu.x = menu.v = menu.t = 0;
    pageA.x = pageA.v = pageA.t = 0;
  }
  else if (screen == SC_ICONS)
  {
    Item *c = g_root[pick];
    if (!c) // 空槽（应用在 init 之后改了根表）：按 OK 什么也不做，不崩
      return;
    if (c->kind == K_GROUP)
    {
      g_depth = 0; // 从图标页进入时一定是第一层（防止状态残留）
      // 进层失败（空分组）必须原地不动：pushLevel 已经拒绝，但 screen 不能跟着
      // 切过去——否则会落在“根层的列表”上（深度 0、8 行），看起来像是按空分组
      // 打开了主菜单。失败的表现应当是“按下去没反应”。
      if (!pushLevel(c->sub, c->subCount))
        return;
      expand.x = expand.v = 0;
      screen = SC_LIST;
      zoomPage = 0;
      snapFocus = true;
    }
    else if (c->kind == K_CHART)
    {
      screen = SC_CHART;
      chartFromMenu = true;
      zoomPage = 1;
      // 菜单 CHART 图标进入哪一屏交给应用决定（缺省第 0 屏）；越界夹回第 0 屏，
      // 避免把 g_widget 指到不存在的屏上。
      const int wc = TACT_APP.widgetCount ? TACT_APP.widgetCount() : 1;
      const int w = TACT_APP.chartWidget ? TACT_APP.chartWidget() : 0;
      g_widget = (w >= 0 && w < wc) ? w : 0;
    }
    else if (c->kind == K_INFO)
      say(c->info ? c->info : labelOf(c), c->icon);
    else if (c->kind == K_ACT)
      runAct(c); // 图标页也能挂动作行：把按键交出去，层级不动
    else if (c->kind == K_OFF)
      sleepNow();
    else
    {
      // 图标格只认“开关类行”。K_NUM/K_OPTS/K_TIME/K_ACC 这些“要进面板/要展开”
      // 的行放在图标位上没有面板可进（图标页没有列表行），按下什么也不该发生；
      // 从前这里一律 say("NAME ON")，屏上就报了一个没发生的变化。
      // 判据用 setOn 的返回值：值真的变了才弹提示、才做图标弹跳。
      const bool nv = !c->on;
      if (!setOn(c, nv, true))
        return;
      since = 0;
      hop.v += 60;
      say(msg2(labelOf(c), nv ? " ON" : " OFF"));
    }
  }
  else if (screen == SC_PANEL)
    screen = SC_LIST;
  else if (screen == SC_CHART)
    screen = chartFromMenu ? SC_ICONS : SC_HOME;
  else if (screen == SC_TIME)
  {
    if (seg == 0)
      seg = 1;
    else
      screen = SC_LIST;
  }
  else if (screen == SC_DIALOG)
  {
    const int c = choice;
    screen = SC_LIST;
    if (it && TACT_APP.dlgResult) // 对话框项丢了（运行期换树）就不回调
      TACT_APP.dlgResult(it, c);
  }
  else if (screen == SC_LIST)
  {
    if (!it) // 空槽（init 已兜底，这里防运行期改坏）：按 OK 什么也不做
      return;
    if (it->kind == K_ACC)
    {
      // 展开：子项紧跟在父项之后，光标直接落到第一个子项（与参考稿一致）；
      // BACK 把光标送回父行并收起，两者都不换层。
      if (it->subCount > 0)
      {
        for (int i = 0; i < lvl().count; i++)
        {
          if (lvl().items[i] != it)
            continue;
          openGroup(it); // 记下组内 on 位图快照：退出时比较“这一趟改没改”
          // 新组从第 0 行开始：只改目标，让 ks 弹簧自己回零，
          // 上一个组刚收起时屏上还有残量，硬 reset 会跳一帧。
          accScroll.t = 0.f;
          // 行高则硬清零：kidIdx 指向的是另一批子项，带着上一组的残量起步会让
          // 五根弹簧起点不同，整组第一帧就有参差，后面的同步就等于白做。
          for (int q = 0; q < CAP_ACC_KIDS; q++)
            accRows[q].x = accRows[q].v = 0.f;
          int k = i + 1;
          while (k < lvl().count && (!lvl().items[k] || lvl().items[k]->kidOf != it))
            k++;
          if (k < lvl().count)
            lvl().sel = k;
          // 参考稿打开组时把滚动条计时清零（ks 与 scrollLeft 各自独立）。
          scrollLeft = 0.f;
          break;
        }
      }
      return;
    }
    if (it->kind == K_GROUP)
    {
      // 列表里的分组：进入下一层，父层的 sel/cam 留在栈里。
      // 新层从右侧滑入、父层向左滑出；卡片不做 snap，直接让四边弹簧从
      // 当前这行飞到新列表的第一项——和普通光标移动、浮窗形变是同一套手感。
      if (pushLevel(it->sub, it->subCount))
        startNest(1, g_depth - 1);
      return;
    }
    if (it->kind == K_OPTS)
    {
      screen = SC_PANEL;
      wheel.x = wheel.t = (float)it->i;
      wheel.v = 0;
      return;
    }
    if (it->kind == K_DIALOG)
    {
      dlgFrom = focusRect();
      dlgItem = it; // 记下对话框项：关闭动画期间 cur() 已回落，内容仍按它绘制
      dlgTick.x = dlgTick.v = 0; // 每次打开都从零起划，不带上一次的收尾残量
      screen = SC_DIALOG;
      choice = 0;
      return;
    }
    if (it->kind == K_TIME)
    {
      screen = SC_TIME;
      seg = 0;
      segX.x = segX.t = (float)SEG[0];
      segX.v = 0;
      return;
    }
    if (it->kind == K_SYNC)
    {
      loading = 1.8f;
      spin = 0;
      loadItem = it;               // 标题取该项文案（labelOf：rowLabel 可动态覆盖）
      toastMix.x = toastMix.v = 0; // 填充从全白起：与 toast 弹出同款白→黑碎点
      return;
    }
    if (it->kind == K_ACT)
    {
      // 动作行：把“用户按了 OK”交出去。层级/光标都不动，提示由应用自己决定
      // （tact_notify 入队，或者改数据让界面下一帧自己读）。
      runAct(it);
      return;
    }
    if (it->kind == K_OFF)
    {
      // 关机行在列表里与图标页同义：K_OFF 是通用“睡眠”行，不限于根表。
      sleepNow();
      return;
    }
    if (it->kind == K_INFO)
    {
      say(it->info ? it->info : labelOf(it), it->icon);
      return;
    }
    if (it->kind == K_NUM)
    {
      screen = SC_PANEL;
      bar.x = 0;
      bar.v = 0;
      setDigits(it->v, it->dec, 0);
    }
    else if (it->kind == K_SWITCH || it->kind == K_CHECK)
    {
      const bool nv = !it->on;
      // 复选行安静切换（参考稿：chk 行不弹提示），只有单独存在的开关才报状态。
      if (!it->kidOf)
        say(msg2(labelOf(it), nv ? " ON" : " OFF"));
      // 走写入门面：与 tact::setOn 共用同一份判重与回调。
      setOn(it, nv, true);
    }
    else if (it->kind == K_RADIO)
    {
      // 组内：点中即“这一项变成唯一选中态”，再按已选项不是取消（单选组不允许空），
      // setOn 会直接返回 false。互斥搬动、判重、回调都在 setOn/selectRadio 里，
      // 与程序侧 setIndex() 共用同一份实现，所以“用户点”和“程序设”完全一致。
      // 单独放的单选行没有组可互斥，OK 就是切换（与复选行同语义）。
      setOn(it, !it->on, true);
    }
  }
}

static void goBack()
{
  // 曲线页的上级取决于“从主页进”还是“从菜单进”，保留特判。
  if (screen == SC_CHART)
  {
    screen = chartFromMenu ? SC_ICONS : SC_HOME;
    return;
  }
  // TIME 的第一段返回只退出“调分钟”，仍停在时间页。
  if (screen == SC_TIME && seg)
  {
    seg = 0;
    return;
  }
  // 列表页：还有父层就弹一层，光标滑回父行；回到栈底则走原来的缩放回退。
  // 注意这里**不 pop 最后一层**：和原单层模型一致，图标页仍能读到最后一层
  // 的数据（滚动条淡出、bar/wheel 弹簧收尾都依赖它）；下次从图标页进入
  // 列表时 confirm() 会把深度重置为 0 再 push。
  if (screen == SC_LIST)
  {
    // 展开组优先收起：光标回到父行，列表本身不退层。
    if (g_accOpen)
    {
      // 收起只清“逻辑展开态”（光标落回父行、子窗目标归零在 closeGroup 里）：
      // 子项行高由 accRows 的弹簧自己缩回 0，绘制端按行高判断可见性，所以整组
      // 是缩回去的、不是一帧闪没。相机目标同帧就跟上（updateFocusTarget 只看
      // g_accOpen），于是整屏回滚和子项收缩是同一个动作。
      // report=true：等整组真的收完之后，把“这一趟改没改”汇报给应用
      // （TACT_APP.groupClosed），别用逐项 toast 打断连续调参。
      closeGroup(true);
      return;
    }
    if (g_depth > 1)
    {
      popLevel();
      // 同样不 snap：卡片从子层那行弹回父层这一行，父层列表从左滑回。
      startNest(-1, g_depth + 1);
      return;
    }
    const PageDesc &pg = PAGES[SC_LIST];
    if (pg.onLeave)
      pg.onLeave();
    screen = pg.parent;
    return;
  }
  const PageDesc &pg = PAGES[screen];
  // 图标页 → 主页：如果“子页面 → 图标页”的缩放还没静止，就把半路这张卡片
  // 交给四边弹簧——先用当前缩放卡片的外框作为起点（不写 v，速度从 0 起步），
  // 目标由 updateFocusTarget 按 anchorHome 那根横线来。于是卡片从半路那个形状
  // 直接开始变形成主页面的线，不再把缩放跑完、也不再画缩放里那枚图标。
  if (screen == SC_ICONS && zoom.t == 0.f &&
      (fabsf(zoom.x) > .002f || fabsf(zoom.v) > .02f))
  {
    const float p = clampf(zoom.x, -.14f, 1.f);
    const int tx = iconSlotX(pick);
    const int X = JR(lerpf((float)tx, -2.f, p)), Y = JR(lerpf(15.f, -2.f, p));
    const int X2 = JR(lerpf((float)tx + 28.f, 130.f, p)), Y2 = JR(lerpf(41.f, 66.f, p));
    card.lo.x = (float)X;
    card.hi.x = (float)X2;
    card.tp.x = (float)Y;
    card.bt.x = (float)Y2;
    card.lo.v = card.hi.v = card.tp.v = card.bt.v = 0.f;
    g_hasLastTarget = false; // lead 从新目标重新算，别沿用缩放前的位移
    zoom.x = zoom.v = 0.f;   // 缩放卡片已交出去，半路不再画它
  }
  if (pg.onLeave)
    pg.onLeave();
  if (pg.parent != SC_COUNT)
    screen = pg.parent;
  else
    nudge.v -= 80; // HOME：没有上一级，用边缘轻推代替
}

// 吞键分支（sleep/boot/error/loading/toast 模态）共用的按键状态设置；
// 各分支自己的副作用（wake / press / loading）留在调用点，执行顺序不变。
static void swallowKey(KeyState &d, bool dismiss)
{
  d.active = true;
  d.t = 0;
  d.next = 0;
  d.used = true;
  d.dismiss = dismiss;
}

} // namespace tacti

using namespace tacti;

void tact_key_down(TactKey k)
{
  if ((int)k < 0 || (int)k >= TACT_KEY_COUNT)
    return;
  KeyState &d = g_keys[k];
  if (d.active)
    return;
  idle = 0;
  if (screen == SC_SLEEP)
  {
    swallowKey(d, false);
    wake();
    return;
  }
  if (screen == SC_BOOT)
  {
    swallowKey(d, false);
    return;
  }
  if (errLook)
  {
    press.t = 1;
    swallowKey(d, true);
    return;
  }
  if (loading > 0.f)
  {
    swallowKey(d, false);
    if (k == TACT_BACK)
      loading = 0;
    else
      shake.v = 140; // 加载框不可点击：其它键只做左右轻摇反馈，不触发任何操作
    return;
  }
  // toast 模态：背景按键一律吞掉。OK/BACK 在松开沿把 toastLeft 清零，
  // 由 toast 弹簧自然回落完成关闭动画（中途打断也能平滑反向）。
  // 进入动画结束后才按下才给卡片按压反馈（press.t=1 → SINK），
  // 该位移只落在浮窗卡片上，背景已在 draw() 里隔离。
  if (toastBlocking())
  {
    swallowKey(d, k == TACT_OK || k == TACT_BACK);
    if (d.dismiss && toastSettled())
      press.t = 1;
    return;
  }
  d.active = true;
  d.t = 0;
  d.next = .4f;
  d.used = false;
  d.dismiss = false;
  if (k == TACT_UP)
    step(-1);
  if (k == TACT_DOWN)
    step(1);
  if (k == TACT_OK)
  {
    press.t = 1;
    if (screen == SC_LIST && curIs(K_HOLD))
      holding = true;
  }
  if (k == TACT_BACK)
  {
    press.t = 1;
    holding = false;
  }
}

void tact_key_up(TactKey k)
{
  if ((int)k < 0 || (int)k >= TACT_KEY_COUNT)
    return;
  KeyState &d = g_keys[k];
  if (!d.active)
    return;
  d.active = false;
  if (d.dismiss)
  {
    press.t = 0;
    errLook = false;
    toastLeft = 0;
    return;
  }
  // 先清理按键视觉/长按状态，再判断是否吞掉：避免 press 弹簧卡在按下态。
  if (k == TACT_OK || k == TACT_BACK)
    press.t = 0;
  const bool wasHolding = (k == TACT_OK && holding);
  if (k == TACT_OK)
    holding = false;
  // 按键在 toast 出现前就已按下、在 toast 期间才松开：吞掉，不触发背景操作。
  if (toastBlocking())
    return;
  if (d.used || wasHolding)
    return;
  if (k == TACT_OK && !(screen == SC_LIST && curIs(K_HOLD)))
    confirm();
  if (k == TACT_BACK)
    goBack();
}