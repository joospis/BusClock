// Tests for display.h: what the panel shows and where pixels land.
#include <unity.h>
#include <string.h>
#include "display.h"

void setUp() {}
void tearDown() {}

// A 64x32 framebuffer that also records out-of-range writes.
struct Buffer : Canvas {
  uint16_t px[PANEL_H][PANEL_W];
  int outOfRange = 0;
  Buffer() { memset(px, 0, sizeof px); }
  void set(int x, int y, uint16_t c) override {
    if (x < 0 || x >= PANEL_W || y < 0 || y >= PANEL_H) { outOfRange++; return; }
    px[y][x] = c;
  }
  int count(uint16_t c, int x0 = 0, int y0 = 0, int x1 = PANEL_W, int y1 = PANEL_H) const {
    int n = 0;
    for (int y = y0; y < y1; y++)
      for (int x = x0; x < x1; x++) n += px[y][x] == c;
    return n;
  }
  int lit(int x0 = 0, int y0 = 0, int x1 = PANEL_W, int y1 = PANEL_H) const {
    return (x1 - x0) * (y1 - y0) - count(0, x0, y0, x1, y1);
  }
};

static const time_t NOW = 1795640000;

static MainInput input(const time_t* dep, int n, time_t fetched = NOW - 10) {
  MainInput in = {16, 13, nullptr, 0, NOW, dep, n, fetched, true, 4, 180};
  return in;
}

// ------------------------------------------------------------------ text
void test_text_width() {
  TEST_ASSERT_EQUAL_INT(0, textWidth("", 1));
  TEST_ASSERT_EQUAL_INT(3, textWidth("A", 1));
  TEST_ASSERT_EQUAL_INT(7, textWidth("AB", 1));
  TEST_ASSERT_EQUAL_INT(9, textWidth("A", 3));
  TEST_ASSERT_EQUAL_INT(21, textWidth("12", 3));
}

void test_glyph_pixels() {
  Buffer b;
  drawText(b, 0, 0, "1", 1, 1);   // 1 = {2,6,2,2,7}
  const char* rows[5] = {".#.", "##.", ".#.", ".#.", "###"};
  for (int y = 0; y < 5; y++)
    for (int x = 0; x < 3; x++)
      TEST_ASSERT_EQUAL_UINT16_MESSAGE(rows[y][x] == '#' ? 1 : 0, b.px[y][x], "glyph 1");
  TEST_ASSERT_EQUAL_INT(8, b.lit());
}

void test_scaled_text_and_case() {
  Buffer a, b;
  drawText(a, 0, 0, "abc", 1, 2);
  drawText(b, 0, 0, "ABC", 1, 2);
  TEST_ASSERT_EQUAL_MEMORY(a.px, b.px, sizeof a.px);
  Buffer one;
  drawText(one, 0, 0, "1", 1, 1);
  Buffer two;
  drawText(two, 0, 0, "1", 1, 2);
  TEST_ASSERT_EQUAL_INT(one.lit() * 4, two.lit());
}

void test_unknown_chars_are_blank_and_clipping_is_safe() {
  Buffer b;
  drawText(b, 0, 0, "@#?", 1, 1);
  TEST_ASSERT_EQUAL_INT(0, b.lit());
  drawText(b, 62, 30, "88", 1, 3);   // mostly off-panel
  TEST_ASSERT_EQUAL_INT(0, b.outOfRange);
  TEST_ASSERT_TRUE(b.lit() > 0);
}

// ------------------------------------------------------------------ urgency
void test_urgency_thresholds() {
  TEST_ASSERT_EQUAL_UINT16(C_RED, urgencyColor(0, 4));
  TEST_ASSERT_EQUAL_UINT16(C_RED, urgencyColor(3, 4));
  TEST_ASSERT_EQUAL_UINT16(C_AMBER, urgencyColor(4, 4));
  TEST_ASSERT_EQUAL_UINT16(C_AMBER, urgencyColor(6, 4));
  TEST_ASSERT_EQUAL_UINT16(C_GREEN, urgencyColor(7, 4));
  TEST_ASSERT_EQUAL_UINT16(C_AMBER, urgencyColor(0, 0));
  TEST_ASSERT_EQUAL_UINT16(C_GREEN, urgencyColor(3, 0));
}

// ------------------------------------------------------------------ main view
void test_clock_12_hour() {
  time_t d[1] = {NOW + 600};
  MainInput in = input(d, 1);
  in.hour = 0;  in.minute = 5;  TEST_ASSERT_EQUAL_STRING("12:05", mainView(in).clock);
  in.hour = 12; in.minute = 0;  TEST_ASSERT_EQUAL_STRING("12:00", mainView(in).clock);
  in.hour = 16; in.minute = 13; TEST_ASSERT_EQUAL_STRING("4:13", mainView(in).clock);
  in.hour = 9;  in.minute = 59; TEST_ASSERT_EQUAL_STRING("9:59", mainView(in).clock);
}

void test_minutes_and_next_bus() {
  time_t d[2] = {NOW + 7 * 60 + 59, NOW + 22 * 60};
  MainView v = mainView(input(d, 2));
  TEST_ASSERT_EQUAL_STRING("7", v.big);       // rounds down
  TEST_ASSERT_EQUAL_STRING("MIN", v.unit);
  TEST_ASSERT_EQUAL_UINT16(C_GREEN, v.bigColor);
  TEST_ASSERT_EQUAL_STRING("22M", v.next);
  TEST_ASSERT_TRUE(v.fresh);
  TEST_ASSERT_EQUAL_UINT16(C_CHEVRON, v.chevColor);
}

void test_only_one_bus() {
  time_t d[1] = {NOW + 120};
  MainView v = mainView(input(d, 1));
  TEST_ASSERT_EQUAL_STRING("2", v.big);
  TEST_ASSERT_EQUAL_UINT16(C_RED, v.bigColor);
  TEST_ASSERT_EQUAL_STRING("--", v.next);
}

void test_hours() {
  time_t d[2] = {NOW + 100 * 60, NOW + 150 * 60};
  MainView v = mainView(input(d, 2));
  TEST_ASSERT_EQUAL_STRING("2", v.big);       // 100 min rounds to 2 h
  TEST_ASSERT_EQUAL_STRING("HR", v.unit);
  TEST_ASSERT_EQUAL_UINT16(C_GREEN, v.bigColor);
  TEST_ASSERT_EQUAL_STRING("3H", v.next);     // 150 min -> 3 h
}

// Hours stay one digit: anything that rounds past MAX_HOURS (9) shows NO BUS.
void test_more_than_nine_hours_is_no_bus() {
  time_t edge[2] = {NOW + 569 * 60, NOW + 570 * 60};   // 9 h 29 m rounds to 9, 9 h 30 m to 10
  MainView v = mainView(input(edge, 2));
  TEST_ASSERT_EQUAL_STRING("9", v.big);
  TEST_ASSERT_EQUAL_STRING("HR", v.unit);
  TEST_ASSERT_EQUAL_STRING("--", v.next);
  time_t far[2] = {NOW + 570 * 60, NOW + 300 * 3600};
  v = mainView(input(far, 2));
  TEST_ASSERT_EQUAL_STRING("NO", v.big);
  TEST_ASSERT_EQUAL_STRING("BUS", v.unit);
  TEST_ASSERT_EQUAL_UINT16(C_DIM, v.bigColor);
  TEST_ASSERT_EQUAL_STRING("--", v.next);
}

