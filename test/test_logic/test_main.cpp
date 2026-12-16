// Tests for logic.h: stop keys and the night-brightness window.
#include <unity.h>
#include "logic.h"

void setUp() {}
void tearDown() {}

void test_stop_key_new_format() {
  uint32_t id = 0; char dir[DIR_LEN] = "";
  TEST_ASSERT_TRUE(parseStopKey("34:S", &id, dir));
  TEST_ASSERT_EQUAL_UINT32(34, id); TEST_ASSERT_EQUAL_STRING("S", dir);
  TEST_ASSERT_TRUE(parseStopKey("8002:N", &id, dir));
  TEST_ASSERT_EQUAL_UINT32(8002, id); TEST_ASSERT_EQUAL_STRING("N", dir);
}

void test_stop_key_other_directions() {   // E/W routes, campus shuttles, loops
  uint32_t id = 0; char dir[DIR_LEN] = "";
  TEST_ASSERT_TRUE(parseStopKey("9009:E", &id, dir));  TEST_ASSERT_EQUAL_STRING("E", dir);
  TEST_ASSERT_TRUE(parseStopKey("40:UP", &id, dir));   TEST_ASSERT_EQUAL_STRING("UP", dir);
  TEST_ASSERT_TRUE(parseStopKey("41:DWN", &id, dir));  TEST_ASSERT_EQUAL_STRING("DWN", dir);
  TEST_ASSERT_TRUE(parseStopKey("7:CCW", &id, dir));   TEST_ASSERT_EQUAL_STRING("CCW", dir);
  TEST_ASSERT_TRUE(parseStopKey("7:ABCD", &id, dir));  TEST_ASSERT_EQUAL_STRING("ABCD", dir);  // 4 fit
}

void test_stop_key_old_gtfs_directions() {
  uint32_t id = 0; char dir[DIR_LEN] = "";
  TEST_ASSERT_TRUE(parseStopKey("34:1", &id, dir));
  TEST_ASSERT_EQUAL_STRING("S", dir);
  TEST_ASSERT_TRUE(parseStopKey("104:0", &id, dir));
  TEST_ASSERT_EQUAL_UINT32(104, id); TEST_ASSERT_EQUAL_STRING("N", dir);
}

void test_stop_key_rejects_bad_input() {
  uint32_t id = 7; char dir[DIR_LEN] = "X";
  const char* bad[] = {nullptr, "", "34", "34:", ":S", "0:S", "34:s", "34:Up", "34:ABCDE", "34S",
                       "abc:S", "34:2", "34:10", "34:S ", "34:S-"};
  for (const char* k : bad) TEST_ASSERT_FALSE_MESSAGE(parseStopKey(k, &id, dir), k ? k : "null");
  TEST_ASSERT_EQUAL_UINT32(7, id);     // outputs untouched on failure
  TEST_ASSERT_EQUAL_STRING("X", dir);
}

void test_direction_matching() {
  TEST_ASSERT_TRUE(dirMatches("S", "S"));
  TEST_ASSERT_TRUE(dirMatches("UP", "UP"));
  TEST_ASSERT_TRUE(dirMatches("U", "UP"));       // one-letter code for a longer direction
  TEST_ASSERT_TRUE(dirMatches("D", "DWN"));
  TEST_ASSERT_FALSE(dirMatches("N", "S"));
  TEST_ASSERT_FALSE(dirMatches("E", "W"));
  TEST_ASSERT_FALSE(dirMatches("UP", "U"));      // only the departure's code may be short
  TEST_ASSERT_FALSE(dirMatches("CW", "CCW"));
  TEST_ASSERT_FALSE(dirMatches("", "S"));
  TEST_ASSERT_FALSE(dirMatches("S", ""));
  TEST_ASSERT_FALSE(dirMatches(nullptr, "S"));
}

void test_hex_colors() {
  uint32_t c = 1;
  TEST_ASSERT_TRUE(parseHexColor("FBB033", &c));  TEST_ASSERT_EQUAL_HEX32(0xFBB033, c);
  TEST_ASSERT_TRUE(parseHexColor("#00467e", &c)); TEST_ASSERT_EQUAL_HEX32(0x00467E, c);
  TEST_ASSERT_TRUE(parseHexColor("000000", &c));  TEST_ASSERT_EQUAL_HEX32(0, c);
  c = 7;
  const char* bad[] = {nullptr, "", "#", "FBB03", "FBB0333", "GBB033", "FB B033", "0xFBB0"};
  for (const char* s : bad) TEST_ASSERT_FALSE_MESSAGE(parseHexColor(s, &c), s ? s : "null");
  TEST_ASSERT_EQUAL_HEX32(7, c);   // untouched on failure
}

