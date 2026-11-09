#ifndef HOST_TEST
#include "ble/central.hpp"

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
uint16_t g_telHandle = 0;
uint16_t g_telEndHandle = 0;
bool g_ready = false;
bool g_synced = false;

int gapEvent(struct ble_gap_event* ev, void* arg);

void beginScan() {
  if (!g_synced) return;
  struct ble_gap_disc_params p = {};
  p.passive = 0;  // active: the 0xFF09 UUID or name may live in the scan response
  p.filter_duplicates = 1;
  p.itvl = 0x50;
  p.window = 0x30;
  int rc = ble_gap_disc(g_ownAddrType, BLE_HS_FOREVER, &p, gapEvent, nullptr);
  if (rc != 0 && rc != BLE_HS_EALREADY) ESP_LOGW(TAG, "ble_gap_disc rc=%d", rc);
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
    const uint8_t on[2] = {0x01, 0x00};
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
    ESP_LOGI(TAG, "telemetry chr handle %u", g_telHandle);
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
    g_cmdWriteNoRsp = (chr->properties & BLE_GATT_CHR_PROP_WRITE_NO_RSP) != 0;
    ESP_LOGI(TAG, "command chr handle %u (write%s)", g_cmdHandle, g_cmdWriteNoRsp ? "-no-rsp" : "");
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
    case BLE_GAP_EVENT_DISC: {
      struct ble_hs_adv_fields f;
      if (ble_hs_adv_parse_fields(&f, ev->disc.data, ev->disc.length_data) != 0) return 0;
      bool solix = false;
      for (int i = 0; i < f.num_uuids16; ++i)
        if (ble_uuid_u16(&f.uuids16[i].u) == SOLIX_SERVICE_UUID16) solix = true;
      if (!solix) return 0;
      std::string name(reinterpret_cast<const char*>(f.name), f.name_len);
      ESP_LOGI(TAG, "found %02x:%02x:%02x:%02x:%02x:%02x type=%d rssi=%d name='%s'", ev->disc.addr.val[5],
               ev->disc.addr.val[4], ev->disc.addr.val[3], ev->disc.addr.val[2], ev->disc.addr.val[1],
               ev->disc.addr.val[0], ev->disc.addr.type, ev->disc.rssi, name.c_str());
      if (g_cb.onFound) g_cb.onFound(ev->disc.addr.val, ev->disc.addr.type, name);
      return 0;
    }
    case BLE_GAP_EVENT_CONNECT:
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
      return 0;
    case BLE_GAP_EVENT_MTU:
      ESP_LOGI(TAG, "mtu event value=%u", ev->mtu.value);
      return 0;
    case BLE_GAP_EVENT_NOTIFY_RX: {
      if (ev->notify_rx.attr_handle != g_telHandle) return 0;
      const uint16_t len = OS_MBUF_PKTLEN(ev->notify_rx.om);
      solix::Bytes data(len);
      os_mbuf_copydata(ev->notify_rx.om, 0, len, data.data());
      ESP_LOGD(TAG, "RX %s", solix::toHex(data).c_str());
      if (g_cb.onNotify) g_cb.onNotify(data);
      return 0;
    }
    default:
      return 0;
  }
}

void onSync() {
  ble_hs_util_ensure_addr(0);
  ble_hs_id_infer_auto(0, &g_ownAddrType);
  g_synced = true;
  ESP_LOGI(TAG, "nimble synced, own addr type %d", g_ownAddrType);
}

void onReset(int reason) {
  ESP_LOGW(TAG, "nimble reset reason=%d", reason);
  g_synced = false;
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
  nimble_port_freertos_init(hostTask);
}

void Central::startScan() { beginScan(); }

void Central::stopScan() {
  int rc = ble_gap_disc_cancel();
  if (rc != 0 && rc != BLE_HS_EALREADY) ESP_LOGD(TAG, "disc_cancel rc=%d", rc);
}

void Central::connect(const uint8_t addr[6], uint8_t type) {
  ble_gap_disc_cancel();
  ble_addr_t peer;
  peer.type = type;
  memcpy(peer.val, addr, 6);
  int rc = ble_gap_connect(g_ownAddrType, &peer, 30000, nullptr, gapEvent, nullptr);
  if (rc != 0) {
    ESP_LOGW(TAG, "ble_gap_connect rc=%d", rc);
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
                           : ble_gattc_write_flat(g_conn, g_cmdHandle, packet.data(), packet.size(), nullptr, nullptr);
  if (rc != 0) ESP_LOGW(TAG, "write rc=%d", rc);
  return rc == 0;
}

}  // namespace ble
#endif
