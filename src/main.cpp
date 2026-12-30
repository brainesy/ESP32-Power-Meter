#include <cstring>
#include <ctime>
#include <memory>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "ble/central.hpp"
#include "board/board.hpp"
#include "board/button_logic.hpp"
#include "board/display.hpp"
#include "board/power.hpp"
#include "board/touch.hpp"
#include "ble/link_fsm.hpp"
#include "config.hpp"
#include "solix/bytes.hpp"
#include "solix/crypto_mbedtls.hpp"
#include "store/epoch.hpp"
#include "store/settings.hpp"
#include "ui/ac_gesture.hpp"
#include "ui/model.hpp"
#include "ui/screen.hpp"
#include "victron/protect_link.hpp"
#include "victron/shunt_link.hpp"

#include "freertos/semphr.h"

static const char* TAG = "main";

namespace {

// ---- time source: build time + uptime (no RTC/NTP on this device) ----------
uint32_t buildEpoch() {
  static const char* months = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char mon[4] = {};
  int day = 0, year = 0, hh = 0, mm = 0, ss = 0;
  sscanf(__DATE__, "%3s %d %d", mon, &day, &year);
  sscanf(__TIME__, "%d:%d:%d", &hh, &mm, &ss);
  int m = (strstr(months, mon) - months) / 3 + 1;  // 1..12
  // days from civil (Howard Hinnant)
  int y = year - (m <= 2);
  int era = y / 400;
  int yoe = y - era * 400;
  int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  long days = era * 146097L + doe - 719468L;
  // __DATE__/__TIME__ are local time on the build machine; convert to UTC.
#ifndef BUILD_UTC_OFFSET_S
#define BUILD_UTC_OFFSET_S 0
#endif
  return static_cast<uint32_t>(days * 86400L + hh * 3600 + mm * 60 + ss - (BUILD_UTC_OFFSET_S));
}

uint32_t g_epochBase = 0;  // set after settings load; see store::chooseStartEpoch

uint32_t unixNow() { return g_epochBase + static_cast<uint32_t>(esp_timer_get_time() / 1000000); }

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

// ---- link task ---------------------------------------------------------------
QueueHandle_t g_events;
ble::Central g_central;
store::Settings g_settings;
uint8_t g_foundAddr[6];
uint8_t g_foundType = 0;
bool g_haveFound = false;

SemaphoreHandle_t g_snapMutex;
ui::Snapshot g_snapshot;
ui::AcGesture g_gesture;
board::ButtonLogic g_button;
board::SleepPolicy g_sleep;
// The Sleep switch on the settings panel. Written by the UI task, read by the tick.
volatile bool g_sleepEnabled = true;

// ---- sleep / wake ------------------------------------------------------------
// One task owns every transition so the screen, the tick rate and the link's
// low-power mode always change together.
TaskHandle_t g_powerTask = nullptr;
esp_timer_handle_t g_tickTimer = nullptr;
volatile bool g_asleep = false;
volatile uint32_t g_wakeGraceUntilMs = 0;
constexpr uint32_t NOTIFY_SLEEP = 1, NOTIFY_WAKE = 2;

void publishSnapshot(const ble::LinkFsm& fsm) {
  xSemaphoreTake(g_snapMutex, portMAX_DELAY);
  g_snapshot.link = fsm.state();
  g_snapshot.acCmd = fsm.acState();
  g_snapshot.t = fsm.telemetry();
  xSemaphoreGive(g_snapMutex);
}

void uiRenderTimer(lv_timer_t*) {
  xSemaphoreTake(g_snapMutex, portMAX_DELAY);
  ui::Snapshot snap = g_snapshot;
  xSemaphoreGive(g_snapMutex);
  ui::screenRender(snap, g_gesture, lv_tick_get());
}

void post(ble::Event::Kind kind, solix::Bytes data = {}) {
  auto* e = new ble::Event;
  e->kind = kind;
  e->data = std::move(data);
  e->nowMs = nowMs();
  if (xQueueSend(g_events, &e, 0) != pdTRUE) delete e;
}

void postLowPower(bool on) {
  auto* e = new ble::Event;
  e->kind = ble::Event::LowPower;
  e->flag = on;
  e->nowMs = nowMs();
  if (xQueueSend(g_events, &e, pdMS_TO_TICKS(100)) != pdTRUE) delete e;
}

void setIgnoreTouches(bool on) {
  xSemaphoreTake(g_snapMutex, portMAX_DELAY);
  g_snapshot.backlightDimmed = on;
  xSemaphoreGive(g_snapMutex);
}

void uiRenderTimer(lv_timer_t*);

// Called from the touch / button wake interrupt.
void IRAM_ATTR onWakeIsr() {
  BaseType_t woken = pdFALSE;
  if (g_powerTask) xTaskNotifyFromISR(g_powerTask, NOTIFY_WAKE, eSetBits, &woken);
  if (woken) portYIELD_FROM_ISR();
}

void powerTask(void*) {
  store::SleepStats stats;  // this power-up only; saved on each wake, logged at the next boot
  uint32_t sleepStartMs = 0, sleepStartChipUs = 0;
  for (;;) {
    uint32_t bits = 0;
    xTaskNotifyWait(0, UINT32_MAX, &bits, portMAX_DELAY);
    if ((bits & NOTIFY_WAKE) && g_asleep) {
      board::allowLightSleep(false);
      const uint32_t now = nowMs();
      g_wakeGraceUntilMs = now + timing::WAKE_TOUCH_GRACE_MS;
      g_sleep.activity(now);
      g_asleep = false;
      esp_timer_restart(g_tickTimer, timing::LINK_TICK_MS * 1000);
      postLowPower(false);
      board::displaySleep(false);
      const int src = board::consumeWakeSource();
      const uint32_t offMs = now - sleepStartMs;
      const uint32_t chipMs = (board::chipSleptUs() - sleepStartChipUs) / 1000;
      ESP_LOGI(TAG, "awake (%s): screen off %lu.%lu s, chip in light sleep %lu.%lu s",
               src == 1 ? "touch interrupt" : src == 2 ? "button interrupt" : "input poll",
               static_cast<unsigned long>(offMs / 1000), static_cast<unsigned long>(offMs % 1000 / 100),
               static_cast<unsigned long>(chipMs / 1000), static_cast<unsigned long>(chipMs % 1000 / 100));
      stats.screenOffS += offMs / 1000;
      stats.chipSleptS += chipMs / 1000;
      stats.wakes += 1;
      store::saveSleepStats(stats);
    } else if ((bits & NOTIFY_SLEEP) && !g_asleep) {
      ESP_LOGI(TAG, "sleeping (no interaction for %lu s)", static_cast<unsigned long>(timing::SLEEP_AFTER_MS / 1000));
      // Render one frame that knows the screen is off, so the touch that
      // wakes it is not also taken as a tap on the AC pill.
      setIgnoreTouches(true);
      board::lvglLock();
      uiRenderTimer(nullptr);
      board::lvglUnlock();
      board::displaySleep(true);
      postLowPower(true);
      esp_timer_restart(g_tickTimer, timing::SLEEP_POLL_INPUT_MS * 1000);
      sleepStartMs = nowMs();
      sleepStartChipUs = board::chipSleptUs();
      g_asleep = true;
      board::allowLightSleep(true);
    }
  }
}

void onTick(void*) {
  const uint32_t now = nowMs();
  if (g_asleep) {
    // Poll the inputs directly as well as relying on their interrupts.
    static uint32_t n = 0;
    if (++n % timing::SLEEP_LINK_TICK_EVERY == 0) post(ble::Event::Tick);
    if (board::consumeMissedWake() || board::buttonPressed() || board::touchPressedNow())
      xTaskNotify(g_powerTask, NOTIFY_WAKE, eSetBits);
    return;
  }
  post(ble::Event::Tick);
  switch (g_button.update(board::buttonPressed(), now)) {
    case board::ButtonLogic::Out::Wake:
      g_sleep.activity(now);
      break;
    case board::ButtonLogic::Out::FactoryReset:
      ESP_LOGW(TAG, "factory reset: clearing pairing and rebooting");
      store::clearSettings();
      esp_restart();
      break;
    default:
      break;
  }
  // Right after a wake, keep ignoring touches briefly (the waking tap).
  if (static_cast<int32_t>(now - g_wakeGraceUntilMs) >= 0) setIgnoreTouches(false);

  // Stay awake while the screen is asking for something.
  xSemaphoreTake(g_snapMutex, portMAX_DELAY);
  const ble::LinkState link = g_snapshot.link;
  xSemaphoreGive(g_snapMutex);
  bool inhibit = link == ble::LinkState::BindPrompt || g_gesture.state() != ui::AcUi::Idle || !g_sleepEnabled ||
                 ui::screenKeepsAwake();  // the clock screen is showing
#if STAY_AWAKE_ON_USB_HOST
  inhibit = inhibit || board::usbHostConnected();
#endif
  if (g_sleep.shouldSleep(now, inhibit)) xTaskNotify(g_powerTask, NOTIFY_SLEEP, eSetBits);
}

// Any touch counts as activity.
void onTouchPressed(lv_event_t*) { g_sleep.activity(nowMs()); }

void logTelemetry(const solix::Telemetry& t) {
  ESP_LOGI(TAG, "soc=%d%% chg=%d in=%dW out=%dW ac=%d tleft=%d(0.1h) temp=%dC", t.soc ? *t.soc : -1,
           static_cast<int>(t.charging), t.inputW() ? *t.inputW() : -1, t.outputW() ? *t.outputW() : -1,
           t.acOutputOn ? *t.acOutputOn : -1, t.timeRemainingTenths ? *t.timeRemainingTenths : -1,
           t.temperatureC ? *t.temperatureC : -99);
}

void linkTask(void*) {
  solix::MbedtlsCrypto crypto;
  solix::cryptoSelftest(crypto);
  ble::LinkFsm fsm(crypto, g_settings.clientUuid, ble::LinkInputs{g_settings.bound}, unixNow);

  solix::Telemetry lastLogged;
  bool loggedOnce = false;
  ble::Event* e = nullptr;
  while (xQueueReceive(g_events, &e, portMAX_DELAY) == pdTRUE) {
    std::unique_ptr<ble::Event> ev(e);
    for (const ble::Action& a : fsm.handle(*ev)) {
      switch (a.kind) {
        case ble::Action::StartScan: g_central.startScan(); break;
        case ble::Action::StopScan: g_central.stopScan(); break;
        case ble::Action::Connect:
          if (g_haveFound) g_central.connect(g_foundAddr, g_foundType);
          break;
        case ble::Action::Disconnect: g_central.disconnect(); break;
        case ble::Action::Write: g_central.write(a.data); break;
        case ble::Action::SaveBound:
          g_settings.bound = true;
          g_settings.lastUnix = unixNow();
          if (g_haveFound) {
            g_settings.hasAddr = true;
            memcpy(g_settings.addr, g_foundAddr, 6);
            g_settings.addrType = g_foundType;
          }
          store::saveSettings(g_settings);
          ESP_LOGI(TAG, "bind saved");
          break;
        case ble::Action::ClearBound:
          g_settings.bound = false;
          store::saveSettings(g_settings);
          break;
        case ble::Action::Log: ESP_LOGI(TAG, "%s", a.text.c_str()); break;
      }
    }
    if (ev->kind == ble::Event::LowPower) g_central.setLowPower(ev->flag);
    // A link that comes up while asleep negotiates at full speed, then drops
    // to the slow interval once it is live.
    static ble::LinkState prevState = ble::LinkState::Boot;
    if (fsm.state() != prevState) {
      prevState = fsm.state();
      if (prevState == ble::LinkState::Live && fsm.lowPower()) g_central.setLowPower(true);
    }
    publishSnapshot(fsm);
    if (ev->kind == ble::Event::Tick && fsm.state() == ble::LinkState::Live) {
      // Not on the first tick: a flash write just as the gauge appears makes
      // the larger screen stutter.
      static uint32_t lastSavedUnix = 0;
      const uint32_t now = unixNow();
      if (lastSavedUnix == 0) lastSavedUnix = now;
      if (now - lastSavedUnix >= 300) {  // every 5 minutes while live
        lastSavedUnix = now;
        g_settings.lastUnix = now;
        store::saveSettings(g_settings);
      }
    }
    if (ev->kind == ble::Event::Packet && fsm.telemetry()) {
      const auto& t = *fsm.telemetry();
      bool changed = !loggedOnce || t.soc != lastLogged.soc || t.inputW() != lastLogged.inputW() ||
                     t.outputW() != lastLogged.outputW() || t.acOutputOn != lastLogged.acOutputOn ||
                     t.timeRemainingTenths != lastLogged.timeRemainingTenths;
      if (changed) {
        logTelemetry(t);
        lastLogged = t;
        loggedOnce = true;
      }
    }
  }
}

}  // namespace

