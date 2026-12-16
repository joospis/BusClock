/*
  BusClock - PVTA Route 30 countdown sign
  ESP32 + 64x32 HUB75 LED panel (P5, 1/16 scan)

  Screen layout (matches the mockup):
    +----------------------------------------------------------------+
    |                          4:13                                  |  clock
    +-------------------------------------------+--------------------+
    |                                           |        >>          |
    |                 7 MIN                     |        22M         |  next bus | the one after
    +-------------------------------------------+--------------------+

  Libraries (Arduino Library Manager):
    - "ESP32 HUB75 LED MATRIX PANEL DMA Display" by Faptastic (mrfaptastic)
      (it also installs "Adafruit GFX Library")
    - "ArduinoJson" by Benoit Blanchon, version 7.x
  Board: ESP32 Dev Module (classic ESP32 or ESP32-S3; not C3/C6)

  First boot: the panel shows JOIN WIFI / BUSCLOCK. On your phone, join the Wi-Fi network
  "BusClock" (no password). A setup page opens (or browse to
  http://192.168.4.1). Pick your home Wi-Fi and your stop, then Save.
  Afterwards the same page is at http://busclock.local on your home network.
  Hold the BOOT button for 3 seconds at any time to bring the setup network back.

  Everything comes from PVTA's bus tracker (InfoPoint): departures every 30
  seconds, and the route's stop list once a day. Nothing is stored on the
  ESP32, so schedule changes show up on their own. If the tracker can't be
  reached, the clock keeps counting down to the departures it last received
  and dims the >> icon after 3 minutes so you can tell.

  The temperature and weather icon next to the time come from Open-Meteo
  (no account needed) every 15 minutes, for the location set on the setup page.
*/

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <time.h>
#include <utility>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include "live_parse.h"
#include "logic.h"
#include "display.h"
#include "buses.h"
#include "weather.h"

// ------------------------------------------------------------------ settings
#define AP_SSID      "BusClock"
#define HOSTNAME     "busclock"        // http://busclock.local
#define TZ_INFO      "EST5EDT,M3.2.0,M11.1.0"  // America/New_York
#define BOOT_BUTTON  0                 // hold 3 s to open the setup network

// The bus tracked until the setup page saves a list: Route 30 at Puffton
// Village Apts, southbound. Route ids are InfoPoint's (30030), not GTFS's.
// (Older firmware stored one bus under the keys these defaults fill in.)
#define DEFAULT_ROUTE_ID    30030
#define DEFAULT_ROUTE_NAME  "30"
#define DEFAULT_ROUTE_COLOR 0xFBB033   // PVTA's orange for Route 30
#define DEFAULT_STOP        "34:S"     // stop keys are "<StopId>:<N|S>"
#define DEFAULT_STOP_NAME   "Puffton Village Apts toward Old Belchertown Road"
#define DEFAULT_WALK        4
#define DEFAULT_ROTATE_S    5          // seconds each bus stays on screen

// PVTA InfoPoint (bus tracker)
#define LIVE_BASE        "https://bustracker.pvta.com/InfoPoint/rest/"
#define LIVE_INTERVAL_MS 30000UL       // average time per request to PVTA
static_assert(LIVE_INTERVAL_MS >= 30000UL, "Poll PVTA at most once per 30 seconds on average");
#define WIFI_TX_QDBM     44            // Wi-Fi transmit power in 0.25 dBm steps: 11 dBm (the maximum is about 20)
#define SAFE_BRI         20            // brightness (of 255) to fall back to when a brighter one stops the clock
#define BRI_TRIAL_MS     (5UL * 60 * 1000)   // a brighter setting is trusted after running this long
#define FADE_MS          400           // screen changes: 200 ms fade out, 200 ms fade in
#define LIVE_MAX_AGE_S   180           // after this long without fresh data, dim the >> icon
#define ROUTE_REFRESH_MS (24UL * 3600 * 1000)  // re-check the route's name and colors daily

// Weather (Open-Meteo)
#define WX_INTERVAL_MS (15UL * 60 * 1000)  // it updates current conditions every 15 minutes
#define WX_RETRY_MS    (2UL * 60 * 1000)   // after a failed request
#define WX_MAX_AGE_S   3600                // older than this, the weather is hidden

// HUB75 wiring (ESP32 GPIO numbers). A 64x32 1/16-scan panel doesn't use the
// E line.
#define PIN_R1  32
#define PIN_G1  23
#define PIN_B1  33
#define PIN_R2  25
#define PIN_G2  22
#define PIN_B2  26
#define PIN_A   27
#define PIN_B   21
#define PIN_C   14
#define PIN_D   19
#define PIN_E   -1
#define PIN_LAT 18
#define PIN_OE  13
#define PIN_CLK 12

// ------------------------------------------------------------------ state
MatrixPanel_I2S_DMA* panel = nullptr;
WebServer server(80);
DNSServer dns;
Preferences prefs;

String cfgSsid, cfgPass;
uint8_t cfgBri = 128, cfgNightBri = 20, cfgNightStart = 23, cfgNightEnd = 7, cfgDriver = 0;
uint8_t cfgRotate = DEFAULT_ROTATE_S;   // seconds per bus when its stop name doesn't scroll
uint8_t cfgScroll = SCROLL_DEFAULT;     // ticker speed, px per second
bool cfgSleep = false;                  // panel dark (and no fetching) from cfgSleepStart to cfgSleepEnd
uint8_t cfgSleepStart = 1, cfgSleepEnd = 6;
bool cfgHideNoBus = false;              // take buses showing NO BUS out of the rotation
bool cfgSleepNoBus = false;             // panel dark while every bus shows NO BUS
bool cfgWeather = true, cfgCelsius = false;   // temperature and icon next to the time
float cfgLat = WX_DEFAULT_LAT, cfgLon = WX_DEFAULT_LON;   // where the weather is for
bool cfgWxStop = true;                  // the setup page keeps the location at bus 1's stop
volatile bool wxRefetch = true;         // fetch the weather as soon as allowed (location changed)
volatile uint32_t peekUntil = 0;        // a short BOOT press wakes the panel until then
bool panelDark = false;                 // the sleep screen is showing (redraw rarely)
bool busNoBus[MAX_BUSES];               // which buses showed NO BUS at the last frame (for the status page)
bool asleepNoBus = false;               // dark because no bus is coming

// Everything below marked "guarded" is shared between the fetch task and the
// web server / display, and only touched inside portENTER_CRITICAL(&liveMux).
portMUX_TYPE liveMux = portMUX_INITIALIZER_UNLOCKED;

