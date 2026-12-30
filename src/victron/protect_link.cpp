#ifndef HOST_TEST
#include "victron/protect_link.hpp"

#if defined(BOARD_ESP32S3)
#include <atomic>
#include <cstring>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "lvgl.h"

#include "victron/protect.hpp"

#if __has_include("secrets.hpp")
#include "secrets.hpp"
#endif
#ifndef VICTRON_BP_ADDR
#define VICTRON_BP_ADDR ""
#endif
#ifndef VICTRON_BP_PIN
#define VICTRON_BP_PIN ""
#endif

// The connection sequence follows victron-lorable-remote by Roel Broersma
// (MIT; see NOTICE.md): pair, find the three characteristics of Victron's
// service, open a session, then read and write registers.
namespace victron {

namespace {
const char* TAG = "protect";

constexpr uint32_t CONNECT_MS = 15000, SECURITY_MS = 15000, GATT_MS = 8000, WRITE_MS = 5000, VALUE_MS = 3000;
constexpr int64_t ATTEMPT_US = 45LL * 1000 * 1000;
constexpr EventBits_t EV_CONNECT = 1, EV_SECURITY = 2, EV_GATT = 4, EV_WRITE = 8, EV_VALUE = 16, EV_DISCONNECT = 32;

// 306b000N-b081-4037-83dc-e59fcc3cdfd0
ble_uuid128_t victronUuid(uint8_t n) {
  ble_uuid128_t u = BLE_UUID128_INIT(0xd0, 0xdf, 0x3c, 0xcc, 0x9f, 0xe5, 0xdc, 0x83, 0x37, 0x40, 0x81, 0xb0, 0x00, 0x00,
                                     0x6b, 0x30);
  u.value[12] = n;
  return u;
}

struct Slot {
  uint16_t def = 0, val = 0, end = 0, cccd = 0;
  bool found = false;
};

// One connection's state. The Bluetooth task fills it in from its callbacks;
// the worker task below drives the sequence and waits on the event group.
struct Session {
  bool connected = false;
  uint16_t conn = BLE_HS_CONN_HANDLE_NONE;
  int connectStatus = 0, securityStatus = 0, gattStatus = 0, writeStatus = 0;
  uint16_t svcStart = 0, svcEnd = 0;
  Slot control, lastData, data;
  uint8_t readValue[32];
  size_t readLength = 0;
  uint8_t message[512];
  size_t messageLength = 0;
  bool overflow = false;
  uint16_t awaited = 0;
  uint8_t value[32];
  size_t valueLength = 0;
  bool valueReady = false;
  protect::Flow flow;
  uint32_t devices = 0, subscribed = 0;
  uint8_t subscribeTarget = 255;
  bool rejected = false;
  int64_t deadlineUs = 0;
};

Session g;
portMUX_TYPE g_lock = portMUX_INITIALIZER_UNLOCKED;
EventGroupHandle_t g_events = nullptr;
TaskHandle_t g_task = nullptr;
std::function<void(bool)> g_holdScan;

ble_addr_t g_peer = {};
uint32_t g_pin = 0;
bool g_configured = false;

// What the screen reads.
std::atomic<bool> g_known{false}, g_on{false}, g_outputOn{false}, g_busy{false}, g_failed{false};
std::atomic<uint32_t> g_finishedMs{0};
std::atomic<int> g_request{0};  // 0 none, 1 query, 2 switch on, 3 switch off

bool expired() { return esp_timer_get_time() >= g.deadlineUs; }

// Waits for an event, but never past the end of the attempt.
bool waitFor(EventBits_t bit, uint32_t ms) {
  const int64_t left = (g.deadlineUs - esp_timer_get_time()) / 1000;
  if (left <= 0) return false;
  if (static_cast<int64_t>(ms) > left) ms = static_cast<uint32_t>(left);
  return (xEventGroupWaitBits(g_events, bit, pdTRUE, pdFALSE, pdMS_TO_TICKS(ms)) & bit) != 0;
}
void clear(EventBits_t bit) { xEventGroupClearBits(g_events, bit); }
void signal(EventBits_t bit) { xEventGroupSetBits(g_events, bit); }

void onNotify(uint16_t handle, struct os_mbuf* om) {
  if (!om) return;
  const uint16_t n = OS_MBUF_PKTLEN(om);
  if (handle == g.control.val) {
    uint8_t c[8];
    if (n && n <= sizeof(c) && os_mbuf_copydata(om, 0, n, c) == 0) {
      portENTER_CRITICAL(&g_lock);
      g.flow.control(c, n);
      if (c[0] == 0xf8) {  // the message under way is abandoned
        g.messageLength = 0;
        g.overflow = false;
      }
      portEXIT_CRITICAL(&g_lock);
      signal(EV_VALUE);
    }
    return;
  }
  if ((handle != g.lastData.val && handle != g.data.val) || n == 0) return;
  static uint8_t chunk[512];  // only ever used on the Bluetooth task
  const bool copied = n <= sizeof(chunk) && os_mbuf_copydata(om, 0, n, chunk) == 0;
  portENTER_CRITICAL(&g_lock);
  g.flow.chunkReceived();
  if (!copied || g.messageLength + n > sizeof(g.message)) {
    g.overflow = true;
  } else if (!g.overflow) {
    memcpy(g.message + g.messageLength, chunk, n);
    g.messageLength += n;
  }
  // A chunk on the "last" characteristic completes the message.
  const bool last = handle == g.lastData.val;
  if (last) {
    if (!g.overflow) {
      protect::sessionFrame(g.message, g.messageLength, &g.devices, &g.subscribed, 0, g.subscribeTarget, g.awaited,
                            &g.rejected);
      if (g.awaited && protect::findValue(g.message, g.messageLength, 0, g.awaited, g.value, sizeof(g.value),
                                          &g.valueLength)) {
        g.valueReady = true;
      }
    }
    g.messageLength = 0;
    g.overflow = false;
  }
  portEXIT_CRITICAL(&g_lock);
  if (last) signal(EV_VALUE);
}

int gapEvent(struct ble_gap_event* ev, void*) {
  switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT:
      g.connectStatus = ev->connect.status;
      if (ev->connect.status == 0) {
        g.connected = true;
        g.conn = ev->connect.conn_handle;
      }
      signal(EV_CONNECT);
      return 0;
    case BLE_GAP_EVENT_DISCONNECT:
      g.connected = false;
      g.connectStatus = g.securityStatus = g.gattStatus = g.writeStatus = ev->disconnect.reason;
      signal(EV_CONNECT | EV_SECURITY | EV_GATT | EV_WRITE | EV_VALUE | EV_DISCONNECT);
      return 0;
    case BLE_GAP_EVENT_ENC_CHANGE:
      g.securityStatus = ev->enc_change.status;
      signal(EV_SECURITY);
      return 0;
    case BLE_GAP_EVENT_PASSKEY_ACTION: {
      struct ble_sm_io io = {};
      io.action = ev->passkey.params.action;
      if (io.action == BLE_SM_IOACT_INPUT) {
        io.passkey = g_pin;
        ble_sm_inject_io(ev->passkey.conn_handle, &io);
      } else if (io.action == BLE_SM_IOACT_NUMCMP) {
        io.numcmp_accept = 0;  // never agree to a number nobody has seen
        ble_sm_inject_io(ev->passkey.conn_handle, &io);
      }
      return 0;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
      // The device has forgotten us: drop our half of the pairing and pair again.
      struct ble_gap_conn_desc d;
      if (ble_gap_conn_find(ev->repeat_pairing.conn_handle, &d) == 0) ble_store_util_delete_peer(&d.peer_id_addr);
      return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    case BLE_GAP_EVENT_NOTIFY_RX:
      if (ev->notify_rx.conn_handle == g.conn) onNotify(ev->notify_rx.attr_handle, ev->notify_rx.om);
      return 0;
    default:
      return 0;
  }
}

bool authenticated() {
  struct ble_gap_conn_desc d;
  return g.connected && ble_gap_conn_find(g.conn, &d) == 0 && d.sec_state.encrypted && d.sec_state.authenticated;
}

void hangUp() {
  if (!g.connected) return;
  clear(EV_DISCONNECT);
  if (ble_gap_terminate(g.conn, BLE_ERR_REM_USER_CONN_TERM) == 0) {
    xEventGroupWaitBits(g_events, EV_DISCONNECT, pdTRUE, pdFALSE, pdMS_TO_TICKS(3000));
  }
}

int onGattDone(int status) {
  g.gattStatus = status == BLE_HS_EDONE ? 0 : status;
  signal(EV_GATT);
  return 0;
}

int onService(uint16_t, const struct ble_gatt_error* err, const struct ble_gatt_svc* svc, void*) {
  if (err->status == 0 && svc) {
    g.svcStart = svc->start_handle;
    g.svcEnd = svc->end_handle;
    return 0;
  }
  return onGattDone(err->status);
}

void closeSlot(Slot& s, uint16_t nextDef) {
  if (s.found && s.end == 0 && nextDef > s.def) s.end = static_cast<uint16_t>(nextDef - 1);
}

int onCharacteristic(uint16_t, const struct ble_gatt_error* err, const struct ble_gatt_chr* chr, void*) {
  if (err->status == 0 && chr) {
    closeSlot(g.control, chr->def_handle);
    closeSlot(g.lastData, chr->def_handle);
    closeSlot(g.data, chr->def_handle);
    Slot* slot = nullptr;
    const ble_uuid128_t c2 = victronUuid(2), c3 = victronUuid(3), c4 = victronUuid(4);
    if (ble_uuid_cmp(&chr->uuid.u, &c2.u) == 0) slot = &g.control;
    else if (ble_uuid_cmp(&chr->uuid.u, &c3.u) == 0) slot = &g.lastData;
    else if (ble_uuid_cmp(&chr->uuid.u, &c4.u) == 0) slot = &g.data;
    if (slot) {
      slot->def = chr->def_handle;
      slot->val = chr->val_handle;
      slot->found = (chr->properties & BLE_GATT_CHR_PROP_WRITE_NO_RSP) && (chr->properties & BLE_GATT_CHR_PROP_NOTIFY);
    }
    return 0;
  }
  for (Slot* s : {&g.control, &g.lastData, &g.data})
    if (s->found && s->end == 0) s->end = g.svcEnd;
  return onGattDone(err->status);
}

int onDescriptor(uint16_t, const struct ble_gatt_error* err, uint16_t chrVal, const struct ble_gatt_dsc* dsc, void* arg) {
  Slot* slot = static_cast<Slot*>(arg);
  if (err->status == 0 && dsc) {
    if (ble_uuid_u16(&dsc->uuid.u) == BLE_GATT_DSC_CLT_CFG_UUID16 && chrVal == slot->val) slot->cccd = dsc->handle;
    return 0;
  }
  return onGattDone(err->status);
}

int onMtu(uint16_t, const struct ble_gatt_error* err, uint16_t, void*) {
  // A refusal leaves the default size, which is enough.
  g.gattStatus = err->status == BLE_HS_ATT_ERR(BLE_ATT_ERR_REQ_NOT_SUPPORTED) ? 0 : err->status;
  signal(EV_GATT);
  return 0;
}

int onWrite(uint16_t, const struct ble_gatt_error* err, struct ble_gatt_attr*, void*) {
  g.writeStatus = err->status;
  signal(EV_WRITE);
  return 0;
}

int onRead(uint16_t, const struct ble_gatt_error* err, struct ble_gatt_attr* attr, void*) {
  g.gattStatus = err->status;
  g.readLength = 0;
  if (err->status == 0 && attr && attr->om) {
    const size_t n = OS_MBUF_PKTLEN(attr->om);
    if (n <= sizeof(g.readValue) && os_mbuf_copydata(attr->om, 0, n, g.readValue) == 0) g.readLength = n;
    else g.gattStatus = BLE_HS_EBADDATA;
  }
  signal(EV_GATT);
  return 0;
}

bool gattStep(int rc, uint32_t ms = GATT_MS) { return rc == 0 && waitFor(EV_GATT, ms) && g.gattStatus == 0 && g.connected; }

bool discover() {
  g.svcStart = g.svcEnd = 0;
  g.control = g.lastData = g.data = Slot{};
  const ble_uuid128_t svc = victronUuid(1);
  clear(EV_GATT);
  if (!gattStep(ble_gattc_disc_svc_by_uuid(g.conn, &svc.u, onService, nullptr)) || !g.svcStart) return false;
  clear(EV_GATT);
  if (!gattStep(ble_gattc_disc_all_chrs(g.conn, g.svcStart, g.svcEnd, onCharacteristic, nullptr))) return false;
  if (!g.control.found || !g.lastData.found || !g.data.found) return false;
  for (Slot* s : {&g.control, &g.lastData, &g.data}) {
    if (s->end <= s->val) return false;
    clear(EV_GATT);
    if (!gattStep(ble_gattc_disc_all_dscs(g.conn, s->val, s->end, onDescriptor, s)) || !s->cccd) return false;
  }
  return true;
}

bool writeAttribute(uint16_t handle, const uint8_t* bytes, size_t n) {
  if (!g.connected || !handle) return false;
  clear(EV_WRITE);
  g.writeStatus = BLE_HS_EUNKNOWN;
  if (ble_gattc_write_flat(g.conn, handle, bytes, static_cast<uint16_t>(n), onWrite, nullptr) != 0) return false;
  return waitFor(EV_WRITE, WRITE_MS) && g.writeStatus == 0 && g.connected;
}

// Hands back credits for the chunks received, once enough are owed.
bool returnCredits() {
  if (!g.connected || expired()) return false;
  portENTER_CRITICAL(&g_lock);
  const bool dead = g.flow.failed || g.rejected;
  const uint8_t owed = g.flow.creditsToReturn();
  portEXIT_CRITICAL(&g_lock);
  if (dead) return false;
  if (owed) {
    const uint8_t credits[] = {0xf9, owed};
    if (ble_gattc_write_no_rsp_flat(g.conn, g.control.val, credits, sizeof(credits)) != 0) return false;
  }
  return true;
}

// Sends one chunk. Data chunks cost a credit and wait for one if need be.
bool send(uint16_t handle, const uint8_t* data, size_t n) {
  if (!handle || n == 0 || n > 20 || !returnCredits()) return false;
  if (handle != g.control.val) {
    const int64_t until = esp_timer_get_time() + static_cast<int64_t>(WRITE_MS) * 1000;
    for (;;) {
      portENTER_CRITICAL(&g_lock);
      const bool ready = g.flow.takeTx();
      portEXIT_CRITICAL(&g_lock);
      if (ready) break;
      if (!returnCredits() || esp_timer_get_time() >= until) return false;
      vTaskDelay(pdMS_TO_TICKS(10));
    }
  }
  return ble_gattc_write_no_rsp_flat(g.conn, handle, data, static_cast<uint16_t>(n)) == 0;
}

enum class Await { Value, Devices, Subscribed };
bool waitSession(Await what, uint32_t mask) {
  const int64_t until = esp_timer_get_time() + static_cast<int64_t>(VALUE_MS) * 1000;
  while (esp_timer_get_time() < until) {
    if (!returnCredits()) return false;
    portENTER_CRITICAL(&g_lock);
    const bool ready = what == Await::Value     ? g.valueReady
                       : what == Await::Devices ? (g.devices & mask) == mask
                                                : (g.subscribed & mask) == mask;
    portEXIT_CRITICAL(&g_lock);
    if (ready) return true;
    waitFor(EV_VALUE, 50);
  }
  return false;
}

bool openSession() {
  const uint8_t init1[] = {0xfa, 0x80, 0xff}, init2[] = {0xf9, 0x80}, devices[] = {1}, subscribe[] = {3, 0};
  if (!send(g.control.val, init1, sizeof(init1)) || !send(g.control.val, init2, sizeof(init2))) return false;
  if (!send(g.lastData.val, devices, sizeof(devices)) || !waitSession(Await::Devices, 1)) return false;
  portENTER_CRITICAL(&g_lock);
  g.subscribeTarget = 0;
  portEXIT_CRITICAL(&g_lock);
  const bool ok = send(g.lastData.val, subscribe, sizeof(subscribe)) && waitSession(Await::Subscribed, 1);
  portENTER_CRITICAL(&g_lock);
  g.subscribeTarget = 255;
  portEXIT_CRITICAL(&g_lock);
  return ok;
}

bool readRegister(uint16_t reg, uint8_t* out, size_t size) {
  uint8_t frame[8];
  const size_t n = protect::getFrame(reg, frame);
  clear(EV_VALUE);
  portENTER_CRITICAL(&g_lock);
  g.awaited = reg;
  g.valueReady = false;
  g.valueLength = 0;
  g.rejected = false;
  portEXIT_CRITICAL(&g_lock);
  const bool replied = send(g.lastData.val, frame, n) && waitSession(Await::Value, 0);
  portENTER_CRITICAL(&g_lock);
  const bool ok = replied && g.valueReady && g.valueLength == size;
  if (ok) memcpy(out, g.value, size);
  g.awaited = 0;
  portEXIT_CRITICAL(&g_lock);
  return ok && g.connected;
}

// One whole attempt: connect, pair, open a session, read, maybe switch.
// `want` is 0 to only read, else MODE_ON or MODE_OFF. Returns a short reason
// on failure, null on success.
const char* attempt(uint8_t want) {
  g = Session{};
  g.deadlineUs = esp_timer_get_time() + ATTEMPT_US;
  xEventGroupClearBits(g_events, 0xff);

  uint8_t ownType = BLE_OWN_ADDR_PUBLIC;
  if (ble_hs_id_infer_auto(0, &ownType) != 0) return "no address";
  // The other link may be in the middle of its own connection: wait for it.
  int rc = BLE_HS_EUNKNOWN;
  for (int i = 0; i < 20 && !expired(); ++i) {
    rc = ble_gap_connect(ownType, &g_peer, CONNECT_MS, nullptr, gapEvent, nullptr);
    if (rc != BLE_HS_EALREADY && rc != BLE_HS_EBUSY) break;
    vTaskDelay(pdMS_TO_TICKS(500));
  }
  if (rc != 0) {
    ESP_LOGW(TAG, "connect could not start, rc=%d", rc);
    return "connect";
  }
  if (!waitFor(EV_CONNECT, CONNECT_MS + 1000) || g.connectStatus != 0 || !g.connected) {
    if (!g.connected) ble_gap_conn_cancel();
    ESP_LOGW(TAG, "connect failed, status=%d", g.connectStatus);
    return "connect";
  }

  if (!authenticated()) {
    clear(EV_SECURITY);
    g.securityStatus = BLE_HS_EUNKNOWN;
    rc = ble_gap_security_initiate(g.conn);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
      ESP_LOGW(TAG, "security could not start, rc=%d", rc);
      return "pairing";
    }
    if (!authenticated()) waitFor(EV_SECURITY, SECURITY_MS);
  }
  if (!authenticated()) {
    ESP_LOGW(TAG, "pairing failed, status=%d (is the PIN right?)", g.securityStatus);
    // A stale pairing on our side would fail every time: forget it.
    ble_store_util_delete_peer(&g_peer);
    return "pairing";
  }

