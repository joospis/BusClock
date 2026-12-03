// Tests for buses.h: the saved bus list, rotation, and fetch scheduling.
#include <unity.h>
#include <string>
#include "buses.h"

void setUp() {}
void tearDown() {}

static const char* TWO = R"([
  {"route":30030,"name":"30","color":"FBB033","stop":"34:S","stopName":"Puffton Village Apts toward Old Belchertown Road","walk":4},
  {"route":10043,"name":"B43","color":"00467e","stop":"82:E","stopName":"Fearing Street (S) toward Hampshire Mall","walk":9}
])";

// ------------------------------------------------------------------ parsing
void test_parse_valid_list() {
  BusConfig b[MAX_BUSES];
  TEST_ASSERT_EQUAL_INT(2, parseBusList(TWO, b, MAX_BUSES));
  TEST_ASSERT_EQUAL_UINT32(30030, b[0].route);
  TEST_ASSERT_EQUAL_STRING("30", b[0].routeName);
  TEST_ASSERT_EQUAL_HEX32(0xFBB033, b[0].color);
  TEST_ASSERT_EQUAL_UINT32(34, b[0].stopId);
  TEST_ASSERT_EQUAL_STRING("S", b[0].dir);
  TEST_ASSERT_EQUAL_STRING("Puffton Village Apts toward Old Belchertown Road", b[0].stopName);
  TEST_ASSERT_EQUAL_UINT8(4, b[0].walk);
  TEST_ASSERT_EQUAL_STRING("B43", b[1].routeName);
  TEST_ASSERT_EQUAL_HEX32(0x00467E, b[1].color);
  TEST_ASSERT_EQUAL_STRING("E", b[1].dir);
  TEST_ASSERT_EQUAL_UINT8(9, b[1].walk);
}

void test_parse_empty_and_invalid_json() {
  BusConfig b[MAX_BUSES];
  TEST_ASSERT_EQUAL_INT(0, parseBusList("[]", b, MAX_BUSES));       // user removed every bus
  TEST_ASSERT_EQUAL_INT(-1, parseBusList("", b, MAX_BUSES));
  TEST_ASSERT_EQUAL_INT(-1, parseBusList(nullptr, b, MAX_BUSES));
  TEST_ASSERT_EQUAL_INT(-1, parseBusList("{\"route\":1}", b, MAX_BUSES));   // not a list
  TEST_ASSERT_EQUAL_INT(-1, parseBusList("[{", b, MAX_BUSES));
}

void test_parse_skips_bad_entries() {
  BusConfig b[MAX_BUSES];
  const char* json = R"([
    {"route":0,"name":"30","color":"FBB033","stop":"34:S"},
    {"route":30030,"name":"","color":"FBB033","stop":"34:S"},
    {"route":30030,"name":"TOOLONGX","color":"FBB033","stop":"34:S"},
    {"route":30030,"name":"30","color":"orange","stop":"34:S"},
    {"route":30030,"name":"30","color":"FBB033","stop":"34"},
    {"route":30030,"name":"30","color":"FBB033"},
    {"route":30034,"name":"34","color":"00467E","stop":"40:UP"}
  ])";
  TEST_ASSERT_EQUAL_INT(1, parseBusList(json, b, MAX_BUSES));
  TEST_ASSERT_EQUAL_STRING("34", b[0].routeName);
  TEST_ASSERT_EQUAL_STRING("UP", b[0].dir);
}

void test_parse_clamps_and_truncates() {
  BusConfig b[MAX_BUSES];
  std::string longName(200, 'x');
  std::string json = R"([{"route":1,"name":"1","color":"000000","stop":"5:N","walk":99,"stopName":")" + longName +
                     R"("},{"route":1,"name":"1","color":"000000","stop":"5:1","walk":-3}])";
  TEST_ASSERT_EQUAL_INT(2, parseBusList(json.c_str(), b, MAX_BUSES));
  TEST_ASSERT_EQUAL_UINT8(WALK_MAX_MIN, b[0].walk);
  TEST_ASSERT_EQUAL_size_t(STOP_NAME_LEN - 1, strlen(b[0].stopName));
  TEST_ASSERT_EQUAL_UINT8(0, b[1].walk);
  TEST_ASSERT_EQUAL_STRING("S", b[1].dir);             // old "5:1" key style
  TEST_ASSERT_EQUAL_STRING("", b[1].stopName);         // optional
}

