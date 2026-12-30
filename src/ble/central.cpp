#ifndef HOST_TEST
#include "ble/central.hpp"

#include <cctype>
#include <cstring>

#include "esp_log.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_hs_adv.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "os/os_mbuf.h"

#include "ble/phone_time.hpp"
#include "config.hpp"
#include "esp_timer.h"
#include "victron/shunt_link.hpp"

namespace ble {

static const char* TAG = "central";

namespace {
constexpr uint16_t SOLIX_SERVICE_UUID16 = 0xff09;
// 8c850002-0302-41c5-b46e-cf057c562025 (commands) and ...0003... (telemetry notify)
const ble_uuid128_t UUID_COMMAND = BLE_UUID128_INIT(0x25, 0x20, 0x56, 0x7c, 0x05, 0xcf, 0x6e, 0xb4, 0xc5, 0x41,
                                                    0x02, 0x03, 0x02, 0x00, 0x85, 0x8c);
const ble_uuid128_t UUID_TELEMETRY = BLE_UUID128_INIT(0x25, 0x20, 0x56, 0x7c, 0x05, 0xcf, 0x6e, 0xb4, 0xc5, 0x41,
                                                      0x02, 0x03, 0x03, 0x00, 0x85, 0x8c);
const ble_uuid16_t UUID_CCCD = BLE_UUID16_INIT(0x2902);

CentralCallbacks g_cb;
uint8_t g_ownAddrType = 0;
uint16_t g_conn = BLE_HS_CONN_HANDLE_NONE;
uint16_t g_cmdHandle = 0;
bool g_cmdWriteNoRsp = false;
uint8_t g_telProps = 0;
uint16_t g_telHandle = 0;
uint16_t g_telEndHandle = 0;
bool g_ready = false;
bool g_synced = false;
bool g_lowPower = false;
bool g_solixScan = false;   // looking for the S2000
bool g_background = false;  // listening for broadcasts while awake
bool g_connecting = false;  // a connection attempt is in progress: no scanning
bool g_held = false;        // another link is connecting: no scanning
// What the radio is doing now: not scanning, scanning for the S2000, the same
// while also taking every repeat of every broadcast, or only listening.
enum class Scan { None, Solix, SolixAll, Listen };
Scan g_scan = Scan::None;

int gapEvent(struct ble_gap_event* ev, void* arg);

// Starts, changes or stops scanning to match what is wanted.
void applyScan() {
  if (!g_synced) return;
  const bool listen = g_background && !g_lowPower;
  Scan want = Scan::None;
  if (g_connecting || g_held) want = Scan::None;
  else if (g_solixScan) want = listen ? Scan::SolixAll : Scan::Solix;
  else if (listen) want = Scan::Listen;
  if (want == g_scan && (want == Scan::None || ble_gap_disc_active())) return;
  if (ble_gap_disc_active()) ble_gap_disc_cancel();
  g_scan = Scan::None;
  if (want == Scan::None) return;
  // Extended discovery reports both legacy and BLE 5 extended advertisements.
  struct ble_gap_ext_disc_params p = {};
  // Looking for the S2000 is active: its UUID or name may live in the scan
  // response. Only listening is passive.
  p.passive = want == Scan::Listen ? 1 : 0;
  // Awake: listen 30 ms in every 50 ms (60 ms when only listening). Asleep:
  // 30 ms in every 1.28 s, which still catches the S2000 (it advertises
  // several times a second) within a few seconds but leaves the radio off
  // 98 % of the time.
  p.itvl = g_lowPower ? 0x800 : (want == Scan::Listen ? 0x60 : 0x50);
  p.window = 0x30;
  // Repeats of a broadcast are wanted when listening: each carries new readings.
  const uint8_t filterRepeats = want == Scan::Solix ? 1 : 0;
  int rc = ble_gap_ext_disc(g_ownAddrType, 0, 0, filterRepeats, 0, 0, &p, nullptr, gapEvent, nullptr);
  if (rc == 0) g_scan = want;
  else if (rc != BLE_HS_EALREADY) ESP_LOGW(TAG, "ble_gap_ext_disc rc=%d", rc);
}

// True when an advertisement looks like an Anker SOLIX device.
bool looksLikeSolix(const struct ble_hs_adv_fields& f, const std::string& name) {
  for (int i = 0; i < f.num_uuids16; ++i)
    if (ble_uuid_u16(&f.uuids16[i].u) == SOLIX_SERVICE_UUID16) return true;
  // 0000ff09-0000-1000-8000-00805f9b34fb spelled out as a 128-bit UUID
  static const ble_uuid128_t full = BLE_UUID128_INIT(0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10,
                                                     0x00, 0x00, 0x09, 0xff, 0x00, 0x00);
  for (int i = 0; i < f.num_uuids128; ++i)
    if (ble_uuid_cmp(&f.uuids128[i].u, &full.u) == 0) return true;
  if (f.svc_data_uuid16_len >= 2 && f.svc_data_uuid16[0] == 0x09 && f.svc_data_uuid16[1] == 0xff) return true;
  std::string lower;
  for (char c : name) lower.push_back(static_cast<char>(tolower(static_cast<unsigned char>(c))));
  for (const char* key : {"anker", "solix", "s2000", "as220"})
    if (lower.find(key) != std::string::npos) return true;
  return false;
}

void onAdvert(const ble_addr_t& addr, int8_t rssi, int kind, const uint8_t* data, uint8_t len) {
  struct ble_hs_adv_fields f;
  if (ble_hs_adv_parse_fields(&f, data, len) != 0) return;
  if (g_background && f.mfg_data_len >= 3 && f.mfg_data[0] == 0xE1 && f.mfg_data[1] == 0x02) {
    victron::shuntOnAdvert(addr.val, rssi, f.mfg_data, f.mfg_data_len);
    return;
  }
  if (!g_solixScan) return;
  std::string name(reinterpret_cast<const char*>(f.name), f.name_len);
#if LOG_ALL_ADVERTS
  {
    std::string u16, u128;
    char tmp[BLE_UUID_STR_LEN];
    for (int i = 0; i < f.num_uuids16; ++i) u16 += std::string(ble_uuid_to_str(&f.uuids16[i].u, tmp)) + " ";
    for (int i = 0; i < f.num_uuids128; ++i) u128 += std::string(ble_uuid_to_str(&f.uuids128[i].u, tmp)) + " ";
    ESP_LOGI(TAG, "adv %02x:%02x:%02x:%02x:%02x:%02x t=%d kind=0x%02x rssi=%d name='%s' u16=[%s] u128=[%s] svc16=%s mfg=%s",
             addr.val[5], addr.val[4], addr.val[3], addr.val[2], addr.val[1], addr.val[0], addr.type, kind, rssi,
             name.c_str(), u16.c_str(), u128.c_str(), solix::toHex(f.svc_data_uuid16, f.svc_data_uuid16_len).c_str(),
             solix::toHex(f.mfg_data, f.mfg_data_len).c_str());
  }
#endif
  if (!looksLikeSolix(f, name)) return;
  // With repeats unfiltered the S2000 is heard many times before the
  // connection attempt stops the scan; report it once a second at most.
  static int64_t reportedAt = 0;
  const int64_t now = esp_timer_get_time();
  if (reportedAt != 0 && now - reportedAt < 1000 * 1000) return;
  reportedAt = now;
  ESP_LOGI(TAG, "found %02x:%02x:%02x:%02x:%02x:%02x type=%d rssi=%d name='%s'", addr.val[5], addr.val[4],
           addr.val[3], addr.val[2], addr.val[1], addr.val[0], addr.type, rssi, name.c_str());
  if (g_cb.onFound) g_cb.onFound(addr.val, addr.type, name);
}

int onCmdWritten(uint16_t, const struct ble_gatt_error* err, struct ble_gatt_attr*, void*) {
  if (err->status != 0) ESP_LOGW(TAG, "command write rejected, status=%d", err->status);
  else ESP_LOGD(TAG, "command write acknowledged");
  return 0;
}



int onCccdWritten(uint16_t, const struct ble_gatt_error* err, struct ble_gatt_attr*, void*) {
  if (err->status != 0) {
    ESP_LOGE(TAG, "CCCD write failed status=%d", err->status);
    ble_gap_terminate(g_conn, BLE_ERR_REM_USER_CONN_TERM);
    return 0;
  }
  ESP_LOGI(TAG, "notifications enabled; connected");
  g_ready = true;
  if (g_cb.onConnected) g_cb.onConnected();
  return 0;
}

int onDscDiscovered(uint16_t conn, const struct ble_gatt_error* err, uint16_t, const struct ble_gatt_dsc* dsc,
                    void*) {
  if (err->status == 0 && dsc && ble_uuid_cmp(&dsc->uuid.u, &UUID_CCCD.u) == 0) {
    // Notifications when offered, otherwise indications.
    const uint8_t on[2] = {static_cast<uint8_t>((g_telProps & BLE_GATT_CHR_PROP_NOTIFY) || !(g_telProps & BLE_GATT_CHR_PROP_INDICATE) ? 0x01 : 0x02), 0x00};
    ESP_LOGI(TAG, "CCCD handle %u", dsc->handle);
    ble_gattc_write_flat(conn, dsc->handle, on, sizeof(on), onCccdWritten, nullptr);
    return BLE_HS_EDONE;
  }
  if (err->status == BLE_HS_EDONE && !g_ready) {
    ESP_LOGE(TAG, "no CCCD found for telemetry characteristic");
    ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
  }
  return 0;
}

int onTelChr(uint16_t conn, const struct ble_gatt_error* err, const struct ble_gatt_chr* chr, void*) {
  if (err->status == 0 && chr) {
    g_telHandle = chr->val_handle;
    g_telEndHandle = 0xffff;
    g_telProps = chr->properties;
    ESP_LOGI(TAG, "telemetry chr handle %u props=0x%02x", g_telHandle, chr->properties);
    return 0;
  }
  if (err->status == BLE_HS_EDONE) {
    if (g_telHandle == 0) {
      ESP_LOGE(TAG, "telemetry characteristic not found");
      ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
      return 0;
    }
    ble_gattc_disc_all_dscs(conn, g_telHandle, g_telEndHandle, onDscDiscovered, nullptr);
  }
  return 0;
}

int onCmdChr(uint16_t conn, const struct ble_gatt_error* err, const struct ble_gatt_chr* chr, void*) {
  if (err->status == 0 && chr) {
    g_cmdHandle = chr->val_handle;
    // The Anker app sends every command as write-without-response; some stacks
    // hang on write-with-response. Use it whenever the characteristic offers it.
    g_cmdWriteNoRsp = (chr->properties & BLE_GATT_CHR_PROP_WRITE_NO_RSP) != 0;
    ESP_LOGI(TAG, "command chr handle %u props=0x%02x (write%s)", g_cmdHandle, chr->properties,
             g_cmdWriteNoRsp ? "-no-rsp" : "");
    return 0;
  }
  if (err->status == BLE_HS_EDONE) {
    if (g_cmdHandle == 0) {
      ESP_LOGE(TAG, "command characteristic not found");
      ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
      return 0;
    }
    ble_gattc_disc_chrs_by_uuid(conn, 1, 0xffff, &UUID_TELEMETRY.u, onTelChr, nullptr);
  }
  return 0;
}

int onMtu(uint16_t conn, const struct ble_gatt_error* err, uint16_t mtu, void*) {
  ESP_LOGI(TAG, "mtu=%u (status %d)", mtu, err->status);
  ble_gattc_disc_chrs_by_uuid(conn, 1, 0xffff, &UUID_COMMAND.u, onCmdChr, nullptr);
  return 0;
}

void resetConn() {
  g_conn = BLE_HS_CONN_HANDLE_NONE;
  g_cmdHandle = g_telHandle = 0;
  g_ready = false;
}

int gapEvent(struct ble_gap_event* ev, void*) {
  switch (ev->type) {
    case BLE_GAP_EVENT_DISC:
      onAdvert(ev->disc.addr, ev->disc.rssi, ev->disc.event_type, ev->disc.data, ev->disc.length_data);
      return 0;
    case BLE_GAP_EVENT_EXT_DISC:
      // kind: bit 4 (0x10) set = legacy PDU, clear = BLE 5 extended advertisement
      onAdvert(ev->ext_disc.addr, ev->ext_disc.rssi, ev->ext_disc.props, ev->ext_disc.data, ev->ext_disc.length_data);
      return 0;
    case BLE_GAP_EVENT_CONNECT:
      g_connecting = false;
      applyScan();
      if (ev->connect.status == 0) {
        g_conn = ev->connect.conn_handle;
        ESP_LOGI(TAG, "gap connected handle=%u", g_conn);
        ble_gattc_exchange_mtu(g_conn, onMtu, nullptr);
      } else {
        ESP_LOGW(TAG, "connect failed status=%d", ev->connect.status);
        resetConn();
        if (g_cb.onDisconnected) g_cb.onDisconnected();
      }
      return 0;
    case BLE_GAP_EVENT_DISCONNECT:
      ESP_LOGI(TAG, "disconnected reason=%d", ev->disconnect.reason);
      resetConn();
      if (g_cb.onDisconnected) g_cb.onDisconnected();
      applyScan();
      return 0;
    case BLE_GAP_EVENT_CONN_UPDATE: {
      struct ble_gap_conn_desc d;
      if (ble_gap_conn_find(ev->conn_update.conn_handle, &d) == 0) {
        ESP_LOGI(TAG, "conn params: interval %u.%02u ms, timeout %u ms (status %d)", d.conn_itvl * 5 / 4,
                 (d.conn_itvl * 125) % 100, d.supervision_timeout * 10, ev->conn_update.status);
      }
      return 0;
    }
    case BLE_GAP_EVENT_MTU:
      ESP_LOGI(TAG, "mtu event value=%u", ev->mtu.value);
      return 0;
    case BLE_GAP_EVENT_NOTIFY_RX: {
      const uint16_t len = OS_MBUF_PKTLEN(ev->notify_rx.om);
      solix::Bytes data(len);
      os_mbuf_copydata(ev->notify_rx.om, 0, len, data.data());
      ESP_LOGD(TAG, "RX h=%u %s", ev->notify_rx.attr_handle, solix::toHex(data).c_str());
      if (ev->notify_rx.attr_handle != g_telHandle) return 0;
      if (g_cb.onNotify) g_cb.onNotify(data);
      return 0;
    }
    default:
      ESP_LOGD(TAG, "gap event type=%d", ev->type);
      return 0;
  }
}

void onSync() {
  ble_hs_util_ensure_addr(0);
  ble_hs_id_infer_auto(0, &g_ownAddrType);
  g_synced = true;
  ESP_LOGI(TAG, "nimble synced, own addr type %d", g_ownAddrType);
  phoneTimeOnSync(g_ownAddrType);
  applyScan();
}

void onReset(int reason) {
  ESP_LOGW(TAG, "nimble reset reason=%d", reason);
  g_synced = false;
  g_scan = Scan::None;
  g_connecting = false;
}

void hostTask(void*) {
  nimble_port_run();
  nimble_port_freertos_deinit();
}
}  // namespace

void Central::init(CentralCallbacks cb) {
  g_cb = std::move(cb);
  ESP_ERROR_CHECK(nimble_port_init());
  ble_hs_cfg.sync_cb = onSync;
  ble_hs_cfg.reset_cb = onReset;
  phoneTimeConfigure();
  nimble_port_freertos_init(hostTask);
}

void Central::startScan() {
  g_solixScan = true;
  applyScan();
}

void Central::stopScan() {
  g_solixScan = false;
  applyScan();
}

void Central::holdScan(bool hold) {
  g_held = hold;
  applyScan();
}

void Central::setBackgroundScan(bool on) {
  g_background = on;
  applyScan();
}

void Central::connect(const uint8_t addr[6], uint8_t type) {
  g_solixScan = false;
  g_connecting = true;
  applyScan();
  ble_addr_t peer;
  peer.type = type;
  memcpy(peer.val, addr, 6);
  int rc = ble_gap_connect(g_ownAddrType, &peer, 30000, nullptr, gapEvent, nullptr);
  if (rc != 0) {
    ESP_LOGW(TAG, "ble_gap_connect rc=%d", rc);
    g_connecting = false;
    applyScan();
    if (g_cb.onDisconnected) g_cb.onDisconnected();
  }
}

void Central::disconnect() {
  if (g_conn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(g_conn, BLE_ERR_REM_USER_CONN_TERM);
}

bool Central::connected() const { return g_ready; }

bool Central::write(const solix::Bytes& packet) {
  if (!g_ready) return false;
  ESP_LOGD(TAG, "TX %s", solix::toHex(packet).c_str());
  int rc = g_cmdWriteNoRsp ? ble_gattc_write_no_rsp_flat(g_conn, g_cmdHandle, packet.data(), packet.size())
                           : ble_gattc_write_flat(g_conn, g_cmdHandle, packet.data(), packet.size(), onCmdWritten, nullptr);
  if (rc != 0) ESP_LOGW(TAG, "write rc=%d", rc);
  return rc == 0;
}

void Central::setLowPower(bool on) {
  const bool changed = g_lowPower != on;
  g_lowPower = on;
  if (changed) applyScan();
  if (g_conn == BLE_HS_CONN_HANDLE_NONE) return;
  // Connection interval in 1.25 ms units, supervision timeout in 10 ms units.
  struct ble_gap_upd_params p = {};
  p.itvl_min = on ? 400 : 24;   // 500 ms asleep, 30 ms awake
  p.itvl_max = on ? 480 : 40;   // 600 ms asleep, 50 ms awake
  p.latency = 0;
  p.supervision_timeout = on ? 600 : 400;  // 6 s asleep, 4 s awake
  int rc = ble_gap_update_params(g_conn, &p);
  if (rc != 0 && rc != BLE_HS_EALREADY) ESP_LOGW(TAG, "conn param update rc=%d", rc);
}

}  // namespace ble
#endif
