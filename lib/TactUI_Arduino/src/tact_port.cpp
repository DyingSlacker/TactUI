//
// TactUI Arduino 移植层 - ESP32-C3 / SSD1306
//
// 屏幕 : SSD1306 128x64, I2C 0x3C, SDA=GPIO8, SCL=GPIO9, 1MHz
// 按键 : UP=GPIO3, DOWN=GPIO4, OK=GPIO5, BACK=GPIO6 (低有效, 内部上拉)
//
// raw Wire + 脏页 + 每页 5B 命令 + 两个 65B 数据事务（参考同硬件的 LUMEN UI），
// 主循环不被 I2C 阻塞的方案见下方 TACT_ASYNC_FLUSH。
//

#include <Arduino.h>
#include <Wire.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "tact_ui.h"
#include "tact_port.h"

// 运行时硬件配置（由 tact::begin 写入；默认值与历史硬编码一致）。
// 编译期默认引脚宏已移到 tact_port.h，这里只保留运行期生效的副本。
static int s_sda = TACT_OLED_SDA;
static int s_scl = TACT_OLED_SCL;
static uint32_t s_i2c_clock = TACT_I2C_CLOCK;
static uint8_t s_oled_addr = 0x3C;
static int s_pin[4] = {3, 4, 5, 6}; // UP/DOWN/OK/BACK，-1 = 禁用
static void (*s_input_poll)() = nullptr;

static const int PAGE_BYTES = 128;
static const int PAGE_COUNT = 8;
static const int FLUSH_BUFS = 3;

// I2C 总线恢复：RTS 复位/上电时若 SDA 被从机拉低，总线会卡在 busy，
// Wire 的每次传输都会超时。用 9 个 SCL 脉冲把从机释放出总线，再补一个 STOP。
static void i2c_bus_recover()
{
  Wire.end();
  const int sda = s_sda, scl = s_scl;
  pinMode(sda, OUTPUT_OPEN_DRAIN);
  pinMode(scl, OUTPUT_OPEN_DRAIN);
  digitalWrite(sda, HIGH);
  digitalWrite(scl, HIGH);
  delayMicroseconds(10);
  if (digitalRead(sda) == LOW)
  {
    for (int i = 0; i < 9; i++)
    {
      digitalWrite(scl, LOW);
      delayMicroseconds(6);
      digitalWrite(scl, HIGH);
      delayMicroseconds(6);
      if (digitalRead(sda) == HIGH)
        break;
    }
  }
  // STOP: SDA 先低，SCL 拉高，再释放 SDA
  digitalWrite(sda, LOW);
  delayMicroseconds(6);
  digitalWrite(scl, HIGH);
  delayMicroseconds(6);
  digitalWrite(sda, HIGH);
  delayMicroseconds(6);

  Wire.begin(sda, scl);
  Wire.setClock(s_i2c_clock);
  Wire.setTimeOut(50); // 默认 50ms；20ms 在总线刚恢复时容易误判超时
}

// 异步刷屏 + 背压：主循环渲染后投递给 worker；队列满时等缓冲释放，绝不丢帧。
// 这样 I2C 在后台并行，输入/渲染不被阻塞，也不会出现旧快照重发导致的顿挫。
#ifndef TACT_ASYNC_FLUSH
#define TACT_ASYNC_FLUSH 1
#endif

// ---- 面板（raw SSD1306 I2C，与 LUMEN 参考实现一致）------------------------
static uint8_t oled_cmd(uint8_t c)
{
  Wire.beginTransmission(s_oled_addr);
  Wire.write((uint8_t)0x00); // 控制字节：后面是命令
  Wire.write(c);
  return Wire.endTransmission();
}

static void oled_init()
{
  oled_cmd(0xAE);
  oled_cmd(0xD5); oled_cmd(0x80);
  oled_cmd(0xA8); oled_cmd(0x3F);
  oled_cmd(0xD3); oled_cmd(0x00);
  oled_cmd(0x40);
  oled_cmd(0x8D); oled_cmd(0x14);
  oled_cmd(0x20); oled_cmd(0x02); // page addressing：只发脏页（LUMEN 同款）
  oled_cmd(0xA1);
  oled_cmd(0xC8);
  oled_cmd(0xDA); oled_cmd(0x12);
  oled_cmd(0x81); oled_cmd(0x7F);
  oled_cmd(0xA4);
  oled_cmd(0xA6);
  oled_cmd(0xAF);
}

