#ifndef HOST_TEST
#include "victron/protect_link.hpp"
#include "victron/shunt_link.hpp"
#include "ble/phone_time.hpp"
#include "board/board.hpp"
#include "level/level.hpp"
#include "store/settings.hpp"
#include "ui/screen.hpp"

#include <atomic>
#include <cmath>
#include <ctime>
#include <string>

#include "lvgl.h"

#include "config.hpp"
#include "clock.hpp"
#include "ui/format.hpp"

#if UI_SCALE == 2
LV_FONT_DECLARE(font_montserrat_52)
LV_FONT_DECLARE(font_montserrat_96_digits)
LV_FONT_DECLARE(font_montserrat_240_time)
LV_FONT_DECLARE(font_montserrat_176_time)
#endif

namespace ui {

using ble::AcCmdState;
using ble::LinkState;

namespace {
constexpr uint32_t C_BG = 0x0b0f14, C_TEXT = 0xe8eef5, C_MUTED = 0x8a94a0, C_PANEL = 0x1d2733;
constexpr uint32_t C_GREEN = 0x4cd37a, C_AMBER = 0xffb547, C_GREY = 0x394552, C_BLUE = 0x3fa9f5;
constexpr uint32_t C_GREEN_DARK = 0x1a3b27;
// AC pill when off. A neutral dark grey: this panel renders dark blue-greys
// (such as C_PANEL) as a strong blue.
constexpr uint32_t C_PILL_OFF = 0x2f3133;

// The layout below is in 240x240 units (the round panel); K scales it for
// larger screens, with fonts to match.
constexpr int K = UI_SCALE;
#if UI_SCALE == 2
const lv_font_t* const F12 = &lv_font_montserrat_24;
const lv_font_t* const F14 = &lv_font_montserrat_28;
const lv_font_t* const F20 = &lv_font_montserrat_40;
const lv_font_t* const F26 = &font_montserrat_52;
const lv_font_t* const F48 = &font_montserrat_96_digits;  // digits and "-" only
const lv_font_t* const F_ICON = &lv_font_montserrat_48;   // has the Bluetooth symbol
#else
const lv_font_t* const F12 = &lv_font_montserrat_12;
const lv_font_t* const F14 = &lv_font_montserrat_14;
const lv_font_t* const F20 = &lv_font_montserrat_20;
const lv_font_t* const F26 = &lv_font_montserrat_26;
const lv_font_t* const F48 = &lv_font_montserrat_48;
const lv_font_t* const F_ICON = &lv_font_montserrat_26;
#endif

AcGesture* g_gesture = nullptr;
ScreenCallbacks g_cb;
Snapshot g_last;
bool g_haveLast = false;

lv_obj_t *g_arc, *g_lblSoc, *g_lblPct, *g_lblTime;
lv_obj_t *g_lblInVal, *g_lblOutVal, *g_lblInHdr, *g_lblOutHdr;
lv_obj_t *g_pill, *g_pillLbl;
lv_obj_t *g_bindOverlay, *g_bindDot;

// AC command handshake with the link: after a toggle request we wait to see the
// link go non-Idle and back to Idle before telling the gesture it is finished.
bool g_awaitSending = false;
uint32_t g_requestMs = 0;

std::string g_cache[10];

void setText(lv_obj_t* lbl, int slot, const std::string& text) {
  if (g_cache[slot] == text) return;
  g_cache[slot] = text;
  lv_label_set_text(lbl, text.c_str());
}

// LVGL style setters invalidate the object even when the value is unchanged,
// so every per-frame style write goes through a cached setter.
template <typename T>
bool changed(T& slot, T value) {
  if (slot == value) return false;
  slot = value;
  return true;
}
uint32_t g_arcColor = 0xffffffffu, g_pillBg = 0, g_pillFg = 0, g_bindDotColor = 0;
int g_valueOpa = -1, g_lastSoc = -1, g_timeBig = -1;
uint32_t g_timeColor = 0;
bool g_bindHidden = true, g_connHidden = true;
// No time remaining to show (nothing flowing, or pass-through): the time line
// is hidden and the BATTERY caption and percentage move down to sit midway
// between the top of the ring and IN/OUT. This is the layout a connection
// starts in; it changes once the battery is charging or discharging.
int g_idleView = -1;
constexpr int SOC_Y = 44, IDLE_SHIFT_Y = 24;

// Connecting screen: two ripple rings spreading from a pulsing Bluetooth icon.
lv_obj_t *g_connOverlay, *g_connIcon, *g_connText, *g_connHint;
lv_obj_t* g_ripple[2];
constexpr int RIPPLE_MIN = 46, RIPPLE_MAX = 150, RIPPLE_MS = 2200, CONN_CENTER_DY = -24;

void rippleExec(void* obj, int32_t v) {  // v: 0..1000 through one ripple
  auto* o = static_cast<lv_obj_t*>(obj);
  const int size = K * (RIPPLE_MIN + (RIPPLE_MAX - RIPPLE_MIN) * v / 1000);
  lv_obj_set_size(o, size, size);
  lv_obj_set_style_border_opa(o, static_cast<lv_opa_t>(255 * (1000 - v) / 1000), 0);
}

void iconExec(void* obj, int32_t v) {
  lv_obj_set_style_text_opa(static_cast<lv_obj_t*>(obj), static_cast<lv_opa_t>(v), 0);
}

void connAnimate(bool run) {
  for (lv_obj_t* r : g_ripple) lv_anim_delete(r, rippleExec);
  lv_anim_delete(g_connIcon, iconExec);
  if (!run) return;
  for (int i = 0; i < 2; ++i) {
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, g_ripple[i]);
    lv_anim_set_exec_cb(&a, rippleExec);
    lv_anim_set_values(&a, 0, 1000);
    lv_anim_set_duration(&a, RIPPLE_MS);
    lv_anim_set_delay(&a, i * RIPPLE_MS / 2);  // the second ring follows half a beat behind
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
  }
  lv_anim_t p;
  lv_anim_init(&p);
  lv_anim_set_var(&p, g_connIcon);
  lv_anim_set_exec_cb(&p, iconExec);
  lv_anim_set_values(&p, 255, 110);
  lv_anim_set_duration(&p, RIPPLE_MS / 2);
  lv_anim_set_playback_duration(&p, RIPPLE_MS / 2);
  lv_anim_set_repeat_count(&p, LV_ANIM_REPEAT_INFINITE);
  lv_anim_set_path_cb(&p, lv_anim_path_ease_in_out);
  lv_anim_start(&p);
}

// Settings panel. On the round panel it slides in from the right on a swipe
// left and out on a swipe right. On a screen with room beside the gauge a cog
// in the top right corner shows it at once, and turns into a cross to close it.
lv_obj_t *g_settings, *g_sleepSwitch, *g_sleepHint;
lv_obj_t *g_cogIcon = nullptr, *g_crossIcon = nullptr;  // null on the round panel
lv_obj_t* g_tempBox = nullptr;   // S2000 temperature, bottom right; null on the round panel
lv_obj_t* g_lblTemp = nullptr;
lv_obj_t* g_lblClock = nullptr;  // time of day, top left; null on the round panel
bool g_settingsOpen = false;
constexpr int SETTINGS_SLIDE_MS = 220;

void settingsXExec(void* obj, int32_t x) { lv_obj_set_x(static_cast<lv_obj_t*>(obj), x); }
void settingsHideWhenClosed(lv_anim_t*) {
  if (!g_settingsOpen) lv_obj_set_hidden(g_settings, true);
}

void settingsShow(bool open, bool animate) {
  if (open == g_settingsOpen) return;
  g_settingsOpen = open;
  if (g_cogIcon) {
    lv_obj_set_hidden(g_cogIcon, open);
    lv_obj_set_hidden(g_crossIcon, !open);
  }
  lv_anim_delete(g_settings, settingsXExec);
  if (!animate) {
    lv_obj_set_x(g_settings, open ? 0 : K * 240);
    lv_obj_set_hidden(g_settings, !open);
    return;
  }
  lv_obj_set_hidden(g_settings, false);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, g_settings);
  lv_anim_set_exec_cb(&a, settingsXExec);
  lv_anim_set_values(&a, lv_obj_get_x(g_settings), open ? 0 : K * 240);
  lv_anim_set_duration(&a, SETTINGS_SLIDE_MS);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_set_completed_cb(&a, settingsHideWhenClosed);
  lv_anim_start(&a);
}

// The clock screen (wide screens only): a swipe left on the gauge shows it and
// a swipe right goes back. It covers the whole screen with the time in very
// large digits and a Night switch. Night mode is for a dark room: a black
// screen with everything in a dim red. The backlight on this board can only be
// on or off, so the colours are all there is to dim with. (Pulsing the
// backlight's enable line through the I/O expander was tried: its driver
// stays dark even at 8 ms on in every 10 ms, so it cannot be dimmed that way.)
lv_obj_t* g_clock = nullptr;  // null on the round panel
lv_obj_t *g_clockTime, *g_clockAmPm, *g_clockMsg, *g_nightSwitch, *g_nightLbl, *g_clockBatt;
lv_obj_t *g_clockGlass, *g_clockLeft;  // hourglass and time to empty, shown while discharging
lv_obj_t *g_battIcon, *g_battBody, *g_battNub, *g_battFill;  // battery outline that fills to match
std::string g_clockBattShown, g_clockLeftShown;
// The battery and the hourglass are drawn here, not taken from the symbol
// font, so that they match: outlines with the same stroke, the same height.
constexpr int ICON_LINE = 4, BATT_W = 50, BATT_H = 30, BATT_INNER = BATT_W - 2 * ICON_LINE - 6;
// An hourglass drawn as one stroke: across the top, down to the opposite
// corner, across the bottom and back up.
const lv_point_precise_t HOURGLASS_PTS[] = {{2, 2}, {24, 2}, {2, 28}, {24, 28}, {2, 2}};
bool g_clockOpen = false, g_clockNight = false;
std::atomic<bool> g_keepAwake{false};
std::string g_clockShown;
// The panel has 32 levels of red; these are levels 9 and 4.
constexpr uint32_t C_NIGHT = 0x480000, C_NIGHT_DIM = 0x200000;