extern "C" void app_main() {
  board::backlightOffEarly();
  ESP_LOGI(TAG, "solix-gauge boot, build %s %s", __DATE__, __TIME__);
  // NimBLE logs every GATT write at info level; at 115200 baud that keeps the
  // chip awake for milliseconds per line.
  esp_log_level_set("NimBLE", ESP_LOG_WARN);
#if LOG_BLE_PACKETS
  esp_log_level_set("central", ESP_LOG_DEBUG);
#endif

  g_snapMutex = xSemaphoreCreateMutex();
  g_settings = store::loadSettings();
  g_epochBase = store::chooseStartEpoch(buildEpoch(), g_settings.lastUnix);
  ESP_LOGI(TAG, "protocol clock: build epoch %lu, saved high-water %lu, using %lu",
           static_cast<unsigned long>(buildEpoch()), static_cast<unsigned long>(g_settings.lastUnix),
           static_cast<unsigned long>(unixNow()));
  ESP_LOGI(TAG, "client uuid %s, bound=%d, addr=%s", g_settings.clientUuid, g_settings.bound,
           g_settings.hasAddr ? solix::toHex(g_settings.addr, 6).c_str() : "none");

  {
    const store::SleepStats prev = store::loadSleepStats();
    // Not cleared here: plugging into a computer boots the gauge once and opening the
    // serial port resets it again, so a clear at boot would wipe the totals before anyone
    // could read them. They are overwritten by the first wake of the next run that sleeps.
    ESP_LOGI(TAG, "last run that slept: %lu wakes, screen off %lu s, chip in light sleep %lu s",
             static_cast<unsigned long>(prev.wakes), static_cast<unsigned long>(prev.screenOffS),
             static_cast<unsigned long>(prev.chipSleptS));
  }

  g_sleepEnabled = store::loadSleepEnabled();
  ESP_LOGI(TAG, "setting: sleep %s", g_sleepEnabled ? "on" : "off");

  board::boardInit();
  board::displayInit();
  board::touchInit();
  // Before the screen is built: it shows a switch only when one is set up.
  victron::protectInit([](bool hold) { g_central.holdScan(hold); });
  {
    ui::ScreenCallbacks scb;
    scb.onTapRepair = [] { post(ble::Event::UserTapRepair); };
    scb.onAcToggle = [] { post(ble::Event::UserAcToggle); };
    scb.onSleepSetting = [](bool enabled) {
      g_sleepEnabled = enabled;
      store::saveSleepEnabled(enabled);
      ESP_LOGI(TAG, "setting: sleep %s", enabled ? "on" : "off");
    };
    scb.onClockNight = [](bool night) {
      store::saveClockNight(night);
      ESP_LOGI(TAG, "setting: clock %s mode", night ? "night" : "day");
    };
    ui::screenCreate(g_gesture, std::move(scb), g_sleepEnabled, store::loadClockNight());
    lv_timer_create(uiRenderTimer, timing::UI_TICK_MS, nullptr);
    if (board::lvTouch()) lv_indev_add_event_cb(board::lvTouch(), onTouchPressed, LV_EVENT_PRESSED, nullptr);
  }
  uiRenderTimer(nullptr);  // so the first frame shown is the connecting screen, not empty gauges
  board::displayStart();
  g_sleep.activity(nowMs());
  xTaskCreate(board::uiTask, "ui", 6144, nullptr, 4, nullptr);

  g_events = xQueueCreate(16, sizeof(ble::Event*));

  ble::CentralCallbacks cb;
  cb.onFound = [](const uint8_t addr[6], uint8_t type, const std::string&) {
    if (g_settings.hasAddr && memcmp(addr, g_settings.addr, 6) != 0) {
      ESP_LOGI(TAG, "ignoring other SOLIX device (saved address differs)");
      return;
    }
    memcpy(g_foundAddr, addr, 6);
    g_foundType = type;
    g_haveFound = true;
    post(ble::Event::ScanFound);
  };
  cb.onConnected = [] { post(ble::Event::Connected); };
  cb.onDisconnected = [] { post(ble::Event::Disconnected); };
  cb.onNotify = [](const solix::Bytes& b) { post(ble::Event::Packet, b); };
  g_central.init(std::move(cb));
#ifdef BOARD_ESP32S3
  // The boards with room for the SmartShunt screen listen for its broadcasts.
  victron::shuntInit();
  g_central.setBackgroundScan(true);
#endif

  xTaskCreate(linkTask, "link", 8192, nullptr, 5, nullptr);

  const esp_timer_create_args_t targs = {.callback = onTick, .arg = nullptr, .dispatch_method = ESP_TIMER_TASK,
                                         .name = "tick", .skip_unhandled_events = true};
  xTaskCreate(powerTask, "power", 4096, nullptr, 6, &g_powerTask);
  board::powerInit(onWakeIsr);
  ESP_ERROR_CHECK(esp_timer_create(&targs, &g_tickTimer));
  ESP_ERROR_CHECK(esp_timer_start_periodic(g_tickTimer, timing::LINK_TICK_MS * 1000));
}