void test_boundary_99_and_100_minutes() {
  time_t d[2] = {NOW + 99 * 60, NOW + 100 * 60};
  MainView v = mainView(input(d, 2));
  TEST_ASSERT_EQUAL_STRING("99", v.big);
  TEST_ASSERT_EQUAL_STRING("MIN", v.unit);
  TEST_ASSERT_EQUAL_STRING("2H", v.next);
}

void test_states_without_buses() {
  MainInput in = input(nullptr, 0);
  in.hasStop = false;
  MainView v = mainView(in);
  TEST_ASSERT_EQUAL_STRING("NO", v.big); TEST_ASSERT_EQUAL_STRING("STOP", v.unit);

  v = mainView(input(nullptr, 0, 0));
  TEST_ASSERT_EQUAL_STRING("--", v.big); TEST_ASSERT_EQUAL_STRING("", v.unit);
  TEST_ASSERT_FALSE(v.fresh);

  v = mainView(input(nullptr, 0, NOW - 10));
  TEST_ASSERT_EQUAL_STRING("NO", v.big); TEST_ASSERT_EQUAL_STRING("BUS", v.unit);

  v = mainView(input(nullptr, 0, NOW - 600));
  TEST_ASSERT_EQUAL_STRING("NO", v.big); TEST_ASSERT_EQUAL_STRING("DATA", v.unit);
  TEST_ASSERT_EQUAL_UINT16(C_DIM, v.bigColor);
}

void test_stale_data_dims_chevron_but_keeps_counting() {
  time_t d[2] = {NOW + 300, NOW + 900};
  MainView v = mainView(input(d, 2, NOW - 180));
  TEST_ASSERT_TRUE(v.fresh);                       // exactly maxAge is still fresh
  v = mainView(input(d, 2, NOW - 181));
  TEST_ASSERT_FALSE(v.fresh);
  TEST_ASSERT_EQUAL_UINT16(C_CHEV_OLD, v.chevColor);
  TEST_ASSERT_EQUAL_STRING("5", v.big);
  TEST_ASSERT_EQUAL_STRING("15M", v.next);
}

// ------------------------------------------------------------------ drawing
void test_draw_main_layout() {
  time_t d[2] = {NOW + 7 * 60, NOW + 22 * 60};
  Buffer b;
  drawMain(b, mainView(input(d, 2)));
  TEST_ASSERT_EQUAL_INT(0, b.outOfRange);
  // dividers: under the clock, between countdown and next bus, above the ticker
  for (int x = 0; x < PANEL_W; x++) TEST_ASSERT_EQUAL_UINT16(C_LINE, b.px[12][x]);
  for (int y = 13; y < 26; y++) TEST_ASSERT_EQUAL_UINT16(C_LINE, b.px[y][44]);
  for (int x = 0; x < PANEL_W; x++) TEST_ASSERT_EQUAL_UINT16(C_LINE, b.px[26][x]);
  for (int y = 27; y < PANEL_H; y++) TEST_ASSERT_EQUAL_UINT16(0, b.px[y][44]);   // no stop name: empty ticker
  // clock only above the line, countdown only bottom-left, chevron bottom-right
  TEST_ASSERT_TRUE(b.count(C_CLOCK, 0, 0, 64, 12) > 0);
  TEST_ASSERT_EQUAL_INT(0, b.lit(0, 0, 64, 1));                // 1 px margin on top
  TEST_ASSERT_TRUE(b.count(C_GREEN, 0, 13, 44, 32) > 0);
  TEST_ASSERT_EQUAL_INT(0, b.count(C_GREEN, 45, 0, 64, 32));
  TEST_ASSERT_EQUAL_INT(10, b.count(C_CHEVRON, 45, 13, 64, 32));  // ">>" is 2 px x 5 rows
  TEST_ASSERT_TRUE(b.count(C_NEXT, 45, 13, 64, 32) > 0);
}

static const uint16_t ORANGE = RGB565(0xFB, 0xB0, 0x33);

// Columns that contain any pixel of color c in rows y0..y1-1.
static void colRange(const Buffer& b, uint16_t c, int y0, int y1, int* minX, int* maxX) {
  *minX = 99; *maxX = -1;
  for (int y = y0; y < y1; y++)
    for (int x = 0; x < PANEL_W; x++)
      if (b.px[y][x] == c) { if (x < *minX) *minX = x; if (x > *maxX) *maxX = x; }
}

void test_rgb565_conversion() {
  TEST_ASSERT_EQUAL_UINT16(ORANGE, rgb565(0xFBB033));
  TEST_ASSERT_EQUAL_UINT16(0xFFFF, rgb565(0xFFFFFF));
  TEST_ASSERT_EQUAL_UINT16(0, rgb565(0x000000));
  TEST_ASSERT_EQUAL_UINT16(0xF800, rgb565(0xFF0000));
}

void test_badge_width() {
  TEST_ASSERT_EQUAL_INT(11, badgeWidth("3"));      // never narrower than it is tall
  TEST_ASSERT_EQUAL_INT(13, badgeWidth("30"));     // 7 px text + 3 px each side
  TEST_ASSERT_EQUAL_INT(17, badgeWidth("R41"));
  TEST_ASSERT_EQUAL_INT(21, badgeWidth("G101"));
}

// Rows below the divider that contain any pixel of color c in columns x0..x1-1.
static void rowRange(const Buffer& b, uint16_t c, int x0, int x1, int* minY, int* maxY) {
  *minY = 99; *maxY = -1;
  for (int y = 13; y < PANEL_H; y++)
    for (int x = x0; x < x1; x++)
      if (b.px[y][x] == c) { if (y < *minY) *minY = y; if (y > *maxY) *maxY = y; }
}