void clockApplyMode() {
  const bool n = g_clockNight;
  lv_obj_set_style_bg_color(g_clock, lv_color_hex(n ? 0x000000 : C_BG), 0);
  lv_obj_set_style_text_color(g_clockTime, lv_color_hex(n ? C_NIGHT : C_TEXT), 0);
  for (lv_obj_t* o : {g_clockAmPm, g_clockMsg, g_nightLbl, g_clockBatt, g_clockLeft})
    lv_obj_set_style_text_color(o, lv_color_hex(n ? C_NIGHT : C_MUTED), 0);
  lv_obj_set_style_line_color(g_clockGlass, lv_color_hex(n ? C_NIGHT : C_MUTED), 0);
  lv_obj_set_style_border_color(g_battBody, lv_color_hex(n ? C_NIGHT : C_MUTED), 0);
  lv_obj_set_style_bg_color(g_battNub, lv_color_hex(n ? C_NIGHT : C_MUTED), 0);
  lv_obj_set_style_bg_color(g_battFill, lv_color_hex(n ? C_NIGHT : C_MUTED), 0);
  lv_obj_set_style_bg_color(g_nightSwitch, lv_color_hex(n ? C_NIGHT_DIM : C_PILL_OFF), LV_PART_MAIN);
  lv_obj_set_style_bg_color(g_nightSwitch, lv_color_hex(n ? C_NIGHT_DIM : C_BLUE), LV_PART_INDICATOR | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(g_nightSwitch, lv_color_hex(n ? C_NIGHT : C_TEXT), LV_PART_KNOB);
}

void clockRender(const Snapshot& s);

// The SmartShunt screens (wide screens only), for a Victron SmartShunt whose
// readings the Bluetooth side picks up from its broadcasts. A swipe right on
// the gauge swaps it for a second gauge in the same style: a ring for the
// state of charge, the percentage, and watts in and out. The corners keep the
// time and the settings cog; an icon in the bottom left says which battery is
// showing (a power station for the S2000, a caravan for the SmartShunt). A
// swipe up shows every reading as a list; a swipe down goes back. A swipe
// left returns to the S2000's gauge.
lv_obj_t* g_shunt = nullptr;  // null on the round panel
lv_obj_t *g_shuntStats, *g_shuntStatus, *g_shuntStatsStatus, *g_shuntVal[11], *g_shuntAuxName;
lv_obj_t *g_shuntArc, *g_shuntSoc, *g_shuntPct, *g_shuntTime, *g_shuntIn, *g_shuntOut, *g_shuntVolts;
std::string g_shuntShown[32];  // 6 to 12 the gauge, 20 to 30 the list, 31 the aux name
lv_obj_t *g_iconS2000 = nullptr, *g_iconCaravan = nullptr;
uint32_t g_shuntColor[11], g_shuntRing = 0, g_shuntStatusColor = 0;
const lv_font_t* g_shuntAlarmFont = nullptr;
int g_shuntArcValue = -1, g_shuntIdle = -1;
bool g_shuntOpen = false, g_shuntStatsOpen = false;

// The row of device icons on the connecting screen; see connRowRender.
lv_obj_t* g_connRow = nullptr;  // null on the round panel
lv_obj_t* g_connDev[3];
uint32_t g_connDevColor[3] = {0, 0, 0};
int g_connRowShown = -1;

// The switch for the caravan's loads, on the SmartShunt gauge where the
// S2000's has its AC pill. It works a Victron Smart BatteryProtect; there is
// none unless one is set up in secrets.hpp. A first tap asks "Turn off?" (or
// on) and a second within five seconds does it.
lv_obj_t *g_battPill = nullptr, *g_battLbl = nullptr;
std::string g_battText;
uint32_t g_battBg = 0, g_battFg = 0, g_battArmedAt = 0, g_battAskedAt = 0;
bool g_battSwitching = false;
constexpr uint32_t BATT_CONFIRM_MS = 5000, BATT_FAIL_SHOW_MS = 4000, BATT_RECHECK_MS = 5 * 60 * 1000;

void onBattPill(lv_event_t*) {
  const victron::ProtectStatus st = victron::protectStatus();
  if (st.busy) return;
  const uint32_t now = lv_tick_get();
  if (!st.known) {  // find out what it is doing before offering to change it
    g_battSwitching = false;
    victron::protectQuery();
    return;
  }
  if (g_battArmedAt && now - g_battArmedAt < BATT_CONFIRM_MS) {
    g_battArmedAt = 0;
    g_battSwitching = true;
    victron::protectSet(!st.on);
  } else {
    g_battArmedAt = now ? now : 1;
  }
}

// A tap anywhere else takes back an unconfirmed "Turn off?".
void onBattCancel(lv_event_t*) { g_battArmedAt = 0; }

void battRender() {
  if (!g_battPill) return;
  const victron::ProtectStatus st = victron::protectStatus();
  const uint32_t now = lv_tick_get();
  if (g_battArmedAt && now - g_battArmedAt >= BATT_CONFIRM_MS) g_battArmedAt = 0;
  std::string text;
  bool lit = false;
  if (st.busy) {
    text = g_battSwitching ? "Switching..." : "Checking...";
  } else if (st.failed && st.finishedMs && now - st.finishedMs < BATT_FAIL_SHOW_MS) {
    text = "No response";
  } else if (g_battArmedAt) {
    text = st.on ? "Turn off?" : "Turn on?";
  } else if (!st.known) {
    text = LV_SYMBOL_POWER " Batt --";
  } else {
    text = st.on ? LV_SYMBOL_POWER " Batt ON" : LV_SYMBOL_POWER " Batt off";
    lit = st.on;
  }
  if (text != g_battText) {
    g_battText = text;
    lv_label_set_text(g_battLbl, text.c_str());
  }
  const uint32_t bg = g_battArmedAt && !st.busy ? C_AMBER : (lit ? C_GREEN_DARK : C_PILL_OFF);
  const uint32_t fg = g_battArmedAt && !st.busy ? C_BG : (lit ? C_GREEN : C_MUTED);
  if (bg != g_battBg) {
    g_battBg = bg;
    lv_obj_set_style_bg_color(g_battPill, lv_color_hex(bg), 0);
  }
  if (fg != g_battFg) {
    g_battFg = fg;
    lv_obj_set_style_text_color(g_battLbl, lv_color_hex(fg), 0);
  }
}

// Asks the BatteryProtect for its state when the gauge is opened, if that is
// not known or is getting old.
void battRefresh() {
  if (!g_battPill) return;
  const victron::ProtectStatus st = victron::protectStatus();
  const uint32_t now = lv_tick_get();
  if (st.busy || (st.known && g_battAskedAt && now - g_battAskedAt < BATT_RECHECK_MS)) return;
  g_battAskedAt = now ? now : 1;
  g_battSwitching = false;
  victron::protectQuery();
}

void shuntText(int slot, lv_obj_t* label, const std::string& text) {
  if (text == g_shuntShown[slot]) return;
  g_shuntShown[slot] = text;
  lv_label_set_text(label, text.c_str());
}

void shuntRender() {
  if (!g_shunt || !g_shuntOpen) return;
  victron::Reading r;
  const victron::ShuntState st = victron::shuntStatus(r);
  const bool live = st == victron::ShuntState::Live;
  if (!live) r = victron::Reading{};  // readings that have stopped arriving are not shown
  const char* status = "";
  switch (st) {
    case victron::ShuntState::NotSeen: status = "Searching"; break;
    case victron::ShuntState::NoKey: status = "Found: key needed"; break;
    case victron::ShuntState::WrongKey: status = "Key does not match"; break;
    case victron::ShuntState::Stale: status = "No signal"; break;
    case victron::ShuntState::Live: break;
  }
  shuntText(6, g_shuntStatus, status);
  // The list's top line says what the battery is doing while all is well.
  uint32_t statusColor = C_AMBER;
  const char* statsStatus = status;
  if (live) {
    statusColor = C_MUTED;
    statsStatus = !r.milliamps ? "" : (*r.milliamps > 50 ? "Charging" : (*r.milliamps < -50 ? "Discharging" : "Idle"));
  }
  shuntText(7, g_shuntStatsStatus, statsStatus);
  if (statusColor != g_shuntStatusColor) {
    g_shuntStatusColor = statusColor;
    lv_obj_set_style_text_color(g_shuntStatsStatus, lv_color_hex(statusColor), 0);
  }
  // Charging in green, discharging in amber, as on the S2000's gauge.
  const bool charging = r.milliamps && *r.milliamps > 50, discharging = r.milliamps && *r.milliamps < -50;

  if (g_shuntStatsOpen) {
    const int rssi = victron::shuntRssi();
    // Current and power are split into what is coming in and what is going
    // out, as on the S2000's list.
    victron::Reading in = r, out = r;
    if (r.milliamps) {
      in.milliamps = *r.milliamps > 0 ? *r.milliamps : 0;
      out.milliamps = *r.milliamps < 0 ? -*r.milliamps : 0;
    }
    const std::string text[11] = {victron::formatSoc(r),
                                  victron::formatVolts(r),
                                  victron::formatConsumed(r),
                                  victron::formatRemaining(r),
                                  victron::formatAux(r),
                                  live ? victron::alarmText(r.alarm) : "--",
                                  victron::formatAmps(in),
                                  victron::formatPower(in),
                                  live && rssi ? std::to_string(rssi) + " dBm" : "--",
                                  victron::formatAmps(out),
                                  victron::formatPower(out)};
    // An alarm is in amber, and in smaller type so that its words fit.
    const bool alarm = live && r.alarm != 0;
    const lv_font_t* alarmFont = alarm ? F14 : F20;
    if (alarmFont != g_shuntAlarmFont) {
      g_shuntAlarmFont = alarmFont;
      lv_obj_set_style_text_font(g_shuntVal[5], alarmFont, 0);
    }
    for (int i = 0; i < 11; ++i) shuntText(20 + i, g_shuntVal[i], text[i]);
    const uint32_t alarmColor = alarm ? C_AMBER : C_TEXT;
    if (alarmColor != g_shuntColor[5]) {
      g_shuntColor[5] = alarmColor;
      lv_obj_set_style_text_color(g_shuntVal[5], lv_color_hex(alarmColor), 0);
    }
    shuntText(31, g_shuntAuxName, victron::auxName(r));
    return;
  }

  // The gauge. The ring and the big number show whole percent.
  const int soc = r.socTenths ? (*r.socTenths + 5) / 10 : -1;
  if (soc != g_shuntArcValue) {
    g_shuntArcValue = soc;
    lv_arc_set_value(g_shuntArc, soc < 0 ? 0 : soc);
  }
  const uint32_t ring = !live ? C_GREY : (charging ? C_GREEN : (discharging ? C_AMBER : C_BLUE));
  if (ring != g_shuntRing) {
    g_shuntRing = ring;
    lv_obj_set_style_arc_color(g_shuntArc, lv_color_hex(ring), LV_PART_INDICATOR);
  }
  const std::string socText = soc < 0 ? "--" : std::to_string(soc);
  if (socText != g_shuntShown[8]) {
    shuntText(8, g_shuntSoc, socText);
    lv_obj_update_layout(g_shuntSoc);
    lv_obj_align_to(g_shuntPct, g_shuntSoc, LV_ALIGN_OUT_RIGHT_BOTTOM, K * 2, K * -8);
  }
  // Time to empty, only while there is one. Without it the percentage moves
  // down into the space, as on the S2000's gauge.
  const int idle = r.minutesLeft ? 0 : 1;
  if (idle != g_shuntIdle) {
    g_shuntIdle = idle;
    lv_obj_set_hidden(g_shuntTime, idle);
    lv_obj_align(g_shuntSoc, LV_ALIGN_TOP_MID, K * -8, K * (SOC_Y + (idle ? IDLE_SHIFT_Y : 0)));
    lv_obj_update_layout(g_shuntSoc);
    lv_obj_align_to(g_shuntPct, g_shuntSoc, LV_ALIGN_OUT_RIGHT_BOTTOM, K * 2, K * -8);
  }
  shuntText(9, g_shuntTime, r.minutesLeft ? victron::formatRemaining(r) : "");
  const auto watts = victron::powerWatts(r);
  shuntText(10, g_shuntIn, !watts ? "-- W" : std::to_string(*watts > 0 ? *watts : 0) + " W");
  shuntText(11, g_shuntOut, !watts ? "-- W" : std::to_string(*watts < 0 ? -*watts : 0) + " W");
  shuntText(12, g_shuntVolts, r.centivolts ? victron::formatVolts(r) : "");
  battRender();
}

void shuntStatsShow(bool open) {
  if (!g_shunt || open == g_shuntStatsOpen) return;
  g_shuntStatsOpen = open;
  shuntRender();  // filled in before it is shown
  lv_obj_set_hidden(g_shuntStats, !open);
}

void shuntShow(bool open) {
  if (!g_shunt || open == g_shuntOpen) return;
  if (!open) shuntStatsShow(false);
  g_shuntOpen = open;
  if (open) {
    battRefresh();
    shuntRender();  // filled in before it is shown
  } else {
    g_battArmedAt = 0;
  }
  lv_obj_set_hidden(g_shunt, !open);
  lv_obj_set_hidden(g_shuntStatus, !open);
  lv_obj_set_hidden(g_iconCaravan, !open);
  lv_obj_set_hidden(g_iconS2000, open);
  g_connRowShown = -1;  // the connecting row works out afresh what shows
  if (open && g_tempBox) lv_obj_set_hidden(g_tempBox, true);  // that is the S2000's temperature
}

// The two icons are outlines drawn in a 64 x 44 box.
lv_obj_t* iconBox(lv_obj_t* parent) {
  lv_obj_t* box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box, 64, 44);
  lv_obj_set_clickable(box, false);
  lv_obj_align(box, LV_ALIGN_BOTTOM_LEFT, K * 12, K * -9);
  return box;
}
void iconLine(lv_obj_t* box, const lv_point_precise_t* pts, uint32_t n) {
  lv_obj_t* l = lv_line_create(box);
  lv_line_set_points(l, pts, n);
  lv_obj_set_style_line_width(l, 3, 0);
  lv_obj_set_style_line_rounded(l, true, 0);
  lv_obj_set_style_line_color(l, lv_color_hex(C_MUTED), 0);
}
lv_obj_t* iconShape(lv_obj_t* box, int x, int y, int w, int h, int radius, bool filled) {
  lv_obj_t* o = lv_obj_create(box);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_radius(o, radius, 0);
  lv_obj_set_style_bg_color(o, lv_color_hex(filled ? C_MUTED : C_BG), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  if (!filled) {
    lv_obj_set_style_border_width(o, 3, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(C_MUTED), 0);
  }
  lv_obj_set_clickable(o, false);
  return o;
}

// Recolours an icon: its lines, its outlines and its filled parts.
void iconSetColor(lv_obj_t* box, uint32_t color) {
  const lv_color_t c = lv_color_hex(color);
  for (uint32_t i = 0; i < lv_obj_get_child_count(box); ++i) {
    lv_obj_t* o = lv_obj_get_child(box, i);
    if (lv_obj_check_type(o, &lv_line_class)) lv_obj_set_style_line_color(o, c, 0);
    else if (lv_obj_get_style_border_width(o, LV_PART_MAIN) > 0) lv_obj_set_style_border_color(o, c, 0);
    else lv_obj_set_style_bg_color(o, c, 0);
  }
}

// A phone: an upright outline with a bar near the bottom.
lv_obj_t* makePhoneIcon(lv_obj_t* parent) {
  lv_obj_t* box = iconBox(parent);
  lv_obj_set_size(box, 28, 46);
  iconShape(box, 1, 1, 26, 44, 6, false);
  iconShape(box, 9, 36, 10, 3, 1, true);
  return box;
}

// While the gauge is connecting, the bottom of the screen shows the three
// things it talks to: the S2000, the SmartShunt and the phone. Each is grey
// until it is connected, then blue.

void connRowRender(bool connecting, LinkState link) {
  if (!g_connRow) return;
  const bool show = connecting && !g_shuntOpen;
  if (g_connRowShown != (show ? 1 : 0)) {
    g_connRowShown = show ? 1 : 0;
    lv_obj_set_hidden(g_connRow, !show);
    lv_obj_set_hidden(g_iconS2000, show || g_shuntOpen);  // it is in the row instead
  }
  if (!show) return;
  victron::Reading r;
  const bool up[3] = {link == LinkState::Negotiating || link == LinkState::Subscribing || link == LinkState::BindPrompt,
                      victron::shuntStatus(r) == victron::ShuntState::Live, ble::phoneConnected()};
  for (int i = 0; i < 3; ++i) {
    const uint32_t color = up[i] ? C_BLUE : C_GREY;
    if (color == g_connDevColor[i]) continue;
    g_connDevColor[i] = color;
    iconSetColor(g_connDev[i], color);
  }
}

// A caravan from the side: body, window, wheel and tow bar.
lv_obj_t* makeCaravanIcon(lv_obj_t* parent) {
  static const lv_point_precise_t BODY[] = {{4, 30}, {4, 10}, {8, 6}, {40, 6}, {50, 16}, {50, 30}, {4, 30}};
  static const lv_point_precise_t TOWBAR[] = {{50, 28}, {62, 28}, {62, 33}};
  lv_obj_t* box = iconBox(parent);
  iconLine(box, BODY, 7);
  iconLine(box, TOWBAR, 3);
  iconShape(box, 12, 12, 14, 9, 2, false);            // window
  iconShape(box, 20, 24, 14, 14, LV_RADIUS_CIRCLE, false);  // wheel
  return box;
}

// The S2000 from the front: an upright case with its display near the top
// and a row of sockets low down.
lv_obj_t* makeStationIcon(lv_obj_t* parent) {
  lv_obj_t* box = iconBox(parent);
  lv_obj_set_height(box, 52);  // taller than the caravan; it grows upwards
  iconShape(box, 2, 1, 34, 50, 6, false);   // case
  iconShape(box, 9, 9, 20, 13, 2, false);   // display
  iconShape(box, 11, 36, 16, 5, 2, true);   // sockets
  return box;
}

// A full-screen page that covers whatever is under it: the list of readings.
lv_obj_t* shuntPage(lv_obj_t* parent, lv_obj_t** status) {
  lv_obj_t* page = lv_obj_create(parent);
  lv_obj_remove_style_all(page);
  lv_obj_set_size(page, lv_pct(100), lv_pct(100));
  lv_obj_set_style_bg_color(page, lv_color_hex(C_BG), 0);
  lv_obj_set_style_bg_opa(page, LV_OPA_COVER, 0);
  lv_obj_set_scrollable(page, false);
  lv_obj_set_clickable(page, true);  // nothing underneath can be pressed
  lv_obj_t* title = lv_label_create(page);
  lv_obj_set_style_text_font(title, F12, 0);
  lv_obj_set_style_text_color(title, lv_color_hex(C_MUTED), 0);
  lv_label_set_text(title, "Caravan");
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, K * 12, K * 11);
  *status = lv_label_create(page);
  lv_obj_set_style_text_font(*status, F12, 0);
  lv_obj_set_style_text_color(*status, lv_color_hex(C_AMBER), 0);
  lv_label_set_text(*status, "");
  lv_obj_align(*status, LV_ALIGN_TOP_RIGHT, K * -12, K * 11);
  return page;
}

