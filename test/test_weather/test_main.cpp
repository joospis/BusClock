// Tests for weather.h: the Open-Meteo request, its response, and which icon shows.
#include <unity.h>
#include <string>
#include "weather.h"

void setUp() {}
void tearDown() {}

// Shaped like an api.open-meteo.com response for the default location (snow at night).
static const char* RESPONSE = R"({"latitude":42.40394,"longitude":-72.53043,"generationtime_ms":0.03,
  "utc_offset_seconds":0,"timezone":"GMT","timezone_abbreviation":"GMT","elevation":64.0,
  "current_units":{"time":"iso8601","interval":"seconds","temperature_2m":"°C","weather_code":"wmo code","is_day":""},
  "current":{"time":"2026-12-10T19:15","interval":900,"temperature_2m":-3.4,"weather_code":71,"is_day":0}})";

static bool parse(const char* json, Weather* w) {
  JsonDocument filter, doc;
  wx_buildFilter(filter);
  if (deserializeJson(doc, json, DeserializationOption::Filter(filter))) return false;
  return wx_extract(doc, w);
}

void test_url() {
  char url[200];
  wx_url(url, sizeof url, 42.405875f, -72.532484f);
  TEST_ASSERT_EQUAL_STRING("https://api.open-meteo.com/v1/forecast?latitude=42.4059&longitude=-72.5325"
                           "&current=temperature_2m,weather_code,is_day", url);
}

void test_valid_location() {
  TEST_ASSERT_TRUE(wx_validLocation(WX_DEFAULT_LAT, WX_DEFAULT_LON));
  TEST_ASSERT_TRUE(wx_validLocation(-33.9f, 151.2f));
  TEST_ASSERT_FALSE(wx_validLocation(0, 0));        // what a blank form field parses to
  TEST_ASSERT_FALSE(wx_validLocation(91, 0));
  TEST_ASSERT_FALSE(wx_validLocation(42, -181));
}

void test_parse_response() {
  Weather w;
  TEST_ASSERT_TRUE(parse(RESPONSE, &w));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, -3.4f, w.tempC);
  TEST_ASSERT_EQUAL_INT(71, w.code);
  TEST_ASSERT_FALSE(w.day);
}

void test_parse_bad_responses() {
  Weather w;
  TEST_ASSERT_FALSE(parse("{}", &w));
  TEST_ASSERT_FALSE(parse(R"({"error":true,"reason":"Latitude must be in range of -90 to 90°."})", &w));
  TEST_ASSERT_FALSE(parse(R"({"current":{"temperature_2m":null,"weather_code":3}})", &w));
  TEST_ASSERT_FALSE(parse(R"({"current":{"temperature_2m":5.0}})", &w));
  TEST_ASSERT_TRUE(parse(R"({"current":{"temperature_2m":5,"weather_code":3}})", &w));   // no is_day: day
  TEST_ASSERT_TRUE(w.day);
}

void test_filter_keeps_document_small() {
  JsonDocument filter, doc;
  wx_buildFilter(filter);
  deserializeJson(doc, RESPONSE, DeserializationOption::Filter(filter));
  TEST_ASSERT_TRUE(doc["latitude"].isNull());
  TEST_ASSERT_TRUE(doc["current_units"].isNull());
  TEST_ASSERT_TRUE(doc["current"]["time"].isNull());
  TEST_ASSERT_EQUAL_size_t(3, doc["current"].size());
}

void test_degrees() {
  TEST_ASSERT_EQUAL_INT(-3, wx_degrees(-3.4f, true));
  TEST_ASSERT_EQUAL_INT(26, wx_degrees(-3.4f, false));    // 25.88 F
  TEST_ASSERT_EQUAL_INT(32, wx_degrees(0, false));
  TEST_ASSERT_EQUAL_INT(-40, wx_degrees(-40, false));
  TEST_ASSERT_EQUAL_INT(3, wx_degrees(2.5f, true));       // halves round away from zero
  TEST_ASSERT_EQUAL_INT(-3, wx_degrees(-2.5f, true));
  TEST_ASSERT_EQUAL_INT(100, wx_degrees(37.8f, false));
}

void test_icons() {
  TEST_ASSERT_EQUAL_UINT8(WX_CLEAR, wxIcon(0, true));
  TEST_ASSERT_EQUAL_UINT8(WX_CLEAR_NIGHT, wxIcon(1, false));
  TEST_ASSERT_EQUAL_UINT8(WX_PARTLY, wxIcon(2, true));
  TEST_ASSERT_EQUAL_UINT8(WX_PARTLY_NIGHT, wxIcon(2, false));
  TEST_ASSERT_EQUAL_UINT8(WX_CLOUDY, wxIcon(3, false));
  TEST_ASSERT_EQUAL_UINT8(WX_FOG, wxIcon(45, true));
  TEST_ASSERT_EQUAL_UINT8(WX_RAIN, wxIcon(53, true));     // drizzle
  TEST_ASSERT_EQUAL_UINT8(WX_RAIN, wxIcon(66, true));     // freezing rain
  TEST_ASSERT_EQUAL_UINT8(WX_RAIN, wxIcon(81, false));    // showers
  TEST_ASSERT_EQUAL_UINT8(WX_SNOW, wxIcon(71, false));
  TEST_ASSERT_EQUAL_UINT8(WX_SNOW, wxIcon(86, true));
  TEST_ASSERT_EQUAL_UINT8(WX_THUNDER, wxIcon(99, true));
  TEST_ASSERT_EQUAL_UINT8(WX_CLOUDY, wxIcon(42, true));   // unknown code: something neutral
  for (int c = -1; c < 120; c++) {
    uint8_t i = wxIcon(c, c % 2);
    TEST_ASSERT_TRUE(i > WX_NONE && i < WX_COUNT);
    TEST_ASSERT_TRUE(wxName(i)[0]);
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_url);
  RUN_TEST(test_valid_location);
  RUN_TEST(test_parse_response);
  RUN_TEST(test_parse_bad_responses);
  RUN_TEST(test_filter_keeps_document_small);
  RUN_TEST(test_degrees);
  RUN_TEST(test_icons);
  return UNITY_END();
}