// 只发脏页，和 LUMEN 参考实现完全相同：命令与数据分事务，
// 每个数据事务 0x40 + 64B（Wire TX 缓冲 128B，1+128 会静默截断）。
static volatile uint32_t s_i2c_fail = 0;
static volatile uint32_t s_send_max_us = 0;
static volatile uint32_t s_drop = 0;

static uint8_t send_pages(const uint8_t *fb, uint8_t pages)
{
  const uint32_t t0 = micros();
  uint8_t bad = 0;
  for (uint8_t p = 0; p < PAGE_COUNT; p++)
  {
    if (!(pages & (1u << p)))
      continue;
    const uint8_t *row = fb + p * PAGE_BYTES;

    Wire.beginTransmission(s_oled_addr);
    Wire.write((uint8_t)0x00);
    Wire.write((uint8_t)0x40);
    Wire.write((uint8_t)0x10);
    Wire.write((uint8_t)0x00);
    Wire.write((uint8_t)(0xB0 | p));
    if (Wire.endTransmission() != 0) bad |= (1u << p);

    for (int half = 0; half < 2; half++)
    {
      Wire.beginTransmission(s_oled_addr);
      Wire.write((uint8_t)0x40);
      Wire.write(row + half * 64, 64);
      if (Wire.endTransmission() != 0) bad |= (1u << p);
    }
  }
  if (bad)
    s_i2c_fail += bad;
  const uint32_t dur = micros() - t0;
  if (dur > s_send_max_us)
    s_send_max_us = dur;
  return bad;
}

// ---- 异步刷屏 -------------------------------------------------------------
#if TACT_ASYNC_FLUSH
typedef struct
{
  uint8_t fb[1024];
  uint8_t pages;
  volatile uint8_t in_use;
} flush_buf_t;
static flush_buf_t s_flush[FLUSH_BUFS];
static QueueHandle_t s_flush_q;
static SemaphoreHandle_t s_free_sem;
static TaskHandle_t s_flush_task; // 重复 begin 时先删旧任务，防泄漏/并发访问 Wire
// 队列/信号量/任务全部创建成功才置真；否则 loop 降级到同步刷屏，避免 NULL 句柄崩溃。
static bool s_async_ready = false;
static volatile int16_t s_pending_contrast = -1;
// 丢帧 / I2C 失败时的重发机制：core 的 prev 不能领先于屏幕，否则会留下杂点或缺像素。
static portMUX_TYPE s_state_mux = portMUX_INITIALIZER_UNLOCKED;

// 给内核的通知队列提供真正的临界区保护（默认空钩子太弱，
// 多任务下会有数据竞争）。注意：与刷屏链路共用 mux，临界区都很短。
void tact_crit_enter(void) { taskENTER_CRITICAL(&s_state_mux); }
void tact_crit_exit(void) { taskEXIT_CRITICAL(&s_state_mux); }

static volatile uint8_t s_resend_pages = 0;
// 放弃重发旧快照时置位：prev 此时已经领先屏幕，必须让主循环下一帧整帧重发，
// 否则内容未变化的脏页永远不会再次进入发送队列，屏幕会永久停留在旧像素。
static volatile uint8_t s_force_full = 0;
static uint8_t s_resend_fb[1024];
static uint8_t s_worker_fb[1024];
static int s_i2c_consec_fail = 0;