void test_badge_left_of_the_number() {
  time_t d[1] = {NOW + 600};                     // 10 minutes
  MainInput in = input(d, 1);
  in.route = "30"; in.routeColor = ORANGE;
  Buffer b;
  drawMain(b, mainView(in));
  TEST_ASSERT_EQUAL_INT(0, b.outOfRange);
  // badge 13 px from x 1 (x 1..13, rows 14..24); "10 MIN" (14 + 2 + 11 = 27 px)
  // fills x 16..42 exactly: number x 16..29, MIN x 32..42, 1 px clear of the divider
  int minX, maxX, minY, maxY;
  colRange(b, ORANGE, 0, PANEL_H, &minX, &maxX);
  rowRange(b, ORANGE, 0, PANEL_W, &minY, &maxY);
  TEST_ASSERT_EQUAL_INT(1, minX);
  TEST_ASSERT_EQUAL_INT(13, maxX);
  TEST_ASSERT_EQUAL_INT(14, minY);
  TEST_ASSERT_EQUAL_INT(24, maxY);
  Buffer glyphs;
  drawText(glyphs, 0, 0, "30", 1, 1);
  TEST_ASSERT_EQUAL_INT(13 * 11 - glyphs.lit(), b.count(ORANGE));   // filled, "30" cut out
  TEST_ASSERT_EQUAL_UINT16(0, b.px[17][4]);      // top-left of "3" is black (cut out)
  for (int x = 1; x < 4; x++) TEST_ASSERT_EQUAL_UINT16(ORANGE, b.px[19][x]);     // 3 px padding left
  for (int x = 11; x < 14; x++) TEST_ASSERT_EQUAL_UINT16(ORANGE, b.px[19][x]);   // and right
  colRange(b, C_GREEN, 13, PANEL_H, &minX, &maxX);
  rowRange(b, C_GREEN, 0, PANEL_W, &minY, &maxY);
  TEST_ASSERT_EQUAL_INT(16, minX);
  TEST_ASSERT_EQUAL_INT(29, maxX);
  TEST_ASSERT_EQUAL_INT(14, minY);               // 11 rows tall, level with the badge
  TEST_ASSERT_EQUAL_INT(24, maxY);
  colRange(b, C_LABEL, 13, 26, &minX, &maxX);
  rowRange(b, C_LABEL, 0, 44, &minY, &maxY);
  TEST_ASSERT_EQUAL_INT(32, minX);               // MIN on the bottom rows
  TEST_ASSERT_EQUAL_INT(42, maxX);
  TEST_ASSERT_EQUAL_INT(20, minY);
  TEST_ASSERT_EQUAL_INT(24, maxY);
  TEST_ASSERT_EQUAL_INT(0, b.count(ORANGE, 0, 0, PANEL_W, 12));     // nothing but the clock up top
}
void test_hours_label_beside_the_number() {
  time_t d[1] = {NOW + 120 * 60};                // 2 HR
  MainInput in = input(d, 1);
  in.route = "30"; in.routeColor = ORANGE;
  Buffer b;
  drawMain(b, mainView(in));
  // "2 HR" (6 + 2 + 7 = 15 px) centered in x 16..42: "2" at x 22..27, HR at x 30..36
  int minX, maxX, minY, maxY;
  colRange(b, C_GREEN, 13, PANEL_H, &minX, &maxX);
  TEST_ASSERT_EQUAL_INT(22, minX);
  TEST_ASSERT_EQUAL_INT(27, maxX);
  colRange(b, C_LABEL, 13, 26, &minX, &maxX);
  rowRange(b, C_LABEL, 0, 44, &minY, &maxY);
  TEST_ASSERT_EQUAL_INT(30, minX);
  TEST_ASSERT_EQUAL_INT(36, maxX);
  TEST_ASSERT_EQUAL_INT(20, minY);
  TEST_ASSERT_EQUAL_INT(24, maxY);
}
void test_status_shows_two_small_lines() {
  MainInput in = input(nullptr, 0);              // NO BUS
  in.route = "30"; in.routeColor = ORANGE;
  Buffer b;
  drawMain(b, mainView(in));
  // NO over BUS (11 px) centered in x 18..41: x 24, level with the badge's top and bottom
  int minX, maxX, minY, maxY;
  minX = 99; maxX = -1; minY = 99; maxY = -1;    // NO (C_DIM, left of the divider; the chevron is C_DIM too)
  for (int y = 13; y < 26; y++)
    for (int x = 0; x < 44; x++)
      if (b.px[y][x] == C_DIM) { if (x < minX) minX = x; if (x > maxX) maxX = x; if (y < minY) minY = y; if (y > maxY) maxY = y; }
  TEST_ASSERT_EQUAL_INT(24, minX);
  TEST_ASSERT_EQUAL_INT(30, maxX);
  TEST_ASSERT_EQUAL_INT(14, minY);
  TEST_ASSERT_EQUAL_INT(18, maxY);
  colRange(b, C_LABEL, 13, 26, &minX, &maxX);
  rowRange(b, C_LABEL, 0, 44, &minY, &maxY);
  TEST_ASSERT_EQUAL_INT(24, minX);
  TEST_ASSERT_EQUAL_INT(34, maxX);
  TEST_ASSERT_EQUAL_INT(20, minY);
  TEST_ASSERT_EQUAL_INT(24, maxY);
}

void test_clock_centered_with_a_badge() {
  time_t d[1] = {NOW + 600};
  const char* routes[] = {"7", "30", "B43", "G101"};
  for (const char* r : routes)
    for (int h = 0; h < 24; h++) {
      MainInput in = input(d, 1);
      in.route = r; in.routeColor = ORANGE;
      in.hour = h; in.minute = 59;
      MainView v = mainView(in);
      Buffer b;
      drawMain(b, v);
      int minX, maxX;
      colRange(b, C_CLOCK, 0, 12, &minX, &maxX);
      TEST_ASSERT_EQUAL_INT_MESSAGE((PANEL_W - clockWidth(v.clock, 2)) / 2, minX, r);
    }
}

// ------------------------------------------------------------------ weather
static MainInput withWeather(const time_t* d, int n, int temp, uint8_t icon) {
  MainInput in = input(d, n);
  in.hasWeather = true; in.temp = temp; in.wxIcon = icon;
  return in;
}

// Lit columns in rows [y0, y1) from x0 rightward.
static void litRange(const Buffer& b, int x0, int y0, int y1, int* minX, int* maxX) {
  *minX = 99; *maxX = -1;
  for (int y = y0; y < y1; y++)
    for (int x = x0; x < PANEL_W; x++)
      if (b.px[y][x]) { if (x < *minX) *minX = x; if (x > *maxX) *maxX = x; }
}

void test_weather_view() {
  time_t d[1] = {NOW + 600};
  MainView v = mainView(withWeather(d, 1, 38, WX_RAIN));
  TEST_ASSERT_EQUAL_STRING("38", v.temp);
  TEST_ASSERT_EQUAL_UINT8(WX_RAIN, v.wxIcon);
  TEST_ASSERT_EQUAL_STRING("-12", mainView(withWeather(d, 1, -12, WX_SNOW)).temp);
  MainInput off = withWeather(d, 1, 38, WX_RAIN);
  off.hasWeather = false;
  TEST_ASSERT_EQUAL_STRING("", mainView(off).temp);
  TEST_ASSERT_EQUAL_STRING("", mainView(withWeather(d, 1, 1000, WX_CLEAR)).temp);   // nonsense: hidden
  TEST_ASSERT_EQUAL_UINT8(WX_NONE, mainView(withWeather(d, 1, 5, 200)).wxIcon);     // unknown icon: none
  TEST_ASSERT_EQUAL_STRING("", mainView(input(d, 1)).temp);   // left out: no weather
}

// With weather the clock moves left: centered in the WX_X columns left of the weather.
void test_weather_moves_the_clock_left() {
  time_t d[1] = {NOW + 600};
  for (int h = 0; h < 24; h++) {
    MainInput in = withWeather(d, 1, 72, WX_CLEAR);
    in.hour = h; in.minute = 59;
    MainView v = mainView(in);
    Buffer b;
    drawMain(b, v);
    int minX, maxX;
    colRange(b, C_CLOCK, 0, 12, &minX, &maxX);
    TEST_ASSERT_EQUAL_INT((WX_X - clockWidth(v.clock, 2)) / 2, minX);
    TEST_ASSERT_TRUE(minX >= 1);
    // the clock's own pixels stay left of the weather (the temperature is C_CLOCK too)
    for (int y = 1; y < 11; y++)
      for (int x = WX_X - 1; x < WX_X; x++) TEST_ASSERT_EQUAL_HEX16(0, b.px[y][x]);
  }
}