  clear(EV_GATT);
  g.gattStatus = BLE_HS_EUNKNOWN;
  if (!gattStep(ble_gattc_exchange_mtu(g.conn, onMtu, nullptr))) return "mtu";
  if (!discover()) return "service";

  clear(EV_GATT);
  g.gattStatus = BLE_HS_EUNKNOWN;
  if (!gattStep(ble_gattc_read(g.conn, g.control.val, onRead, nullptr))) return "info";
  portENTER_CRITICAL(&g_lock);
  const bool infoOk = g.flow.init(g.readValue, g.readLength);
  portEXIT_CRITICAL(&g_lock);
  if (!infoOk) return "info";

  const uint8_t enable[] = {0x01, 0x00};
  if (!writeAttribute(g.control.cccd, enable, 2) || !writeAttribute(g.lastData.cccd, enable, 2) ||
      !writeAttribute(g.data.cccd, enable, 2)) {
    return "notify";
  }
  if (!openSession()) return "session";

  uint8_t product[4] = {}, mode = 0xff, output = 0xff;
  if (!readRegister(protect::REG_PRODUCT, product, 4)) return "product";
  const unsigned id = product[1] | (product[2] << 8);
  // Only ever write to something that says it is a Smart BatteryProtect
  // (0xA3Bx) and whose switch reads as plainly on or off.
  if (product[0] != 0 || (id & 0xFFF0) != 0xA3B0) {
    ESP_LOGW(TAG, "not a Smart BatteryProtect: product 0x%04x", id);
    return "product";
  }
  if (!readRegister(protect::REG_MODE, &mode, 1) || (mode != protect::MODE_ON && mode != protect::MODE_OFF)) {
    ESP_LOGW(TAG, "unexpected mode 0x%02x", mode);
    return "mode";
  }
  if (!readRegister(protect::REG_OUTPUT, &output, 1)) return "output";
  ESP_LOGI(TAG, "product 0x%04x, switch %s, output %u", id, mode == protect::MODE_ON ? "on" : "off", output);

