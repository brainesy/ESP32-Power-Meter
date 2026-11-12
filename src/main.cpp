#include <cstring>
#include <ctime>
#include <memory>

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
board::BacklightPolicy g_backlight;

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

void onTick(void*) {
  post(ble::Event::Tick);
  const uint32_t now = nowMs();
  switch (g_button.update(board::buttonPressed(), now)) {
    case board::ButtonLogic::Out::Wake:
      g_backlight.activity(now);
      break;
    case board::ButtonLogic::Out::FactoryReset:
      ESP_LOGW(TAG, "factory reset: clearing pairing and rebooting");
      store::clearSettings();
      esp_restart();
      break;
    default:
      break;
  }
  board::setBacklight(g_backlight.percent(now));
  xSemaphoreTake(g_snapMutex, portMAX_DELAY);
  g_snapshot.backlightDimmed = g_backlight.dimmed(now);
  xSemaphoreGive(g_snapMutex);
}

// Any touch counts as activity (wakes the backlight).
void onTouchPressed(lv_event_t*) { g_backlight.activity(nowMs()); }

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
    publishSnapshot(fsm);
    if (ev->kind == ble::Event::Tick && fsm.state() == ble::LinkState::Live) {
      static uint32_t lastSavedUnix = 0;
      const uint32_t now = unixNow();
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
  ESP_LOGI(TAG, "solix-gauge boot, build %s %s", __DATE__, __TIME__);
  esp_log_level_set("central", ESP_LOG_DEBUG);

  g_snapMutex = xSemaphoreCreateMutex();
  g_settings = store::loadSettings();
  g_epochBase = store::chooseStartEpoch(buildEpoch(), g_settings.lastUnix);
  ESP_LOGI(TAG, "protocol clock: build epoch %lu, saved high-water %lu, using %lu",
           static_cast<unsigned long>(buildEpoch()), static_cast<unsigned long>(g_settings.lastUnix),
           static_cast<unsigned long>(unixNow()));
  ESP_LOGI(TAG, "client uuid %s, bound=%d, addr=%s", g_settings.clientUuid, g_settings.bound,
           g_settings.hasAddr ? solix::toHex(g_settings.addr, 6).c_str() : "none");

  board::boardInit();
  board::displayInit();
  board::touchInit();
  {
    ui::ScreenCallbacks scb;
    scb.onTapRepair = [] { post(ble::Event::UserTapRepair); };
    scb.onAcToggle = [] { post(ble::Event::UserAcToggle); };
    ui::screenCreate(g_gesture, std::move(scb));
    lv_timer_create(uiRenderTimer, timing::UI_TICK_MS, nullptr);
    if (board::lvTouch()) lv_indev_add_event_cb(board::lvTouch(), onTouchPressed, LV_EVENT_PRESSED, nullptr);
  }
  g_backlight.activity(nowMs());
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

  xTaskCreate(linkTask, "link", 8192, nullptr, 5, nullptr);

  const esp_timer_create_args_t targs = {.callback = onTick, .arg = nullptr, .dispatch_method = ESP_TIMER_TASK,
                                         .name = "tick", .skip_unhandled_events = true};
  esp_timer_handle_t tick;
  ESP_ERROR_CHECK(esp_timer_create(&targs, &tick));
  ESP_ERROR_CHECK(esp_timer_start_periodic(tick, timing::LINK_TICK_MS * 1000));
}