void test_weather_icon_and_temperature() {
  time_t d[1] = {NOW + 600};
  Buffer b;
  drawMain(b, mainView(withWeather(d, 1, 38, WX_CLEAR)));
  // [9 px icon] 2 px [38: 7 px] 1 px [ring: 3 px] = 22 px, centered in 24: x 41-62
  int minX, maxX;
  litRange(b, WX_X, 0, 12, &minX, &maxX);
  TEST_ASSERT_EQUAL_INT(41, minX);
  TEST_ASSERT_EQUAL_INT(62, maxX);
  TEST_ASSERT_EQUAL_HEX16(C_SUN, b.px[WX_ICON_Y + 4][41 + 4]);   // middle of the sun
  TEST_ASSERT_EQUAL_HEX16(C_CLOCK, b.px[WX_TEMP_Y][52]);        // top of the 3
  TEST_ASSERT_EQUAL_HEX16(C_CLOCK, b.px[WX_TEMP_Y][60]);        // degree ring
  TEST_ASSERT_EQUAL_HEX16(0, b.px[WX_TEMP_Y + 1][61]);          // its hole
  TEST_ASSERT_EQUAL_INT(0, b.lit(0, 0, PANEL_W, 1));            // nothing in row 0
  TEST_ASSERT_EQUAL_INT(0, b.lit(WX_X, 10, PANEL_W, 12));       // or below the icon
}

void test_weather_too_wide_drops_the_degree_sign() {
  time_t d[1] = {NOW + 600};
  const int temps[] = {-10, 100, -40, 110};
  for (int t : temps) {
    Buffer b;
    MainView v = mainView(withWeather(d, 1, t, WX_CLOUDY));
    drawMain(b, v);
    int minX, maxX;
    litRange(b, WX_X, 0, 12, &minX, &maxX);
    TEST_ASSERT_TRUE(minX >= WX_X);
    TEST_ASSERT_TRUE(maxX < PANEL_W);
    TEST_ASSERT_EQUAL_INT(WX_ICON + WX_GAP + textWidth(v.temp, 1), maxX - minX + 1);
    TEST_ASSERT_EQUAL_INT(0, b.outOfRange);
  }
  // two characters still get one
  Buffer b;
  drawMain(b, mainView(withWeather(d, 1, -9, WX_CLOUDY)));
  int minX, maxX;
  litRange(b, WX_X, 0, 12, &minX, &maxX);
  TEST_ASSERT_EQUAL_INT(WX_ICON + WX_GAP + textWidth("-9", 1) + 4, maxX - minX + 1);
}

void test_every_weather_icon_fits() {
  time_t d[1] = {NOW + 600};
  for (int icon = WX_CLEAR; icon < WX_COUNT; icon++) {
    for (int y = 0; y < WX_ICON; y++) TEST_ASSERT_EQUAL_size_t(WX_ICON, strlen(WX_ICONS[icon][y]));
    // vertically centered: as many empty rows above the drawing as below it
    int top = 0, bottom = 0;
    while (top < WX_ICON && strspn(WX_ICONS[icon][top], ".") == WX_ICON) top++;
    while (bottom < WX_ICON && strspn(WX_ICONS[icon][WX_ICON - 1 - bottom], ".") == WX_ICON) bottom++;
    TEST_ASSERT_EQUAL_INT_MESSAGE(top, bottom, "weather icon not vertically centered");
    Buffer b;
    drawMain(b, mainView(withWeather(d, 1, 50, (uint8_t)icon)));
    TEST_ASSERT_TRUE(b.lit(41, WX_ICON_Y, 41 + WX_ICON, WX_ICON_Y + WX_ICON) > 10);
    TEST_ASSERT_EQUAL_INT(0, b.outOfRange);
  }
}

void test_weather_fades_on_its_own() {
  time_t d[1] = {NOW + 600};
  Frame a, b;
  drawMain(a, mainView(withWeather(d, 1, 38, WX_CLEAR)));
  drawMain(b, mainView(withWeather(d, 1, 39, WX_CLEAR)));
  bool changed[SEC_COUNT];
  changedSections(a, b, changed);
  TEST_ASSERT_TRUE(changed[SEC_TEMP]);
  TEST_ASSERT_FALSE(changed[SEC_WX_ICON]);
  TEST_ASSERT_FALSE(changed[SEC_BIG]);
  for (int i = 0; i < 5; i++) TEST_ASSERT_FALSE(changed[SEC_CLOCK + i]);
}

void test_shows_no_bus() {
  time_t far[1] = {NOW + 10 * 3600}, near[1] = {NOW + 600}, edge[1] = {NOW + 9 * 3600 + 29 * 60};
  TEST_ASSERT_TRUE(showsNoBus(true, NOW, nullptr, 0, NOW - 10, 180));   // nothing listed
  TEST_ASSERT_TRUE(showsNoBus(true, NOW, far, 1, NOW - 10, 180));       // more than 9 h away
  TEST_ASSERT_TRUE(showsNoBus(true, NOW, far, 1, NOW - 900, 180));      // ... even on old data
  TEST_ASSERT_FALSE(showsNoBus(true, NOW, edge, 1, NOW - 10, 180));     // shows 9 HR
  TEST_ASSERT_FALSE(showsNoBus(true, NOW, near, 1, NOW - 10, 180));
  TEST_ASSERT_FALSE(showsNoBus(true, NOW, nullptr, 0, NOW - 900, 180)); // NO DATA
  TEST_ASSERT_FALSE(showsNoBus(true, NOW, nullptr, 0, 0, 180));         // waiting: --
  TEST_ASSERT_FALSE(showsNoBus(false, NOW, nullptr, 0, NOW - 10, 180)); // NO STOP
  // agrees with what the screen says
  const time_t* lists[] = {nullptr, far, near, edge};
  const time_t fetched[] = {NOW - 10, NOW - 900, 0};
  for (int l = 0; l < 4; l++)
    for (time_t f : fetched) {
      MainInput in = input(lists[l], lists[l] ? 1 : 0, f);
      MainView v = mainView(in);
      bool noBus = strcmp(v.big, "NO") == 0 && strcmp(v.unit, "BUS") == 0;
      TEST_ASSERT_EQUAL(noBus, showsNoBus(true, NOW, in.dep, in.n, f, 180));
    }
}

// Columns inside [x0, x1) of the badge rows that contain an unlit pixel.
static void holeRange(const Buffer& b, int x0, int x1, int* minX, int* maxX) {
  *minX = 99; *maxX = -1;
  for (int y = BADGE_Y; y < BADGE_Y + BADGE_H; y++)
    for (int x = x0; x < x1; x++)
      if (b.px[y][x] == 0) { if (x < *minX) *minX = x; if (x > *maxX) *maxX = x; }
}