void test_parse_default_walk_and_max() {
  BusConfig b[MAX_BUSES];
  const char* five = R"([
    {"route":1,"name":"1","color":"000000","stop":"1:N"},{"route":2,"name":"2","color":"000000","stop":"2:N"},
    {"route":3,"name":"3","color":"000000","stop":"3:N"},{"route":4,"name":"4","color":"000000","stop":"4:N"},
    {"route":5,"name":"5","color":"000000","stop":"5:N"}])";
  TEST_ASSERT_EQUAL_INT(MAX_BUSES, parseBusList(five, b, MAX_BUSES));
  TEST_ASSERT_EQUAL_UINT8(4, b[0].walk);                // default when missing
  TEST_ASSERT_EQUAL_UINT32(4, b[3].route);
}

void test_json_round_trip() {
  BusConfig a[MAX_BUSES], b[MAX_BUSES];
  int n = parseBusList(TWO, a, MAX_BUSES);
  JsonDocument doc;
  busListJson(a, n, doc);
  std::string out;
  serializeJson(doc, out);
  TEST_ASSERT_TRUE(out.find("\"color\":\"00467E\"") != std::string::npos);
  TEST_ASSERT_TRUE(out.find("\"stop\":\"82:E\"") != std::string::npos);
  TEST_ASSERT_EQUAL_INT(n, parseBusList(out.c_str(), b, MAX_BUSES));
  TEST_ASSERT_EQUAL_MEMORY(a, b, sizeof(BusConfig) * n);
}

// ------------------------------------------------------------------ rotation
void test_rotation() {
  TEST_ASSERT_EQUAL_INT(0, rotationIndex(123456, 0, 5));
  TEST_ASSERT_EQUAL_INT(0, rotationIndex(123456, 1, 5));   // one bus: never rotates
  TEST_ASSERT_EQUAL_INT(0, rotationIndex(0, 3, 5));
  TEST_ASSERT_EQUAL_INT(0, rotationIndex(4999, 3, 5));
  TEST_ASSERT_EQUAL_INT(1, rotationIndex(5000, 3, 5));
  TEST_ASSERT_EQUAL_INT(2, rotationIndex(10000, 3, 5));
  TEST_ASSERT_EQUAL_INT(0, rotationIndex(15000, 3, 5));    // wraps around
  TEST_ASSERT_EQUAL_INT(1, rotationIndex(3000, 2, 3));
  TEST_ASSERT_EQUAL_INT(1, rotationIndex(5000, 2, 0));     // a 0 s setting counts as 1 s (no divide by zero)
}

void test_rotation_gives_each_bus_equal_time() {
  int seen[4] = {0};
  for (uint32_t ms = 0; ms < 120000; ms += 500) seen[rotationIndex(ms, 4, 7)]++;   // 2 minutes at render()'s pace
  // 120 s / 7 s slots: every bus gets 4 or 5 slots of 14 samples
  for (int i = 0; i < 4; i++) TEST_ASSERT_TRUE(seen[i] >= 4 * 14 && seen[i] <= 5 * 14);
}

// ------------------------------------------------------------------ fetching
static BusConfig bus(uint32_t route, uint32_t stop) {
  BusConfig b;
  memset(&b, 0, sizeof b);
  b.route = route; b.stopId = stop; strcpy(b.dir, "S");
  return b;
}

void test_unique_stops() {
  BusConfig b[4] = {bus(30030, 34), bus(30031, 34), bus(30030, 71), bus(10043, 34)};
  uint32_t s[4];
  TEST_ASSERT_EQUAL_INT(2, uniqueStops(b, 4, s));   // routes 30, 31 and B43 at stop 34 share a request
  TEST_ASSERT_EQUAL_UINT32(34, s[0]);
  TEST_ASSERT_EQUAL_UINT32(71, s[1]);
  TEST_ASSERT_EQUAL_INT(0, uniqueStops(b, 0, s));
}

void test_plan_takes_stops_in_turn() {
  bool need[4] = {false, false, false, false};
  int turn = 0, since = 0;
  int order[6];
  for (int i = 0; i < 6; i++) {
    FetchPlan p = planFetch(3, need, 4, &turn, &since);
    TEST_ASSERT_EQUAL_INT(FetchPlan::DEPARTURES, p.kind);
    order[i] = p.index;
  }
  int expect[6] = {0, 1, 2, 0, 1, 2};
  TEST_ASSERT_EQUAL_INT_ARRAY(expect, order, 6);
}

