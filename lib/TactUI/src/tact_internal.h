#pragma once

//
// TactUI 内核内部接口：跨编译单元共享的类型、状态与函数。
// 原单文件匿名 namespace 的内部链接改为 namespace tacti 的外部链接，
// 函数体逐字搬移，逻辑零改动（像素等价由冻结自检哈希验收）。
// 本头文件不对外发布；公共 API 见 tact_ui.h。
//

#include "tact_ui.h"
#include "tact_config.h"
#include "tact_math.h"
#include "tact_app.h"
#include "tact_model.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include <algorithm>
using std::max;
using std::min;

struct TactGlyph; // 定义在 font5x7.h（仅 canvas/api 两个编译单元需要完整类型）

namespace tacti {

// ---------------------------------------------------------------------------
// 弹簧
// ---------------------------------------------------------------------------
struct Spring
{
  float x, v, t, response, damping, lead;
  // 速度系数：表达“相对基础参数慢/快多少”，仍与全局 MOTION 一起缩放。
  float speed = 1.f;
  // 积分系数缓存：有效 response/damping/scale/bounce 不变时复用，省掉每帧软浮点除法。
  float cachedK = 0.f, cachedC = 0.f;
  float cachedResp = -1.f, cachedDamp = -1.f, cachedScale = -1.f, cachedBounce = -1.f;
  // 只对"绘制时会放大很多倍"的弹簧放宽吸附阈值，避免全局放宽影响别的动效。
  float snapMul = 1.f;
  Spring(float x0 = 0.f, float resp = .26f, float damp = .68f, float sp = 1.f)
      : x(x0), v(0), t(x0), response(resp), damping(damp), lead(1.f), speed(sp) {}
  // 只复位运动状态到冷启动值，保留 response/damping/lead/speed/snapMul 等配置。
  void reset(float x0) { x = x0; v = 0.f; t = x0; }
};

// 卡片 actor：光标框和所有浮窗形态共用同一组四边弹簧——这就是“一个卡片生出万物”。
// Dock 描述“本帧想停在哪、用什么手感”；dockTo() 只写目标和参数、从不写 x/v，
// 所以中途换目标不会打断当前轨迹（弹出/收回都靠这一条）。
struct Dock
{
  float lo, hi, tp, bt; // 左右上下四条边的目标位置
  float resp;           // 基础响应时间
  float damping;        // 四边阻尼（1 = 临界，BOUNCY = 带回弹）
  bool uniform;         // 浮窗期间关掉 lead，四边同速
};

struct CardActor
{
  Spring lo, hi, tp, bt;
  CardActor() : lo(63, MOVE, BOUNCY), hi(65, MOVE, BOUNCY), tp(31, MOVE, BOUNCY), bt(33, MOVE, BOUNCY) {}
  R rect() const { return makeR(lo.x, tp.x, max(2.f, hi.x - lo.x), max(2.f, bt.x - tp.x)); }
  void dockTo(const Dock &d)
  {
    lo.t = d.lo;
    hi.t = d.hi;
    tp.t = d.tp;
    bt.t = d.bt;
    lo.response = d.resp * (d.uniform ? 1.f : lo.lead);
    hi.response = d.resp * (d.uniform ? 1.f : hi.lead);
    tp.response = d.resp * (d.uniform ? 1.f : tp.lead);
    bt.response = d.resp * (d.uniform ? 1.f : bt.lead);
    // 四边用同一档阻尼。非浮窗时 d.damping 就是构造时的 BOUNCY，
    // 逐帧取值不变；只有浮窗展开（damping=1）时左右边也跟着临界阻尼，
    // 否则左右会以 .68 阻尼过冲约 1px，收尾时描边在相邻像素间来回跳。
    lo.damping = hi.damping = tp.damping = bt.damping = d.damping;
  }
};

struct Slot
{
  Spring s;
  char now = ' ', old = ' ';
  int dir = 1;
};

// ---------------------------------------------------------------------------
// 菜单模型
// ---------------------------------------------------------------------------
// Item / Kind 已移到公共头 tact_model.h（namespace tact），此处引回 tacti，
// 引擎代码沿用原名、零改动；枚举值一并引入以便非限定使用。
using tact::Item;
using tact::Kind;
using tact::K_GROUP;
using tact::K_NUM;
using tact::K_SWITCH;
using tact::K_OPTS;
using tact::K_TIME;
using tact::K_HOLD;
using tact::K_DIALOG;
using tact::K_SYNC;
using tact::K_INFO;
using tact::K_OFF;
using tact::K_CHART;
using tact::K_ACC;
using tact::K_CHECK;
using tact::K_RADIO;
using tact::K_ACT;

struct Level
{
  Item **items = 0;
  int count = 0;
  int sel = 0;
  Spring cam;
};

// ---------------------------------------------------------------------------
// 状态
// ---------------------------------------------------------------------------
enum Screen
{
  SC_BOOT,
  SC_HOME,
  SC_CHART,
  SC_ICONS,
  SC_LIST,
  SC_PANEL,
  SC_DIALOG,
  SC_TIME,
  SC_SLEEP,
  SC_COUNT // 仅供 PAGES 表做尺寸断言，不是合法状态
};

// 提示队列：内部 say() 也能入队，避免连续触发时后一条把前一条直接覆盖。
// toast 走“读完再换”——当前条显示满 TOAST_HOLD 后平滑切到下一条，
// 卡片宽度用直接缓动（不用弹簧），不重新起弹。
struct ToastMsg
{
  char text[TOAST_TEXT_MAX];
  uint8_t icon;   // TactToastIcon：0=无，1=对勾（旧 check 布尔）
  // 下面三个字段**没有消费方**：toast 一律由光标四边弹簧变形出来（见 pushToast）。
  // 保留它们是为了不动 sayFrom() 的入参签名（demo 在用），不是“以后再接”。
  bool fromFocus; // 记录来源（用户点击连锁 / 外部通知），当前不参与绘制
  bool error;     // 错误提示：整张卡片按 ERROR 样式绘制，且常驻直到按键关闭
  R from;
  float startX; // 起弹位置：普通 0；加载框转 toast 时 .5（从加载框接续）
};

struct KeyState
{
  bool active = false;
  float t = 0.f, next = .4f;
  bool used = false, dismiss = false;
};

// ---------------------------------------------------------------------------
// 页面描述表
// ---------------------------------------------------------------------------
// 每个页面只声明三件事：焦点锚点、页面标志、基础响应。原来 page.t / fill.t /
// expand.t 三条 OR 链和 updateFocusTarget 的 if 链要同步改五六处；现在新增页面
// = 表里加一行 + 一个 anchor 函数，漏改的可能性从“五处”降到“一处”。
enum : uint8_t
{
  PG_SUB = 1u << 0,    // 参与 图标→页面 的缩放转场
  PG_SLIDE = 1u << 1,  // pageRows 横向滑入（page.t = 1）
  PG_EXPAND = 1u << 2, // 焦点框展开成面板（expand.t = 1）
  PG_NOFILL = 1u << 3, // 不画背景填充（面板类页面）
  PG_DIALOG = 1u << 4, // 对话框形变进度（dlg.t = 1）
};

typedef R (*AnchorFn)(Item *it);
struct PageDesc
{
  AnchorFn anchor;
  uint8_t flags;
  float resp;
  Screen parent;     // BACK 时返回的页面；SC_COUNT = 没有上一级
  void (*onLeave)(); // 离开前的副作用（目前只有列表页需要）
};

typedef void (*ContentFn)(int, int);

// ---------------------------------------------------------------------------
// 共享状态（定义在 tact_state.cpp；模型私有数组留在 tact_menu.cpp）
// ---------------------------------------------------------------------------
extern CardActor card;
// 面板展开用更低阻尼：到位时有可见的“过头再收回”，与焦点框四边(BOUNCY=.68)一致。
extern Spring fill, page, expand, show;
extern Spring press, toast, tick, nudge;
// 对话框变体图标的笔划进度（与 toast 的 tick 同款手感，独立实例）：
// 卡片展开到 70% 后起划，关闭时随 dlg 回落反向擦除。
extern Spring dlgTick;
// toast 填充：基础参数与 toast 位置弹簧一致，只是速度系数 1.3 倍慢；
// MOTION/CALM 全局变化时它会自动跟着变。
extern Spring toastMix;
extern Spring bar, grip, thumb, thumbShow;
extern Spring pageRows[4];
extern Spring wheel, dlg;
extern Spring zoom, rowS[4], pageA;
extern Spring ld, menu;
extern Spring chartPos, shake;
// 小组件屏间滑动进度（0=旧屏，1=新屏就位），手感与 chartPos 一致。
extern Spring widgetPos;
extern Spring segX, hop;
// TIME 调整时只让卡片内的数字弹一下，外框保持不动（反馈发生在内容而非容器）。
extern Spring timeDigit;
// 展开组：每个子项一根高度弹簧（0 = 收在父行里，1 = 整行 16px）。
// 同一时刻只展开一个组，所以弹簧按 kidIdx 共用；收起时它先快速归零、无回弹，
// 保证文字在光标落回父行之前就让出位置。
extern Spring accRows[CAP_ACC_KIDS];
// 组外其它行的压暗进度（1 = 40% 密度），与 accRows 同时驱动。
extern Spring dimS;
// 组内子窗滚动量（单位：行）。子项多于 3 个时窗口跟随光标，
// 让展开出来的行始终只占屏内 3 行，与参考稿的 ks 弹簧一致。
extern Spring accScroll;
// 相机“滑行”模式：展开组开合会让相机目标整段跳变（不是一格 16px）。
// 这时相机改用参考稿的近临界阻尼 .36/.76 一次滑到位，走完再切回列表滚动的
// .28/.55。否则 32px 的跳变会冲过 3~4px，整屏要晃四十多帧才停。
extern bool camGlide;
// 当前展开的组（0 = 没有）。它就是“整组开合”的唯一开关：相机目标、子项高度
// 目标、光标可达范围都只看它，所以展开与页面下滑同帧开始，收起与页面回滚同理。
extern Item *g_accOpen;
// 当前拥有共享 accRows 高度弹簧的组：展开中或正在收起。其它 K_ACC 的 kidOf 与它不相等，
// 即使行高弹簧仍有余量也不会被误画/误算行高。
extern Item *g_accAnim;
// 已收起、等行高弹簧落定后再汇报的组（0 = 没有）。BACK 只把 g_accOpen 清零，
// 汇报要等整组真的缩回父行之后——收起动画期间弹提示会盖住动画，而且立刻变模态
// 把 BACK 的余韵也吞掉。见 closeGroup() 与 updateFeedback 的收尾段。
extern Item *g_accLeaving;
// 这一趟组内有没有**发生过提交**（脏标记）。退出时据此决定要不要汇报：
// 进去看一眼又出来 = 0，不打扰用户。刻意不用“收起时比较位图快照”：A→B→A 回到
// 原值时快照相同，但用户确实改过，汇报“现在是什么”比“什么都没发生”更诚实。
extern uint8_t g_accDirty;

// 开关/复选/单选行的备用弹簧：newSw 池满时溢出的项共用它们，裸项
// （tact::item(n, K_SWITCH) 这种没走 newSw 的）也挂它们。所以它们必须注册进
// 积分表——否则溢出项的动画完全不动，而模型值照改，屏上是“点了没反应”。
// 定义在 tact_state.cpp，初值与复位在 tact_ui_init 里。
extern Spring g_faultA, g_faultB;

extern Slot slots[CAP_NUM_SLOTS];
// 主页温度大数字（4 倍字）的滚动槽位，与数值面板同款但独立实例。
extern Slot hslots[HSLOTS];

// 数值面板的**水平**滑移：位数一变（99->100、-0.05->0.00），整串要重新居中，
// 右缘 R 会跳半个字符宽。setDigits 在那一刻给这个弹簧一个“与旧布局对齐”的初值，
// 之后它弹回 0——否则数字是闪一下瞬移的。与数字滚动同一套手感。
extern Spring numSlide;

// 槽位占宽（3 倍字：数字 advance 18、小数点 9、空格 0）。空格但旧字符还在滚出去时
// 保留旧字符的占宽：否则那个槽塌成 0，退出中的字形会压在左邻身上
// （"-0.05" -> "0.00" 时负号正好落在 0 上，是实测抓到的）。
float numSlotW(const Slot &o);

extern Spring *g_springs[CAP_SPRINGS];
extern int g_nsprings;

// 内部帧缓冲（每像素 1 字节，0/1；present 打包成 1bpp 送屏）。
extern uint8_t fb[128 * 64];
extern int clipL, clipR, clipTop, clipBottom;
extern int DX, DY, SINK;
// 主页 ⇄ 小组件屏的整页上下滑动单独走这里，不会被 drawWidget() 里的 place() 清零。
extern int SLIDE_Y;

// ASCII 直接索引，避免每字符线性查表（软浮点/小屏上仍是可观的固定开销）。
extern const TactGlyph *g_glyphMap[128];

extern Item *g_root[ROOT_COUNT];

// 图标页索引：每页 ROOT_COLS 格，翻页判定/转场与坐标共用这一处。
constexpr int iconPage(int n) { return n / ROOT_COLS; }

static_assert(ROOT_COLS >= 1 && ROOT_COLS <= 4, "ROOT_COLS 超出 128px 屏的 4 列格距");

// 图标格 x 坐标：每页 ROOT_COLS 格，末页不足时整行居中。
// 绘制、焦点锚点、缩放转场、半路返回动画共用这一处，避免四处坐标不一致。
constexpr int iconSlotX(int n)
{
  const int page = iconPage(n);
  const int left = ROOT_COUNT - page * ROOT_COLS;
  const int cnt = left < ROOT_COLS ? left : ROOT_COLS;
  // 整页居中基准 + 末页不足整行居中。
  return (128 - ROOT_COLS * 32) / 2 + 2 + (n % ROOT_COLS) * 32 + (ROOT_COLS - cnt) * 16;
}
extern Item *g_leaves[CAP_LEAVES];
extern int g_nleaves;
extern Spring g_switchSprings[CAP_SWITCH_SPRINGS];
extern int g_nswsprings;
// 模型池计数器：构造器在引擎侧（tact_menu.cpp），应用侧 buildModel 复位它。
extern int g_nitems;

// 模型构造期的容量/一致性故障位。构造器溢出时不再“静默复用末槽”，而是置位
// 后照旧返回一个合法指针（不崩、不上屏），由 tact_ui_init 之后的一次读取暴露。
// 每次 tact_ui_init 在 buildModel 之前清零，所以它描述的是“本次构建”。
enum ModelFault : uint16_t
{
  MF_NONE = 0,
  MF_ITEMS = 1,    // 菜单项池满：后续项全部落到垃圾桶槽，彼此字段互相覆盖
  MF_LEAVES = 2,   // 叶子表满：该行不进表（开关弹簧不跟随、resetAll 漏掉它）
  MF_SWSPRING = 4, // 开关弹簧池满：溢出项共用两根备用弹簧，切一个会带着别人动
  MF_ACCCOUNT = 8, // 展开组构造非法：子项超上限（> CAP_ACC_KIDS）或参数为空
  MF_OPTS = 16,    // 选项滚轮项数非法（cnt < 1 或 > CAP_OPTS）
  MF_ACCMIX = 32,  // 展开组子项类型不对：混用 check/radio，或塞进非勾选行（如 K_ACT）
  MF_PUT = 64,     // put() 目标数组容量不足（父项 + 子项放不下）
  MF_ADJACENT = 128, // 展开组子项没有紧跟父项排在同一个 items 数组里（展开会错位）
  MF_NUMRANGE = 256, // 数值行取值域非法（0<=min<max<=999、step>=1），已退回默认域
  MF_NULLITEM = 512, // 列表里有空槽（数组少填一格）：已填成“按了没事”的空白行
  // 内容接缝缺必填钩子（TactApp.buildModel 为空）。别的钩子缺了都有缺省行为，
  // 唯独它缺了菜单树是空的——屏上一片黑，且没有任何报错。
  MF_HOOK = 1024,
  // 弹簧注册表满：addSpring 静默丢弃，那根弹簧从此不被积分——模型值照改、
  // 屏上不动，属于“最难查”的一类。demo 树正好用满旧上限，所以必须能被查出来。
  MF_SPRINGS = 2048
};
// uint16_t 而不是 uint8_t：故障位会继续加（128 邻接、256 数值域），8 位已经不够。
// tact::modelFault() 返回 int，应用侧比较方式不受影响。
extern uint16_t g_modelFault;

// 导航层级栈：0 = 图标根。进入一层列表 push，返回时 pop；
// 父层的 sel/cam 原样保留，回来时光标还停在原来那行。
extern Level g_levels[LEVEL_MAX];
extern int g_depth;
#if TACT_SELFTEST
// 自检探针：选中的是不是开关行、这一帧有没有真的把它画出来。
// 用来守住“展开卡片接管选中行时漏画右侧控件”这类回归。
extern int g_dbgSelSwitch, g_dbgSelDrawn;
#endif

// 层间滑动：每行一个弹簧（1 = 就位，0 = 刚进入）。push 时子层从右侧滑入、
// 父层向左滑出；pop 反过来。行号用与 drawList 相同的显示行号，所以滚动时
// 也是“当前可见的这四行”一起动。
extern Spring nestRows[4];
extern int nestDir;    // +1：子层从右进；-1：父层从左进
extern int nestOther;  // 同时滑出的那一层；-1 = 没有转场
// 滑动本身是否还在进行（含落位尾段）。nestOther 只决定“还要不要画滑出的那一层”，
// 它在 q≈1 就清了；位移要一直应用到弹簧真正静止，否则弹簧尾部会被提前清零。
extern bool nestFlying;

extern Screen screen;
extern float clockT, idle, charge;
extern float dimSec, sleepSec, dimLum; // 运行期可调（tact_set_sleep_timing）
extern bool holding;
extern char g_toastBuf[TOAST_TEXT_MAX]; // say() 独占缓冲，避免被 msg2() 轮转槽覆盖
extern bool g_toastMorph;   // toast 是否正在从原光标变形展开
extern const char *toastText;
extern float toastLeft, scrollLeft;
extern uint8_t toastIcon; // TactToastIcon：当前 toast 的图标动画编号
extern R dlgFrom;
extern const Item *dlgItem;
// loadFrom 已弃用：SYNC 加载框和 toast 一样由光标四边形变绘制
extern int choice, seg;
extern float loading;
extern const Item *loadItem; // 当前（或刚结束）的 K_SYNC 项：加载框标题取 labelOf(loadItem)
extern bool g_shownLoad; // 关闭回弹期间仍按加载框内容绘制
// 错误提示状态。原来 errorOn / errLook 两个布尔在每一处都成对赋值、值恒等，
// 属于同一语义的双源记录；合并为一个，避免将来只改一处造成绘制与吞键不一致。
extern bool errLook;
extern float spin;
extern bool chartFromMenu, snapFocus;
// 当前小组件屏索引 / 屏间滑动时滑出的那一屏 / 滑动是否仍在进行（含落位尾段）。
extern int g_widget, g_widgetFrom;
extern bool widgetFlying;
extern int zoomPage; // 0=list, 1=chart
extern R subRect;
extern bool g_hasLastTarget;
extern float lastTarget[4];
extern int pick;
extern float since;
extern bool g_Zactive;
extern float Zx, Zy;
extern float g_lastZoomT; // HTML 里 rowS 初始化判断的是 zoom.t（上一帧的目标）
extern float g_pageE;
extern bool g_pageSub;

extern ToastMsg g_tq[TOAST_Q];
extern int g_tqH, g_tqN;
extern float g_toastW; // toast 卡片当前缓动宽度

extern KeyState g_keys[TACT_KEY_COUNT];

// p^0.65 / p^1.35 查表：popup 每帧最多 6 次 powf()，C3 上是纯软件幂运算，
// 256 段线性插值的视觉差异远小于 1 像素，但省掉每帧的全部 powf 调用。
extern float g_powPos[257], g_powSize[257];

// 顺序必须与 Screen 枚举一致（SC_BOOT ... SC_SLEEP）。定义在 tact_menu.cpp。
extern const PageDesc PAGES[];

// ---------------------------------------------------------------------------
// 内联谓词（原 static 函数，被多个编译单元逐帧调用，保持内联）
// ---------------------------------------------------------------------------
inline Level &lvl() { return g_levels[g_depth]; }
inline Item *cur() { return lvl().items[lvl().sel]; }
// “当前行是某种类型”。cur() 可能为空（应用运行期改了 items/根表，或层是空的），
// 而按键路径上有七八处 cur()->kind —— 一行判空就把这一类空解引用集中掉。
inline bool curIs(Kind k)
{
  Item *c = cur();
  return c && c->kind == k;
}
// 图标亮/灭：缺省 true（不是开关的行没有“灭”态）。空指针返回 false —— 空槽与
// 没填的根表位置都可能是 0，应用侧的 iconOn(n) 往往直接丢 g_root[n] 进来。
inline bool iconOn(const Item *it)
{
  if (!it)
    return false;
  return (it->kind == K_SWITCH || it->kind == K_CHECK || it->kind == K_RADIO) ? it->on : true;
}

// ---------------------------------------------------------------------------
// 展开组几何：行高不再恒定 16px——子项按自己的高度弹簧从 0 长到 16px。
// 没有展开组时 height 恒为 16、rowY 逐项累加 16（浮点精确），
// 所以普通列表的像素结果与“i*16”逐位相同。
// ---------------------------------------------------------------------------
// 空槽（应用写 `Item *root[8] = {...}` 少填一格）按“占一行的空白行”处理：
// 行高照旧 16、光标可以经过，但绘制端跳过、按 OK 无反应。不这么做的代价是
// drawListLevel 第一行就空解引用——ESP32 上直接重启，日志里只有 backtrace。
inline bool rowShown(const Item *m, const Item *open) { return !m || !m->kidOf || m->kidOf == open; }
inline float rowH(const Item *m)
{
  if (!m || !m->kidOf)
    return 16.f;
  if (m->kidOf != g_accAnim)
    return 0.f;
  return 16.f * max(0.f, accRows[m->kidIdx].x);
}
// 第 upto 行的顶部 y（未减滚动 cam）。
inline float rowY(const Level &L, int upto)
{
  float y = 0.f;
  for (int i = 0; i < upto && i < L.count; i++)
    y += rowH(L.items[i]);
  return y;
}
// 目标高度：子项只分“完全收起 0 / 完全展开 16”，不含展开动画。
// 相机目标、焦点锚点、滚动上限一律用它（参考稿的 hT）——绘制用 rowY（动画值，hK）。
// 混用会让相机上限跟着生长中的行高一起抬，cam.t 被夹成一小段一小段地往上爬，
// 整屏看起来就是在追着布局跑。
inline float rowHT(const Item *m, const Item *open) { return (m && m->kidOf) ? (m->kidOf == open ? 16.f : 0.f) : 16.f; }
inline float rowYT(const Level &L, int upto)
{
  float y = 0.f;
  for (int i = 0; i < upto && i < L.count; i++)
    y += rowHT(L.items[i], g_accOpen);
  return y;
}
// 顶层行数（不含子项），收起状态下的滚动条按它算。
inline int topCount(const Level &L)
{
  int n = 0;
  for (int i = 0; i < L.count; i++)
    n += (L.items[i] && L.items[i]->kidOf) ? 0 : 1;
  return n;
}
// 可见行数（展开组的子项只在展开时计入），滚动条据此决定是否出现。
inline int visCount(const Level &L)
{
  int n = 0;
  for (int i = 0; i < L.count; i++)
    if (rowShown(L.items[i], g_accOpen))
      n++;
  return n;
}
// 组内已勾选数量，父行右侧“n/5”用。
inline int accOns(const Item *g)
{
  if (!g || !g->sub)
    return 0;
  int n = 0;
  for (int i = 0; i < g->subCount; i++)
    n += (g->sub[i] && g->sub[i]->on) ? 1 : 0;
  return n;
}
// 单选组：子项全是 K_RADIO。父行计数换成“第几项/总数”，OK 互斥。
inline bool accRadio(const Item *g)
{
  // 只嗅首项就够了：全是 K_RADIO 的组怎么挪还是单选组，真正危险的是 check 与
  // radio 混用，那个由 newAcc() 检测并记 MF_ACCMIX。
  return g && g->subCount > 0 && g->sub && g->sub[0] && g->sub[0]->kind == K_RADIO;
}
// 组内当前选中的子项下标（没有则为 -1）。单选组最多一个 on，故取第一个。
inline int accSel(const Item *g)
{
  if (!g || !g->sub)
    return -1;
  for (int i = 0; i < g->subCount; i++)
    if (g->sub[i] && g->sub[i]->on)
      return i;
  return -1;
}
// 展开进度：子项行高弹簧里最高的那个（0 = 收起，1 = 展开完）。
// 收起动画期间它从 1 缓降到 0，父行的“v/引导条”和“>”靠它交叉淡出，
// 否则 g_accOpen 一清零，屏上就是“整组子项连箭头一起闪没”。
inline float accProg(const Item *g)
{
  if (!g || g != g_accAnim) // 只有当前展开/收起组拥有 accRows
    return 0.f;
  float p = 0.f;
  for (int i = 0; i < g->subCount && i < CAP_ACC_KIDS; i++)
    p = max(p, accRows[i].x);
  return clamp01(p);
}
// 卡片位置**不要**跟着动画几何跑：开合途中 cam.x/accScroll.x 本身就在滑，
// 卡片再套一层弹簧去追，整段开合都在慢慢拖，观感是“光标发飘”。
// 卡片一律用目标几何（rowYT + cam.t），目标静止，一帧就到位。

inline R focusRect()
{
  return card.rect();
}

inline bool inSub()
{
  // 曲线页既可能从主页直接进（整页上下滑），也可能从菜单进（缩放子页）。
  if (screen == SC_CHART)
    return chartFromMenu;
  return (PAGES[screen].flags & PG_SUB) != 0;
}

// toast 从 say() 到关闭动画结束都是模态：背景被 dim() 压黑，
// 这段时间内按键不应穿透到下方界面。toast.x > .03 覆盖关闭动画阶段
// （popup 在 t < .03 时不再绘制），toastLeft > 0 覆盖刚 say() 尚未起弹的帧。
// 阈值与 popup() 的绘制门（t < .03 不画）保持一致：>= .03 即视为仍在显示。
inline bool toastBlocking() { return toastLeft > 0.f || toast.x >= .03f; }
// 进入动画结束：卡片已飞到目标矩形且基本静止（与缩放 still 同款判据）。
// 只有在此之后用户按下 OK/BACK 才给卡片按压反馈，避免形变途中叠加位移。
inline bool toastSettled() { return toast.x > .985f && fabsf(toast.v) < .2f; }

// 浮窗阶段：open = 卡片目标仍在展开（toast 读秒中或 SYNC 加载中）；
// active = open 或正在收回（toast.x 尚未落回 0）。这三个判断原来在 update 里
// 以 "toastLeft > 0 || loading > 0 || toast.x > .02" 的形式重复写了四遍，
// 现在集中到一处；表达式与原顺序逐字相同，取值不变。
inline bool floatOpen() { return toastLeft > 0.f || loading > 0.f; }
inline bool floatActive() { return floatOpen() || toast.x > CARD_DRAW_MIN; }

inline float cardH() { return errLook ? CARD_H_ERR : CARD_H; }

// ---------------------------------------------------------------------------
// 跨编译单元函数（默认参数只写在声明处；定义处函数体逐字搬移）
// ---------------------------------------------------------------------------
// tact_canvas.cpp —— 像素原语热点同编译单元
void px(int x, int y, int mode);
void rect(float x, float y, float w, float h, int mode = 1, float density = 1.f);
void frameRect(float x, float y, float w, float h, float density = 1.f);
void shadow(float x, float y, float w, float h, int o = 0);
float width(const char *s, float k = 1.f);
// 动态内容接缝：行标题（TACT_APP.rowLabel 覆盖 Item::n，空则回退 n）与
// K_ACT/K_INFO 右侧状态（TACT_APP.rowValue，仅这两类 kind 生效）。
const char *labelOf(const Item *it);
const char *rowValueOf(const Item *it);
void text(const char *s, float x, float y, float k = 1.f, int mode = 1, float density = 1.f);
void dim();

// tact_spring.cpp
void addSpring(Spring *s);
void integrateSprings(float dt, bool plain);

// tact_card.cpp —— toast 队列与卡片外壳
float toastWidth(const char *s, int icon);
// SYNC 加载框：标题（labelOf(loadItem)）与按文字自适应的整数宽度/目标矩形。
const char *loadTitle();
float loadBoxWidth();
R loadBoxRect(bool done = false);
void pushToast(const char *s, int icon, bool fromFocus, bool error, const R *from, float startX);
void popToast(bool cold);
void sayFrom(const char *s, int icon, const R *from, float startX, bool fromFocus, bool error,
             bool fromLoad = false);
void say(const char *s, int icon = TACT_TOAST_NONE);
void cardShell(int X, int Y, int W, int H, int sink, bool outer, bool inner, bool shadowOn);
void withCardContent(int X, int Y, int W, int H, int sink, ContentFn content, int cx, int cy);
void popup(float t, const R *from, float tw, float th, int sink, float shakeX, ContentFn content,
           float contentFrom = .5f, float minT = .03f);

// tact_menu.cpp —— 模型构造器、字符串、导航栈、页面表
// 构造器是通用模型机制，留在引擎；具体菜单树由应用侧 buildModel 调用它们搭建。
Item *mk(const char *n, Kind k);
Item *newNum(const char *n, int v, int min = 0, int max = 100, int step = 5);
// 定点小数行（同一 kind，多一个显示位）。v/min/max/step 都是放大 10^dec 倍的整数。
Item *newFnum(const char *n, int v, int min, int max, int step, int dec);
Item *newSw(const char *n, bool on);
Item *newOpts(const char *n, const char *const *opts, int cnt);
Item *newTime(const char *n, int h, int m);
Item *newGroup(const char *n, Item **sub, int cnt);
Item *newAcc(const char *n, Item **sub, int cnt);
Item *newCheck(const char *n, bool on);
Item *newRadio(const char *n, bool on);
// 动作行：OK 时调 fn（为空则落到 TACT_APP.onAct）。构造期不校验，见 runAct()。
Item *newAct(const char *n, void (*fn)(Item *));
// 展开组父行的计数文本 "n/5"（scratch 轮转缓冲，只在一帧内有效）。
const char *accCount(const Item *g);
// 动作行分派：项自带函数优先，其次 TACT_APP.onAct。输入相位同步调用，
// 与 commit() 同规则（不要改模型/光标/层级；要提示用户走 tact_notify）。
void runAct(Item *it);
// 复选组的位图存取（单选组/单项不适用）：
//   accBits(g)       位 i = sub[i]->on
//   accBitOf(g, i)   单项查询（g 为空/下标越界返回 0）
//   setAccBits(g, b, notify)  整组按位图写一次，末尾只回调一次（it = g）
// 单选组一律返回 false/0：互斥由 selectRadio 负责，中间态位图对它没有意义。
int accBits(const Item *g);
int accBitOf(const Item *g, int i);
bool setAccBits(Item *g, int b, bool notify);
// 展开组布局校验：从 g_root 递归走一遍所有可达列表，检查每个 K_ACC 的子项是否
// 真的紧跟在它后面（行位置按“父项下标 +1”算出）。摆错置 MF_ADJACENT —— 这类
// 错误没有崩溃、只是展开后错位，靠肉眼看很难发现。在 buildModel 之后调一次。
void verifyAdjacency();
// 空槽兜底：根表与各普通组的子表里出现 nullptr 时填成 g_nullSlot（按了没事的
// 空白动作行）并置 MF_NULLITEM。tact_ui_init 在 buildModel 之后自动调一次。
void fillNulls();
Item *newDlg(const char *title, const char *body, int kind, const char *ok, const char *cancel);
void addLeaf(Item *it);
void resetAll();
// 单选互斥：把选中态搬到 it（同组其它 K_RADIO 清零）。只改模型、不回调，
// 用户按键与 setIndex() 共用这一份，两条路径的动画/回调因此完全一致。
void selectRadio(Item *it);
// 单选组不变式：组内恒有且只有一项 on。应用把默认值写成两项 true、或全 false
// 时在这里兜住（accSel 只报第一个，屏上却会有两个实心圆）。
void normalizeRadios();

// 写入门面（内核侧）：notify = false 时只改模型不回调，供批量恢复使用。
// 返回 true 表示值真的变了（notify 时已回调）；类型不符/越界/无变化返回 false。
// **这是修改模型的唯一入口**：按键处理里也调它们（confirm / 数值面板 / 选项
// 滚轮 / 时间页 / 图标页开关），所以判重、夹范围、回调次数只有一份实现。
bool setOn(Item *it, bool on, bool notify);
bool setNum(Item *it, int v, bool notify);
bool setOpt(Item *it, int i, bool notify);
bool setIndex(Item *g, int i, bool notify);
bool setTime(Item *it, int h, int m, bool notify);
// 统一值访问器（内核侧实现，tact::value/setValue 只是转发）：
// 按 kind 分派到 setOn/setNum/setOpt/setIndex，路径与用户按键完全相同。
// 单选组按“语义值”定位子项（vals 为空时值就是下标）。
int itemValue(const Item *it);
bool itemHasValue(const Item *it); // 有没有可存的单值（见 tact_model.h 的 hasValue）
bool itemSetValue(Item *it, int v, bool notify);
// 状态提交点：模型已经改完、屏幕还没重画，全引擎只在这里通知应用。
// 一次“真正的变化”只调一次（由调用点保证真的变了）；it == 0 表示整批复位
// （resetAll），应用应当重新读取全部设置。回调里不要改模型/光标/层级。
void commit(Item *it);
// 冷启动批量恢复的收尾信号（tact::restoreDone）。与 commit(0) 刻意分开：
// 两者都是“全部设置都变了”，但 resetAll 要应用把出厂值写回存储，而这里刚把
// 存储里的值装进来、绝不能回写。合成一个信号时应用只能二选一。
void notifyRestored();
#if TACT_SELFTEST
extern int g_changeCalls;
#endif
const char *msg2(const char *a, const char *b);
const char *intStr(int v);
// 数值面板/列表行的字符串：dec = 0 时与 intStr 逐字节相同（共用同一个 scratch 槽，
// 调用次数不变，所以字符串轮转顺序也不变）。
const char *numStr(int v, int dec);
const char *pad2(int v);
const char *charStr(char c);
const char *clockText(const int t[2]);
void setDigits(int v, int dec, int dir); // dec = 0 与旧行为逐字节相同
// 面板开着的时候值被程序改了（写入门面 / 恢复存档 / 别的任务同步）：槽位要跟着滚，
// 否则屏上还是旧数字，而居中宽度已经按新值算了（半格错位，直到用户按一下键）。
// 值没变时是空操作，所以可以每帧调。
void setDigitsFollow(int v, int dec);
void setHomeTemp(int dir);
void startNest(int dir, int other);
float nestDx(int row, int mode);
bool pushLevel(Item **items, int count);
void popLevel();

// 展开组开合的唯一入口（代替直接写 g_accOpen）：
//   openGroup(g)     进组，把“这一趟改没改”的脏标记清零；
//   closeGroup(rep)  收起并把光标落回父行。rep=true 时留下待汇报标记，等行高
//                    弹簧归零那一帧读脏标记、调 TACT_APP.groupClosed；
//                    rep=false 用于睡眠/换层（屏幕要黑或换内容，汇报没有意义）。
void openGroup(Item *g);
void closeGroup(bool report);

// 动态字符串轮转缓冲：唯一 Id 做模板参数，实例化后是互相独立的缓冲组。
// 引擎侧实例化 MSG2/INTSTR/PAD2/CHARSTR/CLOCKTEXT，应用侧 temp() 实例化 TEMP，
// 各自编译单元各持一份，互不覆盖（不能只按尺寸复用实例化）。
enum class ScratchId : uint8_t { MSG2, INTSTR, PAD2, CHARSTR, CLOCKTEXT, TEMP, ACC };
// 轮转深度：容量与取模掩码同源，必须是 2 的幂。
constexpr int SCRATCH_SLOTS = 4;
static_assert((SCRATCH_SLOTS & (SCRATCH_SLOTS - 1)) == 0, "SCRATCH_SLOTS 必须为 2 的幂");
template <ScratchId Id, int N>
static char *scratch()
{
  static char buf[SCRATCH_SLOTS][N];
  static unsigned k = 0;
  return buf[k++ & (SCRATCH_SLOTS - 1)];
}

// tact_shell_input.cpp
void step(int dir);
void sleepNow();

// tact_shell_draw.cpp —— 缩放转场的内容坐标位移（引擎列表/焦点与应用侧曲线页共用）
void place(float ax, float ay, float r);

} // namespace tacti