// 每次失败都先恢复总线（根因是总线被从机拉住，不是偶发 NACK），
// 再安排重发；连续失败过多则放弃旧快照，避免无限重发卡死 worker。
static void handle_i2c_fail(uint8_t failed, const uint8_t *buf)
{
  if (!failed)
  {
    s_i2c_consec_fail = 0;
    return;
  }
  i2c_bus_recover();
  if (++s_i2c_consec_fail >= 4)
  {
    s_i2c_consec_fail = 0;
    taskENTER_CRITICAL(&s_state_mux);
    s_resend_pages = 0; // 放弃旧快照
    s_force_full = 1;   // 真正让主循环下一帧整帧重发（修正：只清 resend 不会触发）
    taskEXIT_CRITICAL(&s_state_mux);
    return;
  }
  taskENTER_CRITICAL(&s_state_mux);
  // 主循环若刚因背压/整帧重发写过更新的全帧快照，别用 worker 手里的旧快照覆盖它。
  if (!s_force_full)
  {
    s_resend_pages |= failed;
    memcpy(s_resend_fb, buf, sizeof(s_resend_fb));
  }
  taskEXIT_CRITICAL(&s_state_mux);
}

static void flush_task(void *arg)
{
  (void)arg;
  for (;;)
  {
    uint8_t idx = 0;
    const BaseType_t got = xQueueReceive(s_flush_q, &idx, pdMS_TO_TICKS(10));

    // 先补发上一次丢帧 / 失败页，保证屏幕最终状态与 core 完全一致。
    uint8_t rp = 0;
    taskENTER_CRITICAL(&s_state_mux);
    rp = s_resend_pages;
    if (rp)
    {
      s_resend_pages = 0;
      memcpy(s_worker_fb, s_resend_fb, sizeof(s_worker_fb));
    }
    taskEXIT_CRITICAL(&s_state_mux);
    if (rp)
    {
      const uint8_t failed = send_pages(s_worker_fb, rp);
      handle_i2c_fail(failed, s_worker_fb);
    }

    int16_t c = -1;
    taskENTER_CRITICAL(&s_state_mux);
    c = s_pending_contrast;
    s_pending_contrast = -1;
    taskEXIT_CRITICAL(&s_state_mux);
    if (c >= 0)
    {
      if (oled_cmd(0x81) != 0 || oled_cmd((uint8_t)c) != 0)
      {
        // 对比度命令失败：恢复总线并把值放回待重发，否则亮度会永久停在旧值。
        // 若期间主循环已写入更新的对比度，则保留新值，不覆盖。
        i2c_bus_recover();
        taskENTER_CRITICAL(&s_state_mux);
        if (s_pending_contrast < 0)
          s_pending_contrast = c;
        taskEXIT_CRITICAL(&s_state_mux);
      }
    }

    if (got == pdTRUE)
    {
      const uint8_t failed = send_pages(s_flush[idx].fb, s_flush[idx].pages);
      handle_i2c_fail(failed, s_flush[idx].fb);
      s_flush[idx].in_use = 0;
      xSemaphoreGive(s_free_sem);
    }
  }
}
#endif

// ---- 锁帧（frame lock）----------------------------------------------------
// 目标帧率运行期可调。按“绝对截止时间”节流：每帧开头等到下一截止时刻再渲染。
// dt 仍取 millis() 的真实差值，所以锁帧不改变动画速度与轨迹，只是采样变稀、
// 入队压力变小、按键延迟更稳。关闭时是空操作，完全保留原来的全速行为。
static uint32_t s_lock_period_us = 0;
static uint32_t s_lock_next_us = 0;

static void applyFrameLock(bool on, uint16_t fps)
{
  if (!on || fps == 0)
  {
    s_lock_period_us = 0;
    return;
  }
  if (fps > 1000)
    fps = 1000; // 周期下限 1ms，与 FreeRTOS tick 同量级
  s_lock_period_us = 1000000UL / (uint32_t)fps;
  s_lock_next_us = micros(); // 第一帧立即开始，不白等一个周期
}