lv_obj_t* makeLabel(lv_obj_t* parent, const lv_font_t* font, uint32_t color, int y);

void shuntCreate(lv_obj_t* screen, lv_obj_t* gaugeBox) {
#if UI_SCALE == 2
  // The gauge: laid out like the S2000's, and covering it. It sits just under
  // the settings panel, so the cog works on it too.
  g_shunt = lv_obj_create(gaugeBox);
  lv_obj_remove_style_all(g_shunt);
  lv_obj_set_size(g_shunt, K * 240, K * 240);
  lv_obj_set_style_bg_color(g_shunt, lv_color_hex(C_BG), 0);
  lv_obj_set_style_bg_opa(g_shunt, LV_OPA_COVER, 0);
  lv_obj_set_scrollable(g_shunt, false);
  lv_obj_set_clickable(g_shunt, true);  // the S2000's gauge underneath cannot be pressed
  lv_obj_move_to_index(g_shunt, lv_obj_get_index(g_settings));
  lv_obj_t* box = g_shunt;
  // In the corners of the screen: which battery this is, and what is wrong
  // when there are no readings.
  g_iconS2000 = makeStationIcon(screen);
  g_iconCaravan = makeCaravanIcon(screen);
  lv_obj_set_hidden(g_iconCaravan, true);
  g_connRow = lv_obj_create(screen);
  lv_obj_remove_style_all(g_connRow);
  lv_obj_set_size(g_connRow, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(g_connRow, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(g_connRow, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(g_connRow, K * 14, 0);
  lv_obj_align(g_connRow, LV_ALIGN_BOTTOM_MID, 0, K * -3);
  lv_obj_set_clickable(g_connRow, false);
  g_connDev[0] = makeStationIcon(g_connRow);
  lv_obj_set_width(g_connDev[0], 38);  // just the drawing, so the row is evenly spaced
  g_connDev[1] = makeCaravanIcon(g_connRow);
  g_connDev[2] = makePhoneIcon(g_connRow);
  lv_obj_set_hidden(g_connRow, true);
  g_shuntStatus = lv_label_create(screen);
  lv_obj_set_style_text_font(g_shuntStatus, F12, 0);
  lv_obj_set_style_text_color(g_shuntStatus, lv_color_hex(C_AMBER), 0);
  lv_label_set_text(g_shuntStatus, "");
  lv_obj_align(g_shuntStatus, LV_ALIGN_BOTTOM_RIGHT, K * -12, K * -11);
  lv_obj_set_hidden(g_shuntStatus, true);
  g_shuntArc = lv_arc_create(box);
  lv_obj_set_size(g_shuntArc, K * 236, K * 236);
  lv_obj_align(g_shuntArc, LV_ALIGN_CENTER, 0, K * 1);
  lv_arc_set_rotation(g_shuntArc, 270);
  lv_arc_set_bg_angles(g_shuntArc, 0, 360);
  lv_arc_set_range(g_shuntArc, 0, 100);
  lv_arc_set_value(g_shuntArc, 0);
  lv_obj_remove_style(g_shuntArc, nullptr, LV_PART_KNOB);
  lv_obj_set_clickable(g_shuntArc, false);
  lv_obj_set_style_arc_width(g_shuntArc, K * 12, LV_PART_MAIN);
  lv_obj_set_style_arc_width(g_shuntArc, K * 12, LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(g_shuntArc, true, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(g_shuntArc, lv_color_hex(C_PANEL), LV_PART_MAIN);
  lv_obj_set_style_arc_color(g_shuntArc, lv_color_hex(C_GREY), LV_PART_INDICATOR);
  g_shuntRing = C_GREY;

  g_shuntSoc = makeLabel(box, F48, C_TEXT, SOC_Y);
  lv_label_set_text(g_shuntSoc, "--");
  g_shuntShown[8] = "--";
  lv_obj_align(g_shuntSoc, LV_ALIGN_TOP_MID, K * -8, K * SOC_Y);
  g_shuntPct = lv_label_create(box);
  lv_obj_set_style_text_font(g_shuntPct, F20, 0);
  lv_obj_set_style_text_color(g_shuntPct, lv_color_hex(C_TEXT), 0);
  lv_label_set_text(g_shuntPct, "%");
  lv_obj_align_to(g_shuntPct, g_shuntSoc, LV_ALIGN_OUT_RIGHT_BOTTOM, K * 2, K * -8);
  g_shuntTime = makeLabel(box, F12, C_AMBER, 112);
  lv_obj_t* inHdr = makeLabel(box, F12, C_MUTED, 136);
  lv_obj_align(inHdr, LV_ALIGN_TOP_MID, K * -45, K * 136);
  lv_label_set_text(inHdr, "IN");
  lv_obj_t* outHdr = makeLabel(box, F12, C_MUTED, 136);
  lv_obj_align(outHdr, LV_ALIGN_TOP_MID, K * 45, K * 136);
  lv_label_set_text(outHdr, "OUT");
  g_shuntIn = makeLabel(box, F20, C_GREEN, 150);
  lv_obj_align(g_shuntIn, LV_ALIGN_TOP_MID, K * -45, K * 150);
  g_shuntOut = makeLabel(box, F20, C_AMBER, 150);
  lv_obj_align(g_shuntOut, LV_ALIGN_TOP_MID, K * 45, K * 150);
  // Battery voltage where the S2000's gauge has its AC button.
  g_shuntVolts = makeLabel(box, F14, C_MUTED, 186);
  if (victron::protectStatus().configured) {
    // With a BatteryProtect set up its switch goes there instead; the
    // voltage is on the list of readings.
    lv_obj_set_hidden(g_shuntVolts, true);
    g_battPill = lv_obj_create(box);
    lv_obj_remove_style_all(g_battPill);
    lv_obj_set_size(g_battPill, K * 100, K * 28);
    lv_obj_align(g_battPill, LV_ALIGN_TOP_MID, 0, K * 178);
    lv_obj_set_style_radius(g_battPill, K * 14, 0);
    lv_obj_set_style_bg_opa(g_battPill, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(g_battPill, lv_color_hex(C_PILL_OFF), 0);
    g_battBg = C_PILL_OFF;
    lv_obj_set_scrollable(g_battPill, false);
    lv_obj_set_clickable(g_battPill, true);
    lv_obj_add_event_cb(g_battPill, onBattPill, LV_EVENT_SHORT_CLICKED, nullptr);
    lv_obj_add_event_cb(g_shunt, onBattCancel, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(screen, onBattCancel, LV_EVENT_PRESSED, nullptr);
    g_battLbl = lv_label_create(g_battPill);
    lv_obj_set_style_text_font(g_battLbl, F12, 0);
    lv_obj_set_style_text_color(g_battLbl, lv_color_hex(C_MUTED), 0);
    g_battFg = C_MUTED;
    lv_label_set_text(g_battLbl, "");
    lv_obj_center(g_battLbl);
    lv_obj_set_clickable(g_battLbl, false);
  }
  lv_obj_set_hidden(g_shunt, true);

  // Every reading, laid out like the S2000's list: three columns, a small
  // name above each value.
  g_shuntStats = shuntPage(screen, &g_shuntStatsStatus);
  g_shuntStatusColor = C_AMBER;
  static const char* const NAMES[11] = {"Battery",    "Voltage",  "Consumed", "Remaining",   "Aux input", "Alarm",
                                        "Current in", "Power in", "Signal",   "Current out", "Power out"};
  const int width = lv_display_get_horizontal_resolution(nullptr);
  const int top = K * 40, rowHeight = (K * 240 - top - K * 4) / 4;
  for (int i = 0; i < 11; ++i) {
    const int x = (i % 3) * (width - K * 12) / 3 + K * 12, y = top + (i / 3) * rowHeight;
    lv_obj_t* name = lv_label_create(g_shuntStats);
    lv_obj_set_style_text_font(name, F12, 0);
    lv_obj_set_style_text_color(name, lv_color_hex(C_MUTED), 0);
    lv_label_set_text(name, NAMES[i]);
    lv_obj_set_pos(name, x, y);
    if (i == 4) g_shuntAuxName = name;
    g_shuntVal[i] = lv_label_create(g_shuntStats);
    lv_obj_set_style_text_font(g_shuntVal[i], F20, 0);
    // What comes in is green and what goes out amber, as on the S2000's list.
    g_shuntColor[i] = (i == 6 || i == 7) ? C_GREEN : (i >= 9 ? C_AMBER : C_TEXT);
    lv_obj_set_style_text_color(g_shuntVal[i], lv_color_hex(g_shuntColor[i]), 0);
    lv_label_set_text(g_shuntVal[i], "--");
    g_shuntShown[20 + i] = "--";
    lv_obj_set_pos(g_shuntVal[i], x, y + K * 15);
  }
  g_shuntShown[31] = "Aux input";
  g_shuntAlarmFont = F20;
  lv_obj_set_hidden(g_shuntStats, true);
#else
  (void)screen;
  (void)gaugeBox;
#endif
}

void clockShow(bool open) {
  if (!g_clock || open == g_clockOpen) return;
  g_clockOpen = open;
  g_keepAwake.store(open);  // a clock that turns itself off is no use
  g_clockShown.clear();
  // Fill it in before it is shown, so it never appears with stale contents.
  if (open && g_haveLast) clockRender(g_last);
  lv_obj_set_hidden(g_clock, !g_clockOpen);
}

void onNightSwitch(lv_event_t*) {
  g_clockNight = lv_obj_has_state(g_nightSwitch, LV_STATE_CHECKED);
  clockApplyMode();
  if (g_cb.onClockNight) g_cb.onClockNight(g_clockNight);
}

// Everything the S2000 reports (wide screens only): a swipe up on its gauge
// shows this list and a swipe down goes back.
lv_obj_t* g_stats = nullptr;  // null on the round panel
lv_obj_t *g_statsStatus, *g_statsVal[12];
std::string g_statsShown[13];
uint32_t g_statsTimeColor = 0;
bool g_statsOpen = false;

void statsText(int slot, lv_obj_t* label, const std::string& text) {
  if (text == g_statsShown[slot]) return;
  g_statsShown[slot] = text;
  lv_label_set_text(label, text.c_str());
}

void statsRender(const Snapshot& s) {
  if (!g_stats || !g_statsOpen) return;
  const bool connected = s.link == LinkState::Live || s.link == LinkState::BoundElsewhere;
  // Readings from a link that has gone are not shown.
  const solix::Telemetry t = connected && s.t ? *s.t : solix::Telemetry{};
  const auto percent = [](std::optional<uint8_t> v) { return v ? std::to_string(*v) + "%" : std::string("--"); };
  // A switched output shows "Off" in place of its watts.
  const auto output = [](std::optional<bool> on, std::optional<uint16_t> w) {
    return on && !*on ? std::string("Off") : formatWatts(w);
  };
  std::string temp = "--", limits = "--", mains = "--";
  if (t.temperatureC) temp = std::to_string(static_cast<int>(*t.temperatureC)) + "\xc2\xb0""C";
  if (t.socMin && t.socMax) limits = std::to_string(*t.socMin) + "-" + std::to_string(*t.socMax) + "%";
  if (t.acInputConnected) mains = *t.acInputConnected ? "Yes" : "No";
  const std::string text[12] = {
      percent(t.soc),          percent(t.health),                 temp,
      formatTimeRemaining(t.timeRemainingTenths, t.charging), limits, mains,
      formatWatts(t.acInW),    formatWatts(t.solarInW),           formatWatts(t.inputW()),
      output(t.acOutputOn, t.acOutW), output(t.usbOutputOn, t.usbW), formatWatts(t.outputW())};
  for (int i = 0; i < 12; ++i) statsText(i, g_statsVal[i], text[i]);
  // Time to full in green and time to empty in amber, as on the gauge.
  const uint32_t timeColor = t.charging == solix::ChargingStatus::Charging
                                 ? C_GREEN
                                 : (t.charging == solix::ChargingStatus::Discharging ? C_AMBER : C_TEXT);
  if (timeColor != g_statsTimeColor) {
    g_statsTimeColor = timeColor;
    lv_obj_set_style_text_color(g_statsVal[3], lv_color_hex(timeColor), 0);
  }
  const char* status = "Not connected";
  if (connected) {
    switch (t.charging) {
      case solix::ChargingStatus::Charging: status = "Charging"; break;
      case solix::ChargingStatus::Discharging: status = "Discharging"; break;
      case solix::ChargingStatus::Idle: status = "Idle"; break;
      default: status = ""; break;
    }
  }
  statsText(12, g_statsStatus, status);
}

void statsShow(bool open) {
  if (!g_stats || open == g_statsOpen) return;
  g_statsOpen = open;
  if (open && g_haveLast) statsRender(g_last);  // filled in before it is shown
  lv_obj_set_hidden(g_stats, !open);
}

void statsCreate(lv_obj_t* screen) {
#if UI_SCALE == 2
  g_stats = lv_obj_create(screen);
  lv_obj_remove_style_all(g_stats);
  lv_obj_set_size(g_stats, lv_pct(100), lv_pct(100));
  lv_obj_set_style_bg_color(g_stats, lv_color_hex(C_BG), 0);
  lv_obj_set_style_bg_opa(g_stats, LV_OPA_COVER, 0);
  lv_obj_set_scrollable(g_stats, false);
  lv_obj_set_clickable(g_stats, true);  // nothing underneath can be pressed
  const auto small = [](lv_obj_t* parent, uint32_t color, const char* text) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, F12, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text);
    return l;
  };
  lv_obj_t* title = small(g_stats, C_MUTED, "S2000");
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, K * 12, K * 11);
  g_statsStatus = small(g_stats, C_MUTED, "");
  lv_obj_align(g_statsStatus, LV_ALIGN_TOP_RIGHT, K * -12, K * 11);

  // Three columns of four readings: a small name above the value.
  static const char* const NAMES[12] = {"Battery", "Health",   "Temperature", "Remaining", "Charge limits", "Mains input",
                                        "AC in",   "Solar in", "Total in",    "AC out",    "USB out",       "Total out"};
  const int width = lv_display_get_horizontal_resolution(nullptr);
  const int top = K * 40, rowHeight = (K * 240 - top - K * 4) / 4;
  for (int i = 0; i < 12; ++i) {
    const int x = (i % 3) * (width - K * 12) / 3 + K * 12, y = top + (i / 3) * rowHeight;
    lv_obj_t* name = small(g_stats, C_MUTED, NAMES[i]);
    lv_obj_set_pos(name, x, y);
    g_statsVal[i] = lv_label_create(g_stats);
    lv_obj_set_style_text_font(g_statsVal[i], F20, 0);
    // Power coming in is green and power going out amber, as on the gauge.
    const uint32_t color = i >= 9 ? C_AMBER : (i >= 6 ? C_GREEN : C_TEXT);
    lv_obj_set_style_text_color(g_statsVal[i], lv_color_hex(color), 0);
    lv_label_set_text(g_statsVal[i], "");
    lv_obj_set_pos(g_statsVal[i], x, y + K * 15);
  }
  g_statsTimeColor = C_TEXT;
  lv_obj_set_hidden(g_stats, true);
#else
  (void)screen;
#endif
}

// The levelling screen (the AMOLED board only, which has a motion sensor): a
// second swipe right, past the SmartShunt. It shows how far the caravan is
// from level: pitch (front to back) on the left and roll (side to side) on
// the right, each as a drawing that tilts with the van, the angle, and which
// end is high. The board may lie flat or stand on its base, with the screen's
// right edge towards the front of the van; holding "Set level" while the van
// is level saves the zero for whichever way it is sitting.
lv_obj_t* g_level = nullptr;  // null on boards without the sensor
bool g_levelOpen = false;
#ifdef BOARD_WAVESHARE_AMOLED_241
// Which way the sensor chip sits on the board: for the screen's right, top
// and front, the chip axis (0 X, 1 Y, 2 Z) and its sign. Measured: standing
// on its base the chip reads +1 g on X, and lying face up -1 g on Z.
constexpr int LEVEL_AXIS[3] = {1, 0, 2};
constexpr float LEVEL_SIGN[3] = {1.0f, 1.0f, -1.0f};
constexpr float LEVEL_DRAW_GAIN = 3.0f, LEVEL_DRAW_MAX = 30.0f;  // the drawings exaggerate the angle
constexpr int LEVEL_BOX_W = 300, LEVEL_BOX_H = 220, LEVEL_CX = 150, LEVEL_CY = 140;
constexpr float LEVEL_UNIT = 2.6f;  // pixels per drawing unit

struct LevelShape {
  const float (*src)[2];
  int n;
  lv_obj_t* line;
  lv_point_precise_t pts[14];
};
// Drawing units, origin where the wheels meet the ground, y downwards.
const float PITCH_GROUND[][2] = {{-50, 0}, {50, 0}};
const float PITCH_BODY[][2] = {{-23, -9}, {-23, -29}, {-19, -33}, {13, -33}, {23, -23}, {23, -9}, {-23, -9}};
const float PITCH_TOWBAR[][2] = {{23, -11}, {36, -11}, {36, -6}};
const float PITCH_WINDOW[][2] = {{-15, -27}, {-2, -27}, {-2, -19}, {-15, -19}, {-15, -27}};
float g_pitchWheel[13][2];  // a circle, filled in when the screen is built
const float ROLL_GROUND[][2] = {{-50, 0}, {50, 0}};
const float ROLL_BODY[][2] = {{-17, -9}, {-17, -33}, {-13, -37}, {13, -37}, {17, -33}, {17, -9}, {-17, -9}};
const float ROLL_WINDOW[][2] = {{-10, -31}, {10, -31}, {10, -23}, {-10, -23}, {-10, -31}};
const float ROLL_WHEEL_L[][2] = {{-15, -9}, {-15, 0}, {-9, 0}, {-9, -9}};
const float ROLL_WHEEL_R[][2] = {{9, -9}, {9, 0}, {15, 0}, {15, -9}};
LevelShape g_pitchShapes[] = {{PITCH_GROUND, 2}, {PITCH_BODY, 7}, {PITCH_TOWBAR, 3}, {PITCH_WINDOW, 5}, {g_pitchWheel, 13}};
LevelShape g_rollShapes[] = {{ROLL_GROUND, 2}, {ROLL_BODY, 7}, {ROLL_WINDOW, 5}, {ROLL_WHEEL_L, 4}, {ROLL_WHEEL_R, 4}};

lv_obj_t *g_levelVal[2], *g_levelText[2], *g_levelPosture, *g_levelHint, *g_levelBtnLabel;
std::string g_levelShown[5];
int g_levelDrawn[2] = {INT32_MIN, INT32_MIN};
uint32_t g_levelColor[2] = {0, 0};
level::Smoother g_levelSmooth;
level::Posture g_levelPosture_ = level::Posture::Flat;
level::Tilt g_levelZero[2], g_levelRaw;
bool g_levelHaveZero[2] = {false, false}, g_levelHaveRaw = false;
uint32_t g_levelReadAt = 0, g_levelSavedAt = 0, g_levelStartedAt = 0;
bool g_levelSettled = false;
float g_levelPrev[3] = {0, 0, 0};
// The sensor's first readings after it is switched on are wrong while its
// filter fills. They are skipped, and the screen shows what it showed last
// time until good ones arrive.
constexpr uint32_t LEVEL_SETTLE_MS = 300;

void levelText(int slot, lv_obj_t* label, const std::string& text) {
  if (text == g_levelShown[slot]) return;
  g_levelShown[slot] = text;
  lv_label_set_text(label, text.c_str());
}

// Turns a drawing anticlockwise by `degrees` about the point where its wheels
// meet the ground.
template <size_t N>
void levelDraw(LevelShape (&shapes)[N], float degrees) {
  const float a = degrees / 57.29578f, c = std::cos(a), sn = std::sin(a);
  for (LevelShape& sh : shapes) {
    for (int i = 0; i < sh.n; ++i) {
      const float x = sh.src[i][0] * LEVEL_UNIT, y = sh.src[i][1] * LEVEL_UNIT;
      sh.pts[i].x = LEVEL_CX + x * c + y * sn;
      sh.pts[i].y = LEVEL_CY - x * sn + y * c;
    }
    lv_line_set_points(sh.line, sh.pts, sh.n);
  }
}

void levelRender(uint32_t nowMs) {
  if (!g_level || !g_levelOpen) return;
  if (nowMs - g_levelReadAt >= 50) {  // 20 readings a second
    g_levelReadAt = nowMs;
    float chip[3];
    bool use = nowMs - g_levelStartedAt >= LEVEL_SETTLE_MS;
    if (use) {
      const bool ok = board::motionRead(chip);
      if (!ok) {
        g_levelHaveRaw = false;
        use = false;
      } else if (!g_levelSettled) {
        // Start from a reading that is plainly gravity (about 1 g in all)
        // and that agrees with the one before it.
        const float g2 = chip[0] * chip[0] + chip[1] * chip[1] + chip[2] * chip[2];
        bool steady = g2 > 0.90f && g2 < 1.10f;
        for (int i = 0; i < 3; ++i) {
          if (std::fabs(chip[i] - g_levelPrev[i]) > 0.01f) steady = false;
          g_levelPrev[i] = chip[i];
        }
        // A board that never holds still starts anyway after two seconds.
        use = g_levelSettled = steady || nowMs - g_levelStartedAt >= 2000;
      }
    }
    if (use) {
      g_levelHaveRaw = true;
      const level::Vec3 up = g_levelSmooth.add({LEVEL_SIGN[0] * chip[LEVEL_AXIS[0]], LEVEL_SIGN[1] * chip[LEVEL_AXIS[1]],
                                               LEVEL_SIGN[2] * chip[LEVEL_AXIS[2]]});
      g_levelPosture_ = level::detectPosture(up, g_levelPosture_);
      g_levelRaw = level::tilt(up, g_levelPosture_);
    }
  }
  const int p = g_levelPosture_ == level::Posture::Standing ? 1 : 0;
  const level::Tilt t = level::relativeTo(g_levelRaw, g_levelZero[p]);
  const float angle[2] = {t.pitch, t.roll};
  for (int i = 0; i < 2; ++i) {
    const int tenths = level::tenths(angle[i]);
    levelText(i, g_levelVal[i], g_levelHaveRaw ? level::formatDegrees(angle[i]) : "--");
    levelText(2 + i, g_levelText[i], !g_levelHaveRaw ? "" : (i == 0 ? level::pitchText(angle[i]) : level::rollText(angle[i])));
    const uint32_t color = !g_levelHaveRaw ? C_MUTED : (std::abs(tenths) <= 2 ? C_GREEN : C_AMBER);
    if (color != g_levelColor[i]) {
      g_levelColor[i] = color;
      lv_obj_set_style_text_color(g_levelVal[i], lv_color_hex(color), 0);
    }
    if (g_levelHaveRaw && tenths != g_levelDrawn[i]) {
      g_levelDrawn[i] = tenths;
      float shown = tenths / 10.0f * LEVEL_DRAW_GAIN;
      shown = shown > LEVEL_DRAW_MAX ? LEVEL_DRAW_MAX : (shown < -LEVEL_DRAW_MAX ? -LEVEL_DRAW_MAX : shown);
      // The pitch drawing has the van's front on the right, so front high is
      // anticlockwise. The roll drawing is seen from behind: left high is clockwise.
      if (i == 0) levelDraw(g_pitchShapes, shown);
      else levelDraw(g_rollShapes, -shown);
    }
  }
  levelText(4, g_levelPosture, !g_levelHaveRaw ? "No sensor" : (p ? "Standing" : "Lying flat"));
  const bool saved = g_levelSavedAt && nowMs - g_levelSavedAt < 2000;
  lv_label_set_text_static(g_levelBtnLabel, saved ? "Saved" : "Hold to set level");
  lv_obj_set_hidden(g_levelHint, g_levelHaveZero[p] || !g_levelHaveRaw);
}

void onLevelSet(lv_event_t*) {
  if (!g_levelHaveRaw) return;
  const int p = g_levelPosture_ == level::Posture::Standing ? 1 : 0;
  g_levelZero[p] = g_levelRaw;
  g_levelHaveZero[p] = true;
  store::saveLevelZero(p, g_levelRaw.pitch, g_levelRaw.roll);
  g_levelSavedAt = lv_tick_get() ? lv_tick_get() : 1;
}
#endif

void levelShow(bool open) {
#ifdef BOARD_WAVESHARE_AMOLED_241
  if (!g_level || open == g_levelOpen) return;
  if (open) {
    board::motionStart();
    g_levelSmooth.reset();
    g_levelSettled = false;
    g_levelPrev[0] = g_levelPrev[1] = g_levelPrev[2] = 0;
    g_levelStartedAt = lv_tick_get();
    g_levelReadAt = g_levelStartedAt - 50;
  } else {
    board::motionStop();
  }
  g_levelOpen = open;
  g_keepAwake.store(open);  // it is watched while the van is being levelled
  if (open) levelRender(lv_tick_get());  // filled in before it is shown
  lv_obj_set_hidden(g_level, !open);
#else
  (void)open;
#endif
}

void levelCreate(lv_obj_t* screen) {
#ifdef BOARD_WAVESHARE_AMOLED_241
  for (int p = 0; p < 2; ++p) g_levelHaveZero[p] = store::loadLevelZero(p, g_levelZero[p].pitch, g_levelZero[p].roll);
  for (int i = 0; i < 13; ++i) {  // the side view's wheel: a circle sitting on the ground
    const float a = i * 6.2831853f / 12;
    g_pitchWheel[i][0] = 7 * std::cos(a);
    g_pitchWheel[i][1] = -7 + 7 * std::sin(a);
  }
  g_level = lv_obj_create(screen);
  lv_obj_remove_style_all(g_level);
  lv_obj_set_size(g_level, lv_pct(100), lv_pct(100));
  lv_obj_set_style_bg_color(g_level, lv_color_hex(C_BG), 0);
  lv_obj_set_style_bg_opa(g_level, LV_OPA_COVER, 0);
  lv_obj_set_scrollable(g_level, false);
  lv_obj_set_clickable(g_level, true);  // nothing underneath can be pressed
  const auto label = [](lv_obj_t* parent, const lv_font_t* font, uint32_t color, const char* text) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text);
    return l;
  };
  g_levelPosture = label(g_level, F12, C_MUTED, "");
  lv_obj_align(g_levelPosture, LV_ALIGN_TOP_RIGHT, K * -12, K * 11);
  g_levelHint = label(g_level, F12, C_AMBER, "Not set");
  lv_obj_align(g_levelHint, LV_ALIGN_TOP_LEFT, K * 12, K * 11);

  const int half = lv_display_get_horizontal_resolution(nullptr) / 2;
  static const char* const TITLES[2] = {"PITCH", "ROLL"};
  for (int i = 0; i < 2; ++i) {
    lv_obj_t* col = lv_obj_create(g_level);
    lv_obj_remove_style_all(col);
    lv_obj_set_size(col, half, lv_pct(100));
    lv_obj_set_pos(col, i * half, 0);
    lv_obj_set_scrollable(col, false);
    lv_obj_set_clickable(col, false);
    lv_obj_align(label(col, F12, C_MUTED, TITLES[i]), LV_ALIGN_TOP_MID, 0, K * 30);
    lv_obj_t* box = lv_obj_create(col);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, LEVEL_BOX_W, LEVEL_BOX_H);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, K * 40);
    lv_obj_set_clickable(box, false);
    const auto build = [box](LevelShape& sh) {
      sh.line = lv_line_create(box);
      lv_obj_set_style_line_width(sh.line, 4, 0);
      lv_obj_set_style_line_rounded(sh.line, true, 0);
      lv_obj_set_style_line_color(sh.line, lv_color_hex(C_TEXT), 0);
    };
    if (i == 0) {
      for (LevelShape& sh : g_pitchShapes) build(sh);
      lv_obj_set_style_line_color(g_pitchShapes[0].line, lv_color_hex(C_MUTED), 0);
      levelDraw(g_pitchShapes, 0);
    } else {
      for (LevelShape& sh : g_rollShapes) build(sh);
      lv_obj_set_style_line_color(g_rollShapes[0].line, lv_color_hex(C_MUTED), 0);
      levelDraw(g_rollShapes, 0);
    }
    g_levelVal[i] = label(col, F26, C_MUTED, "--");
    g_levelShown[i] = "--";
    g_levelColor[i] = C_MUTED;
    lv_obj_align(g_levelVal[i], LV_ALIGN_TOP_MID, 0, K * 148);
    g_levelText[i] = label(col, F12, C_MUTED, "");
    lv_obj_align(g_levelText[i], LV_ALIGN_TOP_MID, 0, K * 182);
  }

  lv_obj_t* btn = lv_obj_create(g_level);
  lv_obj_remove_style_all(btn);
  lv_obj_set_size(btn, K * 130, K * 26);
  lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, K * -8);
  lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(btn, lv_color_hex(C_PANEL), 0);
  lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(btn, lv_color_hex(C_GREY), LV_STATE_PRESSED);
  lv_obj_set_clickable(btn, true);
  lv_obj_set_scrollable(btn, false);
  lv_obj_add_event_cb(btn, onLevelSet, LV_EVENT_LONG_PRESSED, nullptr);
  g_levelBtnLabel = label(btn, F12, C_TEXT, "Hold to set level");
  lv_obj_center(g_levelBtnLabel);
  lv_obj_set_hidden(g_level, true);