void test_plan_refreshes_badges_after_each_full_round() {
  bool need[3] = {true, false, true};
  int turn = 0, since = 0;
  // departures for both stops first, so the panel has data as soon as possible
  FetchPlan p = planFetch(2, need, 3, &turn, &since);
  TEST_ASSERT_EQUAL_INT(FetchPlan::DEPARTURES, p.kind); TEST_ASSERT_EQUAL_INT(0, p.index);
  p = planFetch(2, need, 3, &turn, &since);
  TEST_ASSERT_EQUAL_INT(FetchPlan::DEPARTURES, p.kind); TEST_ASSERT_EQUAL_INT(1, p.index);
  p = planFetch(2, need, 3, &turn, &since);
  TEST_ASSERT_EQUAL_INT(FetchPlan::ROUTE, p.kind); TEST_ASSERT_EQUAL_INT(0, p.index);
  need[0] = false;
  p = planFetch(2, need, 3, &turn, &since);
  TEST_ASSERT_EQUAL_INT(FetchPlan::DEPARTURES, p.kind); TEST_ASSERT_EQUAL_INT(0, p.index);
  p = planFetch(2, need, 3, &turn, &since);
  TEST_ASSERT_EQUAL_INT(FetchPlan::DEPARTURES, p.kind); TEST_ASSERT_EQUAL_INT(1, p.index);
  p = planFetch(2, need, 3, &turn, &since);
  TEST_ASSERT_EQUAL_INT(FetchPlan::ROUTE, p.kind); TEST_ASSERT_EQUAL_INT(2, p.index);
  need[2] = false;
  p = planFetch(2, need, 3, &turn, &since);
  TEST_ASSERT_EQUAL_INT(FetchPlan::DEPARTURES, p.kind); TEST_ASSERT_EQUAL_INT(0, p.index);
}

void test_plan_with_nothing_to_do() {
  bool need[1] = {false};
  int turn = 0, since = 0;
  TEST_ASSERT_EQUAL_INT(FetchPlan::NONE, planFetch(0, need, 0, &turn, &since).kind);
  need[0] = true;   // a bus whose stop is unknown can still refresh its badge
  TEST_ASSERT_EQUAL_INT(FetchPlan::ROUTE, planFetch(0, need, 1, &turn, &since).kind);
}

void test_plan_survives_shrinking_list() {
  bool need[4] = {false, false, false, false};
  int turn = 3, since = 0;   // was on the 4th stop, then buses were removed
  FetchPlan p = planFetch(2, need, 2, &turn, &since);
  TEST_ASSERT_EQUAL_INT(FetchPlan::DEPARTURES, p.kind);
  TEST_ASSERT_TRUE(p.index >= 0 && p.index < 2);
}

// Worst case freshness: 4 buses at 4 different stops, all badges due for a
// refresh. No stop may wait longer than LIVE_MAX_AGE_S (180 s) between updates.
void test_worst_case_staleness_under_three_minutes() {
  bool need[4] = {true, true, true, true};
  int turn = 0, since = 0;
  int lastSeen[4] = {-1, -1, -1, -1};
  int worst = 0, routes = 0;
  for (int slot = 0; slot < 40; slot++) {
    FetchPlan p = planFetch(4, need, 4, &turn, &since);
    if (p.kind == FetchPlan::ROUTE) { need[p.index] = false; routes++; continue; }
    if (lastSeen[p.index] >= 0 && (slot - lastSeen[p.index]) * 30 > worst) worst = (slot - lastSeen[p.index]) * 30;
    lastSeen[p.index] = slot;
  }
  TEST_ASSERT_TRUE_MESSAGE(worst <= 180, "a stop went more than 3 minutes without an update");
  TEST_ASSERT_EQUAL_INT(150, worst);   // 4 stops + 1 badge refresh = 5 slots
  TEST_ASSERT_EQUAL_INT(4, routes);    // and every badge still got refreshed
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_parse_valid_list);
  RUN_TEST(test_parse_empty_and_invalid_json);
  RUN_TEST(test_parse_skips_bad_entries);
  RUN_TEST(test_parse_clamps_and_truncates);
  RUN_TEST(test_parse_default_walk_and_max);
  RUN_TEST(test_json_round_trip);
  RUN_TEST(test_rotation);
  RUN_TEST(test_rotation_gives_each_bus_equal_time);
  RUN_TEST(test_unique_stops);
  RUN_TEST(test_plan_takes_stops_in_turn);
  RUN_TEST(test_plan_refreshes_badges_after_each_full_round);
  RUN_TEST(test_plan_with_nothing_to_do);
  RUN_TEST(test_plan_survives_shrinking_list);
  RUN_TEST(test_worst_case_staleness_under_three_minutes);
  return UNITY_END();
}