void test_night_wrapping_midnight() {  // 23:00 - 07:00
  TEST_ASSERT_TRUE(isNight(23, 23, 7));
  TEST_ASSERT_TRUE(isNight(0, 23, 7));
  TEST_ASSERT_TRUE(isNight(6, 23, 7));
  TEST_ASSERT_FALSE(isNight(7, 23, 7));
  TEST_ASSERT_FALSE(isNight(12, 23, 7));
  TEST_ASSERT_FALSE(isNight(22, 23, 7));
}

void test_night_same_day() {  // 01:00 - 05:00
  TEST_ASSERT_FALSE(isNight(0, 1, 5));
  TEST_ASSERT_TRUE(isNight(1, 1, 5));
  TEST_ASSERT_TRUE(isNight(4, 1, 5));
  TEST_ASSERT_FALSE(isNight(5, 1, 5));
}

void test_night_disabled_when_equal() {
  for (int h = 0; h < 24; h++) TEST_ASSERT_FALSE(isNight(h, 6, 6));
}

void test_dim_at_boot() {
  TEST_ASSERT_TRUE(dimAtBoot(true, false, false));    // brownout at a trusted brightness
  TEST_ASSERT_TRUE(dimAtBoot(true, false, true));
  TEST_ASSERT_TRUE(dimAtBoot(false, false, true));    // got stuck during the trial, then replugged
  TEST_ASSERT_FALSE(dimAtBoot(false, false, false));  // ordinary power-up
  TEST_ASSERT_FALSE(dimAtBoot(false, true, true));    // restarted itself after a settings change
}

// ------------------------------------------------------------------ chooseScreen
// Connected, clock set, setup network closed: the normal state.
void test_sleep_window() {  // 1 AM - 6 AM
  TEST_ASSERT_FALSE(isAsleep(true, 0, 1, 6));
  TEST_ASSERT_TRUE(isAsleep(true, 1, 1, 6));
  TEST_ASSERT_TRUE(isAsleep(true, 5, 1, 6));
  TEST_ASSERT_FALSE(isAsleep(true, 6, 1, 6));
  TEST_ASSERT_FALSE(isAsleep(false, 3, 1, 6));   // turned off
  TEST_ASSERT_FALSE(isAsleep(true, 3, 4, 4));    // start == end: never
  TEST_ASSERT_TRUE(isAsleep(true, 23, 22, 7));   // wraps midnight
  TEST_ASSERT_TRUE(isAsleep(true, 2, 22, 7));
}

void test_sleep_fetches_again_before_waking() {  // 1 AM - 6 AM
  TEST_ASSERT_TRUE(sleepFetchAllowed(true, 0 * 60 + 59, 1, 6));    // awake
  TEST_ASSERT_FALSE(sleepFetchAllowed(true, 1 * 60, 1, 6));        // asleep
  TEST_ASSERT_FALSE(sleepFetchAllowed(true, 5 * 60 + 56, 1, 6));
  TEST_ASSERT_TRUE(sleepFetchAllowed(true, 5 * 60 + 57, 1, 6));    // 3 min before waking
  TEST_ASSERT_TRUE(sleepFetchAllowed(false, 3 * 60, 1, 6));
  TEST_ASSERT_FALSE(sleepFetchAllowed(true, 23 * 60 + 58, 22, 7)); // wrapping: still asleep
  TEST_ASSERT_TRUE(sleepFetchAllowed(true, 6 * 60 + 58, 22, 7));
}

void test_sleep_screen() {
  ScreenInput s = {false, false, true, false, true, true, 0, 0, true};
  TEST_ASSERT_EQUAL_INT(SCREEN_SLEEP, chooseScreen(s));
  s.connected = false; s.offlineMs = 60000;     // dark even while Wi-Fi is down
  TEST_ASSERT_EQUAL_INT(SCREEN_SLEEP, chooseScreen(s));
  s.apActive = true; s.forceSetup = true;       // but setup always shows
  TEST_ASSERT_EQUAL_INT(SCREEN_SETUP, chooseScreen(s));
}