// 睡到“截止时间对应的系统 tick”：vTaskDelay 只有 1ms 粒度，但截止 tick 会随
// 周期在 13/14 tick 间交替（75fps），跨帧平均仍是精确的 1/fps，不会系统性偏慢。
// 落后超过一个周期（I2C 恢复、首帧长绘制）就重新对齐，避免连续补帧“爆发”。
static void frameLockWait()
{
  if (!s_lock_period_us)
    return;
  // 统一用 micros() 比较（有符号差天然处理 32 位回绕），不依赖 FreeRTOS tick 频率，
  // 也不会在 micros 约 71.6 分钟回绕后与 tick 计数错基。
  const uint32_t now = micros();
  const int32_t wait_us = (int32_t)(s_lock_next_us - now);
  if (wait_us > 0)
  {
    uint32_t wait_ms = ((uint32_t)wait_us + 999UL) / 1000UL;
    TickType_t ticks = pdMS_TO_TICKS(wait_ms);
    if (ticks == 0 && wait_ms > 0)
      ticks = 1;
    if (ticks > 0)
      vTaskDelay(ticks);
  }
  s_lock_next_us += s_lock_period_us;
  const uint32_t after = micros();
  if ((int32_t)(after - s_lock_next_us) > (int32_t)s_lock_period_us)
    s_lock_next_us = after + s_lock_period_us;
}

// ---- 按键：30ms 消抖，连发由 tact_ui 按真实 dt 处理 -----------------------
class TactButton
{
public:
  int pin = -1;
  bool enabled = false;
  bool raw = false, stable = false;
  uint32_t changed = 0;

  void begin(int p, TactKey code)
  {
    key = code;
    if (p < 0) // -1：禁用该 GPIO 按键，改由 tact::setInput 注入
    {
      enabled = false;
      return;
    }
    pin = p;
    enabled = true;
    pinMode(pin, INPUT_PULLUP);
    raw = (digitalRead(pin) == LOW);
    stable = raw;
    changed = millis();
  }
  void poll()
  {
    if (!enabled)
      return;
    const bool r = (digitalRead(pin) == LOW);
    const uint32_t now = millis();
    if (r != raw)
    {
      raw = r;
      changed = now;
    }
    if (r != stable && (now - changed) >= 30)
    {
      stable = r;
      if (stable)
        tact_key_down(key);
      else
        tact_key_up(key);
    }
  }

private:
  TactKey key = TACT_UP;
};

static TactButton btn_up, btn_down, btn_ok, btn_back;

// tick 状态：放在 port_begin 之前，重入初始化时需要复位它们。
static uint32_t s_last = 0, s_frames = 0, s_sends = 0, s_heartbeat = 0;
static int s_last_contrast = -1; // 首帧必定下发，否则面板停在 oled_init 的 0x7F
static uint8_t s_packed[1024];
static uint8_t s_prev_packed[1024];
static bool s_first_frame = true;

