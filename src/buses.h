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

// Which bus the panel shows at time ms: each gets `seconds` in turn.
static inline int rotationIndex(uint32_t ms, int count, int seconds) {
  if (count <= 1) return 0;
  if (seconds < 1) seconds = 1;
  return (int)((ms / ((uint32_t)seconds * 1000UL)) % (uint32_t)count);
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

// What to fetch in the next 30 s slot.
struct FetchPlan {
  enum { NONE, DEPARTURES, ROUTE } kind;
  int index;   // DEPARTURES: which unique stop; ROUTE: which bus
};

// Departures take turns stop by stop. A badge refresh only gets a slot after
// every stop has had its turn, so with up to MAX_BUSES stops no stop waits more
// than MAX_BUSES + 1 slots (2.5 minutes) between updates. *turn and
// *depsSinceRoute carry the state from one call to the next (start both at 0).
static inline FetchPlan planFetch(int stopCount, const bool* needRoute, int busCount,
                                  int* turn, int* depsSinceRoute) {
  int need = -1;
  for (int i = 0; i < busCount && need < 0; i++) if (needRoute[i]) need = i;
  FetchPlan p;
  if (need >= 0 && *depsSinceRoute >= stopCount) {
    p.kind = FetchPlan::ROUTE; p.index = need;
    *depsSinceRoute = 0;
    return p;
  }
  if (stopCount > 0) {
    p.kind = FetchPlan::DEPARTURES;
    p.index = *turn % stopCount;
    *turn = (*turn + 1) % stopCount;
    (*depsSinceRoute)++;
    return p;
  }
  p.kind = FetchPlan::NONE; p.index = -1;
  return p;
}
