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
Item *num(const char *n, int v, int min, int max, int step)
{
  return tacti::newNum(n, v, min, max, step);
}
Item *fnum(const char *n, int v, int min, int max, int step, int dec)
{
  return tacti::newFnum(n, v, min, max, step, dec);
}
Item *sw(const char *n, bool on) { return tacti::newSw(n, on); }
Item *opts(const char *n, const char *const *options, int cnt)
{
  return tacti::newOpts(n, options, cnt);
}
Item *time(const char *n, int h, int m) { return tacti::newTime(n, h, m); }
Item *group(const char *n, Item **sub, int cnt) { return tacti::newGroup(n, sub, cnt); }
Item *acc(const char *n, Item **sub, int cnt) { return tacti::newAcc(n, sub, cnt); }
Item *check(const char *n, bool on) { return tacti::newCheck(n, on); }
Item *radio(const char *n, bool on) { return tacti::newRadio(n, on); }
Item *action(const char *n, void (*fn)(Item *)) { return tacti::newAct(n, fn); }
Item *radioGroup(const char *n, Item **sub, const char *const *labels, int cnt, int defIdx)
{
  return radioGroup(n, sub, labels, 0, cnt, defIdx); // 无值表：值就是下标
}
Item *radioGroup(const char *n, Item **sub, const char *const *labels, const int *vals, int cnt,
                 int defIdx)
{
  if (!sub || !labels || cnt < 1)
  {
    tacti::g_modelFault |= tacti::MF_ACCCOUNT;
    return 0;
  }
  if (cnt > tacti::CAP_ACC_KIDS)
  {
    // 先按上限截断再建：从前的顺序是先建 cnt 个再让 newAcc 截，
    // 多出来的项白占项池与叶子表，还挂在叶子表里没人管。
    tacti::g_modelFault |= tacti::MF_ACCCOUNT;
    cnt = tacti::CAP_ACC_KIDS;
  }
  if (defIdx < 0 || defIdx >= cnt)
    defIdx = 0; // 越界/负数：落到第一项（单选组不允许空）
  for (int i = 0; i < cnt; i++)
  {
    sub[i] = tacti::newRadio(labels[i], i == defIdx);
    tacti::addLeaf(sub[i]); // 跟随 on 的弹簧 + resetAll 复位，构造器代管不会忘
  }
  Item *g = tacti::newAcc(n, sub, cnt);
  g->vals = vals; // 语义值表：可为空（空 = 值就是组内下标）
  return g;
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
// 批量恢复收尾：发的是 restored() 而不是 changed(nullptr)。
// 应用在 restored() 里只“重读”，在 changed(nullptr) 里是“复位，要写回存储”。
void restoreDone() { tacti::notifyRestored(); }
int getIndex(const Item *g) { return tacti::accSel(g); }
int bits(const Item *g) { return tacti::accBits(g); }
bool bitsOf(const Item *g, int i) { return tacti::accBitOf(g, i) != 0; }
bool setBits(Item *g, int b) { return tacti::setAccBits(g, b, true); }
bool setBitsQuiet(Item *g, int b) { return tacti::setAccBits(g, b, false); }
int value(const Item *it) { return tacti::itemValue(it); }
bool hasValue(const Item *it) { return tacti::itemHasValue(it); }
bool setValue(Item *it, int v) { return tacti::itemSetValue(it, v, true); }
bool setValueQuiet(Item *it, int v) { return tacti::itemSetValue(it, v, false); }
int put(Item **arr, int n, int cap, Item *it)
{
  if (!arr || !it)
    return n;
  // 放不下就一个都不放：半放会让数组里出现“父项没有子项”的残局，
  // 展开时按 kidIdx 找不到行，比少一行更难查。原样返回 n，调用方按缺行处理。
  const int need = 1 + (it->kind == K_ACC ? it->subCount : 0);
  if (n < 0 || n + need > cap)
  {
    tacti::g_modelFault |= tacti::MF_PUT;
    return n;
  }
  arr[n++] = it;
  // 只有展开组的子项在数组里与父项相邻；普通组的子项活在另一层，不能照抄。
  if (it->kind == K_ACC)
    for (int i = 0; i < it->subCount; i++)
      arr[n++] = it->sub[i];
  return n;
}
int modelFault() { return (int)tacti::g_modelFault; }

} // namespace tact