static void port_begin(const tact::Config &cfg)
{
#if TACT_ASYNC_FLUSH
  // 重复 begin：先拆旧流水线再碰 I2C——否则旧 worker 还在跑，会与下面的
  // 总线恢复/面板初始化并发访问 Wire，且每次重配置泄漏一套任务/队列/信号量。
  if (s_flush_task)
  {
    vTaskDelete(s_flush_task);
    s_flush_task = NULL;
  }
  if (s_flush_q) { vQueueDelete(s_flush_q); s_flush_q = NULL; }
  if (s_free_sem) { vSemaphoreDelete(s_free_sem); s_free_sem = NULL; }
  s_async_ready = false;
  taskENTER_CRITICAL(&s_state_mux);
  s_resend_pages = 0;
  s_force_full = 0;
  s_pending_contrast = -1;
  taskEXIT_CRITICAL(&s_state_mux);
  s_i2c_consec_fail = 0;
#endif
  s_sda = cfg.sda;
  s_scl = cfg.scl;
  s_i2c_clock = cfg.i2cClock;
  s_oled_addr = cfg.oledAddr;
  s_pin[0] = cfg.pinUp;
  s_pin[1] = cfg.pinDown;
  s_pin[2] = cfg.pinOk;
  s_pin[3] = cfg.pinBack;

  btn_up.begin(s_pin[0], TACT_UP);
  btn_down.begin(s_pin[1], TACT_DOWN);
  btn_ok.begin(s_pin[2], TACT_OK);
  btn_back.begin(s_pin[3], TACT_BACK);

  i2c_bus_recover(); // 上电/复位后先把可能卡住的总线释放掉
  delay(50);         // OLED 升压电路上电
  oled_init();
  // 启动自检：屏幕不在线时再恢复一次并重试初始化。
  Wire.beginTransmission(s_oled_addr);
  if (Wire.endTransmission() != 0)
  {
    i2c_bus_recover();
    oled_init();
  }
  Serial.printf("[TactUI] SSD1306 @0x%02X I2C=%lu Hz\r\n",
                s_oled_addr, (unsigned long)Wire.getClock());

#if TACT_ASYNC_FLUSH
  s_flush_q = xQueueCreate(FLUSH_BUFS, sizeof(uint8_t));
  s_free_sem = xSemaphoreCreateCounting(FLUSH_BUFS, FLUSH_BUFS);
  memset(s_flush, 0, sizeof(s_flush));
  s_flush_task = NULL;
  BaseType_t taskOk = pdFAIL;
  // 队列/信号量没建好时绝不能先起 worker：否则它会对 NULL 队列调用 xQueueReceive。
  if (s_flush_q && s_free_sem)
    taskOk = xTaskCreate(flush_task, "oled_flush", 4096, NULL, 2, &s_flush_task);
  if (s_flush_q && s_free_sem && taskOk == pdPASS)
  {
    s_async_ready = true;
  }
  else
  {
    // 堆不足导致创建失败：清理已分配对象，降级到同步刷屏（而不是后续 configASSERT 崩溃）。
    Serial.println("[TactUI] async flush init failed, fallback to sync");
    if (s_flush_task) { vTaskDelete(s_flush_task); s_flush_task = NULL; }
    if (s_flush_q) { vQueueDelete(s_flush_q); s_flush_q = NULL; }
    if (s_free_sem) { vSemaphoreDelete(s_free_sem); s_free_sem = NULL; }
    s_async_ready = false;
  }
#endif
  // 新配置/新面板：首帧必须整帧重发、对比度必须重新下发（否则停在旧值）。
  // 首次上电时这些本就是初值，此复位对默认路径是 no-op。
  s_first_frame = true;
  s_last_contrast = -1;
  s_last = 0;
  applyFrameLock(cfg.frameLockEnabled, cfg.frameLockFps);
}

void tact_port_begin() { port_begin(tact::Config()); }

namespace tact {
void begin(const Config &cfg) { port_begin(cfg); }
void tick() { tact_port_tick(); }
void setInput(void (*poll)()) { s_input_poll = poll; }
void setFrameLock(bool on, uint16_t fps) { applyFrameLock(on, fps); }
} // namespace tact

// 只复制本帧脏页：入队快照与 prev 快照两处完全相同的循环。
static void copyDirty(uint8_t *dst, const uint8_t *src, uint8_t pages)
{
  for (int p = 0; p < PAGE_COUNT; p++)
    if (pages & (1u << p))
      memcpy(dst + p * PAGE_BYTES, src + p * PAGE_BYTES, PAGE_BYTES);
}