// The buses being tracked (guarded). Changed only by applyBuses().
BusConfig buses[MAX_BUSES];
int busCount = 0;
uint32_t busesVersion = 0;         // bumped on every change, so a fetch in flight can tell

// Live data for each bus (guarded), same index as buses[].
struct BusLive {
  time_t deps[8];
  int count;
  time_t fetchedAt;                // last successful fetch (epoch seconds), 0 = never
  char badgeName[LIVE_ROUTE_NAME_LEN];
  uint16_t badgeColor;             // starts from the saved color, refreshed from PVTA daily
  uint32_t routeLoadedAt;          // millis() of the last route refresh, 0 = never
} busLive[MAX_BUSES];
char liveError[48] = "";           // last error talking to PVTA (guarded)
Weather wxNow;                     // latest weather (guarded)
time_t wxFetchedAt = 0;            // when it arrived, 0 = never (guarded)
char wxError[48] = "";             // last error talking to Open-Meteo (guarded)
bool timeValid();
bool fetchAllowedNow();
bool apActive = false, forceSetup = false, mdnsStarted = false, wasConnected = false;
uint32_t staConnectedAt = 0, apStartedAt = 0, lastStaTry = 0, disconnectedSince = 0, bootPressedAt = 0, restartAt = 0;
uint8_t appliedBri = 0;
bool briTrial = false;       // brightness is above SAFE_BRI and hasn't run for BRI_TRIAL_MS yet
uint32_t briTrialMs = 0;     // how long it has run so far
bool dimmedAtBoot = false;   // brightness was lowered during this boot


// ------------------------------------------------------------------ departures
// Next departures for bus i from its last bus tracker response that haven't
// left yet. *fetched is when that response arrived (0 = never).
int getDepartures(int i, time_t now, time_t* out, int maxOut, time_t* fetched) {
  time_t l[8];
  int ln = 0;
  *fetched = 0;
  portENTER_CRITICAL(&liveMux);
  if (i >= 0 && i < busCount) {
    ln = busLive[i].count;
    memcpy(l, busLive[i].deps, sizeof(time_t) * ln);
    *fetched = busLive[i].fetchedAt;
  }
  portEXIT_CRITICAL(&liveMux);
  int n = 0;
  for (int k = 0; k < ln && n < maxOut; k++)
    if (l[k] >= now) out[n++] = l[k];
  return n;
}

// "Puffton Village Apts toward Old Belchertown Road" for the status page.
String stopLabel(const BusConfig& b) {
  if (b.stopName[0]) return String(b.stopName);
  return "Stop " + String(b.stopId) + " (" + b.dir + ")";
}

// Replace the bus list. A bus that was already tracked (same route, stop and
// direction) keeps its live data, so reordering or adding buses loses nothing.
void applyBuses(const BusConfig* list, int n) {
  static BusLive next[MAX_BUSES];
  portENTER_CRITICAL(&liveMux);
  for (int i = 0; i < n; i++) {
    int old = -1;
    for (int j = 0; j < busCount && old < 0; j++)
      if (buses[j].route == list[i].route && buses[j].stopId == list[i].stopId &&
          strcmp(buses[j].dir, list[i].dir) == 0) old = j;
    if (old >= 0) next[i] = busLive[old];
    else { memset(&next[i], 0, sizeof next[i]); }
    if (old < 0 || buses[old].color != list[i].color ||   // fresh pick from the setup page
        strcmp(buses[old].routeName, list[i].routeName) != 0) {
      memcpy(next[i].badgeName, list[i].routeName, sizeof next[i].badgeName);
      next[i].badgeColor = rgb565(list[i].color);
    }
  }
  memcpy(buses, list, sizeof(BusConfig) * n);
  memcpy(busLive, next, sizeof(BusLive) * n);
  busCount = n;
  busesVersion++;
  portEXIT_CRITICAL(&liveMux);
}

int currentBusCount() {
  portENTER_CRITICAL(&liveMux);
  int n = busCount;
  portEXIT_CRITICAL(&liveMux);
  return n;
}

// The bus shown on every other screen, or -1.
int currentEveryOther() {
  portENTER_CRITICAL(&liveMux);
  int i = everyOtherBus(buses, busCount);
  portEXIT_CRITICAL(&liveMux);
  return i;
}

void setLiveError(const char* msg) {
  portENTER_CRITICAL(&liveMux);
  strncpy(liveError, msg, sizeof liveError - 1);
  liveError[sizeof liveError - 1] = 0;
  portEXIT_CRITICAL(&liveMux);
  Serial.printf("Live data: %s\n", msg);
}

// GET url and parse the JSON (through `filter`) into doc. On failure, err says why.
bool getJson(const String& url, JsonDocument& filter, JsonDocument& doc, char* err, size_t errLen) {
  WiFiClientSecure client;
  client.setInsecure();   // public, read-only data; skips certificate checks
  HTTPClient http;
  http.useHTTP10(true);   // no chunked encoding, so we can parse straight from the stream
  http.setTimeout(10000);
  if (!http.begin(client, url)) { snprintf(err, errLen, "connect failed"); return false; }
  http.addHeader("Accept", "application/json");
  int code = http.GET();
  if (code != 200) {
    snprintf(err, errLen, code < 0 ? "network error %d" : "HTTP %d", code);
    http.end();
    return false;
  }
  DeserializationError e = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (e) { snprintf(err, errLen, "%s", e.c_str()); return false; }
  return true;
}

// GET LIVE_BASE + path from the bus tracker.
bool fetchJson(const String& path, JsonDocument& filter, JsonDocument& doc) {
  char err[48];
  if (getJson(String(LIVE_BASE) + path, filter, doc, err, sizeof err)) return true;
  setLiveError(err);
  return false;
}

// Current weather for the saved location. Returns false on failure.
bool fetchWeather() {
  char url[200];
  wx_url(url, sizeof url, cfgLat, cfgLon);
  JsonDocument filter, doc;
  wx_buildFilter(filter);
  char err[48] = "";
  Weather w;
  bool ok = getJson(url, filter, doc, err, sizeof err);
  if (ok && !wx_extract(doc, &w)) { ok = false; snprintf(err, sizeof err, "unexpected response"); }
  portENTER_CRITICAL(&liveMux);
  if (ok) { wxNow = w; wxFetchedAt = time(nullptr); }
  memcpy(wxError, err, sizeof wxError);
  portEXIT_CRITICAL(&liveMux);
  if (ok) Serial.printf("Weather: %.1f C, code %d\n", w.tempC, w.code);
  else Serial.printf("Weather: %s\n", err);
  return ok;
}