void test_badge_text_color() {
  // cut out (unlit) on every route color PVTA uses, including the dark ones...
  const uint32_t cutout[] = {0xFBB033, 0xEF4E91, 0x00AEEC, 0x00A94E, 0xFF0000, 0x00467E, 0x7E0A6D,
                             0x27276E, 0xFFDD15, 0x808080, 0x404040};
  for (uint32_t c : cutout) TEST_ASSERT_EQUAL_UINT16_MESSAGE(0, badgeTextColor(rgb565(c)), "should be cut out");
  // ...except a badge too dark to show a hole, like X90's black
  const uint32_t dark[] = {0x000000, 0x3F3F3F, 0x10203F};
  for (uint32_t c : dark) TEST_ASSERT_EQUAL_UINT16_MESSAGE(C_CLOCK, badgeTextColor(rgb565(c)), "should be drawn");
}

void test_black_badge_draws_the_number() {
  time_t d[1] = {NOW + 600};
  MainInput in = input(d, 1);
  in.route = "X90"; in.routeColor = 0;
  Buffer b;
  drawMain(b, mainView(in));
  Buffer glyphs;
  drawText(glyphs, 0, 0, "X90", 1, 1);
  // the only clock-colored pixels in the badge are the route number
  TEST_ASSERT_EQUAL_INT(glyphs.lit(), b.count(C_CLOCK, 1, BADGE_Y, 1 + badgeWidth("X90"), BADGE_Y + BADGE_H));
}

void test_widest_badge_and_countdown_fit() {
  time_t d[1] = {NOW + 99 * 60};                // "99", the widest countdown
  MainInput in = input(d, 1);
  const uint16_t GREEN = RGB565(0x00, 0xA9, 0x4E);
  in.route = "G101"; in.routeColor = GREEN;
  Buffer b;
  drawMain(b, mainView(in));
  TEST_ASSERT_EQUAL_INT(0, b.outOfRange);
  int minX, maxX;
  // badge 21 (x 1..21); x 24..42 left: "99" (14) + 2 + "M" (3) = 19 fits exactly, MIN wouldn't
  colRange(b, GREEN, 13, PANEL_H, &minX, &maxX);
  TEST_ASSERT_EQUAL_INT(1, minX);
  TEST_ASSERT_EQUAL_INT(21, maxX);
  holeRange(b, 1, 22, &minX, &maxX);            // number cut out, 3 px in from the badge edges
  TEST_ASSERT_EQUAL_INT(4, minX);
  TEST_ASSERT_EQUAL_INT(18, maxX);
  Buffer glyphs;
  drawText(glyphs, 0, 0, "G101", 1, 1);
  TEST_ASSERT_EQUAL_INT(21 * BADGE_H - glyphs.lit(), b.count(GREEN));
  colRange(b, C_GREEN, 13, 26, &minX, &maxX);
  TEST_ASSERT_EQUAL_INT(24, minX);
  TEST_ASSERT_EQUAL_INT(37, maxX);
  colRange(b, C_LABEL, 13, 26, &minX, &maxX);   // "M"
  TEST_ASSERT_EQUAL_INT(40, minX);
  TEST_ASSERT_EQUAL_INT(42, maxX);
  // the widest label cases fit too: G101 + NO / STOP, and G101 + 9 HR
  const time_t h9[1] = {NOW + 9 * 3600};
  in.hasStop = false;
  Buffer c;
  drawMain(c, mainView(in));
  TEST_ASSERT_EQUAL_INT(0, c.outOfRange);
  TEST_ASSERT_EQUAL_INT(0, c.count(C_LABEL, 44, 13, 64, 26));   // nothing spilled past the divider
  in.hasStop = true; in.dep = h9; in.n = 1;
  Buffer e;
  drawMain(e, mainView(in));
  colRange(e, C_LABEL, 13, 26, &minX, &maxX);
  TEST_ASSERT_TRUE(maxX >= 0 && maxX < 44);      // HR shows, left of the divider
}

void test_no_badge_keeps_clock_centered() {
  time_t d[1] = {NOW + 600};
  MainInput in = input(d, 1);                   // route = nullptr
  Buffer b;
  drawMain(b, mainView(in));
  int minX, maxX;
  colRange(b, C_CLOCK, 0, 12, &minX, &maxX);    // "4:13" is 26 px: (64-26)/2 = 19
  TEST_ASSERT_EQUAL_INT(19, minX);
  TEST_ASSERT_EQUAL_INT(44, maxX);
  in.route = "";
  Buffer e;
  drawMain(e, mainView(in));
  TEST_ASSERT_EQUAL_MEMORY(b.px, e.px, sizeof b.px);
}

void test_badge_name_truncated_to_four() {
  time_t d[1] = {NOW + 600};
  MainInput in = input(d, 1);
  in.route = "ABCDEFG";
  TEST_ASSERT_EQUAL_STRING("ABCD", mainView(in).route);
}

// Lit columns of color c in the bottom-left box.
static void bottomLeftCols(const Buffer& b, uint16_t c, int* minX, int* maxX) {
  *minX = 99; *maxX = -1;
  for (int y = 13; y < 32; y++)
    for (int x = 0; x < 44; x++)
      if (b.px[y][x] == c) { if (x < *minX) *minX = x; if (x > *maxX) *maxX = x; }
}

void test_draw_main_bottom_left_without_badge() {
  // no badge: "7 MIN" (6 + 2 + 11 = 19 px) centered in x 1..42 -> "7" x 12..17, MIN x 20..30
  time_t d7[1] = {NOW + 7 * 60};
  Buffer b;
  drawMain(b, mainView(input(d7, 1)));
  int minX, maxX;
  bottomLeftCols(b, C_GREEN, &minX, &maxX);
  TEST_ASSERT_EQUAL_INT(12, minX);
  TEST_ASSERT_EQUAL_INT(17, maxX);
  bottomLeftCols(b, C_LABEL, &minX, &maxX);
  TEST_ASSERT_EQUAL_INT(20, minX);
  TEST_ASSERT_EQUAL_INT(30, maxX);
  // status: NO over BUS, centered (BUS x 16..26)
  Buffer c;
  drawMain(c, mainView(input(nullptr, 0)));
  bottomLeftCols(c, C_LABEL, &minX, &maxX);
  TEST_ASSERT_EQUAL_INT(16, minX);
  TEST_ASSERT_EQUAL_INT(26, maxX);
}
void test_tall_digits() {
  // same width as double size, one row taller: the middle font row gets 3 px
  Buffer tall, dbl;
  drawTall(tall, 0, 0, "8", 1);
  drawText(dbl, 0, 0, "8", 1, 2);
  int minX, maxX, minY, maxY;
  colRange(tall, 1, 0, PANEL_H, &minX, &maxX);
  TEST_ASSERT_EQUAL_INT(0, minX);
  TEST_ASSERT_EQUAL_INT(5, maxX);
  minY = 99; maxY = -1;
  for (int y = 0; y < PANEL_H; y++) for (int x = 0; x < PANEL_W; x++) if (tall.px[y][x]) { if (y < minY) minY = y; maxY = y; }
  TEST_ASSERT_EQUAL_INT(0, minY);
  TEST_ASSERT_EQUAL_INT(BIG_H - 1, maxY);
  TEST_ASSERT_EQUAL_INT(dbl.lit() + 6, tall.lit());          // one extra 6 px row: the middle bar
  for (int x = 0; x < 6; x++) TEST_ASSERT_EQUAL_UINT16(1, tall.px[6][x]);   // the 3-row middle bar
}

