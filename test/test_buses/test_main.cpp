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

void test_every_other_setting() {
  BusConfig a[MAX_BUSES], b[MAX_BUSES];
  const char* json = R"([{"route":1,"name":"1","color":"000000","stop":"1:N","everyOther":true},
                         {"route":2,"name":"2","color":"000000","stop":"2:N"}])";
  TEST_ASSERT_EQUAL_INT(2, parseBusList(json, a, MAX_BUSES));
  TEST_ASSERT_TRUE(a[0].everyOther);
  TEST_ASSERT_FALSE(a[1].everyOther);   // off unless set (older saves)
  JsonDocument doc;
  busListJson(a, 2, doc);
  std::string out;
  serializeJson(doc, out);
  TEST_ASSERT_EQUAL_INT(2, parseBusList(out.c_str(), b, MAX_BUSES));
  TEST_ASSERT_TRUE(b[0].everyOther);
  TEST_ASSERT_FALSE(b[1].everyOther);
  TEST_ASSERT_EQUAL_INT(0, everyOtherBus(b, 2));
  TEST_ASSERT_EQUAL_INT(-1, everyOtherBus(b + 1, 1));
  // one bus at most: the first one marked
  const char* two = R"([{"route":1,"name":"1","color":"000000","stop":"1:N"},
                        {"route":2,"name":"2","color":"000000","stop":"2:N","everyOther":true},
                        {"route":3,"name":"3","color":"000000","stop":"3:N","everyOther":true}])";
  TEST_ASSERT_EQUAL_INT(3, parseBusList(two, a, MAX_BUSES));
  TEST_ASSERT_EQUAL_INT(1, everyOtherBus(a, 3));
  TEST_ASSERT_FALSE(a[2].everyOther);
}

// ------------------------------------------------------------------ rotation
void test_rotation() {
  Rotation r = {0, 0};
  TEST_ASSERT_FALSE(rotationStep(&r, 99999, 1, 5000));   // one bus: never switches
  TEST_ASSERT_EQUAL_INT(0, r.index);
  TEST_ASSERT_EQUAL_UINT32(0, r.since);                   // so its ticker keeps looping
  TEST_ASSERT_FALSE(rotationStep(&r, 4999, 3, 5000));
  TEST_ASSERT_TRUE(rotationStep(&r, 5000, 3, 5000));
  TEST_ASSERT_EQUAL_INT(1, r.index);
  TEST_ASSERT_EQUAL_UINT32(5000, r.since);
  TEST_ASSERT_TRUE(rotationStep(&r, 9000, 3, 4000));     // each bus has its own page time
  TEST_ASSERT_EQUAL_INT(2, r.index);
  TEST_ASSERT_TRUE(rotationStep(&r, 13000, 3, 4000));
  TEST_ASSERT_EQUAL_INT(0, r.index);                      // wraps around
  TEST_ASSERT_FALSE(rotationStep(&r, 13500, 3, 0));       // pages last at least 1 s
  TEST_ASSERT_TRUE(rotationStep(&r, 14000, 3, 0));
  r.index = 3;
  TEST_ASSERT_TRUE(rotationStep(&r, 14001, 2, 99999));   // list got shorter: start over
  TEST_ASSERT_EQUAL_INT(0, r.index);
  TEST_ASSERT_EQUAL_UINT32(14001, r.since);
}

void test_rotation_gives_each_bus_its_page_time() {
  // pages of 6, 9 and 12 s, stepped at render's pace (25 ms) for 5 minutes
  const uint32_t page[3] = {6000, 9000, 12000};
  Rotation r = {0, 0};
  uint32_t shown[3] = {0, 0, 0};
  for (uint32_t ms = 0; ms < 300000; ms += 25) {
    rotationStep(&r, ms, 3, page[r.index]);
    shown[r.index] += 25;
  }
  // a full round is 27 s; each bus gets its share of 300 s, give or take one page
  for (int i = 0; i < 3; i++) {
    uint32_t expect = 300000UL * page[i] / 27000;
    TEST_ASSERT_TRUE(shown[i] + page[i] >= expect && shown[i] <= expect + page[i]);
  }
}

