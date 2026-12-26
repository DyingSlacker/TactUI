//
// toast 队列与卡片外壳：popup / drawFloatingCard 共用的形变绘制通道，
// 以及外部通知入口 tact_notify（weak 临界区钩子由平台层重写）。
//

#include "tact_internal.h"

namespace tacti {

// 按 UTF-8 码点边界截断拷贝到 cap 字节（含结尾 NUL）。ASCII 行为与
// strncpy(dst, s, cap-1)+NUL 完全一致；多字节文本不会把半个汉字截进 toast。
static void copyUtf8(char *dst, size_t cap, const char *s)
{
  if (!dst || cap == 0)
    return;
  if (!s)
    s = "";
  size_t n = strlen(s);
  if (n >= cap)
  {
    n = cap - 1;
    while (n > 0 && ((uint8_t)s[n] & 0xC0) == 0x80)
      --n;
  }
  memcpy(dst, s, n);
  dst[n] = 0;
}

float toastWidth(const char *s, int icon)
{
  const float full = width(s) + 16.f + (icon ? 11.f : 0.f);
  // 上限压到屏宽：tact_notify 的文本缓冲有 TOAST_TEXT_MAX 字符，全用满能算出 300px 的卡片，
  // 四边会跑到屏幕外（x 为负、内容原点上移），比截断文字更难解释。
  return min(128.f, errLook ? max(72.f, full) : full);
}

// 入队一条 toast。
// **from / startX / fromFocus 目前都不影响画面**：toast 卡片一律由“光标四边弹簧”
// 变形出来（drawFloatingCard），无论它是由用户点击连锁产生还是外部 tact_notify 投递。
// 三者只被记进队列（from/startX 连读都没有），是“从哪张卡起弹”这个想法的遗骸。
// 传它们不会让卡片从那个矩形飞出来——想让提示从某处出现，现在的做法是先把光标移到
// 那儿（或改 drawFloatingCard 的起点，那是引擎侧改动）。
// 注意：调用方必须持有临界区（tact_notify 可能来自其它任务）。
void pushToast(const char *s, int icon, bool fromFocus, bool error, const R *from, float startX)
{
  if (g_tqN >= (int)(sizeof(g_tq) / sizeof(g_tq[0])))
    return; // 队列满，丢弃最新一条，不影响正在显示的
  ToastMsg &m = g_tq[(g_tqH + g_tqN) & (TOAST_Q - 1)];
  copyUtf8(m.text, sizeof(m.text), s);
  m.icon = (uint8_t)icon;
  m.fromFocus = fromFocus;
  m.error = error;
  // 只存不读（见函数头）。留着是为了不动跨层的入参签名，删它们要连 sayFrom() 一起改。
  m.from = from ? *from : makeR(63.f, 31.f, 2.f, 2.f);
  m.startX = startX;
  g_tqN++;
}

// 取队首并开始显示。cold=true：从零起弹（形变/复位）；false：仅换文字，
// 卡片保持当前位置与填充，宽度交给缓动，实现“读完再平滑换下一条”。
void popToast(bool cold)
{
  tact_crit_enter();
  if (g_tqN <= 0)
  {
    tact_crit_exit();
    return;
  }
  ToastMsg m = g_tq[g_tqH]; // 拷出临界区，避免在锁内做字符串操作
  g_tqH = (g_tqH + 1) & (TOAST_Q - 1);
  g_tqN--;
  tact_crit_exit();

  copyUtf8(g_toastBuf, sizeof(g_toastBuf), m.text);
  toastText = g_toastBuf;
  toastIcon = m.icon;
  tick.x = tick.v = 0;
  g_toastMorph = m.fromFocus;
  // 错误状态随消息走：切到普通提示时必定清除，不会把 ERROR 样式带给下一条。
  errLook = m.error;
  toastLeft = m.error ? 1e9f : TOAST_HOLD; // 错误提示常驻直到按键关闭
  if (m.error)
    shake.v = 140;
  // 宽度缓动只为“卡片已经开在屏上、只是换下一条文字”服务。除此之外（本节第一条、
  // 上一条已收完、或正在收拢）都必须**直接取目标宽度**：
  // 卡片四边的水平目标是由 g_toastW 算出来的（updateFocusTarget: 64-tw/2、tw），
  // 所以宽度一旦从 0 缓动，目标自己就在“从中心向两边长”，四边去追一个移动目标，
  // 观感就是横向先缩到中间再张开、比纵向慢一大截——而且只在第一条、或前后宽度差
  // 很大时才明显（第二条起点已是上一条的宽度，几乎不动）。
  // 判据用 toast.x（上一帧真正画出来的形变进度）：> .9 说明卡片还完整开着，
  // 那是唯一值得缓动的情形。
  if (cold || toast.x <= .9f)
    g_toastW = toastWidth(g_toastBuf, m.icon);
  if (cold)
  {
    // 加载框直接续成 toast 时形变进度已在 1，不能归零，否则卡片会先缩回光标再重弹。
    if (toast.t <= 0.f)
    {
      toast.x = 0; // 形变进度从 0 起：光标四边从当前位置变到卡片矩形
      toast.v = 0;
    }
    toastMix.x = toastMix.v = 0;
  }
}

// 入一条提示并按需立即起弹。from=0 表示取当前光标卡片（点击连锁）——
// 但注意：from/startX 现在只被存进队列、没有消费方（见 pushToast 的说明），
// 传屏上任何矩形都不会改变卡片的起弹位置。
// “队列是否为空 + 入队 + 是否立即起弹”必须在同一临界区内完成，
// 否则并发 tact_notify 会插到中间，导致起弹了别人家的消息。
void sayFrom(const char *s, int icon, const R *from, float startX, bool fromFocus, bool error,
             bool fromLoad)
{
  const R src = from ? *from : focusRect();
  tact_crit_enter();
  // 加载框结束时形变进度仍在 1，toastBlocking() 会误判成"toast 还在显示"，
  // 把这条消息塞进队列等关闭后再 pop(false)：于是卡片先缩小、文字再慢慢拉宽。
  // 加载接续的消息要立刻起弹，让卡片从加载形态直接变到 toast 形态。
  const bool startNow = (g_tqN == 0) && (fromLoad || !toastBlocking());
  pushToast(s, icon, fromFocus, error, &src, startX);
  tact_crit_exit();
  if (startNow)
    popToast(true);
}

void say(const char *s, int icon)
{
  sayFrom(s, icon, 0, 0.f, true, false);
}

// popup 与 drawFloatingCard 共用的卡片外壳：外清 → 内清 → 边框 → 阴影，
// 顺序与原来逐句一致；差异用标志表达（popup 无内清且阴影恒画，浮窗按 m/H 门限）。
void cardShell(int X, int Y, int W, int H, int sink, bool outer, bool inner, bool shadowOn)
{
  if (outer)
    rect(X - 1, Y - 1, W + 4, H + 4, 0);
  if (inner)
    rect(X + sink, Y + sink, W, H, 0);
  frameRect(X + sink, Y + sink, W, H);
  if (shadowOn)
    shadow(X, Y, W, H, sink);
}

// 共用的"内容 riding with the card"：裁剪到卡片内部、按卡片中心设置 DX/DY、
// 调内容函数、再恢复。两个调用点只负责传内容函数和坐标。
void withCardContent(int X, int Y, int W, int H, int sink, ContentFn content, int cx, int cy)
{
  // 内容函数是可选钩子（TACT_APP.loadContent 之类）。空指针就什么都不画：
  // 卡片的底/边框已经由 cardShell 画过，缺内容只是空卡，不是崩溃。
  if (!content)
    return;
  const int FX = X + sink, FY = Y + sink;
  clipL = max(0, FX + 1);
  clipR = min(128, FX + W - 1);
  clipTop = max(0, FY + 1);
  clipBottom = min(64, FY + H - 1);
  DX = JR(FX + W / 2.f - 64.f);
  DY = JR(FY + H / 2.f - 32.f);
  content(cx, cy);
  DX = DY = 0;
  clipL = 0;
  clipR = 128;
  clipTop = 0;
  clipBottom = 64;
}

void popup(float t, const R *from, float tw, float th, int sink, float shakeX, ContentFn content,
           float contentFrom, float minT)
{
  if (t < minT)
    return;
  const float p = clampf(t, 0.f, 1.15f);
  const float q = p * (256.f / 1.15f);
  int pi = (int)q;
  if (pi >= 256)
    pi = 255;
  const float pa = q - (float)pi;
  const float pos = lerpf(g_powPos[pi], g_powPos[pi + 1], pa);
  const float size = lerpf(g_powSize[pi], g_powSize[pi + 1], pa);
  const R f = from ? *from : makeR(63, 31, 2, 2);
  const float W = (float)max(3, JR(lerpf(f.w, tw, size)));
  const float H = (float)max(3, JR(lerpf(f.h, th, size)));
  const float cx = lerpf(f.x + f.w / 2.f, 64.f, pos) + shakeX;
  const float cy = lerpf(f.y + f.h / 2.f, 32.f, pos);
  const int X = JR(cx - W / 2.f), Y = JR(cy - H / 2.f);
  if (p > .4f)
    dim();
  cardShell(X, Y, (int)W, (int)H, sink, true, false, true);
  if (p > contentFrom)
    withCardContent(X, Y, (int)W, (int)H, sink, content, 64 - JR(tw / 2.f), 32 - JR(th / 2.f));
}

} // namespace tacti

// ---------------------------------------------------------------------------
// 外部通知队列（供集成方从其它任务安全地投递 toast）
// ---------------------------------------------------------------------------
// 默认空钩子：单任务环境下无需平台提供锁。多任务由平台层重写为 FreeRTOS 临界区。
__attribute__((weak)) void tact_crit_enter(void) {}
__attribute__((weak)) void tact_crit_exit(void) {}

using namespace tacti;

// 外部通知：先把文本安全复制到临时缓冲，再入 toast 队列。
// 外部通知不走光标形变，从中点小卡片展开，且排队等当前 toast 读完。
int tact_notify(const char *text, int icon)
{
  if (!text)
    return 0;
  if (icon < TACT_TOAST_NONE || icon > TACT_TOAST_PARTY)
    icon = TACT_TOAST_NONE; // 外部边界：越界编号按无图标处理
  char tmp[TOAST_TEXT_MAX];
  copyUtf8(tmp, sizeof(tmp), text);
  tact_crit_enter();
  const int room = g_tqN < (int)(sizeof(g_tq) / sizeof(g_tq[0]));
  if (room)
    pushToast(tmp, icon, false, false, 0, 0.f);
  tact_crit_exit();
  return room ? 1 : 0;
}