void test_minutes_always_have_a_unit() {
  // Route 30: MIN fits even next to two digits
  time_t d12[1] = {NOW + 12 * 60};
  MainInput in = input(d12, 1);
  in.route = "30"; in.routeColor = ORANGE;
  Buffer b;
  drawMain(b, mainView(in));
  int minX, maxX;
  colRange(b, C_LABEL, 13, 26, &minX, &maxX);
  TEST_ASSERT_EQUAL_INT(11, maxX - minX + 1);    // "MIN" is 11 px
  // B43: "12 MIN" doesn't fit, so it's "12 M"; "7 MIN" does
  in.route = "B43";
  Buffer c;
  drawMain(c, mainView(in));
  colRange(c, C_LABEL, 13, 26, &minX, &maxX);
  TEST_ASSERT_EQUAL_INT(3, maxX - minX + 1);     // "M" is 3 px
  time_t d7[1] = {NOW + 7 * 60};
  in.dep = d7;
  Buffer e;
  drawMain(e, mainView(in));
  colRange(e, C_LABEL, 13, 26, &minX, &maxX);
  TEST_ASSERT_EQUAL_INT(11, maxX - minX + 1);
  // every route width and every minute: a unit shows, on the number's bottom
  // rows, and nothing comes within 1 px of the divider
  const char* routes[] = {"7", "30", "B43", "G101"};
  for (const char* r : routes)
    for (int m = 0; m < 100; m++) {
      time_t d[1] = {NOW + m * 60};
      MainInput k = input(d, 1);
      k.route = r; k.routeColor = ORANGE;
      Buffer f;
      drawMain(f, mainView(k));
      int minY, maxY;
      rowRange(f, C_LABEL, 0, 44, &minY, &maxY);
      TEST_ASSERT_EQUAL_INT_MESSAGE(20, minY, r);
      TEST_ASSERT_EQUAL_INT_MESSAGE(24, maxY, r);
      for (int y = 13; y < 26; y++) {
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(C_LINE, f.px[y][44], r);
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(0, f.px[y][43], r);
      }
    }
}
// ------------------------------------------------------------------ ticker
void test_ticker_position() {
  const uint16_t step = 25;                            // 40 px per second
  TEST_ASSERT_EQUAL_INT(7, tickerX(50, 0, step));      // fits: centered, still
  TEST_ASSERT_EQUAL_INT(7, tickerX(50, 123456, step));
  const int w = 200;                                   // too long: in from the right edge, out the left, loop
  TEST_ASSERT_EQUAL_INT(PANEL_W, tickerX(w, 0, step)); // starts just off the right edge
  TEST_ASSERT_EQUAL_INT(PANEL_W, tickerX(w, step - 1, step));
  TEST_ASSERT_EQUAL_INT(PANEL_W - 1, tickerX(w, step, step));   // 1 px a step, straight away
  TEST_ASSERT_EQUAL_INT(1 - w, tickerX(w, (w + PANEL_W - 1) * step, step));   // last column showing
  uint32_t pass = tickerPassMs(w, step);
  TEST_ASSERT_EQUAL_UINT32((w + PANEL_W) * step, pass);
  TEST_ASSERT_EQUAL_INT(PANEL_W, tickerX(w, pass, step));      // gone: loops back to the start
  TEST_ASSERT_EQUAL_INT(PANEL_W - 1, tickerX(w, pass + step, step));
  TEST_ASSERT_EQUAL_UINT32(0, tickerPassMs(50, step)); // text that fits doesn't scroll
  TEST_ASSERT_EQUAL_INT(PANEL_W - 2, tickerX(w, 2 * scrollMsPerPx(SCROLL_DEFAULT), 0));   // 0 = default speed
}

void test_scroll_speed() {
  TEST_ASSERT_EQUAL_INT(25, scrollMsPerPx(40));
  TEST_ASSERT_EQUAL_INT(10, scrollMsPerPx(100));
  TEST_ASSERT_EQUAL_INT(100, scrollMsPerPx(10));
  TEST_ASSERT_EQUAL_INT(10, scrollMsPerPx(255));       // out of range: clamped
  TEST_ASSERT_EQUAL_INT(100, scrollMsPerPx(0));
}

void test_ticker_text() {
  time_t d[1] = {NOW + 600};
  MainInput in = input(d, 1);
  TEST_ASSERT_EQUAL_STRING("", mainView(in).ticker);    // no stop name: nothing
  in.stopName = "Puffton Village Apts toward Old Belchertown Road";
  MainView v = mainView(in);
  TEST_ASSERT_EQUAL_STRING("ESTIMATED DEPARTURE FROM Puffton Village Apts", v.ticker);   // no "toward ..."
  TEST_ASSERT_EQUAL_INT(PANEL_W, v.tickerX);            // starts just off the right edge
  in.hasStop = false;
  TEST_ASSERT_EQUAL_STRING("", mainView(in).ticker);
  const int maxName = 80;                               // STOP_NAME_LEN - 1 in buses.h
  char longName[maxName + 1];                           // the longest stop name still fits the buffer
  memset(longName, 'A', maxName); longName[maxName] = 0;
  in.hasStop = true; in.stopName = longName;
  TEST_ASSERT_EQUAL_INT(25 + maxName, (int)strlen(mainView(in).ticker));
}

void test_ticker_drawn_along_the_bottom() {
  time_t d[1] = {NOW + 600};
  MainInput in = input(d, 1);
  in.stopName = "Puffton Village Apts";
  in.scrollMs = 2000;                                   // 80 px in at the default speed
  Buffer b;
  drawMain(b, mainView(in));
  TEST_ASSERT_EQUAL_INT(0, b.outOfRange);               // clipped at both ends, never written off-panel
  int minY, maxY;
  rowRange(b, C_NEXT, 0, 44, &minY, &maxY);             // (the next-bus time is C_NEXT too, but x >= 45)
  TEST_ASSERT_EQUAL_INT(27, minY);
  TEST_ASSERT_EQUAL_INT(31, maxY);
}

void test_ticker_never_fades() {
  time_t d[1] = {NOW + 600};
  MainInput in = input(d, 1);
  in.stopName = "Puffton Village Apts toward Old Belchertown Road";
  in.scrollMs = 3000;
  Frame a, b;
  drawMain(a, mainView(in));
  in.scrollMs = 3000 + scrollMsPerPx(SCROLL_DEFAULT);   // one step later
  drawMain(b, mainView(in));
  TEST_ASSERT_FALSE(a.sameAs(b));
  TEST_ASSERT_FALSE(needsFade(a, b));                   // shown at once, no fade
  Buffer mid;
  drawFade(mid, a, b, 200, 400);                        // even during a fade it tracks the new frame
  TEST_ASSERT_EQUAL_MEMORY(b.px, mid.px, sizeof b.px);
  // a real change still fades, while the ticker keeps moving
  time_t d2[1] = {NOW + 660};
  in.dep = d2;
  Frame c;
  drawMain(c, mainView(in));
  TEST_ASSERT_TRUE(needsFade(a, c));
  Buffer mid2;
  drawFade(mid2, a, c, 200, 400);
  for (int y = 26; y < PANEL_H; y++)
    for (int x = 0; x < PANEL_W; x++) TEST_ASSERT_EQUAL_HEX16(c.px[y][x], mid2.px[y][x]);
}

