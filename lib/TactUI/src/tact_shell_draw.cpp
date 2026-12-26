//
// 全部页面/浮窗/缩放转场绘制（通用机制）。函数体自原 tact_ui.cpp 逐字搬移。
// 主页/曲线/图标/对话框/加载框的具体内容已倒置到应用侧（src/demo_app.cpp），
// 这里经 TACT_APP 函数指针表调用；布局、转场、面板、列表、焦点仍由引擎负责。
//

#include "tact_internal.h"

namespace tacti {

// 开关类行（开关/复选/单选）的两个弹簧：前导 a、跟随 b。
// 裸项——tact::item(n, K_SWITCH/K_CHECK/K_RADIO)，没走 newSw——身上没有弹簧：
// 直接 m->a->x 是一次空解引用（ESP32 上就是重启，PC 上是 SIGSEGV）。
// 退回“按模型值静止”：屏上照旧画出真实的 on/off，只是没有那段过渡动画。
// 什么都不画是更糟的选择——那一行会看起来凭空消失。
static inline void swSprings(const Item *m, float &a, float &b)
{
  a = m->a ? m->a->x : (m->on ? 1.f : 0.f);
  b = m->b ? m->b->x : a;
}

// inv = true：用异或绘制。卡片展开/收起期间背景是白填充（或黑底 XOR 文字），
// 行内那套“白轨道 / 黑滑块”会看不见或反相，必须整体取反。
static void drawSwitch(Item *m, float x, float y, float f, bool inv = false)
{
  float a, b;
  swSprings(m, a, b);
  const float lo = min(a, b), hi = max(a, b);
  const bool on = clamp01((a + b) / 2.f) > .5f;
  const int kx = JR(x + 2 + lo * 8), kw = JR(5 + (hi - lo) * 8);
  const int ix = JR(x), iy = JR(y);
  const int mOn = inv ? 2 : 1, mOff = inv ? 2 : 0;
  if (on)
  {
    rect(ix, iy, 17, 9, mOn, f);
    rect(kx, iy + 2, kw, 5, mOff);
  }
  else
  {
    const int boxs[4][4] = {{0, 0, 17, 1}, {0, 8, 17, 1}, {0, 1, 1, 7}, {16, 1, 1, 7}};
    for (int i = 0; i < 4; i++)
      rect(ix + boxs[i][0], iy + boxs[i][1], boxs[i][2], boxs[i][3], mOn, f);
    rect(kx, iy + 2, kw, 5, mOn, f);
  }
}

// 复选行：9×9 方框 + 中心实心块。中心块从 0 弹到 5px（开关弹簧过冲时最宽 7px，
// 正好填满内框），所以“勾选”读起来是方块涨满，而不是描对勾——与参考稿一致。
// inv = true：卡片展开成白底时用 XOR，方框与中心块都反相。
static void drawCheck(Item *m, float x, float y, float f, bool inv = false)
{
  float a, b;
  swSprings(m, a, b);
  const float c = clampf((a + b) / 2.f, 0.f, 1.3f);
  const int ix = JR(x), iy = JR(y);
  const int md = inv ? 2 : 1;
  const int boxs[4][4] = {{0, 0, 9, 1}, {0, 8, 9, 1}, {0, 1, 1, 7}, {8, 1, 1, 7}};
  for (int i = 0; i < 4; i++)
    rect(ix + boxs[i][0], iy + boxs[i][1], boxs[i][2], boxs[i][3], md, f);
  const int z = JR(5.f * c);
  if (z > 0)
  {
    const int o = JR(4.5f - z / 2.f + .01f);
    rect(ix + o, iy + o, z, z, md, f);
  }
}

// 单选行：与复选行同尺寸的 9×9，面换成 1px 圆环（上下各 5px 横线 + 四角 1px +
// 左右各 5px 竖线）+ 圆心实心点。圆心与复选的中心块走同一条生长曲线：1px 起、
// 从中心涨满到 5px（正好填满环内净空），读起来是“点长出来”，不是“点闪一下”。
static void drawRadio(Item *m, float x, float y, float f, bool inv = false)
{
  float a, b;
  swSprings(m, a, b);
  const float c = clampf((a + b) / 2.f, 0.f, 1.3f);
  const int ix = JR(x), iy = JR(y);
  const int md = inv ? 2 : 1;
  rect(ix + 2, iy, 5, 1, md, f);
  rect(ix + 2, iy + 8, 5, 1, md, f);
  rect(ix, iy + 2, 1, 5, md, f);
  rect(ix + 8, iy + 2, 1, 5, md, f);
  rect(ix + 1, iy + 1, 1, 1, md, f);
  rect(ix + 7, iy + 1, 1, 1, md, f);
  rect(ix + 1, iy + 7, 1, 1, md, f);
  rect(ix + 7, iy + 7, 1, 1, md, f);
  // 上限收到 1（复选那边放到 1.3 让中心块能过冲填满内框）：环内净空正好 5×5，
  // 再大就会和环边粘成一坨，1bpp 上分不出空心/实心。到 5px 后停住，不抖。
  const int z = JR(5.f * clampf(c, 0.f, 1.f));
  if (z > 0)
  {
    const int o = JR(4.5f - z / 2.f + .01f);
    rect(ix + o, iy + o, z, z, md, f);
  }
}

// 缩放转场里把内容坐标按 rowS 位移到卡片中心。引擎列表/焦点与应用侧曲线页共用。
void place(float ax, float ay, float r)
{
  if (!g_Zactive)
  {
    DX = DY = 0;
    return;
  }
  const float k = rowS[clampi(JR(r), 0, 3)].x - 1.f;
  DX = JR(Zx - 64.f + (ax - 64.f) * k);
  DY = JR(Zy - 32.f + (ay - 32.f) * k);
}

// 画一层列表。mode：0 = 静止，+1 = 层间滑入的那层，-1 = 滑出的那层。
// 行位移 = 页面行弹簧（图标页→列表）+ 层间滑动的 dx。
// 展开组：五根子项行高弹簧同步，整块从 0 长到 16px/行，按“行顶～行顶+高度”裁剪。
// 因为每行露出同样的高度、行距又正好等于这个高度，五条裁剪带首尾相接——
// 屏上看到的是一条水平直边把整块内容从父行下沿往下“推”出来，不是逐行参差的阶梯。
// 展开期间组外行按 dimS 压到 40% 密度。
static void drawListLevel(const Level &L, int mode, float e, bool active)
{
  for (int i = 0; i < L.count; i++)
  {
    Item *m = L.items[i];
    if (!m)
      continue; // 空槽：占一行高度（rowY 里给 16），但不画
    // 子项的可见性完全由行高决定：展开时从 0 长出，收起时缩回 0 才消失。
    // 不能按 g_accOpen 判断——BACK 会把 g_accOpen 立刻清零，那样整组子项
    // 会在一帧里闪没，收起弹簧根本没机会被看到。
    const float k = m->kidOf ? ((m->kidOf == g_accAnim) ? max(0.f, accRows[m->kidIdx].x) : 0.f) : 1.f;
    if (m->kidOf && k < .02f)
      continue;
    if (active && i == L.sel && e > .002f)
      continue;
    const float base = rowY(L, i) - L.cam.x;
    const int r = clampi(JR(clampf(base / 16.f, 0.f, 3.f)), 0, 3);
    // HTML 保留浮点 x 到 text()/rect() 内部逐列取整，不要提前取整。
    const float x = (1.f - pageRows[r].x) * 128.f + nestDx(r, mode);
    if (fabsf(x) >= 128.f)
      continue;
    const float y = base + (active ? (i - L.sel) * e * 12.f : 0.f);
    // 非缩放转场时 place() 只把 DX/DY 清零，整行的可见范围就是 [y+3, y+12)。
    // 完全离屏的行直接跳过：rect() 虽然会裁剪，但 text() 仍要为每行每个亮点
    // 逐列逐位调用它。SYSTEM 有 6 行而屏上只能放 4 行，平时两行白跑上千次。
    // 缩放转场里 rowS 的位移会把离屏行挪进视野，所以 g_Zactive 时不做这个跳过。
    // 子项单独判断：它还要减子窗滚动量，屏幕位置不一定等于 y。
    if (!m->kidOf && !g_Zactive && (y >= 64.f || y + 12.f <= 0.f))
      continue;
    const int on = active && i == L.sel ? SINK : 0;
    if (m->kidOf)
    {
      // 子项：缩进 8px（文字 x+14）、右侧 9×9 复选框，跟随子窗滚动量上移。
      // 裁剪带下界取父行下沿，所以展开途中它是“从父行下沿长出来”的；
      // 子项不参与 dimS 压暗（参考稿里组外行才压暗）。
      const float yy = y - accScroll.x * 16.f;
      if (!g_Zactive && (yy >= 64.f || yy + 16.f * k <= 0.f))
        continue;
      const float pb = rowY(L, i - 1 - m->kidIdx) - L.cam.x + 16.f;
      const int ct = clipTop, cb = clipBottom;
      clipTop = max(ct, max(JR(yy), JR(pb)));
      clipBottom = min(cb, JR(yy + 16.f * k));
      // 揭示只靠裁剪带，内容一律画满（参考稿的 text(m.n, x+14+on, y+4+on, 1, 1)）。
      // 不做密度淡入：单色屏上的“淡入”就是抖动点阵，开合途中整组字都在闪雪花，
      // 比被裁掉半截更难读。五根高度弹簧同步（见 updateFeedback），每行露出的
      // 高度一致，所以整块的揭示边是一条直边，不会一行剩一种半截高度。
      place(30, yy + 8, yy / 16.f);
      text(labelOf(m), x + 14 + on, yy + 4 + on, 1, 1);
      place(110, yy + 8, yy / 16.f);
      if (m->kind == K_RADIO)
        drawRadio(m, x + 112, yy + 3, 1.f);
      else
        drawCheck(m, x + 112, yy + 3, 1.f);
      clipTop = ct;
      clipBottom = cb;
      continue;
    }
    // 展开组时组外的行退到 40% 密度：视觉焦点只在展开出来的那几行上。
    // 压暗进度只看 dimS 的动画值，不看 g_accOpen：收起时 g_accOpen 已清零，
    // 按它判断会让组外行在一帧里从 40% 跳回 100%。父行自己始终不压暗
    // （收起途中父行已经不是 g_accOpen，所以再用 accProg 兜一层）。
    const bool groupRow = m == g_accOpen || (m->kind == K_ACC && accProg(m) > .02f);
    const float f = (active ? 1.f - clamp01(e) : 1.f) *
                    (groupRow ? 1.f : lerpf(1.f, .4f, dimS.x));
    const char *label = labelOf(m);
    const char *status = rowValueOf(m);
    place(30, y + 8, y / 16.f);
    text(label, x + 6 + on, y + 4 + on, 1, 1, f);
    place(110, y + 8, y / 16.f);
    // OPTS/TIME/NUM 的右侧值都是同一套右对齐绘制，先选字符串再画一次。
    // 每种 kind 仍只调用一次 clockText/intStr，字符串缓冲轮转顺序不变。
    const char *rv = 0;
    if (m->kind == K_OPTS && m->opts && m->optc > 0)
      rv = m->opts[clampi(m->i, 0, m->optc - 1)];
    else if (m->kind == K_TIME)
      rv = clockText(m->time);
    else if (m->kind == K_NUM)
      rv = numStr(m->v, m->dec);
    else if (status)
      rv = status;
    // 动作行也画 ">"：它和分组/提示行一样“按下去会发生点什么”，视觉上给同一提示。
    // 应用给了右侧状态文本（rowValue）时由状态文本替代 ">"。
    if (m->kind == K_GROUP || ((m->kind == K_INFO || m->kind == K_ACT) && !status))
      text(">", x + 116, y + 4, 1, 1, f);
    if (m->kind == K_ACC)
    {
      // 父行右侧：已勾选计数；展开时换成 5 点 "v" + 左侧引导条，收起时是 ">"。
      // 三态都在 accProg 跨过半程那一刻硬切，不做密度淡入（参考稿也是 grp 一置位
      // 直接画 v）：抖动淡入在单色屏上就是一小片雪花，开合途中比硬切脏得多。
      const char *cnt = accCount(m);
      text(cnt, x + 111 - width(cnt), y + 4, 1, 1, f);
      if (accProg(m) > .5f)
      {
        static const int8_t chev[5][2] = {{0, 0}, {1, 1}, {2, 2}, {3, 1}, {4, 0}};
        for (int q = 0; q < 5; q++)
          rect(x + 116 + chev[q][0], y + 6 + chev[q][1], 1, 1, 1, f);
        // 引导条落在父行文字的第一列（x+6，与 text 的起点同一列）：它竖着长在
        // 标题文字下方，和字形左缘对齐；再往左一格就会“吊”在字外面（相对标题差 1px）。
        // 长度由子项行高累计，天然跟着展开长出来、跟着收起缩回去。
        float len = 0.f;
        for (int q = 0; q < m->subCount; q++)
          len += accRows[q].x * 16.f;
        const int hl = JR(min(len, 48.f));
        if (hl > 0)
          rect(x + 6, y + 14, 1, hl, 1, f);
      }
      else
        text(">", x + 116, y + 4, 1, 1, f);
    }
    if (rv)
      text(rv, x + 121 - width(rv), y + 4, 1, 1, f);
    if (m->kind == K_SWITCH || m->kind == K_CHECK || m->kind == K_RADIO)
    {
#if TACT_SELFTEST
      if (active && i == L.sel)
        g_dbgSelDrawn = 1;
#endif
      if (m->kind == K_CHECK)
        drawCheck(m, x + 104, y + 3, f);
      else if (m->kind == K_RADIO)
        drawRadio(m, x + 104, y + 3, f);
      else
        drawSwitch(m, x + 104, y + 3, f);
    }
  }
}

// 图标页布局/翻页/抬升/名称提示是通用机制；图标画笔本身在应用侧（TACT_APP.drawIcon）。
static void drawIcons()
{
  auto off = [&](int r) { return JR((1.f - pageRows[r].x) * 128.f); };
  const int head = off(0), mid = off(1), foot = off(3);
  text("MENU", head + 3, 2);
  rect(head + 89, 5, 36, 1);
  rect(head + 89 + JR(clampf(pageA.x / (float)max(1, ROOT_COUNT - 1), 0.f, 1.f) * 26.f), 4, 10, 3);
  rect(head, 11, 128, 1);
  // 按根表长度铺格子（末页不足 ROOT_COLS 项时整行居中）：空槽不画框，按 OK 无响应。
  for (int n = 0; n < ROOT_COUNT; n++)
  {
    if (!g_root[n])
      continue;
    const bool sel = n == pick;
    const int tx = iconSlotX(n);
    // HTML: Math.round((Math.floor(n/4) - menu.x) * 128)，先乘后取整。
    const int rel = JR(((float)iconPage(n) - menu.x) * 128.f);
    const int X = mid + tx + rel;
    const int on = sel ? SINK : 0;
    const int lift = sel ? JR(max(0.f, hop.x) * .5f) : 0;
    if (abs(rel) >= 128 || X < -30 || X > 128)
      continue;
    if (!sel || fabsf(card.lo.x - (float)X) > 5.f)
      frameRect(X, 15, 28, 26);
    // 图标画笔与“亮/灭”都是应用内容：没接就只留卡片框，别空调用。
    if (TACT_APP.drawIcon)
      TACT_APP.drawIcon(n, X + 5 + on, 19 + on - lift, sel ? clampf(since / .45f) : 1.f,
                        TACT_APP.iconOn && TACT_APP.iconOn(n));
  }
  rect(foot, 46, 128, 1);
  const int rise = JR((1.f - clampf(since / .16f)) * 8.f);
  Item *selItem = g_root[pick];
  if (selItem) // 空槽（应用在 init 之后改了根表）：这一行没有名字可写
  {
    clipTop = 49;
    clipBottom = 62;
    text(labelOf(selItem), foot + 3, 52 + rise);
    // 右下角只显示操作提示：可进入的子页面显示 >，开关显示当前状态，
    // 其余（信息/关机/曲线等）不显示，去掉原来那行冗余状态文字。
    if (selItem->sub || selItem->kind == K_CHART)
      text(">", foot + 125 - width(">"), 52 + rise);
    else if (selItem->kind == K_SWITCH || selItem->kind == K_CHECK || selItem->kind == K_RADIO)
    {
      const char *v = selItem->on ? "ON" : "OFF";
      text(v, foot + 125 - width(v), 52 + rise);
    }
    clipTop = 0;
    clipBottom = 64;
  }
}

// 图标：由笔划进度弹簧驱动（toast 用 tick、对话框用 dlgTick，共用同一套段表）。
// 对勾/叉/警告/问号是"折线段表 + 进度截断"，烟花是进度的纯函数（无随机、无额外弹簧）。
// 对勾段表与原 7 点逐字一致，保证旧 CHECK 路径像素逐位不变。
struct IconSeg { int8_t x, y, w, h; };
static const IconSeg ICON_CHECK[7] = {
    {0, 3, 2, 1}, {1, 4, 2, 1}, {2, 5, 2, 1}, {3, 4, 2, 1},
    {4, 3, 2, 1}, {5, 2, 2, 1}, {6, 1, 2, 1}};
// 加粗 X：两条 2px 斜臂，顶底 ##...##、次外 .##.##.、中心两行 ..###..。
// 6 行 7 列（比细版宽一列，toast/对话框右侧仍有余量）。
// 注意 drawIconSegs 用 XOR(mode=2) 画段：重叠段会互相抵消。10 段互不重叠，
// 中心拆成上下两个 3x1 段，不能共用同一块。
static const IconSeg ICON_CROSS[10] = {
    {0, 0, 2, 1}, {1, 1, 2, 1}, {2, 2, 3, 1}, {4, 4, 2, 1}, {5, 5, 2, 1},
    {5, 0, 2, 1}, {4, 1, 2, 1}, {2, 3, 3, 1}, {1, 4, 2, 1}, {0, 5, 2, 1}};
// 警告：1px 空心三角轮廓（顶点 → 左斜边 → 底边 → 右斜边），内部留空，
// 最后感叹号竖条与点。8 行高让点与底边之间留出一行空隙，避免糊在一起。
static const IconSeg ICON_WARN[19] = {
    {3, 0, 2, 1},
    {2, 1, 1, 1}, {2, 2, 1, 1}, {1, 3, 1, 1}, {1, 4, 1, 1}, {0, 5, 1, 1}, {0, 6, 1, 1},
    {0, 7, 2, 1}, {2, 7, 2, 1}, {4, 7, 2, 1}, {6, 7, 2, 1},
    {7, 6, 1, 1}, {7, 5, 1, 1}, {6, 4, 1, 1}, {6, 3, 1, 1}, {5, 2, 1, 1}, {5, 1, 1, 1},
    {3, 2, 2, 2}, {3, 5, 2, 1}};
// 加粗问号（对话框 ASK 变体）：顶弧 → 右下钩 → 斜收 → 点。
// 7 行 6 列，笔画由 1px 加粗到 2px；仍 7 段。drawIconSegs 用 XOR(mode=2)
// 画段，各段互不重叠，中心斜收不共用像素，避免翻转抵消。
static const IconSeg ICON_ASK[7] = {
    {1, 0, 4, 1}, {0, 1, 2, 1}, {4, 1, 2, 1}, {4, 2, 2, 1},
    {3, 3, 2, 1}, {2, 4, 2, 1}, {2, 6, 2, 1}};

static void drawIconSegs(const IconSeg *seg, int count, int sx, int ty, float prog)
{
  const int n = JR(clamp01(prog) * (float)count);
  for (int i = 0; i < n; i++)
    rect(sx + seg[i].x, ty + seg[i].y, seg[i].w, seg[i].h, 2);
}

// 烟花：8 方向粒子从中心随进度向外迸发，后半程带拖尾粒子，起划瞬间中心闪光。
static void drawIconParty(int sx, int ty, float prog)
{
  const float p = clamp01(prog);
  if (p <= .05f)
    return;
  static const float dir[8][2] = {{1, 0}, {.7f, .7f}, {0, 1}, {-.7f, .7f},
                                  {-1, 0}, {-.7f, -.7f}, {0, -1}, {.7f, -.7f}};
  const float r = p * 5.f;
  const int cx = sx + 3, cy = ty + 3;
  for (int i = 0; i < 8; i++)
  {
    rect(cx + JR(dir[i][0] * r), cy + JR(dir[i][1] * r), 1, 1, 2);
    if (p > .45f)
      rect(cx + JR(dir[i][0] * r * .55f), cy + JR(dir[i][1] * r * .55f), 1, 1, 2);
  }
  if (p < .3f)
    rect(cx, cy, 1, 1, 2);
}

// 曲线页内容（ROOM/温度/折线）在应用侧；这里只保留通用的 toast 内容绘制。
static void toastContent(int x, int y)
{
  // 卡片宽度用缓动后的 g_toastW，文字位置按当前文本宽度居中；
  // 连续提示换文字时卡片平滑伸缩，不会从纯白重来。
  const float tw = g_toastW;
  const float full = width(toastText) + 16.f + (toastIcon ? 11.f : 0.f);
  const int sx = 64 - JR((full - 16.f) / 2.f);
  const int ty = errLook ? y + 21 : y + 6;

  // 与缩放卡片同款：白色填充随弹出进度碎成点阵退为黑色，内容异或到填充上，
  // 于是文字从“白底黑字”自然过渡成“黑底白字”。关闭时反向聚成白色再消失。
  // 填充走独立弹簧：展开用 1.3x 慢弹簧拉长“白碎成点阵”，关闭在 updateFeedback
  // 里换成更快的响应，让实心白赶在卡片收拢前聚齐。
  const float density = clamp01(1.f - 1.2f * toastMix.x);
  rect(x, y, tw, cardH(), 0);       // 先清空卡片内部
  if (density > 0.f)
    rect(x, y, tw, cardH(), 1, density); // 白 -> 黑抖动填充

  if (errLook)
  {
    text("ERROR", x + 5, y + 4, 1, 2);
    rect(x, y + 14, tw, 1, 2);
  }
  switch (toastIcon)
  {
  case TACT_TOAST_CHECK: drawIconSegs(ICON_CHECK, 7, sx, ty, tick.x); break;
  case TACT_TOAST_CROSS: drawIconSegs(ICON_CROSS, 10, sx + 1, ty, tick.x); break;
  case TACT_TOAST_WARN:  drawIconSegs(ICON_WARN, 19, sx, ty, tick.x); break;
  case TACT_TOAST_PARTY: drawIconParty(sx, ty, tick.x); break;
  }
  text(toastText, sx + (toastIcon ? 11 : 0), ty, 1, 2);
}

// 通用对话框内容（应用侧 dlgContent 为空时使用）：变体动画图标 + 标题 + 正文 +
// 按属性排布的按钮——双键左取消/右确认，单键居中（焦点卡片始终附着在选中键上）。
// 图标与 toast 共用段表与进度截断，进度来自 dlgTick（卡片展开 70% 后起划）。
static void dlgBody(int x, int y)
{
  // 卡片高 52、内容原点 cy=6。标题区（图标/标题/分隔线）用 y+5/y+4/y+14：
  // 绝对位置比最初的 48 高卡片上移 2px，消掉标题上方多出来的留白；正文仍用
  // y+20 保持原位；按钮区用 y+32/y+36 下移 2px。正文与分隔线、按钮之间的
  // 空隙各由 3px 增到 5px，卡片下方的留白回到最初值。
  // 标题与正文在 116px 卡片内水平居中；按钮文字仍在各自按钮框内居中。
  // 收尾动画期间 screen 已离开 SC_DIALOG、cur() 回落到列表项，内容必须继续
  // 按记录下来的对话框项绘制，否则关闭的半路会突然变成一行的名字。
  const Item *it = dlgItem ? dlgItem : cur();
  if (!it) // 对话框项与当前行都没了：只留卡片底/边框，不画内容
    return;
  const char *ok = it->btnOk ? it->btnOk : "OK";
  switch (it->dlgKind)
  {
  case TACT_DLG_DONE:  drawIconSegs(ICON_CHECK, 7, x + 7, y + 5, dlgTick.x); break;
  case TACT_DLG_ASK:   drawIconSegs(ICON_ASK, 7, x + 8, y + 5, dlgTick.x); break;
  case TACT_DLG_WARN:  drawIconSegs(ICON_WARN, 19, x + 6, y + 4, dlgTick.x); break;
  case TACT_DLG_ERROR: drawIconSegs(ICON_CROSS, 10, x + 7, y + 5, dlgTick.x); break;
  }
  {
    const char *dlgTitle = labelOf(it);
    text(dlgTitle, x + (116 - width(dlgTitle)) / 2.f, y + 5);
  }
  rect(x, y + 14, 116, 1);
  if (it->info && it->info[0])
    text(it->info, x + (116 - width(it->info)) / 2.f, y + 20);
  if (it->btnCancel)
  {
    const int o0 = choice == 0 ? SINK : 0, o1 = choice == 1 ? SINK : 0;
    if (choice != 0)
      frameRect(x + 8, y + 32, 48, 15);
    text(it->btnCancel, x + 8 + (48 - width(it->btnCancel)) / 2.f + o0, y + 36 + o0);
    if (choice != 1)
      frameRect(x + 64, y + 32, 44, 15);
    text(ok, x + 64 + (44 - width(ok)) / 2.f + o1, y + 36 + o1);
  }
  else
    text(ok, x + 34 + (48 - width(ok)) / 2.f + SINK, y + 36 + SINK);
}

// 内容接缝：应用自定义 dlgContent 优先，否则走引擎通用布局。
static void dlgContentRoute(int x, int y)
{
  if (TACT_APP.dlgContent)
    TACT_APP.dlgContent(x, y);
  else
    dlgBody(x, y);
}

// SYNC 加载框内容外壳：与 toast 共用白→黑抖动填充（toastMix），应用内容叠在
// 填充上——因此 loadContent 必须用 XOR（text/rect mode=2）绘制，白底时呈黑字，
// 黑底时呈白字；填充随展开碎成点阵退为黑，关闭时反向聚白。
static void loadCardContent(int x, int y)
{
  const float w = loadBoxWidth();
  const float density = clamp01(1.f - 1.2f * toastMix.x);
  rect(x, y, w, LOAD_BOX.h, 0); // 先清空卡片内部
  if (density > 0.f)
    rect(x, y, w, LOAD_BOX.h, 1, density); // 白 -> 黑抖动填充
  if (TACT_APP.loadContent)
    TACT_APP.loadContent(x, y);
}

// toast 卡片直接由光标四边弹簧画出来（demo 的核心思路）：弹出时四边形变到
// 卡片矩形，关闭时目标回原光标，回弹和任何其他焦点移动完全一致；全程只有
// 一张卡，不会出现“卡片还没回去、原位又冒出一张”或空框残留。
static void drawFloatingCard()
{
  const float m = clamp01(toast.x);
  if (m <= CARD_DRAW_MIN)
    return;
  const R b = focusRect();
  // 错误卡片与 SYNC 加载框共用同一根抖动弹簧：错误是弹出时自抖，加载框是被按键触发。
  const int shakeX = (errLook || g_shownLoad) ? JR(shake.x) : 0;
  const int X = JR(b.x) + shakeX, Y = JR(b.y);
  const int W = max(3, JR(b.w)), H = max(3, JR(b.h));
  // 卡片消费按压位移 SINK（与对话框按钮同款 press 弹簧）：按下时整窗下沉、
  // 阴影留在原位，松开弹起。加载框/进入途中 press 未触发，SINK 为 0 不受影响。
  const int sink = SINK;
  if (m > .4f)
    dim();
  cardShell(X, Y, W, H, sink, m > .1f, true, H > 8);
  // 展开到 35% 后画内容；关闭尾段（!floatOpen）还要继续画，让反向聚白的填充
  // 跟到卡片消失为止——toast 与加载框共用这层填充，所以门限一致。
  if (m > .35f || !floatOpen())
  {
    if (g_shownLoad)
      withCardContent(X, Y, W, H, sink, loadCardContent, 64 - JR(loadBoxWidth() / 2.f), 14);
    else
      withCardContent(X, Y, W, H, sink, toastContent, 64 - JR(g_toastW / 2.f),
                      32 - JR(cardH() / 2.f));
  }
}

typedef void (*PageFn)();

// 缩放转场只需要知道“卡片区域里新画了哪些像素”，不需要旧画面的整屏备份：
// 卡片在转场开始时已被清成 0，卡片外自始至终没有被写过。1 位/像素即可。
static uint8_t g_zoomMask[128 * 64 / 8];

// 把 [x0,x1)×[y0,y1) 里已点亮的像素记进 1bpp 掩码；坐标必须已裁剪到屏幕内。
static void zoomCapture(int x0, int y0, int x1, int y1)
{
  memset(g_zoomMask, 0, sizeof(g_zoomMask));
  for (int y = y0; y < y1; y++)
  {
    const uint8_t *row = fb + y * 128;
    const int base = y * 128;
    for (int x = x0; x < x1; x++)
      if (row[x])
        g_zoomMask[(base + x) >> 3] |= (uint8_t)(1u << (x & 7));
  }
}

// 与原来 `if (g_layer[i]) fb[i] ^= 1;` 逐像素等价，只是按位查。
static void zoomXor(int x0, int y0, int x1, int y1)
{
  for (int y = y0; y < y1; y++)
  {
    uint8_t *row = fb + y * 128;
    const uint8_t *m = g_zoomMask + ((y * 128) >> 3);
    for (int x = x0; x < x1; x++)
      if (m[x >> 3] & (1u << (x & 7)))
        row[x] ^= 1;
  }
}

static void zoomCard(PageFn page, float z, R f)
{
  const float p = clampf(z, -.14f, 1.f);
  const int X = JR(lerpf(f.x, -2.f, p)), Y = JR(lerpf(f.y, -2.f, p));
  const int X2 = JR(lerpf(f.x + f.w, 130.f, p)), Y2 = JR(lerpf(f.y + f.h, 66.f, p));
  const int W = X2 - X, H = Y2 - Y;
  rect(X - 1, Y - 1, W + 4, H + 4, 0);
  if (p < .22f)
  {
    if (TACT_APP.drawIcon)
      TACT_APP.drawIcon(pick, JR(X + W / 2.f) - 9, JR(Y + H / 2.f) - 9, 1.f,
                        TACT_APP.iconOn && TACT_APP.iconOn(pick));
  }
  else
  {
    Zx = X + W / 2.f;
    Zy = Y + H / 2.f;
    g_Zactive = true;
    clipL = max(0, X + 1);
    clipR = min(128, X2 - 1);
    clipTop = max(0, Y + 1);
    clipBottom = min(64, Y2 - 1);
    page();
    g_Zactive = false;
    DX = DY = 0;
    clipL = 0;
    clipR = 128;
    clipTop = 0;
    clipBottom = 64;
  }
  // 卡片外没被改过（page() 已裁剪，图标 18×18 也落在卡片内），所以不还原整屏；
  // 只把卡片里的新内容收进掩码，清空卡片，再按抖动密度与掩码合成。
  const int x0 = max(0, X), y0 = max(0, Y), x1 = min(128, X2), y1 = min(64, Y2);
  zoomCapture(x0, y0, x1, y1);
  rect(X, Y, W, H, 0);
  rect(X, Y, W, H, 1, clampf(1.f - p * 1.2f));
  zoomXor(x0, y0, x1, y1);
  frameRect(X, Y, W, H);
  shadow(X, Y, W, H);
}

// 面板 OPTS/TIME 居中后的过冲位移：与内联表达式逐位相同，只统一写法。
// 数值面板 NUM 的 shift 是 vx-to 的另一种写法，浮点舍入未必逐位相等，保持原样。
static inline float overshootShift(float ex, float from, float to)
{
  return (ex - 1.f) * (to - from);
}

// 面板内容的三个分支各自独立：OPTS 轮盘、TIME 时分、NUM 数字槽。
// 函数体是原语句逐字搬移，只把只读的 ex/e/row 作为参数传入；
// 调用点保持原来 if 链的顺序，所以逐帧输出不变（自检哈希可验证）。

// OPTS：e<.95 时值从右对齐位置滑向居中放大，e>.95 后画轮盘。
static void drawOptsPanel(Item *it, float ex, float e, float row)
{
  // 下标夹一次：列表行右侧一直夹（drawList 的 clampi），面板这里以前没夹——
  // 应用把 i 写坏（或表被截断后留下旧下标）就是一次野读。
  const char *word = it->opts ? it->opts[clampi(it->i, 0, it->optc > 0 ? it->optc - 1 : 0)] : "";
  if (e < .95f)
    text(word, lerpf(121.f - width(word), 64.f - width(word, 2.f) / 2.f, ex), lerpf(row + 4, 30, ex),
         max(1.f, lerpf(1.f, 2.f, ex)), 2);
  else
  {
    // expand 的过冲必须继续作用到居中后的选项，否则回弹在 e>.95 时被丢掉。
    const float shift = overshootShift(ex, 121.f - width(word), 64.f - width(word, 2.f) / 2.f);
    clipTop = 18;
    clipBottom = 58;
    for (int n = 0; it->opts && n < it->optc; n++)
    {
      const float q = n - wheel.x;
      const float k = fabsf(q) < .5f ? 2.f : 1.f;
      text(it->opts[n], 64 - width(it->opts[n], k) / 2.f + shift, 37 + q * 15 - 3.5f * k, k, 2);
    }
    clipTop = 0;
    clipBottom = 64;
  }
}

// TIME：e<.95 时整串时钟滑向居中放大，e>.95 后拆成两段数字 + 冒号 + 选中高亮。
static void drawTimePanel(Item *it, float ex, float e, float row)
{
  const char *str = clockText(it->time);
  if (e < .95f)
    text(str, lerpf(121.f - width(str), 64.f - width(str, 3.f) / 2.f, ex), lerpf(row + 4, 28, ex),
         max(1.f, lerpf(1.f, 3.f, ex)), 2);
  else
  {
    const float shift = overshootShift(ex, 121.f - width(str), 64.f - width(str, 3.f) / 2.f);
    // 只有被调整的那一段数字随 timeDigit 轻弹，另一个保持不动。
    for (int i = 0; i < 2; i++)
      text(pad2(it->time[i]), SEG[i] + 2 + shift, 28 + (seg == i ? timeDigit.x * 2.f : 0.f), 3);
    text(":", 56 + shift, 28, 3);
    rect(segX.x + shift, 25, 37, 27, 2);
  }
}

// 面板里那串数字的排版：数字 6k、小数点 1.5k+4.5 —— k=1 是字库原样的 6px 格，
// k=3 是面板的 9px 窄槽。**“放大”那一段和“槽位”那一段必须共用这一套**：
// 字库的 '.' 按整格 6k 推进，若放大时用它、落定后换成窄槽，点右边那几位会在
// 一帧之内整体左跳一个字宽（实测 "1.8" 的 '8' 跳 11px，左边的 '1' 只跳 4px，
// 因为位移全落到点右边）—— 眼睛看到的就是“放大到一半顿一下”。
static inline float numDotAdv(float k) { return 1.5f * k + 4.5f; }

// 按同一套推进画整串。小数点画方块：k=1 时退化成字库那个 2×2（位置、大小都
// 对得上，所以动画第一帧与列表行逐像素相同），k=3 时正好是槽位那个 4×4
// （x+1, y+15, 4×4）。中间线性过渡，于是“点从 2×2 长到 4×4”也是连续的，
// 不会在接缝处突然缩一下。
static void drawNumValue(const char *s, float x, float y, float k)
{
  for (const char *p = s; p && *p; ++p)
  {
    if (*p == '.')
    {
      rect(x + 1.f, y + 5.f * k, k + 1.f, k + 1.f);
      x += numDotAdv(k);
    }
    else
    {
      text(charStr(*p), x, y, k, 2);
      x += 6.f * k;
    }
  }
}

// NUM：e<.95 时整串数字滑向居中放大，e>.95 后逐位滚动 + 底部进度条。
static void drawNumPanel(Item *it, float ex, float e, float row, const char *value)
{
  const float k = max(1.f, lerpf(1.f, 3.f, ex));
  // 小数点只占 9px（数字 18px）：3 倍字号下点本身才 3px，给满一格会把 "0.35"
  // 摊成 "0 . 3 5"。整串占宽用与绘制同一套推进算（末尾字符的右留白不计，与
  // width() 同口径）；dots = 0 时它等于 width(value, 3)，整数行一个像素都不动。
  int dots = 0;
  float wv = -3.f;
  for (const char *q = value; q && *q; q++)
  {
    if (*q == '.')
    {
      dots++;
      wv += numDotAdv(3.f);
    }
    else
      wv += 18.f;
  }
  const float vx = lerpf(121.f - width(value), 64.f - wv / 2.f, ex), vy = lerpf(row + 4, 22, ex);
  if (e > .95f)
  {
    // e>.95 后不再用 vx，必须把 expand 的过冲显式补到居中槽位上，
    // 否则数字滑到中间后的回弹完全看不见。
    const float shift = vx - (64.f - wv / 2.f);
    // 放宽裁剪，让数字滚动末端的过冲（约 3~4px）真正显示出来。
    clipTop = 18;    // 上边线在 y=16，留出 1px 空隙
    clipBottom = 47; // 进度条框从 y=48 开始，不能越过
    const float right = 64.f + wv / 2.f;
    static const float DIGIT_STEP = 25.f;
    // 从右往左摆。dx 是**本槽的左边缘**，所以下一槽的位置要减去**下一槽**的宽度：
    // 本槽右边缘 = dx + 本槽宽度，下一槽左边缘 = 右边缘 - 下一槽宽度。
    // （写成“减本槽宽度”会让整串逐位左移一格，小数点和它左边那位叠在一起——
    //  "-0.35" 里 "0" 和 "." 会撞成 "@"，这是实测抓到的。）
    // 纯数字串每步都是 18，结果与原来的 right-15-p*18 逐位相同 → 整数行零像素。
    // numSlide：位数变化时整串的滑移（见 tact_menu.cpp 的 setDigits）。
    float dx = right - 15 + shift + numSlide.x;
    for (int p = 0; p < CAP_NUM_SLOTS; p++)
    {
      Slot &o = slots[p];
      const float q = o.s.x;
      if (o.now == '.')
      {
        // 小数点单独画方块：字库里的 '.' 是 2×2 个像素点，3 倍字号下只有 6×6，
        // 夹在 21px 高的数字中间像一颗噪点。数字槽仍走 text，所以 1 倍字号的
        // 地方（列表行、时间 07:30）用的还是字库那个点，一个像素都不变。
        rect(dx + 1.f, 22.f + q * DIGIT_STEP + 15.f, 4.f, 4.f);
      }
      else if (o.now != ' ')
        text(charStr(o.now), dx, 22 + q * DIGIT_STEP, 3, 2);
      if (o.old != ' ' && fabsf(q) > .02f)
      {
        // 旧数字用更内层的裁剪带：它正往边框方向滚出去，贴边时被切出的
        // 1 行像素会随取整一闪一闪。内层裁剪让它提前干净地消失。
        clipTop = 20;
        clipBottom = 45;
        text(charStr(o.old), dx, 22 + (q - o.dir) * DIGIT_STEP, 3, 2);
        clipTop = 18;
        clipBottom = 47;
      }
      // 占宽用槽对象算，不用 `now` 字符：空格但旧字符还在滚出去时要保留占宽，
      // 否则下一槽与本槽的 x 相等，两个字形直接叠在一起。
      dx -= (p + 1 < CAP_NUM_SLOTS) ? numSlotW(slots[p + 1]) : 0.f;
    }
    clipTop = 0;
    clipBottom = 64;
  }
  else if (dots)
    // 带小数点：逐字符按上面的推进画。整串一次 text() 会把点按整格摊开，
    // 落定后换成窄槽时点右边整体左跳（见 numDotAdv 的说明）。
    drawNumValue(value, vx, vy, k);
  else
    text(value, vx, vy, k, 2); // 纯整数：整串一次画，与改前逐像素相同
  if (e > .5f)
  {
    const float a = clampf((e - .5f) * 2.f);
    frameRect(8, 48, 110, 8);
    rect(10, 50, 106.f * clampf(bar.x / 100.f, 0.f, 1.f) * a, 4);
  }
}

// 展开中的焦点卡片：清框、填充、内容随光标位移、按 kind 画放大面板、边框。
// 原来是 drawFocus 的 else 分支，整体搬移，参数沿用原来的局部同名值。
static void drawExpandCard(Item *it, float x, float y, float w, float h, int sink, float ex, float e)
{
  rect(x, y, w, h, 0);
  rect(x, y, w, h, 1, clampf(fill.x - e * 1.2f));
  DX = JR(sink + (screen == SC_PANEL ? nudge.x * e : 0.f));
  DY = JR(sink);
  // 这是"画一行字"，必须和 drawList 用同一套动画几何；用 cam.t 会让选中行
  // 在展开组相机移动时比上下邻居先到 32px，屏上直接裂开一行。
  const float row = rowY(lvl(), lvl().sel) - lvl().cam.x - (it->kidOf ? accScroll.x * 16.f : 0.f);
  // intStr 用的是轮转缓冲：必须仍在画标题之前取，字符串内容才和原来一致。
  const char *value = it->kind == K_NUM ? numStr(it->v, it->dec) : "";
  text(labelOf(it), it->kidOf ? 14.f : lerpf(6, 8, ex), lerpf(row + 4, 7, ex), 1, 2);
  if (e > .5f)
    rect(card.lo.x + 1, card.tp.x + 15, (w - 2) * clampf((e - .5f) * 2.f), 1);
  if (it->kind == K_OPTS)
    drawOptsPanel(it, ex, e, row);
  if (it->kind == K_TIME)
    drawTimePanel(it, ex, e, row);
  if (it->kind == K_NUM)
    drawNumPanel(it, ex, e, row, value);
  // 展开/收起期间选中行由这张卡片绘制（drawList 会跳过它）。没有面板的类型
  // 必须自己把行右侧的信息补画出来，否则从面板退回列表、光标马上移到开关行时，
  // 开关会消失到 expand 落回 0.002 为止——也就是几百毫秒。
  // K_RADIO 必须在这张表里：展开/收起期间选中行由卡片绘制（drawList 会跳过它），
  // 少了它，选中的那一行在开合途中圆环会整个消失几百毫秒。
  if (it->kind == K_SWITCH || it->kind == K_CHECK || it->kind == K_RADIO ||
      it->kind == K_GROUP || it->kind == K_ACC || it->kind == K_INFO ||
      it->kind == K_ACT)
  {
    const int sdx = DX, sdy = DY;
    DX = DY = 0; // 行内开关/箭头不跟 SINK 位移，和 drawList 的取位保持一致
    if (it->kind == K_SWITCH)
    {
      drawSwitch(it, 104.f, row + 3.f, 1.f, true);
#if TACT_SELFTEST
      g_dbgSelDrawn = 1;
#endif
    }
    else if (it->kind == K_CHECK || it->kind == K_RADIO)
    {
      // 子项在列表里靠右 8px（x=112），卡片接管时也要用同一位置，否则收尾时会横跳。
      // 单选与复选共用这条布局，只有面不同（圆环 vs 方框）。
      const float bx = it->kidOf ? 113.f : 104.f;
      if (it->kind == K_RADIO)
        drawRadio(it, bx, row + 3.f, 1.f, true);
      else
        drawCheck(it, bx, row + 3.f, 1.f, true);
#if TACT_SELFTEST
      g_dbgSelDrawn = 1;
#endif
    }
    else if (it->kind == K_ACC)
    {
      // 计数与展开箭头和列表里同款；卡片展开成白底，所以用 XOR 绘制取反。
      const char *cnt = accCount(it);
      text(cnt, 111.f - width(cnt), row + 4.f, 1, 2);
      if (g_accOpen == it)
      {
        static const int8_t chev[5][2] = {{0, 0}, {1, 1}, {2, 2}, {3, 1}, {4, 0}};
        for (int q = 0; q < 5; q++)
          rect(116.f + chev[q][0], row + 6.f + chev[q][1], 1, 1, 2);
      }
      else
        text(">", 116.f, row + 4.f, 1, 2);
    }
    else
    {
      const char *st = rowValueOf(it);
      if (st)
        text(st, 121.f - width(st), row + 4.f, 1, 2);
      else
        text(">", 116.f, row + 4.f, 1, 2);
    }
    DX = sdx;
    DY = sdy;
  }
  DX = DY = 0;
  frameRect(x, y, w, h);
}

static void drawFocus(const R *fixed)
{
  Item *it = cur();
  const float ex = expand.x, e = clamp01(ex);
  if (g_Zactive)
  {
    const R b = fixed ? *fixed : focusRect();
    if (zoomPage == 1)
      place(b.x, b.y, 2);
    else
      place(30, b.y + 7, b.y / 16.f);
  }
  const int sink = errLook ? 0 : SINK;
  const R box = fixed ? *fixed : focusRect();
  const float baseX = box.x + (screen == SC_PANEL ? nudge.x : 0.f), baseY = box.y;
  const float x = baseX + sink, y = baseY + sink;
  const float w = max(1.f, box.w), h = max(1.f, box.h);

  // 卡片 116x52（y=6..58）；正文与按钮间距在 dlgBody 里拉开。
  popup(dlg.x, &dlgFrom, 116, 52, 0, 0, dlgContentRoute);

  // demo：浮窗期间光标框本身就形变成为卡片，所以这里直接让位，
  // 不能另画一个焦点框；关闭后 toast.x 归 0，同一组四边弹簧自然弹回原位。
  if (toast.x > CARD_DRAW_MIN)
    return;

  // 没有当前行（空层/运行期改了 items）：只画一个空白焦点块，其余照常，
  // 不让一次空指针把整帧的浮窗和滚动条一起带走。
  if (!it)
    rect(x, y, w, h, 2);
  else if (charge > 0.f && e < .01f)
  {
    // 长按充能：焦点框内部从下往上被填白。
    rect(x, y, w, h, 0);
    frameRect(x, y, w, h);
    text(labelOf(it), 6 + sink, lvl().sel * 16.f - lvl().cam.t + 4 + sink);
    rect(x + 1, y + 1, (w - 2) * charge, h - 2, 2);
  }
  else if (e < .002f)
    rect(x, y, w, h, 2);
  else
    drawExpandCard(it, x, y, w, h, sink, ex, e);

  // 投影只给成块的焦点加：4~8px 宽的窄条/小方块带上向右下错位的阴影后，
  // 边界会糊成一圈厚边，看着像描边卡片而不是一块白。窄的保持纯白块。
  if (h > 8.f && w > 8.f)
    shadow(baseX, baseY, w, h, sink);
  if (thumbShow.x > .01f)
  {
    const int sx = 128 - JR(thumbShow.x * 3.f);
    rect(sx - 1, 0, 4, 64, 0);
    rect(sx, 2 + JR(thumb.x * 46.f), 2, 14);
  }
}
static void pageDraw()
{
  if (zoomPage == 1)
  {
    // 缩放页可能来自 K_CHART（chartWidget() 未必是第 0 屏），按 g_widget 画。
    if (TACT_APP.drawWidget) // 内容缺省：空白小组件页，光标卡片照样画
      TACT_APP.drawWidget(g_widget, 1.f);
    const R r = TACT_APP.widgetAnchor ? TACT_APP.widgetAnchor(g_widget) : makeR(63, 31, 2, 2);
    drawFocus(&r);
  }
  else
  {
    const bool outLayer = nestOther >= 0 && nestOther < LEVEL_MAX && screen == SC_LIST;
    const bool slide = screen == SC_LIST && (outLayer || nestFlying);
    if (outLayer)
    {
      // 父/子两层一起滑：出去的那层往反方向走，出来的那层补位。
      // 卡片只有一张，已经飞到新层的第一项上了，所以滑出的那层不再画光标。
      drawListLevel(g_levels[nestOther], -1, g_pageE, true);
    }
    drawListLevel(lvl(), slide ? 1 : 0, g_pageE, true);
    drawFocus(g_pageSub ? 0 : &subRect);
  }
}

static void draw()
{
#if TACT_SELFTEST
  g_dbgSelDrawn = 0;
#endif
  memset(fb, 0, sizeof(fb));
  DX = DY = 0;
  SINK = JR(clampf(press.x, -.5f, 1.f) * SHADOW);
  const float e = clamp01(expand.x), vis = clamp01(show.x);
  g_pageE = e;
  if (screen == SC_SLEEP && clockT > .5f)
    return;

  // toast 模态期间背景不吃按压位移：SINK 只留给浮窗卡片消费，
  // 否则背景选中行文字/图标会跟着按下位移（修复"按 toast 却动背景字"）。
  const int bgSink = SINK;
  if (toastBlocking())
    SINK = 0;

  bool p0 = false, p1 = false;
  for (int r = 0; r < 4; r++)
  {
    if (pageRows[r].x < .999f)
      p0 = true;
    if (pageRows[r].x > .001f)
      p1 = true;
  }
  if (p0)
  {
    if (widgetFlying)
    {
      // 小组件屏间翻页：旧屏往反方向滑出、新屏补位，与主页⇄小组件同款对滑。
      const float q = widgetPos.x;
      const int dir = g_widget > g_widgetFrom ? 1 : -1;
      SLIDE_Y = -dir * JR(q * 64.f);
      // 缺省（没接 drawWidget）：翻页位移照算，只是没有内容可画。
      if (TACT_APP.drawWidget)
        TACT_APP.drawWidget(g_widgetFrom, vis);
      SLIDE_Y = dir * JR((1.f - q) * 64.f);
      if (TACT_APP.drawWidget)
        TACT_APP.drawWidget(g_widget, vis);
      SLIDE_Y = 0;
    }
    else
    {
      const float c = chartPos.x;
      // 用 SLIDE_Y 而不是 DY：drawWidget() 内部的 place() 会把 DY 清零，
      // 原来曲线页一上来就停在最终位置，只有主页在滑走，转场显得不自然。
      if (c < .999f)
      {
        SLIDE_Y = -JR(c * 64.f);
        if (TACT_APP.drawHome) // 缺省：主页留黑，转场本身照走
          TACT_APP.drawHome(vis);
      }
      if (c > .001f)
      {
        SLIDE_Y = JR((1.f - c) * 64.f);
        if (TACT_APP.drawWidget)
          TACT_APP.drawWidget(g_widget, 1.f);
      }
      SLIDE_Y = 0;
    }
  }
  if (p1)
  {
    const float z = zoom.x;
    const bool sub = inSub();
    g_pageSub = sub;
    bool still = true;
    for (int r = 0; r < 4; r++)
      if (fabsf(rowS[r].x - 1.f) >= .012f || fabsf(rowS[r].v) >= .2f)
        still = false;
    if (!sub && fabsf(z) < .012f && fabsf(zoom.v) < .25f)
    {
      drawIcons();
      drawFocus(0);
    }
    else if (sub && z > .985f && still)
      pageDraw();
    else
    {
      const int keep = SINK;
      SINK = 0;
      drawIcons();
      const int tx = iconSlotX(pick);
      rect(tx, 15, 28, 26, 0);
      if (z > .12f)
        dim();
      SINK = keep;
      zoomCard(pageDraw, z, makeR((float)tx, 15.f, 28.f, 26.f));
    }
  }
  else
    drawFocus(0);

  SINK = bgSink;
  drawFloatingCard();
#if TACT_SELFTEST
  // 探针：本帧结束时的选中项类型（仅自检固件使用）。
  g_dbgSelSwitch = (screen == SC_LIST && curIs(K_SWITCH)) ? 1 : 0;
#endif
}

} // namespace tacti

using namespace tacti;

void tact_draw() { draw(); }