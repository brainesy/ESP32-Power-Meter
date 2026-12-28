#ifndef HOST_TEST
#include "ble/phone_time.hpp"

#ifdef BOARD_ESP32S3
#include "esp_log.h"
#include "esp_timer.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_hs_adv.h"
#include "host/ble_store.h"
#include "os/os_mbuf.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include "clock.hpp"

extern "C" void ble_store_config_init(void);

namespace ble {

static const char* TAG = "phone";

namespace {
constexpr char NAME[] = "Solix Gauge";
constexpr uint8_t ADV_INSTANCE = 0;
// An iPhone lists only a few kinds of accessory under Settings > Bluetooth, and
// reconnects by itself only to those offering a service it uses. The gauge
// therefore presents itself as an input device with one media key (mute) that
// it never presses. A media-key device, unlike a keyboard, does not make the
// phone hide its on-screen keyboard.
constexpr uint16_t APPEARANCE = 0x03c0;
const ble_uuid16_t UUID_HID = BLE_UUID16_INIT(0x1812);
const ble_uuid16_t UUID_CURRENT_TIME = BLE_UUID16_INIT(0x2a2b);
// Apple Notification Centre Service, 7905F431-B5CE-4E99-A40F-4B1E122D00D0.
// Asking for it in the advertisement is the other thing that gets an accessory
// listed; the gauge never uses the service.
const ble_uuid128_t UUID_ANCS = BLE_UUID128_INIT(0xd0, 0x00, 0x2d, 0x12, 0x1e, 0x4b, 0x0f, 0xa4, 0x99, 0x4e, 0xce,
                                                 0xb5, 0x31, 0xf4, 0x05, 0x79);

const ble_uuid16_t UUID_HID_INFO = BLE_UUID16_INIT(0x2a4a);
const ble_uuid16_t UUID_REPORT_MAP = BLE_UUID16_INIT(0x2a4b);
const ble_uuid16_t UUID_HID_CONTROL = BLE_UUID16_INIT(0x2a4c);
const ble_uuid16_t UUID_REPORT = BLE_UUID16_INIT(0x2a4d);
const ble_uuid16_t UUID_REPORT_REF = BLE_UUID16_INIT(0x2908);

const uint8_t HID_INFO[] = {0x11, 0x01, 0x00, 0x02};  // HID 1.11, no country, normally connectable
const uint8_t REPORT_MAP[] = {
    0x05, 0x0c,  // usage page: consumer
    0x09, 0x01,  // usage: consumer control
    0xa1, 0x01,  // collection: application
    0x85, 0x01,  //   report id 1
    0x15, 0x00,  //   logical minimum 0
    0x25, 0x01,  //   logical maximum 1
    0x75, 0x01,  //   1 bit
    0x95, 0x01,  //   1 field
    0x09, 0xe2,  //   usage: mute
    0x81, 0x02,  //   input: data, variable, absolute
    0x95, 0x07,  //   7 fields
    0x81, 0x03,  //   input: constant (padding)
    0xc0,        // end collection
};
const uint8_t REPORT_REF[] = {0x01, 0x01};  // report id 1, input
const uint8_t REPORT_IDLE[] = {0x00};       // no key down, ever
uint16_t g_reportHandle = 0;

int hidAccess(uint16_t, uint16_t, struct ble_gatt_access_ctxt* ctxt, void* arg) {
  if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) return 0;  // suspend / resume from the phone: nothing to do
  const uint8_t* data = REPORT_IDLE;
  size_t len = sizeof(REPORT_IDLE);
  switch (reinterpret_cast<intptr_t>(arg)) {
    case 0: data = HID_INFO; len = sizeof(HID_INFO); break;
    case 1: data = REPORT_MAP; len = sizeof(REPORT_MAP); break;
    case 3: data = REPORT_REF; len = sizeof(REPORT_REF); break;
    default: break;
  }
  return os_mbuf_append(ctxt->om, data, len) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

void* tag(intptr_t n) { return reinterpret_cast<void*>(n); }

void registerHid() {
  constexpr ble_gatt_chr_flags READ = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC;
  static struct ble_gatt_dsc_def reportDscs[2] = {};
  reportDscs[0].uuid = &UUID_REPORT_REF.u;
  reportDscs[0].att_flags = BLE_ATT_F_READ | BLE_ATT_F_READ_ENC;
  reportDscs[0].access_cb = hidAccess;
  reportDscs[0].arg = tag(3);

  static struct ble_gatt_chr_def chrs[5] = {};
  chrs[0].uuid = &UUID_HID_INFO.u;
  chrs[0].access_cb = hidAccess;
  chrs[0].arg = tag(0);
  chrs[0].flags = READ;
  chrs[1].uuid = &UUID_REPORT_MAP.u;
  chrs[1].access_cb = hidAccess;
  chrs[1].arg = tag(1);
  chrs[1].flags = READ;
  chrs[2].uuid = &UUID_HID_CONTROL.u;
  chrs[2].access_cb = hidAccess;
  chrs[2].arg = tag(2);
  chrs[2].flags = BLE_GATT_CHR_F_WRITE_NO_RSP;
  chrs[3].uuid = &UUID_REPORT.u;
  chrs[3].access_cb = hidAccess;
  chrs[3].arg = tag(4);
  chrs[3].flags = READ | BLE_GATT_CHR_F_NOTIFY;
  chrs[3].descriptors = reportDscs;
  chrs[3].val_handle = &g_reportHandle;

  static struct ble_gatt_svc_def svcs[2] = {};
  svcs[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
  svcs[0].uuid = &UUID_HID.u;
  svcs[0].characteristics = chrs;

  int rc = ble_gatts_count_cfg(svcs);
  if (rc == 0) rc = ble_gatts_add_svcs(svcs);
  if (rc != 0) ESP_LOGW(TAG, "input service not registered, rc=%d", rc);
}

constexpr uint64_t REREAD_US = 3600ull * 1000000;
constexpr uint64_t FIRST_TIME_RETRY_US = 300ull * 1000000;  // until the time is first known
constexpr uint64_t RETRY_US = 10ull * 1000000;
constexpr int MAX_RETRIES = 5;

uint8_t g_ownAddrType = 0;
uint16_t g_conn = BLE_HS_CONN_HANDLE_NONE;
bool g_gotTime = false;  // within the read in progress
int g_failures = 0;
bool g_resting = false;  // time read or no phone found; not advertising until the hourly timer
bool g_firstWindow = true;
constexpr int WINDOW_S = 60;
constexpr int PAIRING_WINDOW_S = 300;
esp_timer_handle_t g_timer = nullptr;
esp_timer_handle_t g_secTimer = nullptr;
esp_timer_handle_t g_paramTimer = nullptr;
int g_paramTries = 0;
constexpr int SKIP_WANTED = 30, MAX_PARAM_TRIES = 4;
constexpr uint64_t PARAM_RETRY_US = 5ull * 1000000;
constexpr uint64_t SECURITY_WAIT_US = 1500 * 1000;
void askForSecurity(void*);
bool encrypted(uint16_t conn);

int gapEvent(struct ble_gap_event* ev, void*);

// An iPhone holds an input device at one exchange every 15 ms. Ask to be
// allowed to skip 30 of them at a time, so the radio wakes about twice a
// second and the chip can still sleep. The phone often refuses the first
// request because it is changing the link itself; ask a few times.
void askForSlowLink(void*) {
  if (g_conn == BLE_HS_CONN_HANDLE_NONE) return;
  ++g_paramTries;
  struct ble_gap_upd_params p = {};
  p.itvl_min = p.itvl_max = 12;  // 15 ms
  p.latency = SKIP_WANTED;
  p.supervision_timeout = 600;  // 6 s
  if (int rc = ble_gap_update_params(g_conn, &p); rc != 0 && rc != BLE_HS_EALREADY)
    ESP_LOGW(TAG, "conn param update rc=%d", rc);
}

void advertise() {
  struct ble_gap_ext_adv_params p = {};
  p.connectable = 1;
  p.scannable = 1;
  p.legacy_pdu = 1;
  // 20 ms, which Apple asks of an accessory that wants to be found quickly. A
  // locked iPhone listens only briefly now and then, and at a slow interval it
  // could miss the gauge for the whole window. The window is short, so the
  // extra radio time does not matter.
  p.itvl_min = p.itvl_max = 32;
  p.own_addr_type = g_ownAddrType;
  p.primary_phy = BLE_HCI_LE_PHY_1M;
  p.secondary_phy = BLE_HCI_LE_PHY_1M;
  p.tx_power = 127;  // no preference
  int rc = ble_gap_ext_adv_configure(ADV_INSTANCE, &p, nullptr, gapEvent, nullptr);
  if (rc != 0) {
    ESP_LOGW(TAG, "advert configure rc=%d", rc);
    return;
  }

  struct ble_hs_adv_fields f = {};
  f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
  f.sol_uuids128 = &UUID_ANCS;
  f.sol_num_uuids128 = 1;
  f.uuids16 = &UUID_HID;
  f.num_uuids16 = 1;
  f.uuids16_is_complete = 1;
  f.appearance = APPEARANCE;
  f.appearance_is_present = 1;
  struct os_mbuf* om = os_msys_get_pkthdr(BLE_HS_ADV_MAX_SZ, 0);
  if (!om || ble_hs_adv_set_fields_mbuf(&f, om) != 0) {
    ESP_LOGW(TAG, "advert data did not fit");
    if (om) os_mbuf_free_chain(om);
    return;
  }
  rc = ble_gap_ext_adv_set_data(ADV_INSTANCE, om);
  if (rc != 0) ESP_LOGW(TAG, "advert data rc=%d", rc);

  struct ble_hs_adv_fields r = {};
  r.name = reinterpret_cast<const uint8_t*>(NAME);
  r.name_len = sizeof(NAME) - 1;
  r.name_is_complete = 1;
  om = os_msys_get_pkthdr(BLE_HS_ADV_MAX_SZ, 0);
  if (om && ble_hs_adv_set_fields_mbuf(&r, om) == 0) {
    rc = ble_gap_ext_adv_rsp_set_data(ADV_INSTANCE, om);
    if (rc != 0) ESP_LOGW(TAG, "scan response rc=%d", rc);
  } else if (om) {
    os_mbuf_free_chain(om);
  }

  // The phone is often out of range, so only advertise for a while: a paired
  // phone that is near connects within seconds. A gauge with no pairing gets
  // longer after start-up, so there is time to pair it from the phone.
  int paired = 0;
  ble_store_util_count(BLE_STORE_OBJ_TYPE_PEER_SEC, &paired);
  const int seconds = (paired == 0 && g_firstWindow) ? PAIRING_WINDOW_S : WINDOW_S;
  g_firstWindow = false;
  rc = ble_gap_ext_adv_start(ADV_INSTANCE, seconds * 100, 0);  // duration in 10 ms units
  if (rc != 0 && rc != BLE_HS_EALREADY) ESP_LOGW(TAG, "advert start rc=%d", rc);
  else ESP_LOGI(TAG, "advertising as '%s' for %d s (%s)", NAME, seconds, paired ? "paired" : "not paired");
}

void scheduleRead(uint64_t us) {
  esp_timer_stop(g_timer);
  esp_timer_start_once(g_timer, us);
}

void readFailed(const char* why, int status) {
  ++g_failures;
  ESP_LOGW(TAG, "time not read: %s (status %d), attempt %d", why, status, g_failures);
  if (g_conn != BLE_HS_CONN_HANDLE_NONE) scheduleRead(g_failures < MAX_RETRIES ? RETRY_US : REREAD_US);
}

// Current Time: year (2 bytes, low first), month, day, hours, minutes,
// seconds, day of week, 1/256 s, reason. All in the phone's local time.
int onTimeRead(uint16_t conn, const struct ble_gatt_error* err, struct ble_gatt_attr* attr, void*) {
  if (err->status == 0 && attr && attr->om) {
    uint8_t b[10] = {};
    const uint16_t len = OS_MBUF_PKTLEN(attr->om);
    if (len < 7) return 0;
    os_mbuf_copydata(attr->om, 0, 7, b);
    const int year = b[0] | (b[1] << 8);
    if (year < 2024 || b[2] < 1 || b[2] > 12 || b[3] < 1 || b[3] > 31 || b[4] > 23 || b[5] > 59 || b[6] > 59) {
      ESP_LOGW(TAG, "phone sent a time that makes no sense: %d-%u-%u %u:%u:%u", year, b[2], b[3], b[4], b[5], b[6]);
      return 0;
    }
    wallclock::setLocal(year, b[2], b[3], b[4], b[5], b[6]);
    g_gotTime = true;
    ESP_LOGI(TAG, "time set from the phone: %04d-%02u-%02u %02u:%02u:%02u local", year, b[2], b[3], b[4], b[5], b[6]);
    return 0;
  }
  if (err->status == BLE_HS_EDONE && g_gotTime) {
    g_failures = 0;
    // Stay connected and read again in an hour. Hanging up would be cheaper,
    // but an iPhone does not come back by itself to an accessory that
    // disconnected on purpose, only to one whose link was lost.
    scheduleRead(REREAD_US);
    g_paramTries = 0;
    askForSlowLink(nullptr);
    return 0;
  }
  readFailed(err->status == BLE_HS_EDONE ? "the phone has no Current Time" : "read refused", err->status);
  return 0;
}

void readTime(void*) {
  if (g_conn == BLE_HS_CONN_HANDLE_NONE) {
    // The hourly timer: time to let the phone back in.
    if (g_resting) {
      g_resting = false;
      advertise();
    }
    return;
  }
  g_gotTime = false;
  int rc = ble_gattc_read_by_uuid(g_conn, 1, 0xffff, &UUID_CURRENT_TIME.u, onTimeRead, nullptr);
  if (rc != 0) readFailed("could not start the read", rc);
}

bool encrypted(uint16_t conn) {
  struct ble_gap_conn_desc d;
  return ble_gap_conn_find(conn, &d) == 0 && d.sec_state.encrypted;
}

// A phone that has not been paired waits to be asked: this makes it show its
// pairing request.
void askForSecurity(void*) {
  if (g_conn == BLE_HS_CONN_HANDLE_NONE || encrypted(g_conn)) return;
  if (int rc = ble_gap_security_initiate(g_conn); rc != 0) ESP_LOGW(TAG, "security initiate rc=%d", rc);
}

int gapEvent(struct ble_gap_event* ev, void*) {
  switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT:
      if (ev->connect.status != 0) {
        advertise();
        return 0;
      }
      ESP_LOGI(TAG, "phone connected, handle=%u", ev->connect.conn_handle);
      if (g_conn == ev->connect.conn_handle) return 0;  // already encrypted and being read
      g_conn = ev->connect.conn_handle;
      g_failures = 0;
      // The phone only serves the time over an encrypted link. A phone that
      // is already paired switches encryption on by itself, sometimes before
      // this event arrives. Give it a moment, then ask (see askForSecurity).
      if (encrypted(g_conn)) readTime(nullptr);
      else esp_timer_start_once(g_secTimer, SECURITY_WAIT_US);
      return 0;
    case BLE_GAP_EVENT_ENC_CHANGE: {
      const uint16_t conn = ev->enc_change.conn_handle;
      esp_timer_stop(g_secTimer);
      if (ev->enc_change.status == 0) {
        g_conn = conn;
        ESP_LOGI(TAG, "link encrypted");
        readTime(nullptr);
      } else if (encrypted(conn)) {
        ESP_LOGD(TAG, "ignoring a failed re-encryption, status=%d", ev->enc_change.status);
      } else {
        // Usually the phone has forgotten the gauge, or its owner declined.
        // Drop our half of the pairing so the next connection starts afresh.
        ESP_LOGW(TAG, "encryption failed, status=%d", ev->enc_change.status);
        struct ble_gap_conn_desc d;
        if (ble_gap_conn_find(conn, &d) == 0) ble_store_util_delete_peer(&d.peer_id_addr);
        ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
      }
      return 0;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
      // The phone wants to pair again although we still hold its old keys.
      struct ble_gap_conn_desc d;
      if (ble_gap_conn_find(ev->repeat_pairing.conn_handle, &d) == 0) ble_store_util_delete_peer(&d.peer_id_addr);
      return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    case BLE_GAP_EVENT_DISCONNECT:
      ESP_LOGI(TAG, "phone disconnected, reason=%d", ev->disconnect.reason);
      g_conn = BLE_HS_CONN_HANDLE_NONE;
      esp_timer_stop(g_timer);
      esp_timer_stop(g_secTimer);
      esp_timer_stop(g_paramTimer);
      g_paramTries = 0;
      if (g_resting) esp_timer_start_once(g_timer, REREAD_US);
      else advertise();
      return 0;
    case BLE_GAP_EVENT_ADV_COMPLETE:
      // Advertising ends when a phone connects (reason 0) or when its time is
      // up. No phone: stay quiet and try again in an hour.
      if (g_conn == BLE_HS_CONN_HANDLE_NONE && ev->adv_complete.reason != 0) {
        // With no time at all yet (a start-up with the phone away), look
        // again sooner than the hourly refresh.
        const bool haveTime = wallclock::valid();
        ESP_LOGI(TAG, "no phone in range; trying again in %s", haveTime ? "an hour" : "five minutes");
        g_resting = true;
        esp_timer_stop(g_timer);
        esp_timer_start_once(g_timer, haveTime ? REREAD_US : FIRST_TIME_RETRY_US);
      }
      return 0;
    case BLE_GAP_EVENT_CONN_UPDATE: {
      struct ble_gap_conn_desc d;
      if (ble_gap_conn_find(ev->conn_update.conn_handle, &d) == 0)
        ESP_LOGI(TAG, "conn params: interval %u ms, may skip %u, timeout %u ms (status %d)", d.conn_itvl * 5 / 4,
                 d.conn_latency, d.supervision_timeout * 10, ev->conn_update.status);
      if (g_paramTries > 0 && g_paramTries < MAX_PARAM_TRIES && d.conn_latency < SKIP_WANTED) {
        esp_timer_stop(g_paramTimer);
        esp_timer_start_once(g_paramTimer, PARAM_RETRY_US);
      }
      return 0;
    }
    case BLE_GAP_EVENT_SUBSCRIBE:
      ESP_LOGI(TAG, "phone %s the input report", ev->subscribe.cur_notify ? "subscribed to" : "unsubscribed from");
      return 0;
    default:
      return 0;
  }
}
}  // namespace

void phoneTimeConfigure() {
  ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;  // nothing to type or compare: "just works" pairing
  ble_hs_cfg.sm_bonding = 1;
  ble_hs_cfg.sm_mitm = 0;
  ble_hs_cfg.sm_sc = 1;
  ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
  ble_store_config_init();
  ble_svc_gap_init();
  ble_svc_gatt_init();
  ble_svc_gap_device_name_set(NAME);
  ble_svc_gap_device_appearance_set(APPEARANCE);
  registerHid();
  const esp_timer_create_args_t args = {readTime, nullptr, ESP_TIMER_TASK, "phone_time", true};
  esp_timer_create(&args, &g_timer);
  const esp_timer_create_args_t secArgs = {askForSecurity, nullptr, ESP_TIMER_TASK, "phone_sec", true};
  esp_timer_create(&secArgs, &g_secTimer);
  const esp_timer_create_args_t paramArgs = {askForSlowLink, nullptr, ESP_TIMER_TASK, "phone_param", true};
  esp_timer_create(&paramArgs, &g_paramTimer);
}

void phoneTimeOnSync(uint8_t ownAddrType) {
  g_ownAddrType = ownAddrType;
  g_conn = BLE_HS_CONN_HANDLE_NONE;
  g_resting = false;
  g_firstWindow = true;
  advertise();
}

bool phoneConnected() { return g_conn != BLE_HS_CONN_HANDLE_NONE; }

}  // namespace ble

#else

namespace ble {
void phoneTimeConfigure() {}
void phoneTimeOnSync(uint8_t) {}
bool phoneConnected() { return false; }
}  // namespace ble

#endif
#endif