static ScreenInput normal() {
  ScreenInput s = {false, false, true, false, true, true, 0, 0};
  return s;
}

void test_screen_normal() {
  TEST_ASSERT_EQUAL_INT(SCREEN_MAIN, chooseScreen(normal()));
}

void test_screen_setup_only_when_needed() {
  ScreenInput s = normal();
  s.apActive = true; s.connected = false; s.offlineMs = 20 * 60 * 1000;  // outage reopened setup
  s.ms = 1000;                                                           // main phase
  TEST_ASSERT_EQUAL_INT(SCREEN_MAIN, chooseScreen(s));                   // countdown stays up
  s.setupClient = true;
  TEST_ASSERT_EQUAL_INT(SCREEN_SETUP, chooseScreen(s));                  // a phone joined setup
  s.setupClient = false; s.forceSetup = true;
  TEST_ASSERT_EQUAL_INT(SCREEN_SETUP, chooseScreen(s));                  // BOOT held
  ScreenInput fresh = {true, false, false, false, false, false, 0, 0};   // first boot
  TEST_ASSERT_EQUAL_INT(SCREEN_SETUP, chooseScreen(fresh));
}

void test_screen_clock_not_set() {
  ScreenInput s = normal();
  s.timeValid = false;
  TEST_ASSERT_EQUAL_INT(SCREEN_SETTING_CLOCK, chooseScreen(s));
  s.connected = false;
  TEST_ASSERT_EQUAL_INT(SCREEN_WIFI_OFFLINE, chooseScreen(s));          // nothing to count down
}

void test_screen_flashes_when_wifi_down() {
  ScreenInput s = normal();
  s.connected = false;
  s.offlineMs = OFFLINE_FLASH_GRACE_MS;
  int mainCount = 0, offCount = 0;
  for (uint32_t ms = 100000; ms < 100000 + 60000; ms += 500) {   // one minute, sampled like render()
    s.ms = ms;
    ScreenKind k = chooseScreen(s);
    TEST_ASSERT_TRUE(k == SCREEN_MAIN || k == SCREEN_WIFI_OFFLINE);
    (k == SCREEN_MAIN ? mainCount : offCount)++;
  }
  TEST_ASSERT_EQUAL_INT(80, mainCount);   // 4 s of every 6 s
  TEST_ASSERT_EQUAL_INT(40, offCount);    // 2 s of every 6 s
  s.ms = 4000;  TEST_ASSERT_EQUAL_INT(SCREEN_WIFI_OFFLINE, chooseScreen(s));
  s.ms = 5999;  TEST_ASSERT_EQUAL_INT(SCREEN_WIFI_OFFLINE, chooseScreen(s));
  s.ms = 6000;  TEST_ASSERT_EQUAL_INT(SCREEN_MAIN, chooseScreen(s));
}

void test_screen_no_flash_during_short_blip() {
  ScreenInput s = normal();
  s.connected = false;
  s.offlineMs = OFFLINE_FLASH_GRACE_MS - 1;
  for (uint32_t ms = 0; ms < 12000; ms += 500) { s.ms = ms; TEST_ASSERT_EQUAL_INT(SCREEN_MAIN, chooseScreen(s)); }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_stop_key_new_format);
  RUN_TEST(test_stop_key_other_directions);
  RUN_TEST(test_stop_key_old_gtfs_directions);
  RUN_TEST(test_direction_matching);
  RUN_TEST(test_stop_key_rejects_bad_input);
  RUN_TEST(test_hex_colors);
  RUN_TEST(test_night_wrapping_midnight);
  RUN_TEST(test_night_same_day);
  RUN_TEST(test_night_disabled_when_equal);
  RUN_TEST(test_dim_at_boot);
  RUN_TEST(test_sleep_window);
  RUN_TEST(test_sleep_fetches_again_before_waking);
  RUN_TEST(test_sleep_screen);
  RUN_TEST(test_screen_normal);
  RUN_TEST(test_screen_setup_only_when_needed);
  RUN_TEST(test_screen_clock_not_set);
  RUN_TEST(test_screen_flashes_when_wifi_down);
  RUN_TEST(test_screen_no_flash_during_short_blip);
  return UNITY_END();
}