void tact_port_tick()
{
  frameLockWait(); // 可选锁帧：对齐到目标帧率；关闭时立即返回
  const uint32_t now = millis();
  float dt = s_last == 0 ? 0.016f : (float)(now - s_last) / 1000.0f;
  if (dt > 0.033f)
    dt = 0.033f;
  s_last = now;

  btn_up.poll();
  btn_down.poll();
  btn_ok.poll();
  btn_back.poll();
  if (s_input_poll)
    s_input_poll(); // 自定义输入源（编码器等），默认未注册不执行

  tact_update(dt);
  tact_draw();

  int contrast = s_last_contrast;
  tact_present(s_packed, &contrast);
  if (contrast != s_last_contrast)
  {
#if TACT_ASYNC_FLUSH
    if (s_async_ready)
    {
      s_last_contrast = contrast; // worker 内部失败会放回重试
      taskENTER_CRITICAL(&s_state_mux);
      s_pending_contrast = (int16_t)contrast;
      taskEXIT_CRITICAL(&s_state_mux);
    }
    else
#endif
    {
      if (oled_cmd(0x81) == 0 && oled_cmd((uint8_t)contrast) == 0)
        s_last_contrast = contrast;
      else
        i2c_bus_recover(); // 同步降级路径：不更新缓存，下一帧恢复总线后再试
    }
  }

  uint8_t dirty = 0;
  if (s_first_frame)
  {
    dirty = 0xFF;
    s_first_frame = false;
  }
  else
  {
#if TACT_ASYNC_FLUSH
    // worker 放弃重发后置位：此时 prev 领先屏幕，必须整帧重发来重新对齐。
    uint8_t force = 0;
    if (s_async_ready)
    {
      taskENTER_CRITICAL(&s_state_mux);
      force = s_force_full;
      s_force_full = 0;
      taskEXIT_CRITICAL(&s_state_mux);
    }
    if (force)
      dirty = 0xFF;
    else
#endif
      for (int p = 0; p < PAGE_COUNT; p++)
        if (memcmp(s_prev_packed + p * PAGE_BYTES, s_packed + p * PAGE_BYTES, PAGE_BYTES) != 0)
          dirty |= (uint8_t)(1u << p);
  }

  // prev 只能在真正入队/发出后才更新；重发由 worker 用保存的快照独立处理，
  // 不能把旧快照与当前帧混在同一帧里，否则 prev 又会领先于屏幕。
  if (dirty)
  {
    bool queued = false;
#if TACT_ASYNC_FLUSH
    // 背压：队列满就等 worker 释放缓冲，宁可本帧慢一点也绝不丢帧。
    if (s_async_ready)
    {
      if (xSemaphoreTake(s_free_sem, pdMS_TO_TICKS(30)) == pdTRUE)
      {
        for (int i = 0; i < FLUSH_BUFS; i++)
        {
          if (!s_flush[i].in_use)
          {
            s_flush[i].in_use = 1;
            copyDirty(s_flush[i].fb, s_packed, dirty);
            s_flush[i].pages = dirty;
            if (xQueueSend(s_flush_q, &i, 0) == pdTRUE)
            {
              queued = true;
              s_sends++;
            }
            else
            {
              s_flush[i].in_use = 0;
              xSemaphoreGive(s_free_sem);
            }
            break;
          }
        }
      }
    }
    else
#endif
    {
      const uint8_t bad = send_pages(s_packed, dirty);
      queued = (bad == 0);
      s_sends++;
      if (bad)
        i2c_bus_recover(); // 同步降级路径：失败先恢复总线，prev 不更新，下一帧自然重发
    }
    if (queued)
    {
      // 只有成功交给刷屏链路后才认为屏幕已同步。
      copyDirty(s_prev_packed, s_packed, dirty);
    }
    else
    {
#if TACT_ASYNC_FLUSH
      if (s_async_ready)
      {
        // 3 个缓冲都在忙：整帧丢掉。保存快照供 worker 补发，并置 force_full 让
        // 主循环下一帧整帧重发——否则 prev 仍停在丢帧前，内容回退到旧值的页会永久残影。
        s_drop++;
        taskENTER_CRITICAL(&s_state_mux);
        s_resend_pages = 0xFF;
        memcpy(s_resend_fb, s_packed, sizeof(s_resend_fb));
        s_force_full = 1;
        taskEXIT_CRITICAL(&s_state_mux);
      }
      else
#endif
      {
        // 同步发送失败：prev 不更新，下一帧自然会重发这一帧。
      }
    }
  }

  s_frames++;
  if (now - s_heartbeat >= 5000)
  {
    Serial.printf("[TactUI] loop=%lu fps flush=%lu fps send=%luus fail=%lu drop=%lu\r\n",
                  (unsigned long)(s_frames / 5), (unsigned long)(s_sends / 5),
                  (unsigned long)s_send_max_us, (unsigned long)s_i2c_fail,
                  (unsigned long)s_drop);
    s_frames = 0;
    s_sends = 0;
    s_send_max_us = 0;
    s_i2c_fail = 0;
    s_drop = 0;
    s_heartbeat = now;
  }
  // 默认和 LUMEN 一样不人为节流：渲染跑满，背压由刷屏队列负责。
  // 动画按真实 dt 积分，采样越密越平滑，不会因为固定节拍和刷新错拍而顿。
  // 需要省 CPU / 稳定节奏时可在帧首用锁帧节流（见 frameLockWait）。
  vTaskDelay(1);
}