#else
  (void)screen;
#endif
}

// Wide screens: the SmartShunt, the gauge and the clock sit side by side.
// Swipe left on the gauge for the clock and right for the SmartShunt; the
// opposite swipe comes back. On either gauge a swipe up shows that battery's
// list of readings and a swipe down hides it; the two lists are also a swipe
// apart.
void onWideGesture(lv_event_t*) {
  if (!g_haveLast || g_last.backlightDimmed) return;  // the touch that woke the screen
  const lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_active());
  if (dir == LV_DIR_TOP || dir == LV_DIR_BOTTOM) {
    const bool up = dir == LV_DIR_TOP;
    if (g_settingsOpen || g_clockOpen || g_levelOpen) return;
    if (g_shuntOpen) {
      shuntStatsShow(up);
    } else if (!up) {
      statsShow(false);
    } else if (g_gesture->state() == AcUi::Idle && g_last.link != LinkState::BindPrompt) {
      g_gesture->pressLost();  // a swipe that began on the AC pill is not a tap on it
      statsShow(true);
    }
    return;
  }
  if (dir != LV_DIR_LEFT && dir != LV_DIR_RIGHT) return;
  // The two lists of readings sit side by side as the gauges do: a swipe right
  // on the S2000's shows the SmartShunt's, and a swipe left comes back.
  if (g_statsOpen) {
    if (dir == LV_DIR_RIGHT && g_shunt) {
      shuntShow(true);
      shuntStatsShow(true);
      statsShow(false);
    }
    return;
  }
  if (g_shuntStatsOpen && !g_levelOpen) {
    if (dir == LV_DIR_LEFT) {
      statsShow(true);
      shuntShow(false);  // closes its list too
    }
    return;
  }
  g_gesture->pressLost();  // a swipe that began on the AC pill is not a tap on it
  const bool canLeave = !g_settingsOpen && g_gesture->state() == AcUi::Idle && g_last.link != LinkState::BindPrompt;
  if (dir == LV_DIR_RIGHT) {
    if (g_clockOpen) {
      clockShow(false);
    } else if (g_shuntOpen) {
      if (!g_settingsOpen && !g_shuntStatsOpen) levelShow(true);  // a second swipe right
    } else if (canLeave) {
      shuntShow(true);
    }
  } else {
    if (g_levelOpen) {
      levelShow(false);  // back to the SmartShunt
    } else if (g_shuntOpen) {
      if (!g_settingsOpen) shuntShow(false);
    } else if (canLeave) {
      clockShow(true);
    }
  }
}