// The screens shown, stepping one page at a time.
static std::string screens(int count, int everyOther, int pages, const bool* hide = nullptr, Rotation r = {0, 0, -1}) {
  std::string out;
  uint32_t ms = 0;
  rotationStep(&r, ms, count, 1000, hide, everyOther);   // settle (a hidden bus on screen moves at once)
  out += (char)('A' + r.index);
  for (int p = 1; p < pages; p++) {
    ms += 1000;
    rotationStep(&r, ms, count, 1000, hide, everyOther);
    out += (char)('A' + r.index);
  }
  return out;
}

void test_every_other_screen() {
  TEST_ASSERT_EQUAL_STRING("ABCDABCD", screens(4, -1, 8).c_str());
  TEST_ASSERT_EQUAL_STRING("ABACADABAC", screens(4, 0, 10).c_str());   // A between each of the others
  TEST_ASSERT_EQUAL_STRING("ACBCDCACBC", screens(4, 2, 10).c_str());   // C, wherever it is in the list
  TEST_ASSERT_EQUAL_STRING("ABABAB", screens(2, 1, 6).c_str());        // two buses: same as usual
  TEST_ASSERT_EQUAL_STRING("AAAA", screens(1, 0, 4).c_str());
  TEST_ASSERT_EQUAL_STRING("ABCAB", screens(3, 7, 5).c_str());         // out of range: none
}

void test_every_other_screen_with_hidden_buses() {
  bool hideB[4] = {false, true, false, false};
  TEST_ASSERT_EQUAL_STRING("ACADACAD", screens(4, 0, 8, hideB).c_str());
  bool hideA[4] = {true, false, false, false};   // the every-other bus itself has no bus
  TEST_ASSERT_EQUAL_STRING("BCDBCD", screens(4, 0, 6, hideA).c_str());
  bool onlyA[3] = {false, true, true};           // nothing else to show: A stays, ticker looping
  Rotation r = {0, 0, -1};
  TEST_ASSERT_FALSE(rotationStep(&r, 5000, 3, 1000, onlyA, 0));
  TEST_ASSERT_EQUAL_INT(0, r.index);
  TEST_ASSERT_EQUAL_UINT32(0, r.since);
}

void test_rotation_skips_hidden_buses() {
  Rotation r = {0, 0};
  bool hide[3] = {false, true, false};
  TEST_ASSERT_FALSE(rotationStep(&r, 4999, 3, 5000, hide));
  TEST_ASSERT_TRUE(rotationStep(&r, 5000, 3, 5000, hide));
  TEST_ASSERT_EQUAL_INT(2, r.index);                     // 1 skipped
  TEST_ASSERT_TRUE(rotationStep(&r, 10000, 3, 5000, hide));
  TEST_ASSERT_EQUAL_INT(0, r.index);
}

void test_rotation_replaces_a_bus_hidden_on_screen() {
  Rotation r = {1, 1000};
  bool hide[3] = {false, true, false};
  TEST_ASSERT_TRUE(rotationStep(&r, 1200, 3, 5000, hide));   // at once, not after its page
  TEST_ASSERT_EQUAL_INT(2, r.index);
  TEST_ASSERT_EQUAL_UINT32(1200, r.since);
  hide[2] = true;
  TEST_ASSERT_TRUE(rotationStep(&r, 1300, 3, 5000, hide));
  TEST_ASSERT_EQUAL_INT(0, r.index);                         // wraps around
}

void test_rotation_with_one_bus_left_shown() {
  Rotation r = {2, 0};
  bool hide[3] = {true, true, false};
  TEST_ASSERT_FALSE(rotationStep(&r, 5000, 3, 5000, hide));  // nothing to switch to
  TEST_ASSERT_FALSE(rotationStep(&r, 50000, 3, 5000, hide));
  TEST_ASSERT_EQUAL_INT(2, r.index);
  TEST_ASSERT_EQUAL_UINT32(0, r.since);                      // its ticker keeps looping
}