// One request for a stop fills in every bus that waits there.
void fetchStop(uint32_t stop) {
  static BusConfig snap[MAX_BUSES];
  int n;
  uint32_t version;
  portENTER_CRITICAL(&liveMux);
  n = busCount; version = busesVersion;
  memcpy(snap, buses, sizeof(BusConfig) * n);
  portEXIT_CRITICAL(&liveMux);

  JsonDocument filter, doc;
  live_buildFilter(filter);
  if (!fetchJson("StopDepartures/Get/" + String(stop), filter, doc)) return;

  time_t now = time(nullptr);
  static time_t found[MAX_BUSES][8];
  int count[MAX_BUSES];
  for (int i = 0; i < n; i++)
    count[i] = snap[i].stopId == stop ? live_extract(doc, snap[i].route, snap[i].dir, now, found[i], 8) : -1;
  portENTER_CRITICAL(&liveMux);
  if (version == busesVersion) {   // ignore if the list changed meanwhile
    for (int i = 0; i < n; i++) {
      if (count[i] < 0) continue;
      memcpy(busLive[i].deps, found[i], sizeof(time_t) * count[i]);
      busLive[i].count = count[i];
      busLive[i].fetchedAt = now;
    }
    liveError[0] = 0;
  }
  portEXIT_CRITICAL(&liveMux);
}

// Refresh bus i's badge name and color from PVTA (they rarely change). Every
// bus on the same route gets the update.
void fetchRoute(int i) {
  uint32_t route, version;
  portENTER_CRITICAL(&liveMux);
  bool ok = i < busCount;
  route = ok ? buses[i].route : 0;
  version = busesVersion;
  portEXIT_CRITICAL(&liveMux);
  if (!ok) return;

  JsonDocument filter, doc;
  live_buildRouteFilter(filter);
  bool fetched = fetchJson("RouteDetails/Get/" + String(route), filter, doc);
  LiveRoute r;
  bool known = fetched && live_extractRoute(doc, &r);
  if (fetched && !known) setLiveError("unknown route");
  uint32_t bg;
  bool okBg = known && parseHexColor(r.color, &bg);
  portENTER_CRITICAL(&liveMux);
  if (version == busesVersion) {
    for (int k = 0; k < busCount; k++) {
      if (buses[k].route != route) continue;
      if (known) memcpy(busLive[k].badgeName, r.name, sizeof busLive[k].badgeName);
      if (okBg) busLive[k].badgeColor = rgb565(bg);
      // on failure, wait a full refresh period before asking again (the saved badge still shows)
      busLive[k].routeLoadedAt = millis() | 1;
    }
  }
  portEXIT_CRITICAL(&liveMux);
  if (known) Serial.printf("Route %s: color %s\n", r.name, r.color);
}