void clockCreate(lv_obj_t* screen, bool night) {
#if UI_SCALE == 2
  g_clockNight = night;
  g_clock = lv_obj_create(screen);
  lv_obj_remove_style_all(g_clock);
  lv_obj_set_size(g_clock, lv_pct(100), lv_pct(100));
  lv_obj_set_style_bg_opa(g_clock, LV_OPA_COVER, 0);
  lv_obj_set_scrollable(g_clock, false);
  lv_obj_set_clickable(g_clock, true);  // nothing underneath can be pressed

  g_clockTime = lv_label_create(g_clock);
  // The largest digits that leave room for "am"/"pm" beside them.
  const bool roomy = lv_display_get_horizontal_resolution(nullptr) >= 800;
  lv_obj_set_style_text_font(g_clockTime, roomy ? &font_montserrat_240_time : &font_montserrat_176_time, 0);
  lv_label_set_text(g_clockTime, "");
  g_clockAmPm = lv_label_create(g_clock);
  lv_obj_set_style_text_font(g_clockAmPm, F26, 0);
  lv_label_set_text(g_clockAmPm, "");
  g_clockMsg = lv_label_create(g_clock);
  lv_obj_set_style_text_font(g_clockMsg, F14, 0);
  lv_label_set_text(g_clockMsg, "Waiting for the phone to set the time");
  lv_obj_align(g_clockMsg, LV_ALIGN_CENTER, 0, K * -20);
  lv_obj_set_hidden(g_clockMsg, true);

  // Bottom left: the Night switch.
  g_nightSwitch = lv_switch_create(g_clock);
  lv_obj_set_size(g_nightSwitch, K * 52, K * 28);
  lv_obj_align(g_nightSwitch, LV_ALIGN_BOTTOM_LEFT, K * 16, K * -16);
  lv_obj_set_ext_click_area(g_nightSwitch, K * 12);
  lv_obj_set_state(g_nightSwitch, LV_STATE_CHECKED, night);
  lv_obj_add_event_cb(g_nightSwitch, onNightSwitch, LV_EVENT_VALUE_CHANGED, nullptr);
  g_nightLbl = lv_label_create(g_clock);
  lv_obj_set_style_text_font(g_nightLbl, F14, 0);
  lv_label_set_text(g_nightLbl, "Night");
  lv_obj_align_to(g_nightLbl, g_nightSwitch, LV_ALIGN_OUT_RIGHT_MID, K * 10, 0);
  // Top left, in a row: the S2000's battery level and, while it is
  // discharging, an hourglass and the time until it is empty.
  lv_obj_t* row = lv_obj_create(g_clock);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(row, 14, 0);
  lv_obj_align(row, LV_ALIGN_TOP_LEFT, K * 16, K * 12);
  lv_obj_set_clickable(row, false);
  g_battIcon = lv_obj_create(row);
  lv_obj_remove_style_all(g_battIcon);
  lv_obj_set_size(g_battIcon, BATT_W + 6, BATT_H);
  lv_obj_set_clickable(g_battIcon, false);
  g_battBody = lv_obj_create(g_battIcon);
  lv_obj_remove_style_all(g_battBody);
  lv_obj_set_size(g_battBody, BATT_W, BATT_H);
  lv_obj_set_style_radius(g_battBody, 6, 0);
  lv_obj_set_style_border_width(g_battBody, ICON_LINE, 0);
  lv_obj_set_clickable(g_battBody, false);
  g_battNub = lv_obj_create(g_battIcon);
  lv_obj_remove_style_all(g_battNub);
  lv_obj_set_size(g_battNub, 5, 12);
  lv_obj_align(g_battNub, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_set_style_bg_opa(g_battNub, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(g_battNub, 2, 0);
  g_battFill = lv_obj_create(g_battIcon);
  lv_obj_remove_style_all(g_battFill);
  lv_obj_set_size(g_battFill, BATT_INNER, BATT_H - 2 * ICON_LINE - 6);
  lv_obj_align(g_battFill, LV_ALIGN_LEFT_MID, ICON_LINE + 3, 0);
  lv_obj_set_style_bg_opa(g_battFill, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(g_battFill, 1, 0);
  lv_obj_set_hidden(g_battIcon, true);
  g_clockBatt = lv_label_create(row);
  lv_obj_set_style_text_font(g_clockBatt, F_ICON, 0);
  lv_label_set_text(g_clockBatt, "");
  g_clockGlass = lv_line_create(row);
  lv_line_set_points(g_clockGlass, HOURGLASS_PTS, 5);
  lv_obj_set_style_line_width(g_clockGlass, ICON_LINE, 0);
  lv_obj_set_style_line_rounded(g_clockGlass, true, 0);
  lv_obj_set_style_margin_left(g_clockGlass, K * 12, 0);  // a gap after the battery level
  g_clockLeft = lv_label_create(row);
  lv_obj_set_style_text_font(g_clockLeft, F_ICON, 0);
  lv_label_set_text(g_clockLeft, "");
  lv_obj_set_hidden(g_clockGlass, true);
  lv_obj_set_hidden(g_clockLeft, true);

  clockApplyMode();
  lv_obj_set_hidden(g_clock, true);
  lv_obj_add_event_cb(screen, onWideGesture, LV_EVENT_GESTURE, nullptr);
#else
  (void)screen;
  (void)night;
#endif
}

void clockRender(const Snapshot& s) {
  if (!g_clock || !g_clockOpen) return;
  if (s.link == LinkState::BindPrompt) {  // the gauge needs an answer
    clockShow(false);
    return;
  }
  // Battery level, beside a battery outline that fills to match. Hidden when
  // there is no reading.
  std::string batt;
  if ((s.link == LinkState::Live || s.link == LinkState::BoundElsewhere) && s.t && s.t->soc) {
    batt = std::to_string(*s.t->soc) + "%";
  }
  if (batt != g_clockBattShown) {
    g_clockBattShown = batt;
    lv_label_set_text(g_clockBatt, batt.c_str());
    lv_obj_set_hidden(g_battIcon, batt.empty());
    if (!batt.empty()) {
      const int soc = *s.t->soc > 100 ? 100 : *s.t->soc;
      lv_obj_set_width(g_battFill, soc * BATT_INNER / 100);
      lv_obj_set_hidden(g_battFill, soc * BATT_INNER / 100 < 1);
    }
  }

  std::string left;
  if (!batt.empty() && s.t->charging == solix::ChargingStatus::Discharging && hasTimeRemaining(*s.t))
    left = formatTimeRemaining(s.t->timeRemainingTenths, s.t->charging);
  if (left != g_clockLeftShown) {
    g_clockLeftShown = left;
    lv_label_set_text(g_clockLeft, left.c_str());
    lv_obj_set_hidden(g_clockGlass, left.empty());
    lv_obj_set_hidden(g_clockLeft, left.empty());
  }

  char buf[8] = "";
  const char* ampm = "";
  const bool valid = wallclock::valid();
  if (valid) {
    const time_t now = time(nullptr);
    struct tm tm;
    localtime_r(&now, &tm);
    snprintf(buf, sizeof(buf), "%d:%02d", tm.tm_hour % 12 == 0 ? 12 : tm.tm_hour % 12, tm.tm_min);
    ampm = tm.tm_hour < 12 ? "am" : "pm";
  }
  const std::string key = std::string(buf) + ampm;
  if (key == g_clockShown && !g_clockShown.empty()) return;
  g_clockShown = key.empty() ? " " : key;
  lv_obj_set_hidden(g_clockMsg, valid);
  lv_label_set_text(g_clockTime, buf);
  lv_label_set_text(g_clockAmPm, ampm);
  // The digits sit a little left of centre so that they and the am/pm beside
  // them are centred together; am/pm shares their baseline.
  lv_obj_align(g_clockTime, LV_ALIGN_CENTER, K * -20, 0);
  lv_obj_align_to(g_clockAmPm, g_clockTime, LV_ALIGN_OUT_RIGHT_BOTTOM, K * 4, -36);
}

void sleepHintText(bool enabled) {
  const std::string on = "Screen turns off after " + std::to_string(timing::SLEEP_AFTER_MS / 1000) + " s";
  lv_label_set_text(g_sleepHint, enabled ? on.c_str() : "Screen stays on");
}

void onSleepSwitch(lv_event_t*) {
  const bool enabled = lv_obj_has_state(g_sleepSwitch, LV_STATE_CHECKED);
  sleepHintText(enabled);
  if (g_cb.onSleepSetting) g_cb.onSleepSetting(enabled);
}

// Swipes anywhere on the screen. A swipe that began on the AC pill must not
// also count as a tap on it.
void onScreenGesture(lv_event_t*) {
  if (!g_haveLast || g_last.backlightDimmed) return;  // the touch that woke the screen
  const lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_active());
  if (dir != LV_DIR_LEFT && dir != LV_DIR_RIGHT) return;
  g_gesture->pressLost();
  if (dir == LV_DIR_LEFT) {
    // Not over a screen that is waiting for an answer.
    if (g_gesture->state() == AcUi::Idle && g_last.link != LinkState::BindPrompt) settingsShow(true, true);
  } else {
    settingsShow(false, true);
  }
}

void onSettingsButton(lv_event_t*) {
  if (!g_haveLast || g_last.backlightDimmed) return;  // the touch that woke the screen
  if (g_settingsOpen) {
    settingsShow(false, false);
  } else if (g_gesture->state() == AcUi::Idle && g_last.link != LinkState::BindPrompt) {
    // Not over a screen that is waiting for an answer.
    settingsShow(true, false);
  }
}

// The cog and the cross are drawn as thin outlines; the symbols in LVGL's
// fonts are solid and look heavy at this size.
constexpr int ICON = 24;        // box size, before scaling
constexpr int ICON_STROKE = 3;  // in real pixels
constexpr int COG_TEETH = 8;
lv_point_precise_t g_cogPts[COG_TEETH * 4 + 1];
lv_point_precise_t g_crossPts[2][2];

lv_obj_t* makeIconBox(lv_obj_t* parent) {
  lv_obj_t* box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box, K * ICON, K * ICON);
  lv_obj_align(box, LV_ALIGN_TOP_RIGHT, K * -12, K * 12);
  lv_obj_set_clickable(box, false);
  return box;
}

lv_obj_t* makeStroke(lv_obj_t* parent, const lv_point_precise_t* pts, uint32_t n) {
  lv_obj_t* l = lv_line_create(parent);
  lv_line_set_points(l, pts, n);
  lv_obj_set_style_line_width(l, ICON_STROKE, 0);
  lv_obj_set_style_line_rounded(l, true, 0);
  lv_obj_set_style_line_color(l, lv_color_hex(C_MUTED), 0);
  return l;
}

// A thermometer: an outlined stem with a filled bulb at the bottom. Sizes are
// in real pixels and suit the small text beside it.
lv_obj_t* makeThermometer(lv_obj_t* parent) {
  lv_obj_t* box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box, K * 6, K * 13);
  lv_obj_set_clickable(box, false);
  lv_obj_t* stem = lv_obj_create(box);
  lv_obj_remove_style_all(stem);
  lv_obj_set_size(stem, K * 4, K * 10);
  lv_obj_align(stem, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_set_style_radius(stem, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(stem, K, 0);
  lv_obj_set_style_border_color(stem, lv_color_hex(C_MUTED), 0);
  lv_obj_t* bulb = lv_obj_create(box);
  lv_obj_remove_style_all(bulb);
  lv_obj_set_size(bulb, K * 6, K * 6);
  lv_obj_align(bulb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_radius(bulb, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(bulb, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(bulb, lv_color_hex(C_MUTED), 0);
  return box;
}

lv_obj_t* makeCog(lv_obj_t* parent) {
  lv_obj_t* box = makeIconBox(parent);
  // Outline of a gear: for each tooth, up the flank, across the top, down again.
  const float c = K * ICON / 2.0f, tip = K * 10.0f, root = K * 7.5f;
  const float step = 2 * 3.14159265f / COG_TEETH;
  int n = 0;
  for (int t = 0; t <= COG_TEETH; ++t) {
    const float a = t * step;
    const float ang[4] = {a - step * 0.30f, a - step * 0.17f, a + step * 0.17f, a + step * 0.30f};
    const float rad[4] = {root, tip, tip, root};
    for (int i = 0; i < 4 && n < COG_TEETH * 4 + 1; ++i) {
      g_cogPts[n].x = static_cast<lv_value_precise_t>(std::lround(c + rad[i] * std::cos(ang[i])));
      g_cogPts[n].y = static_cast<lv_value_precise_t>(std::lround(c + rad[i] * std::sin(ang[i])));
      ++n;
    }
  }
  makeStroke(box, g_cogPts, n);
  lv_obj_t* hub = lv_obj_create(box);
  lv_obj_remove_style_all(hub);
  lv_obj_set_size(hub, K * 7, K * 7);
  lv_obj_center(hub);
  lv_obj_set_style_radius(hub, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(hub, ICON_STROKE, 0);
  lv_obj_set_style_border_color(hub, lv_color_hex(C_MUTED), 0);
  lv_obj_set_clickable(hub, false);
  return box;
}

lv_obj_t* makeCross(lv_obj_t* parent) {
  lv_obj_t* box = makeIconBox(parent);
  const lv_value_precise_t lo = K * 5, hi = K * (ICON - 5);
  g_crossPts[0][0] = {lo, lo};
  g_crossPts[0][1] = {hi, hi};
  g_crossPts[1][0] = {hi, lo};
  g_crossPts[1][1] = {lo, hi};
  makeStroke(box, g_crossPts[0], 2);
  makeStroke(box, g_crossPts[1], 2);
  return box;
}

void setBg(lv_obj_t* o, uint32_t& slot, uint32_t color) {
  if (changed(slot, color)) lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
}
void setHidden(lv_obj_t* o, bool& slot, bool hidden) {
  if (changed(slot, hidden)) lv_obj_set_hidden(o, hidden);
}

lv_color_t ringLv(RingColor c) {
  switch (c) {
    case RingColor::Green: return lv_color_hex(C_GREEN);
    case RingColor::Amber: return lv_color_hex(C_AMBER);
    case RingColor::Blue: return lv_color_hex(C_BLUE);
    default: return lv_color_hex(C_GREY);
  }
}

lv_obj_t* makeLabel(lv_obj_t* parent, const lv_font_t* font, uint32_t color, int y) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  lv_obj_align(l, LV_ALIGN_TOP_MID, 0, K * (y));
  lv_label_set_text(l, "");
  return l;
}

void onPillEvent(lv_event_t* e) {
  const lv_event_code_t code = lv_event_get_code(e);
  const uint32_t now = lv_tick_get();
  if (code == LV_EVENT_PRESSED) {
    g_gesture->press(now, g_haveLast && g_last.backlightDimmed);
  } else if (code == LV_EVENT_RELEASED) {
    g_gesture->release(now);
  } else if (code == LV_EVENT_PRESS_LOST) {
    g_gesture->pressLost();
  }
}

void onStatusClicked(lv_event_t*) {
  if (!g_haveLast || g_last.backlightDimmed) return;  // the tap that woke the screen
  if (g_last.link == LinkState::BoundElsewhere || g_last.link == LinkState::BindFailed) {
    if (g_cb.onTapRepair) g_cb.onTapRepair();
  }
}

// A touch anywhere but the pill takes back its unconfirmed "Turn off?".
void onAcCancel(lv_event_t*) { g_gesture->confirmCancel(); }

}  // namespace

void screenCreate(AcGesture& gesture, ScreenCallbacks cb, bool sleepEnabled, bool clockNight) {
  g_gesture = &gesture;
  g_cb = std::move(cb);
  lv_obj_t* screen = lv_screen_active();
  lv_obj_set_style_bg_color(screen, lv_color_hex(C_BG), 0);
  lv_obj_set_scrollable(screen, false);
  // The gauge is a square, K * 240 each way. On a wider screen it goes in a
  // box in the middle (which also hides the settings panel while it is parked
  // off to the right) and the settings button goes in the corner beside it.
  const bool wide = lv_display_get_horizontal_resolution(nullptr) > K * 240;
  lv_obj_t* scr = screen;
  if (wide) {
    scr = lv_obj_create(screen);
    lv_obj_remove_style_all(scr);
    lv_obj_set_size(scr, K * 240, K * 240);
    lv_obj_center(scr);
    lv_obj_set_scrollable(scr, false);
  } else {
    lv_obj_add_event_cb(screen, onScreenGesture, LV_EVENT_GESTURE, nullptr);
  }

  // Battery ring
  g_arc = lv_arc_create(scr);
  lv_obj_set_size(g_arc, K * 236, K * 236);  // 2 px in from the edge of the round panel
  // The visible glass sits about 1 px lower than the panel's pixel centre.
  lv_obj_align(g_arc, LV_ALIGN_CENTER, 0, K * 1);
  lv_arc_set_rotation(g_arc, 270);
  lv_arc_set_bg_angles(g_arc, 0, 360);
  lv_arc_set_range(g_arc, 0, 100);
  lv_arc_set_value(g_arc, 0);
  lv_obj_remove_style(g_arc, nullptr, LV_PART_KNOB);
  lv_obj_set_clickable(g_arc, false);
  lv_obj_set_style_arc_width(g_arc, K * 12, LV_PART_MAIN);
  lv_obj_set_style_arc_width(g_arc, K * 12, LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(g_arc, true, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(g_arc, lv_color_hex(C_PANEL), LV_PART_MAIN);
  lv_obj_set_style_arc_color(g_arc, lv_color_hex(C_GREY), LV_PART_INDICATOR);

  g_lblSoc = makeLabel(scr, F48, C_TEXT, 44);
  lv_label_set_text(g_lblSoc, "--");
  lv_obj_align(g_lblSoc, LV_ALIGN_TOP_MID, K * -8, K * (SOC_Y));
  g_lblPct = lv_label_create(scr);
  lv_obj_set_style_text_font(g_lblPct, F20, 0);
  lv_obj_set_style_text_color(g_lblPct, lv_color_hex(C_TEXT), 0);
  lv_label_set_text(g_lblPct, "%");
  lv_obj_align_to(g_lblPct, g_lblSoc, LV_ALIGN_OUT_RIGHT_BOTTOM, K * 2, K * -8);

  // Time remaining / status line (tappable for re-pair)
  g_lblTime = makeLabel(scr, F12, C_MUTED, 106);
  lv_obj_set_width(g_lblTime, K * 200);
  lv_obj_set_style_text_align(g_lblTime, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_pad_ver(g_lblTime, K * 6, 0);
  lv_obj_set_clickable(g_lblTime, true);
  lv_obj_add_event_cb(g_lblTime, onStatusClicked, LV_EVENT_CLICKED, nullptr);

  // IN / OUT columns
  g_lblInHdr = makeLabel(scr, F12, C_MUTED, 136);
  lv_obj_align(g_lblInHdr, LV_ALIGN_TOP_MID, K * -45, K * 136);
  lv_label_set_text(g_lblInHdr, "IN");
  g_lblOutHdr = makeLabel(scr, F12, C_MUTED, 136);
  lv_obj_align(g_lblOutHdr, LV_ALIGN_TOP_MID, K * 45, K * 136);
  lv_label_set_text(g_lblOutHdr, "OUT");
  g_lblInVal = makeLabel(scr, F20, C_GREEN, 150);
  lv_obj_align(g_lblInVal, LV_ALIGN_TOP_MID, K * -45, K * 150);
  g_lblOutVal = makeLabel(scr, F20, C_AMBER, 150);
  lv_obj_align(g_lblOutVal, LV_ALIGN_TOP_MID, K * 45, K * 150);

  // AC pill: tap to open the confirm overlay
  g_pill = lv_obj_create(scr);
  // Sized and placed to sit wholly inside the battery ring (inner radius 106).
  lv_obj_set_size(g_pill, K * 100, K * 28);
  lv_obj_align(g_pill, LV_ALIGN_TOP_MID, 0, K * 178);
  lv_obj_set_style_radius(g_pill, K * 14, 0);
  lv_obj_set_style_border_width(g_pill, 0, 0);
  lv_obj_set_style_pad_all(g_pill, 0, 0);
  lv_obj_set_style_bg_color(g_pill, lv_color_hex(C_PILL_OFF), 0);
  lv_obj_set_scrollable(g_pill, false);
  lv_obj_set_clickable(g_pill, true);
  lv_obj_add_event_cb(g_pill, onPillEvent, LV_EVENT_ALL, nullptr);
  g_pillLbl = lv_label_create(g_pill);
  lv_obj_set_style_text_font(g_pillLbl, F12, 0);
  lv_obj_set_style_text_color(g_pillLbl, lv_color_hex(C_TEXT), 0);
  lv_label_set_text(g_pillLbl, LV_SYMBOL_POWER " AC --");
  lv_obj_center(g_pillLbl);
  lv_obj_set_clickable(g_pillLbl, false);

  // Bind prompt overlay
  // Connecting screen (below the pairing and confirm overlays)
  g_connOverlay = lv_obj_create(scr);
  lv_obj_set_size(g_connOverlay, K * 240, K * 240);
  lv_obj_center(g_connOverlay);
  lv_obj_set_style_radius(g_connOverlay, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(g_connOverlay, 0, 0);
  lv_obj_set_style_pad_all(g_connOverlay, 0, 0);
  lv_obj_set_style_bg_color(g_connOverlay, lv_color_hex(C_BG), 0);
  lv_obj_set_scrollable(g_connOverlay, false);
  for (lv_obj_t*& r : g_ripple) {
    r = lv_obj_create(g_connOverlay);
    lv_obj_set_size(r, K * (RIPPLE_MIN), K * (RIPPLE_MIN));
    lv_obj_align(r, LV_ALIGN_CENTER, 0, K * (CONN_CENTER_DY));
    lv_obj_set_style_radius(r, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(r, lv_color_hex(C_BLUE), 0);
    lv_obj_set_style_border_width(r, K * 3, 0);
    lv_obj_set_style_border_opa(r, LV_OPA_TRANSP, 0);
    lv_obj_set_scrollable(r, false);
    lv_obj_set_clickable(r, false);
  }
  g_connIcon = lv_label_create(g_connOverlay);
  lv_obj_set_style_text_font(g_connIcon, F_ICON, 0);
  lv_obj_set_style_text_color(g_connIcon, lv_color_hex(C_BLUE), 0);
  lv_label_set_text(g_connIcon, LV_SYMBOL_BLUETOOTH);
  lv_obj_align(g_connIcon, LV_ALIGN_CENTER, 0, K * (CONN_CENTER_DY));
  g_connText = lv_label_create(g_connOverlay);
  lv_obj_set_style_text_font(g_connText, F14, 0);
  lv_obj_set_style_text_color(g_connText, lv_color_hex(C_TEXT), 0);
  lv_label_set_text(g_connText, "");
  lv_obj_align(g_connText, LV_ALIGN_CENTER, 0, K * 66);
  g_connHint = lv_label_create(g_connOverlay);
  lv_obj_set_style_text_font(g_connHint, F12, 0);
  lv_obj_set_style_text_color(g_connHint, lv_color_hex(C_MUTED), 0);
  lv_label_set_text(g_connHint, "");
  lv_obj_align(g_connHint, LV_ALIGN_CENTER, 0, K * 86);
  lv_obj_set_hidden(g_connOverlay, true);

  g_bindOverlay = lv_obj_create(scr);
  lv_obj_set_size(g_bindOverlay, K * 240, K * 240);
  lv_obj_center(g_bindOverlay);
  lv_obj_set_style_radius(g_bindOverlay, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(g_bindOverlay, 0, 0);
  lv_obj_set_style_bg_color(g_bindOverlay, lv_color_hex(C_BG), 0);
  lv_obj_set_scrollable(g_bindOverlay, false);
  g_bindDot = lv_obj_create(g_bindOverlay);
  lv_obj_set_size(g_bindDot, K * 14, K * 14);
  lv_obj_set_style_radius(g_bindDot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(g_bindDot, 0, 0);
  lv_obj_set_style_bg_color(g_bindDot, lv_color_hex(C_BLUE), 0);
  lv_obj_align(g_bindDot, LV_ALIGN_TOP_MID, 0, K * 40);
  lv_obj_t* bindText = lv_label_create(g_bindOverlay);
  lv_obj_set_style_text_font(bindText, F20, 0);
  lv_obj_set_style_text_color(bindText, lv_color_hex(C_TEXT), 0);
  lv_obj_set_width(bindText, K * 180);
  lv_label_set_long_mode(bindText, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(bindText, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text(bindText, "Press the power button on your S2000");
  lv_obj_center(bindText);
  lv_obj_set_hidden(g_bindOverlay, true);

  // AC confirm overlay
  lv_obj_add_event_cb(scr, onAcCancel, LV_EVENT_PRESSED, nullptr);
  if (lv_obj_get_parent(scr)) lv_obj_add_event_cb(lv_obj_get_parent(scr), onAcCancel, LV_EVENT_PRESSED, nullptr);

  // Settings panel (on top of everything)
  g_settings = lv_obj_create(scr);
  lv_obj_set_size(g_settings, K * 240, K * 240);
  lv_obj_set_pos(g_settings, K * 240, 0);
  lv_obj_set_style_radius(g_settings, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(g_settings, 0, 0);
  lv_obj_set_style_pad_all(g_settings, 0, 0);
  lv_obj_set_style_bg_color(g_settings, lv_color_hex(C_BG), 0);
  lv_obj_set_scrollable(g_settings, false);
  lv_obj_t* title = lv_label_create(g_settings);
  lv_obj_set_style_text_font(title, F20, 0);
  lv_obj_set_style_text_color(title, lv_color_hex(C_TEXT), 0);
  lv_label_set_text(title, "Settings");
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, K * 44);
  lv_obj_t* sleepLbl = lv_label_create(g_settings);
  lv_obj_set_style_text_font(sleepLbl, F20, 0);
  lv_obj_set_style_text_color(sleepLbl, lv_color_hex(C_TEXT), 0);
  lv_label_set_text(sleepLbl, "Sleep");
  lv_obj_align(sleepLbl, LV_ALIGN_LEFT_MID, K * 44, K * -6);
  g_sleepSwitch = lv_switch_create(g_settings);
  lv_obj_set_size(g_sleepSwitch, K * 60, K * 32);
  lv_obj_align(g_sleepSwitch, LV_ALIGN_RIGHT_MID, K * -44, K * -6);
  lv_obj_set_style_bg_color(g_sleepSwitch, lv_color_hex(C_PILL_OFF), LV_PART_MAIN);
  lv_obj_set_style_bg_color(g_sleepSwitch, lv_color_hex(C_GREEN), LV_PART_INDICATOR | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(g_sleepSwitch, lv_color_hex(C_TEXT), LV_PART_KNOB);
  lv_obj_set_ext_click_area(g_sleepSwitch, K * 10);
  lv_obj_set_state(g_sleepSwitch, LV_STATE_CHECKED, sleepEnabled);
  lv_obj_add_event_cb(g_sleepSwitch, onSleepSwitch, LV_EVENT_VALUE_CHANGED, nullptr);
  g_sleepHint = lv_label_create(g_settings);
  lv_obj_set_style_text_font(g_sleepHint, F12, 0);
  lv_obj_set_style_text_color(g_sleepHint, lv_color_hex(C_MUTED), 0);
  lv_obj_align(g_sleepHint, LV_ALIGN_CENTER, 0, K * 26);
  sleepHintText(sleepEnabled);
  lv_obj_t* back = lv_label_create(g_settings);
  lv_obj_set_style_text_font(back, F12, 0);
  lv_obj_set_style_text_color(back, lv_color_hex(C_MUTED), 0);
  lv_label_set_text(back, "Swipe right to go back");
  lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, K * -40);
  lv_obj_set_hidden(back, wide);
  lv_obj_set_hidden(g_settings, true);

  if (wide) {
    // A large touch target with the icon in its corner.
    lv_obj_t* btn = lv_obj_create(screen);
    lv_obj_remove_style_all(btn);
    lv_obj_set_size(btn, K * 60, K * 60);
    lv_obj_align(btn, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_set_scrollable(btn, false);
    lv_obj_set_clickable(btn, true);
    lv_obj_add_event_cb(btn, onSettingsButton, LV_EVENT_CLICKED, nullptr);
    // Time of day in the opposite corner, the tops of its digits level with
    // the top of the cog. Empty until the time is known.
    g_lblClock = lv_label_create(screen);
    lv_obj_set_style_text_font(g_lblClock, F12, 0);
    lv_obj_set_style_text_color(g_lblClock, lv_color_hex(C_MUTED), 0);
    lv_label_set_text(g_lblClock, "");
    lv_obj_align(g_lblClock, LV_ALIGN_TOP_LEFT, K * 12, K * 11);

    // The S2000's temperature in the bottom right corner, with a thermometer.
    // Hidden until there is a reading.
    g_tempBox = lv_obj_create(screen);
    lv_obj_remove_style_all(g_tempBox);
    lv_obj_set_size(g_tempBox, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(g_tempBox, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(g_tempBox, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(g_tempBox, K * 4, 0);
    lv_obj_align(g_tempBox, LV_ALIGN_BOTTOM_RIGHT, K * -12, K * -11);
    lv_obj_set_clickable(g_tempBox, false);
    makeThermometer(g_tempBox);
    g_lblTemp = lv_label_create(g_tempBox);
    lv_obj_set_style_text_font(g_lblTemp, F12, 0);
    lv_obj_set_style_text_color(g_lblTemp, lv_color_hex(C_MUTED), 0);
    lv_label_set_text(g_lblTemp, "");
    lv_obj_set_hidden(g_tempBox, true);

    g_cogIcon = makeCog(btn);
    g_crossIcon = makeCross(btn);
    lv_obj_set_hidden(g_crossIcon, true);
    shuntCreate(screen, scr);
    statsCreate(screen);
    levelCreate(screen);
    clockCreate(screen, clockNight);  // last, so they cover everything else
  }
}

bool screenKeepsAwake() { return g_keepAwake.load(); }

void screenRender(const Snapshot& s, AcGesture& gesture, uint32_t nowMs) {
  g_last = s;
  g_haveLast = true;
  const bool live = s.link == LinkState::Live;
  const bool connected = live || s.link == LinkState::BoundElsewhere;

  // The settings panel does not survive the screen turning off, or a prompt
  // that needs an answer.
  if (g_settingsOpen && (s.backlightDimmed || s.link == LinkState::BindPrompt)) settingsShow(false, false);

  clockRender(s);
  if (s.link == LinkState::BindPrompt) {  // the gauge needs an answer
    levelShow(false);
    shuntShow(false);
    statsShow(false);
  }
#ifdef BOARD_WAVESHARE_AMOLED_241
  levelRender(nowMs);
#endif
  shuntRender();
  statsRender(s);

  if (g_tempBox) {
    const bool show = connected && s.t && s.t->temperatureC && !g_shuntOpen;
    if (show) {
      char buf[12];
      snprintf(buf, sizeof(buf), "%d\xc2\xb0""C", static_cast<int>(*s.t->temperatureC));
      setText(g_lblTemp, 9, buf);
    }
    lv_obj_set_hidden(g_tempBox, !show);
  }

  if (g_lblClock && wallclock::valid()) {
    const time_t now = time(nullptr);
    struct tm tm;
    localtime_r(&now, &tm);
    char buf[16];
    const int h = tm.tm_hour % 12 == 0 ? 12 : tm.tm_hour % 12;
    snprintf(buf, sizeof(buf), "%d:%02d %s", h, tm.tm_min, tm.tm_hour < 12 ? "am" : "pm");
    setText(g_lblClock, 8, buf);
  }

  // Gesture bookkeeping
  gesture.tick(nowMs);
  if (gesture.consumeToggleRequest()) {
    g_awaitSending = true;
    g_requestMs = nowMs;
    if (g_cb.onAcToggle) g_cb.onAcToggle();
  }
  if (gesture.state() == AcUi::Sending) {
    if (s.acCmd != AcCmdState::Idle) g_awaitSending = false;
    const bool linkDone = !g_awaitSending && s.acCmd == AcCmdState::Idle;
    const bool neverStarted = g_awaitSending && nowMs - g_requestMs > 1000;
    if (linkDone || neverStarted) gesture.commandFinished();
  }
  if (!live && gesture.state() != AcUi::Idle && gesture.state() != AcUi::Sending) gesture.confirmCancel();

  // Ring
  const int soc = s.t && s.t->soc ? *s.t->soc : 0;
  if (changed(g_lastSoc, soc)) lv_arc_set_value(g_arc, soc);
  const RingColor rc = ringColor(s.t, live);
  if (changed(g_arcColor, static_cast<uint32_t>(rc))) lv_obj_set_style_arc_color(g_arc, ringLv(rc), LV_PART_INDICATOR);

  // With nothing flowing, or as much coming in as going out, there is no time
  // remaining: hide that line and move the percentage down into the
  // space it leaves.
  const bool idleView = live && !(s.t && hasTimeRemaining(*s.t));
  if (changed(g_idleView, idleView ? 1 : 0)) {
    const int dy = idleView ? IDLE_SHIFT_Y : 0;
    lv_obj_set_hidden(g_lblTime, idleView);
    lv_obj_align(g_lblSoc, LV_ALIGN_TOP_MID, K * -8, K * (SOC_Y + dy));
  }

  // Numbers
  setText(g_lblSoc, 0, s.t && s.t->soc ? std::to_string(*s.t->soc) : "--");
  lv_obj_align_to(g_lblPct, g_lblSoc, LV_ALIGN_OUT_RIGHT_BOTTOM, K * 2, K * -8);
  std::string line = statusLine(s.link);
  const bool showTime = line.empty() && s.t;
  // Time remaining is shown large; status messages are longer and stay small.
  // Green = time to full (charging), amber = time to empty, like IN and OUT.
  // With no time to show the line is left empty, never a placeholder.
  uint32_t timeColor = C_MUTED;
  if (showTime) {
    line = hasTimeRemaining(*s.t) ? formatTimeRemaining(s.t->timeRemainingTenths, s.t->charging) : "";
    timeColor = s.t->charging == solix::ChargingStatus::Charging ? C_GREEN : C_AMBER;
  }
  if (changed(g_timeBig, showTime ? 1 : 0)) {
    lv_obj_set_style_text_font(g_lblTime, showTime ? F26 : F12, 0);
    lv_obj_set_style_pad_ver(g_lblTime, K * (showTime ? 2 : 6), 0);
    lv_obj_align(g_lblTime, LV_ALIGN_TOP_MID, 0, K * (showTime ? 99 : 106));
  }
  if (changed(g_timeColor, timeColor)) lv_obj_set_style_text_color(g_lblTime, lv_color_hex(timeColor), 0);
  setText(g_lblTime, 1, line);
  setText(g_lblInVal, 2, formatWatts(s.t ? s.t->inputW() : std::nullopt));
  setText(g_lblOutVal, 3, formatWatts(s.t ? s.t->outputW() : std::nullopt));
  const int opa = live ? LV_OPA_COVER : LV_OPA_40;
  if (changed(g_valueOpa, opa))
    for (lv_obj_t* o : {g_lblSoc, g_lblPct, g_lblInVal, g_lblOutVal}) lv_obj_set_style_text_opa(o, static_cast<lv_opa_t>(opa), 0);

  // AC pill
  const std::optional<bool> acOn = s.t ? s.t->acOutputOn : std::nullopt;
  setText(g_pillLbl, 4, std::string(LV_SYMBOL_POWER " ") + acPillText(acOn, s.acCmd));
  const bool acLit = acOn && *acOn && live;
  // After a first tap the pill asks, in amber, and a second tap answers.
  const bool asking = gesture.state() == AcUi::Confirm;
  if (asking) setText(g_pillLbl, 4, acOn && *acOn ? "Turn off?" : "Turn on?");
  setBg(g_pill, g_pillBg, asking ? C_AMBER : (acLit ? C_GREEN_DARK : C_PILL_OFF));
  if (changed(g_pillFg, asking ? C_BG : (acLit ? C_GREEN : C_MUTED))) {
    lv_obj_set_style_text_color(g_pillLbl, lv_color_hex(g_pillFg), 0);
  }

  // Overlays
  const std::string connText = connectingText(s.link);
  const bool showConn = !connText.empty();
  if (changed(g_connHidden, !showConn)) {
    lv_obj_set_hidden(g_connOverlay, !showConn);
    connAnimate(showConn);
  }
  connRowRender(showConn, s.link);
  if (showConn) {
    setText(g_connText, 6, connText);
    setText(g_connHint, 7, s.link == LinkState::Off ? "still looking" : "");
  }
  setHidden(g_bindOverlay, g_bindHidden, s.link != LinkState::BindPrompt);
  if (s.link == LinkState::BindPrompt) setBg(g_bindDot, g_bindDotColor, (nowMs / 500) % 2 ? C_BLUE : C_BG);  // blinks
  (void)connected;
}

}  // namespace ui
#endif