void test_rotation_shows_all_when_all_hidden() {
  Rotation r = {0, 0};
  bool hide[3] = {true, true, true};
  TEST_ASSERT_FALSE(rotationStep(&r, 4000, 3, 5000, hide));
  TEST_ASSERT_TRUE(rotationStep(&r, 5000, 3, 5000, hide));
  TEST_ASSERT_EQUAL_INT(1, r.index);
  r.index = 5;
  TEST_ASSERT_TRUE(rotationStep(&r, 6000, 2, 5000, hide));   // list got shorter
  TEST_ASSERT_EQUAL_INT(0, r.index);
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

void test_round_fetches_every_stop() {
  bool need[4] = {false, false, false, false};
  FetchRound r = planRound(3, need, 4);
  TEST_ASSERT_EQUAL_INT(3, r.stopCount);
  TEST_ASSERT_EQUAL_INT(-1, r.routeBus);
  TEST_ASSERT_EQUAL_INT(3, r.requests);
}

void test_round_adds_one_badge_at_most() {
  bool need[3] = {false, true, true};
  FetchRound r = planRound(2, need, 3);
  TEST_ASSERT_EQUAL_INT(2, r.stopCount);
  TEST_ASSERT_EQUAL_INT(1, r.routeBus);   // the first bus that needs one
  TEST_ASSERT_EQUAL_INT(3, r.requests);
  need[1] = false;
  TEST_ASSERT_EQUAL_INT(2, planRound(2, need, 3).routeBus);
}

void test_round_with_nothing_to_do() {
  bool need[1] = {false};
  TEST_ASSERT_EQUAL_INT(0, planRound(0, need, 0).requests);
  need[0] = true;   // a bus whose stop is unknown can still refresh its badge
  FetchRound r = planRound(0, need, 1);
  TEST_ASSERT_EQUAL_INT(1, r.requests);
  TEST_ASSERT_EQUAL_INT(0, r.routeBus);
}

void test_round_wait_keeps_average_rate() {
  TEST_ASSERT_EQUAL_UINT32(30000, roundWaitMs(0, 30000));
  TEST_ASSERT_EQUAL_UINT32(30000, roundWaitMs(1, 30000));
  TEST_ASSERT_EQUAL_UINT32(120000, roundWaitMs(4, 30000));
}

// Worst case freshness: 4 buses at 4 different stops, all badges due for a
// refresh. No stop may wait longer than LIVE_MAX_AGE_S (180 s) between updates,
// and every badge still gets refreshed.
void test_worst_case_staleness_under_three_minutes() {
  bool need[4] = {true, true, true, true};
  uint32_t worst = 0;
  int routes = 0;
  for (int round = 0; round < 10; round++) {
    FetchRound r = planRound(4, need, 4);
    if (r.routeBus >= 0) { need[r.routeBus] = false; routes++; }
    uint32_t w = roundWaitMs(r.requests, 30000);
    if (w > worst) worst = w;
  }
  TEST_ASSERT_TRUE_MESSAGE(worst <= 180000, "a stop went more than 3 minutes without an update");
  TEST_ASSERT_EQUAL_UINT32(150000, worst);   // 4 stops + 1 badge
  TEST_ASSERT_EQUAL_INT(4, routes);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_parse_valid_list);
  RUN_TEST(test_parse_empty_and_invalid_json);
  RUN_TEST(test_parse_skips_bad_entries);
  RUN_TEST(test_parse_clamps_and_truncates);
  RUN_TEST(test_parse_default_walk_and_max);
  RUN_TEST(test_json_round_trip);
  RUN_TEST(test_every_other_setting);
  RUN_TEST(test_rotation);
  RUN_TEST(test_rotation_gives_each_bus_its_page_time);
  RUN_TEST(test_every_other_screen);
  RUN_TEST(test_every_other_screen_with_hidden_buses);
  RUN_TEST(test_rotation_skips_hidden_buses);
  RUN_TEST(test_rotation_replaces_a_bus_hidden_on_screen);
  RUN_TEST(test_rotation_with_one_bus_left_shown);
  RUN_TEST(test_rotation_shows_all_when_all_hidden);
  RUN_TEST(test_unique_stops);
  RUN_TEST(test_round_fetches_every_stop);
  RUN_TEST(test_round_adds_one_badge_at_most);
  RUN_TEST(test_round_with_nothing_to_do);
  RUN_TEST(test_round_wait_keeps_average_rate);
  RUN_TEST(test_worst_case_staleness_under_three_minutes);
  return UNITY_END();
}