  if (want && want != mode) {
    uint8_t frame[8];
    const size_t n = protect::setModeFrame(want, frame);
    if (!send(g.lastData.val, frame, n)) return "write";
    vTaskDelay(pdMS_TO_TICKS(300));
    if (!readRegister(protect::REG_MODE, &mode, 1)) return "readback";
    if (mode != want) {
      ESP_LOGW(TAG, "the switch did not change: still 0x%02x", mode);
      return "readback";
    }
    // The output follows within a moment, unless the device is holding it
    // off for its own reasons (a flat battery, say).
    const uint8_t expected = mode == protect::MODE_ON ? 1 : 0;
    for (int i = 0; i < 5; ++i) {
      if (!readRegister(protect::REG_OUTPUT, &output, 1)) break;
      if (output == expected) break;
      vTaskDelay(pdMS_TO_TICKS(1000));
    }
    ESP_LOGI(TAG, "switched %s, output %u", mode == protect::MODE_ON ? "on" : "off", output);
  }
  g_on.store(mode == protect::MODE_ON);
  g_outputOn.store(output == 1);
  g_known.store(true);
  return nullptr;
}

void worker(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    const int request = g_request.exchange(0);
    if (!request) continue;
    const uint8_t want = request == 2 ? protect::MODE_ON : request == 3 ? protect::MODE_OFF : 0;
    if (g_holdScan) g_holdScan(true);
    // Pairing with the BatteryProtect means typing its PIN, which the link
    // to the phone must not ask for: switch that on only for this connection.
    const uint8_t ioCap = ble_hs_cfg.sm_io_cap;
    const unsigned mitm = ble_hs_cfg.sm_mitm;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_KEYBOARD_ONLY;
    ble_hs_cfg.sm_mitm = 1;
    const char* why = nullptr;
    for (int i = 0; i < 2; ++i) {
      const int64_t started = esp_timer_get_time();
      why = attempt(want);
      hangUp();
      if (!why) {
        ESP_LOGI(TAG, "done in %lld ms", (esp_timer_get_time() - started) / 1000);
        break;
      }
      ESP_LOGW(TAG, "attempt %d failed at: %s", i + 1, why);
      vTaskDelay(pdMS_TO_TICKS(500));
    }
    ble_hs_cfg.sm_io_cap = ioCap;
    ble_hs_cfg.sm_mitm = mitm;
    if (g_holdScan) g_holdScan(false);
    g_failed.store(why != nullptr);
    uint32_t now = lv_tick_get();
    g_finishedMs.store(now ? now : 1);
    g_busy.store(false);
  }
}