// Height in rows of everything lit in color c.
static int litHeight(const Buffer& b, uint16_t c) {
  int top = -1, bottom = -1;
  for (int y = 0; y < PANEL_H; y++)
    for (int x = 0; x < PANEL_W; x++)
      if (b.px[y][x] == c) { if (top < 0) top = y; bottom = y; }
  return top < 0 ? 0 : bottom - top + 1;
}

void test_fit_scale() {
  TEST_ASSERT_EQUAL_INT(2, fitScale("BUSCLOCK"));   // 8 chars = 62 px at 2x
  TEST_ASSERT_EQUAL_INT(2, fitScale("CLOCK..."));
  TEST_ASSERT_EQUAL_INT(1, fitScale("CONNECTI.")); // 9 chars = 70 px at 2x
  TEST_ASSERT_EQUAL_INT(1, fitScale("192.168.4.1"));
}

void test_setup_screen() {
  Buffer b;
  drawSetupScreen(b, "BusClock", "192.168.4.1");
  TEST_ASSERT_EQUAL_INT(0, b.outOfRange);
  TEST_ASSERT_TRUE(b.count(C_AMBER) > 0);
  TEST_ASSERT_EQUAL_INT(10, litHeight(b, C_CLOCK));   // network name at double size
  TEST_ASSERT_EQUAL_INT(5, litHeight(b, C_NEXT));     // IP stays small
  Buffer longName;
  drawSetupScreen(longName, "MY-LONG-NETWORK", "192.168.4.1");
  TEST_ASSERT_EQUAL_INT(0, longName.outOfRange);
  TEST_ASSERT_EQUAL_INT(5, litHeight(longName, C_CLOCK));  // falls back to small
}

void test_messages_are_large_when_they_fit() {
  Buffer m;
  drawMessage(m, "JOINING", "WIFI...");
  TEST_ASSERT_EQUAL_INT(0, m.outOfRange);
  TEST_ASSERT_EQUAL_INT(10, litHeight(m, C_CLOCK));
  TEST_ASSERT_EQUAL_INT(10, litHeight(m, C_NEXT));
  // the two lines don't touch
  for (int y = 14; y < 18; y++) TEST_ASSERT_EQUAL_INT(0, m.lit(0, y, PANEL_W, y + 1));

  Buffer one;
  drawMessage(one, "HELLO", nullptr);
  TEST_ASSERT_EQUAL_INT(0, one.count(C_NEXT));
  TEST_ASSERT_EQUAL_INT(10, litHeight(one, C_CLOCK));

  Buffer longer;
  drawMessage(longer, "CONNECTING", "WIFI...");
  TEST_ASSERT_EQUAL_INT(0, longer.outOfRange);
  TEST_ASSERT_EQUAL_INT(5, litHeight(longer, C_CLOCK));    // too wide for 2x
}

// Every message the firmware shows fits at double size.
void test_firmware_messages_fit_large() {
  const char* lines[] = {"JOINING", "WIFI...", "SETTING", "CLOCK...", "WIFI", "OFFLINE", "BusClock"};
  for (const char* s : lines) TEST_ASSERT_EQUAL_INT_MESSAGE(2, fitScale(s), s);
}

// ------------------------------------------------------------------ fades
void test_dim565() {
  uint16_t white = RGB565(0xFF, 0xFF, 0xFF);
  TEST_ASSERT_EQUAL_HEX16(white, dim565(white, 256));
  TEST_ASSERT_EQUAL_HEX16(0, dim565(white, 0));
  TEST_ASSERT_EQUAL_HEX16(RGB565(0x78, 0x7C, 0x78), dim565(white, 128));   // each channel halved
  TEST_ASSERT_EQUAL_HEX16(RGB565(0x78, 0, 0), dim565(RGB565(0xFF, 0, 0), 128));
}

void test_fade_leaves_unchanged_sections_alone() {
  for (uint32_t t = 0; t <= 400; t += 50)
    TEST_ASSERT_EQUAL_HEX16(C_CLOCK, fadePixel(C_CLOCK, C_CLOCK, false, t, 400));
  // a pixel that stays lit in a changed section still dips with its section
  TEST_ASSERT_EQUAL_HEX16(0, fadePixel(C_CLOCK, C_CLOCK, true, 200, 400));
}

void test_fade_goes_out_then_in() {
  const uint16_t R = RGB565(0xFF, 0, 0), G = RGB565(0, 0xFF, 0);
  TEST_ASSERT_EQUAL_HEX16(R, fadePixel(R, G, true, 0, 400));       // starts at the old color
  TEST_ASSERT_EQUAL_HEX16(0, fadePixel(R, G, true, 200, 400));         // black halfway
  TEST_ASSERT_EQUAL_HEX16(G, fadePixel(R, G, true, 400, 400));   // ends at the new color
  TEST_ASSERT_EQUAL_HEX16(G, fadePixel(R, G, true, 9999, 400));
  // the old color only ever dims, the new one only brightens
  uint16_t prev = 0xFFFF;
  for (uint32_t t = 0; t < 200; t += 10) {
    uint16_t c = fadePixel(R, G, true, t, 400);
    TEST_ASSERT_TRUE(((c >> 11) & 0x1F) <= ((prev >> 11) & 0x1F));
    TEST_ASSERT_EQUAL_INT(0, (c >> 5) & 0x3F);
    prev = c;
  }
  prev = 0;
  for (uint32_t t = 200; t <= 400; t += 10) {
    uint16_t c = fadePixel(R, G, true, t, 400);
    TEST_ASSERT_TRUE(((c >> 5) & 0x3F) >= ((prev >> 5) & 0x3F));
    TEST_ASSERT_EQUAL_INT(0, (c >> 11) & 0x1F);
    prev = c;
  }
}

void test_fade_from_and_to_black() {
  TEST_ASSERT_EQUAL_HEX16(0, fadePixel(0, C_CLOCK, true, 100, 400));        // new pixel waits for the fade-in
  TEST_ASSERT_EQUAL_HEX16(0, fadePixel(C_CLOCK, 0, true, 300, 400));        // removed pixel is gone after the fade-out
}

void test_frame_compare() {
  Frame a, b;
  TEST_ASSERT_TRUE(a.sameAs(b));
  drawMessage(a, "WIFI", "OFFLINE");
  TEST_ASSERT_FALSE(a.sameAs(b));
  drawMessage(b, "WIFI", "OFFLINE");
  TEST_ASSERT_TRUE(a.sameAs(b));
  a.clear();
  TEST_ASSERT_TRUE(a.sameAs(Frame()));
}

// Fade a main screen from mins1 to mins2 and report which areas dipped at the midpoint.
static void fadeMid(const MainView& a, const MainView& b, Buffer& mid) {
  Frame fa, fb;
  drawMain(fa, a);
  drawMain(fb, b);
  drawFade(mid, fa, fb, 200, 400);
}

// Lit pixels of section sec in f that are dark / unchanged in mid.
static void litStats(const Frame& f, const Buffer& mid, uint8_t sec, int* lit, int* dark, int* same) {
  *lit = *dark = *same = 0;
  for (int y = 0; y < PANEL_H; y++)
    for (int x = 0; x < PANEL_W; x++)
      if (f.sec[y][x] == sec && f.px[y][x]) {
        (*lit)++;
        *dark += mid.px[y][x] == 0;
        *same += mid.px[y][x] == f.px[y][x];
      }
}

