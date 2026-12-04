// buses.h - the list of buses the clock tracks, and how the panel and the
// fetcher move through it. Plain C++ plus ArduinoJson, so it can be tested.
//
// The setup page sends (and the clock stores) the list as JSON:
//   [{"route":30030,"name":"30","color":"FBB033","stop":"34:S",
//     "stopName":"Puffton Village Apts toward Old Belchertown Road","walk":4}, ...]
#pragma once
#include <ArduinoJson.h>
#include <stdint.h>
#include <string.h>
#include "live_parse.h"
#include "logic.h"

#define MAX_BUSES      4
#define STOP_NAME_LEN  81
#define ROTATE_MIN_S   3
#define ROTATE_MAX_S   30
#define WALK_MAX_MIN   30

struct BusConfig {
  uint32_t route;                        // InfoPoint route id (30030)
  char routeName[LIVE_ROUTE_NAME_LEN];   // badge text ("30")
  uint32_t color;                        // badge color, 0xRRGGBB
  uint32_t stopId;
  char dir[DIR_LEN];                     // "S", "E", "UP", ...
  char stopName[STOP_NAME_LEN];          // for the status page
  uint8_t walk;                          // minutes to walk to the stop
};

// Read the JSON list. Entries missing a valid route, name, color or stop are
// skipped; walk is clamped to 0..WALK_MAX_MIN and long names are cut short.
// Returns how many buses were read, or -1 if the JSON isn't a list.
static inline int parseBusList(const char* json, BusConfig* out, int maxOut) {
  JsonDocument doc;
  if (!json || deserializeJson(doc, json) || !doc.is<JsonArray>()) return -1;
  int n = 0;
  for (JsonObject o : doc.as<JsonArray>()) {
    if (n >= maxOut) break;
    BusConfig b;
    memset(&b, 0, sizeof b);
    long route = o["route"] | 0L;
    const char* name = o["name"] | "";
    if (route <= 0 || !name[0] || strlen(name) >= sizeof b.routeName) continue;
    if (!parseHexColor(o["color"] | "", &b.color)) continue;
    if (!parseStopKey(o["stop"] | "", &b.stopId, b.dir)) continue;
    b.route = (uint32_t)route;
    strcpy(b.routeName, name);
    live_copy(b.stopName, o["stopName"] | "", sizeof b.stopName);
    long walk = o["walk"] | 4L;
    b.walk = (uint8_t)(walk < 0 ? 0 : walk > WALK_MAX_MIN ? WALK_MAX_MIN : walk);
    out[n++] = b;
  }
  return n;
}

// Write the list back as JSON (the same format parseBusList reads).
static inline void busListJson(const BusConfig* b, int n, JsonDocument& doc) {
  JsonArray a = doc.to<JsonArray>();
  for (int i = 0; i < n; i++) {
    JsonObject o = a.add<JsonObject>();
    char color[8], stop[24];
    snprintf(color, sizeof color, "%06lX", (unsigned long)(b[i].color & 0xFFFFFF));
    snprintf(stop, sizeof stop, "%lu:%s", (unsigned long)b[i].stopId, b[i].dir);
    o["route"] = b[i].route;
    o["name"] = b[i].routeName;
    o["color"] = color;
    o["stop"] = stop;
    o["stopName"] = b[i].stopName;
    o["walk"] = b[i].walk;
  }
}

// Which bus is on screen, and since when. Each bus stays for its own page time
// (one pass of its ticker), then the next one comes on. With one bus nothing
// switches, so `since` stays put and its ticker just keeps looping.
struct Rotation {
  int index;
  uint32_t since;
};

// Move on if the bus on screen has had pageMs. Returns true when it switched.
static inline bool rotationStep(Rotation* r, uint32_t ms, int count, uint32_t pageMs) {
  if (count <= 1) { r->index = 0; return false; }
  if (r->index >= count) { r->index = 0; r->since = ms; return true; }   // list got shorter
  if (pageMs < 1000) pageMs = 1000;
  if (ms - r->since < pageMs) return false;
  r->index = (r->index + 1) % count;
  r->since = ms;
  return true;
}

// The distinct stops in the list, in order of first appearance. Buses at the
// same stop share one request: PVTA returns every route at a stop at once.
static inline int uniqueStops(const BusConfig* b, int n, uint32_t* out) {
  int k = 0;
  for (int i = 0; i < n; i++) {
    bool seen = false;
    for (int j = 0; j < k; j++) seen |= out[j] == b[i].stopId;
    if (!seen) out[k++] = b[i].stopId;
  }
  return k;
}

// One round of requests: every stop back to back, so all buses get fresh
// times together, plus at most one badge refresh (badges are saved with the
// settings, so they can wait). routeBus is the bus whose badge to refresh, or -1.
struct FetchRound {
  int stopCount;
  int routeBus;
  int requests;
};

static inline FetchRound planRound(int stopCount, const bool* needRoute, int busCount) {
  FetchRound r;
  r.stopCount = stopCount > 0 ? stopCount : 0;
  r.routeBus = -1;
  for (int i = 0; i < busCount && r.routeBus < 0; i++) if (needRoute[i]) r.routeBus = i;
  r.requests = r.stopCount + (r.routeBus >= 0 ? 1 : 0);
  return r;
}

// How long to wait after a round before the next one, so the average stays at
// one request per perRequestMs: 4 stops wait 4 x 30 s = 2 minutes.
static inline uint32_t roundWaitMs(int requests, uint32_t perRequestMs) {
  return (uint32_t)(requests > 1 ? requests : 1) * perRequestMs;
}