int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

void start(int request) {
  if (!g_configured || !g_task) return;
  bool idle = false;
  if (!g_busy.compare_exchange_strong(idle, true)) return;
  g_failed.store(false);
  g_request.store(request);
  xTaskNotifyGive(g_task);
}
}  // namespace

void protectInit(std::function<void(bool)> holdScan) {
  g_holdScan = std::move(holdScan);
  // "aa:bb:cc:dd:ee:ff" and six digits.
  const char* addr = VICTRON_BP_ADDR;
  const char* pin = VICTRON_BP_PIN;
  bool ok = strlen(addr) == 17 && strlen(pin) == 6;
  for (int i = 0; ok && i < 6; ++i) {
    const int hi = hexDigit(addr[3 * i]), lo = hexDigit(addr[3 * i + 1]);
    if (hi < 0 || lo < 0 || (i < 5 && addr[3 * i + 2] != ':')) ok = false;
    else g_peer.val[5 - i] = static_cast<uint8_t>((hi << 4) | lo);
  }
  g_pin = 0;
  for (int i = 0; ok && i < 6; ++i) {
    if (pin[i] < '0' || pin[i] > '9') ok = false;
    else g_pin = g_pin * 10 + static_cast<uint32_t>(pin[i] - '0');
  }
  g_peer.type = BLE_ADDR_RANDOM;  // Victron devices use a fixed random address
  g_configured = ok;
  ESP_LOGI(TAG, "BatteryProtect address and PIN: %s", ok ? "built in" : "none (see src/secrets.example.hpp)");
  if (!ok) return;
  g_events = xEventGroupCreate();
  xTaskCreate(worker, "protect", 6144, nullptr, 4, &g_task);
}

ProtectStatus protectStatus() {
  ProtectStatus s;
  s.configured = g_configured;
  s.known = g_known.load();
  s.on = g_on.load();
  s.outputOn = g_outputOn.load();
  s.busy = g_busy.load();
  s.failed = g_failed.load();
  s.finishedMs = g_finishedMs.load();
  return s;
}

void protectQuery() { start(1); }
void protectSet(bool on) { start(on ? 2 : 3); }

}  // namespace victron

#else
namespace victron {
void protectInit(std::function<void(bool)>) {}
ProtectStatus protectStatus() { return {}; }
void protectQuery() {}
void protectSet(bool) {}
}  // namespace victron
#endif
#endif