void test_clock_fades_digit_by_digit() {
  time_t d[1] = {NOW + 20 * 60};
  MainInput in = input(d, 1);
  in.hour = 16; in.minute = 12;   // "4:12": 4 = +0, colon = +1, 1 = +2, 2 = +3
  MainView a = mainView(in);
  in.minute = 14;
  MainView b = mainView(in);
  Frame fa;
  drawMain(fa, a);
  Buffer mid;
  fadeMid(a, b, mid);
  int lit, dark, same;
  litStats(fa, mid, SEC_CLOCK + 3, &lit, &dark, &same);   // the 2: fades out completely
  TEST_ASSERT_TRUE(lit > 0);
  TEST_ASSERT_EQUAL_INT(lit, dark);
  for (int i = 0; i < 3; i++) {                           // 4, colon and 1 stay lit
    litStats(fa, mid, SEC_CLOCK + i, &lit, &dark, &same);
    TEST_ASSERT_TRUE(lit > 0);
    TEST_ASSERT_EQUAL_INT(lit, same);
  }
  litStats(fa, mid, SEC_UNIT, &lit, &dark, &same);
  TEST_ASSERT_EQUAL_INT(lit, same);
}

void test_countdown_fades_as_a_whole() {
  time_t d1[1] = {NOW + 12 * 60}, d2[1] = {NOW + 14 * 60};
  MainView a = mainView(input(d1, 1)), b = mainView(input(d2, 1));
  Frame fa;
  drawMain(fa, a);
  Buffer mid;
  fadeMid(a, b, mid);
  int lit, dark, same;
  litStats(fa, mid, SEC_BIG, &lit, &dark, &same);   // the 1 of 12 goes dark with the 2
  TEST_ASSERT_TRUE(lit > 0);
  TEST_ASSERT_EQUAL_INT(lit, dark);
}

void test_new_bus_fades_even_when_identical() {
  time_t d[2] = {NOW + 7 * 60, NOW + 20 * 60};
  MainView v = mainView(input(d, 2));
  Frame a, b;
  a.page = 1; drawMain(a, v);
  b.page = 2; drawMain(b, v);
  TEST_ASSERT_FALSE(a.sameAs(b));                   // a different page counts as a change
  Buffer mid;
  drawFade(mid, a, b, 200, 400);
  int lit, dark, same;
  const uint8_t busParts[] = {SEC_BIG, SEC_CHEVRON, SEC_NEXT};   // (MIN isn't drawn)
  for (uint8_t sec : busParts) {
    litStats(a, mid, sec, &lit, &dark, &same);
    TEST_ASSERT_TRUE(lit > 0);
    TEST_ASSERT_EQUAL_INT(lit, dark);
  }
  for (int i = 0; i < 4; i++) {                     // the clock and dividers don't fade
    litStats(a, mid, SEC_CLOCK + i, &lit, &dark, &same);
    TEST_ASSERT_EQUAL_INT(lit, same);
  }
  litStats(a, mid, SEC_DIVIDERS, &lit, &dark, &same);
  TEST_ASSERT_EQUAL_INT(lit, same);
  // the same bus redrawn identically is not a change
  Frame c;
  c.page = 1; drawMain(c, v);
  TEST_ASSERT_TRUE(a.sameAs(c));
}

void test_clock_colon_is_narrow() {
  // the digits are plain drawText; the colon is 2 px wide with 2 px on each side
  Buffer whole, parts;
  drawText(whole, 3, 1, "12", C_CLOCK, 2);          // x 3-16
  const int dotRows[] = {3, 4, 7, 8};
  for (int y : dotRows)
    for (int x = 19; x <= 20; x++) whole.set(x, y, C_CLOCK);
  drawText(whole, 23, 1, "59", C_CLOCK, 2);         // x 23-36
  drawClock(parts, 3, 1, "12:59", 2);
  TEST_ASSERT_EQUAL_MEMORY(whole.px, parts.px, sizeof whole.px);
  TEST_ASSERT_EQUAL_INT(34, clockWidth("12:59", 2));
  TEST_ASSERT_EQUAL_INT(26, clockWidth("4:13", 2));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_text_width);
  RUN_TEST(test_glyph_pixels);
  RUN_TEST(test_scaled_text_and_case);
  RUN_TEST(test_unknown_chars_are_blank_and_clipping_is_safe);
  RUN_TEST(test_urgency_thresholds);
  RUN_TEST(test_clock_12_hour);
  RUN_TEST(test_minutes_and_next_bus);
  RUN_TEST(test_only_one_bus);
  RUN_TEST(test_hours);
  RUN_TEST(test_more_than_nine_hours_is_no_bus);
  RUN_TEST(test_boundary_99_and_100_minutes);
  RUN_TEST(test_states_without_buses);
  RUN_TEST(test_stale_data_dims_chevron_but_keeps_counting);
  RUN_TEST(test_draw_main_layout);
  RUN_TEST(test_draw_main_bottom_left_without_badge);
  RUN_TEST(test_tall_digits);
  RUN_TEST(test_minutes_always_have_a_unit);
  RUN_TEST(test_ticker_position);
  RUN_TEST(test_scroll_speed);
  RUN_TEST(test_ticker_text);
  RUN_TEST(test_ticker_drawn_along_the_bottom);
  RUN_TEST(test_ticker_never_fades);
  RUN_TEST(test_rgb565_conversion);
  RUN_TEST(test_badge_width);
  RUN_TEST(test_badge_left_of_the_number);
  RUN_TEST(test_hours_label_beside_the_number);
  RUN_TEST(test_status_shows_two_small_lines);
  RUN_TEST(test_badge_text_color);
  RUN_TEST(test_black_badge_draws_the_number);
  RUN_TEST(test_widest_badge_and_countdown_fit);
  RUN_TEST(test_clock_centered_with_a_badge);
  RUN_TEST(test_no_badge_keeps_clock_centered);
  RUN_TEST(test_badge_name_truncated_to_four);
  RUN_TEST(test_weather_view);
  RUN_TEST(test_weather_moves_the_clock_left);
  RUN_TEST(test_weather_icon_and_temperature);
  RUN_TEST(test_weather_too_wide_drops_the_degree_sign);
  RUN_TEST(test_every_weather_icon_fits);
  RUN_TEST(test_weather_fades_on_its_own);
  RUN_TEST(test_shows_no_bus);
  RUN_TEST(test_fit_scale);
  RUN_TEST(test_setup_screen);
  RUN_TEST(test_messages_are_large_when_they_fit);
  RUN_TEST(test_firmware_messages_fit_large);
  RUN_TEST(test_dim565);
  RUN_TEST(test_fade_leaves_unchanged_sections_alone);
  RUN_TEST(test_fade_goes_out_then_in);
  RUN_TEST(test_fade_from_and_to_black);
  RUN_TEST(test_frame_compare);
  RUN_TEST(test_clock_fades_digit_by_digit);
  RUN_TEST(test_countdown_fades_as_a_whole);
  RUN_TEST(test_new_bus_fades_even_when_identical);
  RUN_TEST(test_clock_colon_is_narrow);
  return UNITY_END();
}