// Runs on its own so a slow HTTPS request never freezes the clock or setup page.
// This is the only place that contacts PVTA. Each round fetches every stop back
// to back (plus at most one badge), then waits LIVE_INTERVAL_MS (30 s) per
// request made, failed attempts included, so the average load stays the same.
void liveTask(void*) {
  static BusConfig snap[MAX_BUSES];
  uint32_t last = 0, wait = 0, wxLast = 0, wxWait = 0;
  bool attempted = false;
  for (;;) {
    // Weather: its own server and schedule, in this task so only one HTTPS
    // request runs at a time.
    if (cfgWeather && (wxRefetch || millis() - wxLast >= wxWait) &&
        WiFi.status() == WL_CONNECTED && timeValid() && fetchAllowedNow()) {
      wxRefetch = false;
      wxLast = millis();
      wxWait = fetchWeather() ? WX_INTERVAL_MS : WX_RETRY_MS;
    }

    bool allowed = !attempted || millis() - last >= wait;
    if (allowed && WiFi.status() == WL_CONNECTED && timeValid() && fetchAllowedNow()) {
      bool needRoute[MAX_BUSES];
      int n;
      portENTER_CRITICAL(&liveMux);
      n = busCount;
      memcpy(snap, buses, sizeof(BusConfig) * n);
      uint32_t ms = millis();
      for (int i = 0; i < n; i++)
        needRoute[i] = !busLive[i].routeLoadedAt || ms - busLive[i].routeLoadedAt > ROUTE_REFRESH_MS;
      portEXIT_CRITICAL(&liveMux);
      uint32_t stops[MAX_BUSES];
      int k = uniqueStops(snap, n, stops);
      FetchRound round = planRound(k, needRoute, n);
      if (round.requests > 0) {
        attempted = true;
        last = millis();
        wait = roundWaitMs(round.requests, LIVE_INTERVAL_MS);
        for (int i = 0; i < round.stopCount; i++) fetchStop(stops[i]);
        if (round.routeBus >= 0) fetchRoute(round.routeBus);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

// ------------------------------------------------------------------ screens
// Drawing lives in display.h. Each screen is drawn into a Frame first; when it
// differs from the one showing, the sections that changed fade out and back in.
Frame panelCanvas;      // the screen being drawn right now
Frame shownFrame;       // where the panel is heading (the latest screen)
Frame fadeFrom;         // what the panel showed when the fade began
bool fading = false;
uint32_t fadeStart = 0;
uint32_t lastFadeStep = 0;   // when drawFadeStep last put a frame on the panel

struct PanelOut : Canvas {
  void set(int x, int y, uint16_t c) override { panel->drawPixel(x, y, c); }
} panelOut;

// Put the screen on the panel, with every changed section t ms into its fade.
void drawFadeStep(uint32_t t) {
  drawFade(panelOut, fadeFrom, shownFrame, t, FADE_MS);
  panel->flipDMABuffer();
  lastFadeStep = millis();
}

// Show panelCanvas: start a fade if it differs from what's on screen. A screen
// that changes again mid-fade becomes the new target of the running fade.
// A change in the ticker alone is shown at once.
void presentFrame() {
  if (!fading && panelCanvas.sameAs(shownFrame)) return;
  if (!fading && !needsFade(shownFrame, panelCanvas)) {
    shownFrame = panelCanvas;
    fadeFrom = shownFrame;
    drawFadeStep(FADE_MS);
    return;
  }
  if (!fading) {
    fadeFrom = shownFrame;
    fading = true;
    fadeStart = millis();
  }
  shownFrame = panelCanvas;
  // Put it on the panel now, so the ticker keeps moving on schedule during a
  // fade instead of waiting for the next fade step.
  uint32_t t = millis() - fadeStart;
  drawFadeStep(t < FADE_MS ? t : FADE_MS);
  if (t >= FADE_MS) fading = false;
}

// Show panelCanvas at once, with no fade (used before the main loop runs).
void presentNow() {
  shownFrame = panelCanvas;
  fadeFrom = shownFrame;
  fading = false;
  drawFadeStep(FADE_MS);
}

// The bus on screen right now. Each stays for one pass of its ticker (or
// cfgRotate seconds if its stop name fits without scrolling); see rotationStep.
Rotation rotation = {0, 0, -1};
uint32_t frameMs = 0;   // when the frame being drawn is due (see loop)
int shownBus() { return rotation.index; }

// How long bus i stays on screen: one pass of its ticker.
uint32_t pageMs(int i) {
  static char stopName[STOP_NAME_LEN];
  static char text[TICKER_LEN];
  bool ok;
  portENTER_CRITICAL(&liveMux);
  ok = i < busCount;
  if (ok) memcpy(stopName, buses[i].stopName, sizeof stopName);
  portEXIT_CRITICAL(&liveMux);
  tickerText(text, sizeof text, ok, ok ? stopName : nullptr);
  uint32_t pass = tickerPassMs(textWidth(text, 1), scrollMsPerPx(cfgScroll));
  return pass ? pass : cfgRotate * 1000UL;
}

void drawMainNow(time_t now) {
  struct tm lt;
  localtime_r(&now, &lt);
  int i = shownBus();
  time_t dep[2], fetched;
  int n = getDepartures(i, now, dep, 2, &fetched);
  char route[LIVE_ROUTE_NAME_LEN] = "";
  static char stopName[STOP_NAME_LEN];
  uint16_t bg = 0;
  int walk = DEFAULT_WALK;
  bool hasBus;
  portENTER_CRITICAL(&liveMux);
  hasBus = i < busCount;
  stopName[0] = 0;
  if (hasBus) {
    memcpy(route, busLive[i].badgeName, sizeof route);
    memcpy(stopName, buses[i].stopName, sizeof stopName);
    bg = busLive[i].badgeColor;
    walk = buses[i].walk;
  }
  portEXIT_CRITICAL(&liveMux);
  Weather wx;
  time_t wxAt;
  portENTER_CRITICAL(&liveMux);
  wx = wxNow;
  wxAt = wxFetchedAt;
  portEXIT_CRITICAL(&liveMux);
  MainInput in = {lt.tm_hour, lt.tm_min, route, bg, now, dep, n, fetched, hasBus, walk, LIVE_MAX_AGE_S};
  in.stopName = stopName;
  in.scrollMs = frameMs - rotation.since;
  in.msPerPx = scrollMsPerPx(cfgScroll);
  in.hasWeather = cfgWeather && wxAt && now - wxAt <= WX_MAX_AGE_S;
  in.temp = wx_degrees(wx.tempC, cfgCelsius);
  in.wxIcon = wxIcon(wx.code, wx.day);
  drawMain(panelCanvas, mainView(in));
}

// Which buses show NO BUS right now (noBus[i]). True if every bus does
// (and there is at least one).
bool checkNoBus(bool* noBus) {
  time_t now = time(nullptr);
  int n = currentBusCount();
  bool all = n > 0;
  for (int i = 0; i < MAX_BUSES; i++) {
    noBus[i] = false;
    if (i >= n) continue;
    time_t dep[1], fetched;
    int k = getDepartures(i, now, dep, 1, &fetched);
    noBus[i] = showsNoBus(true, now, dep, k, fetched, LIVE_MAX_AGE_S);
    all = all && noBus[i];
  }
  return all;
}

bool timeValid() { return time(nullptr) > 1735689600; }  // after 2025-01-01

bool peeking() { return peekUntil && (int32_t)(peekUntil - millis()) > 0; }

// Inside the sleep window right now (and not woken with the BOOT button)?
bool asleepNow() {
  if (!cfgSleep || !timeValid() || peeking()) return false;
  time_t now = time(nullptr);
  struct tm lt;
  localtime_r(&now, &lt);
  return isAsleep(true, lt.tm_hour, cfgSleepStart, cfgSleepEnd);
}

// Fetch unless asleep; starts again a few minutes before waking.
bool fetchAllowedNow() {
  if (!cfgSleep || peeking()) return true;
  time_t now = time(nullptr);
  struct tm lt;
  localtime_r(&now, &lt);
  return sleepFetchAllowed(true, lt.tm_hour * 60 + lt.tm_min, cfgSleepStart, cfgSleepEnd);
}

void render() {
  bool connected = WiFi.status() == WL_CONNECTED;
  uint32_t ms = millis();
  bool allNoBus = timeValid() && checkNoBus(busNoBus);
  asleepNoBus = cfgSleepNoBus && allNoBus && !peeking();
  ScreenInput si = {apActive, forceSetup, cfgSsid.length() > 0, apActive && WiFi.softAPgetStationNum() > 0,
                    connected, timeValid(), connected ? 0 : ms - disconnectedSince, ms, asleepNow() || asleepNoBus};
  uint8_t bri = cfgBri;
  if (si.timeValid) {
    time_t now = time(nullptr);
    struct tm lt;
    localtime_r(&now, &lt);
    if (isNight(lt.tm_hour, cfgNightStart, cfgNightEnd)) bri = cfgNightBri;
  }

  panelCanvas.clear();
  ScreenKind screen = chooseScreen(si);
  panelDark = screen == SCREEN_SLEEP;
  switch (screen) {
    case SCREEN_SETUP:         drawSetupScreen(panelCanvas, AP_SSID, WiFi.softAPIP().toString().c_str()); break;
    case SCREEN_SETTING_CLOCK: drawMessage(panelCanvas, "SETTING", "CLOCK..."); break;
    case SCREEN_WIFI_OFFLINE:  drawMessage(panelCanvas, "WIFI", "OFFLINE"); break;
    case SCREEN_SLEEP:         break;   // dark: everything fades out
    case SCREEN_MAIN:
      rotationStep(&rotation, frameMs, currentBusCount(), pageMs(rotation.index),
                   cfgHideNoBus ? busNoBus : nullptr, currentEveryOther());
      panelCanvas.page = (uint8_t)(1 + shownBus());   // a new bus fades its parts even if they match
      drawMainNow(time(nullptr));
      break;
  }

  if (bri != appliedBri) { panel->setBrightness8(bri); appliedBri = bri; }
  presentFrame();
}

// ------------------------------------------------------------------ config
void loadConfig() {
  static BusConfig list[MAX_BUSES];
  prefs.begin("busclock", true);
  cfgSsid = prefs.getString("ssid", "");
  cfgPass = prefs.getString("pass", "");
  cfgRotate = prefs.getUChar("rotate", DEFAULT_ROTATE_S);
  cfgScroll = prefs.getUChar("scroll", SCROLL_DEFAULT);
  cfgSleep = prefs.getBool("sleep", false);
  cfgSleepStart = prefs.getUChar("sstart", 1);
  cfgSleepEnd = prefs.getUChar("send", 6);
  cfgHideNoBus = prefs.getBool("hidenb", false);
  cfgSleepNoBus = prefs.getBool("sleepnb", false);
  cfgWeather = prefs.getBool("wx", true);
  cfgCelsius = prefs.getBool("wxc", false);
  cfgWxStop = prefs.getBool("wxstop", true);
  cfgLat = prefs.getFloat("lat", WX_DEFAULT_LAT);
  cfgLon = prefs.getFloat("lon", WX_DEFAULT_LON);
  cfgBri = prefs.getUChar("bri", 128);
  cfgNightBri = prefs.getUChar("nbri", 20);
  cfgNightStart = prefs.getUChar("nstart", 23);
  cfgNightEnd = prefs.getUChar("nend", 7);
  cfgDriver = prefs.getUChar("driver", 0);
  String json = prefs.getString("buses", "");
  int n = json.length() ? parseBusList(json.c_str(), list, MAX_BUSES) : -1;
  if (n < 0) {
    // Nothing saved yet, or saved by firmware that tracked a single bus:
    // start from that bus (or the default one).
    BusConfig& b = list[0];
    memset(&b, 0, sizeof b);
    String stop = prefs.getString("stop", DEFAULT_STOP);
    b.route = prefs.getUInt("route", DEFAULT_ROUTE_ID);
    live_copy(b.routeName, prefs.getString("rname", DEFAULT_ROUTE_NAME).c_str(), sizeof b.routeName);
    b.color = prefs.getUInt("rcolor", DEFAULT_ROUTE_COLOR);
    live_copy(b.stopName, prefs.getString("stopname", stop == DEFAULT_STOP ? DEFAULT_STOP_NAME : "").c_str(),
              sizeof b.stopName);
    b.walk = prefs.getUChar("walk", DEFAULT_WALK);
    n = parseStopKey(stop.c_str(), &b.stopId, b.dir) ? 1 : 0;   // "34:1" keys become "34:S"
  }
  prefs.end();
  if (cfgRotate < ROTATE_MIN_S || cfgRotate > ROTATE_MAX_S) cfgRotate = DEFAULT_ROTATE_S;
  if (cfgScroll < SCROLL_MIN || cfgScroll > SCROLL_MAX) cfgScroll = SCROLL_DEFAULT;
  if (cfgSleepStart > 23) cfgSleepStart = 1;
  if (cfgSleepEnd > 23) cfgSleepEnd = 6;
  if (!wx_validLocation(cfgLat, cfgLon)) { cfgLat = WX_DEFAULT_LAT; cfgLon = WX_DEFAULT_LON; }
  applyBuses(list, n);
}

String busesJson() {
  static BusConfig snap[MAX_BUSES];
  int n;
  portENTER_CRITICAL(&liveMux);
  n = busCount;
  memcpy(snap, buses, sizeof(BusConfig) * n);
  portEXIT_CRITICAL(&liveMux);
  JsonDocument doc;
  busListJson(snap, n, doc);
  String s;
  serializeJson(doc, s);
  return s;
}

void saveConfig() {
  prefs.begin("busclock", false);
  prefs.putString("ssid", cfgSsid);
  prefs.putString("pass", cfgPass);
  prefs.putString("buses", busesJson());
  prefs.putUChar("rotate", cfgRotate);
  prefs.putUChar("scroll", cfgScroll);
  prefs.putBool("sleep", cfgSleep);
  prefs.putUChar("sstart", cfgSleepStart);
  prefs.putUChar("send", cfgSleepEnd);
  prefs.putBool("hidenb", cfgHideNoBus);
  prefs.putBool("sleepnb", cfgSleepNoBus);
  prefs.putBool("wx", cfgWeather);
  prefs.putBool("wxc", cfgCelsius);
  prefs.putBool("wxstop", cfgWxStop);
  prefs.putFloat("lat", cfgLat);
  prefs.putFloat("lon", cfgLon);
  prefs.putUChar("bri", cfgBri);
  prefs.putUChar("nbri", cfgNightBri);
  prefs.putUChar("nstart", cfgNightStart);
  prefs.putUChar("nend", cfgNightEnd);
  prefs.putUChar("driver", cfgDriver);
  prefs.end();
}

// ------------------------------------------------------------------ web page
#include "web_page.h"

// ------------------------------------------------------------------ brightness trial
// On a long cord, a bright panel can pull the 5 V supply so low that the ESP32
// stops and can't restart until it's unplugged. No code runs then, so instead a
// saved flag marks any brightness above SAFE_BRI as on trial until it has run
// for BRI_TRIAL_MS. Booting with the flag still set means the last run was cut short.

// The brightest the panel gets with the current settings.
uint8_t brightest() {
  bool night = cfgNightStart != cfgNightEnd;
  return night && cfgNightBri > cfgBri ? cfgNightBri : cfgBri;
}

// Start (or restart) the trial, or end it.
void setBriTrial(bool on) {
  briTrial = on;
  briTrialMs = 0;
  prefs.begin("busclock", false);
  if (prefs.getBool("britrial", false) != on) prefs.putBool("britrial", on);
  prefs.end();
}

// Count time at full brightness with Wi-Fi up; end the trial after enough of it.
void runBriTrial() {
  static uint32_t last = 0;
  uint32_t ms = millis(), step = ms - last;
  last = ms;
  if (!briTrial || panelDark || appliedBri < brightest() || WiFi.status() != WL_CONNECTED) return;
  briTrialMs += step;
  if (briTrialMs < BRI_TRIAL_MS) return;
  setBriTrial(false);
  Serial.printf("Brightness %d works\n", brightest());
}

String jsonEscape(const String& s) {
  String o;
  o.reserve(s.length() + 8);
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if ((uint8_t)c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
    else o += c;
  }
  return o;
}

void handleRoot() { server.send_P(200, "text/html", INDEX_HTML); }

String hex6(uint32_t rgb) {
  char b[8];
  snprintf(b, sizeof b, "%06lX", (unsigned long)(rgb & 0xFFFFFF));
  return String(b);
}

void handleConfig() {
  String j = "{\"ssid\":\"" + jsonEscape(cfgSsid) + "\"";
  j += ",\"buses\":" + busesJson() + ",\"maxBuses\":" + String(MAX_BUSES);
  j += ",\"rotate\":" + String(cfgRotate) + ",\"rotateMin\":" + String(ROTATE_MIN_S) + ",\"rotateMax\":" + String(ROTATE_MAX_S);
  j += ",\"scroll\":" + String(cfgScroll) + ",\"scrollMin\":" + String(SCROLL_MIN) + ",\"scrollMax\":" + String(SCROLL_MAX);
  j += ",\"bri\":" + String(cfgBri) + ",\"nbri\":" + cfgNightBri;
  j += ",\"nstart\":" + String(cfgNightStart) + ",\"nend\":" + cfgNightEnd + ",\"driver\":" + cfgDriver;
  j += ",\"sleep\":" + String(cfgSleep ? "true" : "false") + ",\"sstart\":" + cfgSleepStart + ",\"send\":" + cfgSleepEnd;
  j += ",\"hideNoBus\":" + String(cfgHideNoBus ? "true" : "false");
  j += ",\"sleepNoBus\":" + String(cfgSleepNoBus ? "true" : "false");
  j += ",\"weather\":" + String(cfgWeather ? "true" : "false") + ",\"wxunit\":\"" + (cfgCelsius ? "c" : "f") + "\"";
  j += ",\"wxloc\":\"" + String(cfgWxStop ? "stop" : "custom") + "\"";
  j += ",\"lat\":" + String(cfgLat, 6) + ",\"lon\":" + String(cfgLon, 6) + "}";
  server.send(200, "application/json", j);
}

void handleStatus() {
  static BusConfig snap[MAX_BUSES];
  bool connected = WiFi.status() == WL_CONNECTED;
  String j = "{\"connected\":" + String(connected ? "true" : "false");
  j += ",\"ssid\":\"" + jsonEscape(connected ? WiFi.SSID() : cfgSsid) + "\"";
  j += ",\"ip\":\"" + (connected ? WiFi.localIP().toString() : String("")) + "\"";
  j += ",\"time\":\"";
  bool valid = timeValid();
  time_t now = time(nullptr);
  if (valid) {
    struct tm lt;
    localtime_r(&now, &lt);
    char b[32];
    strftime(b, sizeof b, "%a %b %d, %I:%M %p", &lt);
    j += b;
  }
  int n;
  char err[48], wxErr[48];
  Weather wx;
  time_t wxAt;
  portENTER_CRITICAL(&liveMux);
  n = busCount;
  memcpy(snap, buses, sizeof(BusConfig) * n);
  memcpy(err, liveError, sizeof err);
  memcpy(wxErr, wxError, sizeof wxErr);
  wx = wxNow;
  wxAt = wxFetchedAt;
  portEXIT_CRITICAL(&liveMux);
  j += "\",\"asleep\":\"" + String(asleepNow() ? "schedule" : asleepNoBus ? "nobus" : "") + "\"";
  j += ",\"weather\":";
  if (!cfgWeather) j += "null";
  else {
    j += "{\"age\":" + String(wxAt && valid ? (long)(now - wxAt) : -1L);
    j += ",\"temp\":" + String(wx_degrees(wx.tempC, cfgCelsius)) + ",\"unit\":\"" + (cfgCelsius ? "C" : "F") + "\"";
    j += ",\"desc\":\"" + String(wxName(wxIcon(wx.code, wx.day))) + "\",\"maxAge\":" + String(WX_MAX_AGE_S);
    j += ",\"error\":\"" + jsonEscape(String(wxErr)) + "\"}";
  }
  j += ",\"showing\":" + String(shownBus()) + ",\"buses\":[";
  for (int i = 0; i < n; i++) {
    time_t dep[3], fetched = 0;
    int k = valid ? getDepartures(i, now, dep, 3, &fetched) : 0;
    String next;
    for (int d = 0; d < k; d++) { if (d) next += ','; next += String((long)((dep[d] - now) / 60)); }
    if (i) j += ',';
    j += "{\"route\":\"" + jsonEscape(snap[i].routeName) + "\",\"color\":\"" + hex6(snap[i].color) + "\"";
    j += ",\"stop\":\"" + jsonEscape(stopLabel(snap[i])) + "\",\"next\":[" + next + "]";
    j += ",\"liveAge\":" + String(fetched ? (long)(now - fetched) : -1L);
    j += ",\"everyOther\":" + String(snap[i].everyOther ? "true" : "false");
    j += ",\"hidden\":" + String(cfgHideNoBus && busNoBus[i] ? "true" : "false") + "}";
  }
  j += "],\"maxAge\":" + String(LIVE_MAX_AGE_S);
  j += ",\"liveError\":\"" + jsonEscape(String(err)) + "\"}";
  server.send(200, "application/json", j);
}

void handleScan() {
  int n = WiFi.scanNetworks();
  // de-duplicate (mesh networks repeat names), keep the strongest, sort by signal
  String names[30];
  int rssi[30];
  bool open[30];
  int count = 0;
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (s.length() == 0) continue;
    int k = 0;
    while (k < count && names[k] != s) k++;
    if (k < count) { if (WiFi.RSSI(i) > rssi[k]) rssi[k] = WiFi.RSSI(i); continue; }
    if (count >= 30) continue;
    names[count] = s; rssi[count] = WiFi.RSSI(i); open[count] = WiFi.encryptionType(i) == WIFI_AUTH_OPEN; count++;
  }
  WiFi.scanDelete();
  for (int a = 0; a < count; a++)
    for (int b = a + 1; b < count; b++)
      if (rssi[b] > rssi[a]) { std::swap(names[a], names[b]); std::swap(rssi[a], rssi[b]); std::swap(open[a], open[b]); }
  String j = "[";
  for (int i = 0; i < count; i++) {
    if (i) j += ',';
    j += "{\"ssid\":\"" + jsonEscape(names[i]) + "\",\"rssi\":" + rssi[i] + ",\"open\":" + (open[i] ? "true" : "false") + "}";
  }
  j += "]";
  server.send(200, "application/json", j);
}

uint8_t argByte(const char* name, uint8_t fallback, int lo, int hi) {
  if (!server.hasArg(name)) return fallback;
  long v = server.arg(name).toInt();
  return (uint8_t)constrain(v, lo, hi);
}

void handleSave() {
  String newSsid = server.arg("ssid");
  newSsid.trim();
  String newPass = server.arg("pass");
  bool wifiChanged = false;
  if (newSsid.length() && newSsid != cfgSsid) {
    cfgSsid = newSsid; cfgPass = newPass; wifiChanged = true;   // new network: blank = open network
  } else if (newPass.length()) {
    cfgPass = newPass; wifiChanged = true;                      // same network, new password
  }

  // Buses: the page sends the whole list as JSON. Entries that don't parse are
  // dropped; if the list itself doesn't parse, the saved one stays.
  if (server.hasArg("buses")) {
    static BusConfig list[MAX_BUSES];
    int n = parseBusList(server.arg("buses").c_str(), list, MAX_BUSES);
    if (n >= 0) applyBuses(list, n);
  }
  cfgRotate = argByte("rotate", cfgRotate, ROTATE_MIN_S, ROTATE_MAX_S);
  cfgScroll = argByte("scroll", cfgScroll, SCROLL_MIN, SCROLL_MAX);
  cfgSleep = server.hasArg("sleep");   // checkbox: sent only when ticked
  cfgSleepStart = argByte("sstart", cfgSleepStart, 0, 23);
  cfgSleepEnd = argByte("send", cfgSleepEnd, 0, 23);
  cfgHideNoBus = server.hasArg("hideNoBus");     // checkboxes: sent only when ticked
  cfgSleepNoBus = server.hasArg("sleepNoBus");
  bool wasWeather = cfgWeather;
  cfgWeather = server.hasArg("weather");
  if (cfgWeather && !wasWeather) wxRefetch = true;   // just turned on: don't wait for the schedule
  if (server.hasArg("wxunit")) cfgCelsius = server.arg("wxunit") == "c";
  if (server.hasArg("wxloc")) cfgWxStop = server.arg("wxloc") != "custom";
  if (server.hasArg("lat") && server.hasArg("lon")) {
    float lat = server.arg("lat").toFloat(), lon = server.arg("lon").toFloat();
    if (wx_validLocation(lat, lon) && (lat != cfgLat || lon != cfgLon)) {
      cfgLat = lat; cfgLon = lon;
      wxRefetch = true;   // new place: fetch its weather now
    }
  }

  uint8_t wasBrightest = brightest();
  cfgBri = argByte("bri", cfgBri, 1, 255);
  cfgNightBri = argByte("nbri", cfgNightBri, 1, 255);
  cfgNightStart = argByte("nstart", cfgNightStart, 0, 23);
  cfgNightEnd = argByte("nend", cfgNightEnd, 0, 23);
  uint8_t newDriver = argByte("driver", cfgDriver, 0, 2);
  bool driverChanged = newDriver != cfgDriver;
  cfgDriver = newDriver;

  saveConfig();
  if (brightest() <= SAFE_BRI) setBriTrial(false);
  else if (brightest() > wasBrightest) setBriTrial(true);
  appliedBri = 0;  // re-apply brightness on the next frame

  if (wifiChanged || driverChanged) {
    String msg = "Saved. The clock is restarting with the new panel driver.";
    if (wifiChanged)
      msg = "Saved. The clock is restarting and joining " + cfgSsid +
            ". From that network you can reopen this page at http://" HOSTNAME ".local";
    server.send(200, "text/plain", msg);
    restartAt = millis() + 1500;
  } else {
    server.send(200, "text/plain", "Saved.");
  }
}

void handleForget() {
  cfgSsid = ""; cfgPass = "";
  saveConfig();
  server.send(200, "text/plain", "OK");
  restartAt = millis() + 1000;
}

// Captive portal: send every unknown request (phone connectivity checks too) to the setup page.
void handleNotFound() {
  if (apActive && server.client().localIP() == WiFi.softAPIP()) {
    server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/", true);
    server.send(302, "text/plain", "");
  } else {
    server.send(404, "text/plain", "Not found");
  }
}

// ------------------------------------------------------------------ wifi
// Transmit below full power: at full power each burst can pull the 5 V supply
// low enough on a long cord to reset the ESP32. Call after WiFi.mode(), which
// starts the radio. Raise WIFI_TX_QDBM if the clock is far from the router.
void limitTxPower() {
  esp_err_t e = esp_wifi_set_max_tx_power(WIFI_TX_QDBM);
  if (e != ESP_OK) Serial.printf("Couldn't set Wi-Fi power: %s\n", esp_err_to_name(e));
}

void startAP() {
  if (apActive) return;
  WiFi.mode(WIFI_AP_STA);
  limitTxPower();
  WiFi.softAP(AP_SSID);   // open network: no password to type during setup
  delay(100);
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.start(53, "*", WiFi.softAPIP());
  apActive = true;
  apStartedAt = millis();
  Serial.printf("Setup network \"%s\" up at %s\n", AP_SSID, WiFi.softAPIP().toString().c_str());
}

void stopAP() {
  if (!apActive) return;
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  apActive = false;
  forceSetup = false;
  Serial.println("Setup network closed");
}

void onConnected() {
  Serial.printf("Connected to %s, IP %s\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
  if (!mdnsStarted && MDNS.begin(HOSTNAME)) {
    MDNS.addService("http", "tcp", 80);
    mdnsStarted = true;
  }
}

void manageWifi() {
  bool connected = WiFi.status() == WL_CONNECTED;
  uint32_t ms = millis();
  if (connected && !wasConnected) { onConnected(); staConnectedAt = ms; }
  if (!connected && wasConnected) disconnectedSince = ms;
  wasConnected = connected;

  if (apActive) {
    // Joined the home network and nobody is using the setup network: close it
    // (after 1 minute, or 10 minutes if it was opened with the BOOT button).
    uint32_t grace = forceSetup ? 600000UL : 60000UL;
    if (connected && ms - staConnectedAt > 60000 && ms - apStartedAt > grace && WiFi.softAPgetStationNum() == 0) stopAP();
    // Keep retrying the home network every minute while no phone is connected to setup.
    if (!connected && cfgSsid.length() && WiFi.softAPgetStationNum() == 0 && ms - lastStaTry > 60000) {
      lastStaTry = ms;
      WiFi.begin(cfgSsid.c_str(), cfgPass.c_str());
    }
  } else if (!connected && ms - disconnectedSince > 10UL * 60 * 1000) {
    // Offline for 10 minutes (router changed?): open setup but keep the clock running.
    startAP();
  }

  // BOOT button held for 3 s: open the setup network on demand.
  // A short press (released before that) wakes a sleeping panel for a minute.
  if (digitalRead(BOOT_BUTTON) == LOW) {
    if (!bootPressedAt) bootPressedAt = ms ? ms : 1;
    else if (ms - bootPressedAt > 3000 && !forceSetup) { forceSetup = true; startAP(); }
  } else {
    if (bootPressedAt && ms - bootPressedAt > 50 && ms - bootPressedAt <= 3000) peekUntil = (ms + SLEEP_PEEK_MS) | 1;
    bootPressedAt = 0;
  }
}

// ------------------------------------------------------------------ setup / loop
void setupPanel() {
  HUB75_I2S_CFG::i2s_pins pins = {PIN_R1, PIN_G1, PIN_B1, PIN_R2, PIN_G2, PIN_B2,
                                  PIN_A, PIN_B, PIN_C, PIN_D, PIN_E, PIN_LAT, PIN_OE, PIN_CLK};
  HUB75_I2S_CFG mxconfig(PANEL_W, PANEL_H, 1, pins);
  mxconfig.double_buff = true;  // draw off-screen, then flip: no flicker
  // 8 MHz instead of the library's 10 MHz: with jumper wires, text showed
  // speckle noise at 10 MHz. Solid fills hide it because the data lines barely toggle.
  mxconfig.i2sspeed = HUB75_I2S_CFG::HZ_8M;
  // The library's default target is 60 Hz, which can flicker in peripheral
  // vision and on camera. 120 Hz merges a few more of the dimmest color steps.
  mxconfig.min_refresh_rate = 120;
  if (cfgDriver == 1) mxconfig.driver = HUB75_I2S_CFG::FM6126A;
  else if (cfgDriver == 2) mxconfig.driver = HUB75_I2S_CFG::ICN2038S;
  panel = new MatrixPanel_I2S_DMA(mxconfig);
  panel->begin();
  panel->setBrightness8(cfgBri);
  appliedBri = cfgBri;
  panel->clearScreen();
}

// Why the ESP32 last reset, in characters the panel font has.
const char* resetReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return "POWER ON";   // also a voltage dip too deep for the brownout detector
    case ESP_RST_BROWNOUT: return "BROWNOUT";
    case ESP_RST_SW:       return "RESTART";    // ESP.restart(), after a settings change
    case ESP_RST_PANIC:    return "CRASH";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:      return "WATCHDOG";
    default:               return "UNKNOWN";
  }
}

// Scroll the reset reason across the panel once, in large text. Runs before
// Wi-Fi starts, so it's readable even if joining Wi-Fi causes the next reset.
// Skipped after the clock's own restarts.
void showResetReason() {
  Serial.printf("Last reset: %s\n", resetReason());
  if (esp_reset_reason() == ESP_RST_SW) return;
  char text[40];
  snprintf(text, sizeof text, "LAST RESET: %s%s", resetReason(), dimmedAtBoot ? " - DIMMED" : "");
  uint16_t msPerPx = scrollMsPerPx(SCROLL_DEFAULT);
  int w = textWidth(text, 2);
  for (int x = PANEL_W; x > -w; x--) {
    panelCanvas.clear();
    drawText(panelCanvas, x, 11, text, C_AMBER, 2);
    presentNow();
    delay(msPerPx);
  }
  panelCanvas.clear();
  presentNow();
}

// At boot: lower the saved brightness if it looks like it stopped the clock
// (see dimAtBoot), otherwise put it on trial again, since the clock may have
// moved to a longer cord. Call before setupPanel().
void checkBrightnessTrial() {
  prefs.begin("busclock", true);
  bool pending = prefs.getBool("britrial", false);
  prefs.end();
  esp_reset_reason_t why = esp_reset_reason();
  if (brightest() > SAFE_BRI && dimAtBoot(why == ESP_RST_BROWNOUT, why == ESP_RST_SW, pending)) {
    if (cfgBri > SAFE_BRI) cfgBri = SAFE_BRI;
    if (cfgNightBri > SAFE_BRI) cfgNightBri = SAFE_BRI;
    prefs.begin("busclock", false);
    prefs.putUChar("bri", cfgBri);
    prefs.putUChar("nbri", cfgNightBri);
    prefs.end();
    dimmedAtBoot = true;
    Serial.printf("Brightness lowered to %d (night %d)\n", cfgBri, cfgNightBri);
  }
  setBriTrial(brightest() > SAFE_BRI);
}

void setup() {
  Serial.begin(115200);
  pinMode(BOOT_BUTTON, INPUT_PULLUP);
  loadConfig();
  checkBrightnessTrial();
  setupPanel();
  showResetReason();

  configTzTime(TZ_INFO, "pool.ntp.org", "time.nist.gov", "time.google.com");

  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/config", HTTP_GET, handleConfig);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/scan", HTTP_GET, handleScan);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/forget", HTTP_POST, handleForget);
  server.onNotFound(handleNotFound);

  if (cfgSsid.length() == 0) {
    startAP();
  } else {
    WiFi.mode(WIFI_STA);
    limitTxPower();
    WiFi.setHostname(HOSTNAME);
    WiFi.setAutoReconnect(true);
    WiFi.begin(cfgSsid.c_str(), cfgPass.c_str());
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) {
      panelCanvas.clear();
      drawMessage(panelCanvas, "JOINING", "WIFI...");
      presentNow();
      delay(250);
    }
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println("Couldn't join the saved network; opening setup");
      startAP();
      lastStaTry = millis();
    }
  }
  server.begin();
  xTaskCreatePinnedToCore(liveTask, "live", 16384, nullptr, 1, nullptr, 0);
}

