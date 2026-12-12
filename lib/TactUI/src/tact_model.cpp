//
// 公共模型构造器的实现：薄封装，转发内核（tacti::）构造器。
// 类型 Item/Kind 经 tact_internal.h 的别名与 tact:: 完全同一，布局/逻辑零改动，
// 因此默认 demo 的像素结果不受影响（冻结自检哈希验收）。
//
// 门面名（num/sw/group/...）区别于内核内部名（newNum/newSw/...），避免引擎
// 内部以 Item/Kind 为实参的非限定调用经 ADL 撞上这里的公共函数。
//

#include "tact_model.h"
#include "tact_internal.h"

namespace tact {

Item *item(const char *n, Kind k) { return tacti::mk(n, k); }
Item *num(const char *n, int v) { return tacti::newNum(n, v); }
Item *sw(const char *n, bool on) { return tacti::newSw(n, on); }
Item *opts(const char *n, const char **options, int cnt) { return tacti::newOpts(n, options, cnt); }
Item *time(const char *n, int h, int m) { return tacti::newTime(n, h, m); }
Item *group(const char *n, Item **sub, int cnt) { return tacti::newGroup(n, sub, cnt); }
Item *acc(const char *n, Item **sub, int cnt) { return tacti::newAcc(n, sub, cnt); }
Item *check(const char *n, bool on) { return tacti::newCheck(n, on); }
Item *radio(const char *n, bool on) { return tacti::newRadio(n, on); }
Item *radioGroup(const char *n, Item **sub, const char **labels, int cnt, int defIdx)
{
  if (!sub || !labels)
  {
    tacti::g_modelFault |= tacti::MF_ACC;
    return 0;
  }
  if (defIdx < 0 || defIdx >= cnt)
    defIdx = cnt > 0 ? 0 : -1; // -1/越界：落到第一项（单选组不允许空）
  for (int i = 0; i < cnt; i++)
  {
    sub[i] = tacti::newRadio(labels[i], i == defIdx);
    tacti::addLeaf(sub[i]); // 跟随 on 的弹簧 + resetAll 复位，构造器代管不会忘
  }
  return tacti::newAcc(n, sub, cnt);
}
Item *dialog(const char *title, const char *body, int kind, const char *ok, const char *cancel)
{
  return tacti::newDlg(title, body, kind, ok, cancel);
}
void leaf(Item *it) { tacti::addLeaf(it); }

// 写入门面：转发内核的同名实现（notify 决定是否走 commit）。
bool setOn(Item *it, bool on) { return tacti::setOn(it, on, true); }
bool setNum(Item *it, int v) { return tacti::setNum(it, v, true); }
bool setOpt(Item *it, int i) { return tacti::setOpt(it, i, true); }
bool setIndex(Item *g, int i) { return tacti::setIndex(g, i, true); }
bool setOnQuiet(Item *it, bool on) { return tacti::setOn(it, on, false); }
bool setNumQuiet(Item *it, int v) { return tacti::setNum(it, v, false); }
bool setOptQuiet(Item *it, int i) { return tacti::setOpt(it, i, false); }
bool setIndexQuiet(Item *g, int i) { return tacti::setIndex(g, i, false); }
void restoreDone() { tacti::commit(0); }
int getIndex(const Item *g) { return tacti::accSel(g); }
int modelFault() { return (int)tacti::g_modelFault; }

} // namespace tact