void loop() {
  if (apActive) dns.processNextRequest();
  server.handleClient();
  manageWifi();
  runBriTrial();

  if (restartAt && (int32_t)(millis() - restartAt) > 0) ESP.restart();

  // Redraw once per ticker step on a fixed schedule: the next step is due one
  // step after the last one was due, not after it finished, so loop overhead
  // doesn't pile up and make the ticker jump 2 px now and then. The ticker's
  // position comes from that scheduled time too, so each redraw moves it exactly 1 px.
  static uint32_t nextDraw = 0;
  uint32_t step = panelDark && !fading ? 500 : scrollMsPerPx(cfgScroll);   // asleep: nothing moves
  if ((int32_t)(millis() - nextDraw) >= 0) {
    frameMs = nextDraw;
    nextDraw += step;
    if ((int32_t)(millis() - nextDraw) >= 0) nextDraw = millis() + step;   // fell far behind: start over
    render();
  }
  // Between frames, fade steps keep a slow ticker's fades smooth (~60 steps a
  // second), but never within 6 ms of the next frame, so they don't delay it.
  if (fading && (int32_t)(nextDraw - millis()) > 6) {
    uint32_t t = millis() - fadeStart;
    if (t >= FADE_MS || millis() - lastFadeStep >= 15) {
      drawFadeStep(t < FADE_MS ? t : FADE_MS);
      if (t >= FADE_MS) fading = false;
    }
  }
  // Sleep up to 2 ms, but wake in time for the next frame.
  int32_t until = (int32_t)(nextDraw - millis());
  delay(until >= 2 ? 2 : until > 0 ? until : 0);
}
