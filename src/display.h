// display.h - everything drawn on the 64x32 panel. Plain C++ (no Arduino calls)
// so it can be unit-tested and compared against the browser simulator
// (sim/panel.js is a line-for-line port; tools/parity checks they match).
#pragma once
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define PANEL_W 64
#define PANEL_H 32
// Rows: clock 1-10, divider 12, countdown row 14-24, divider 26, ticker 27-31.
#define MID_Y     14   // top of the countdown (tall digits, rows 14-24: level with the badge)
#define BIG_H     11   // countdown digit height
#define LEFT_PAD   1   // countdown row: space at the left edge
#define RIGHT_PAD  1   // and before the divider
#define ROW_GAP    2   // between badge, number and unit
#define BADGE_H   11   // route badge: rows 14-24
#define BADGE_Y   14
#define BADGE_PAD  3   // badge color on each side of the route number
#define MAX_HOURS  9   // further out than this shows NO BUS, so hours stay one digit
#define TICKER_Y  27   // scrolling stop name along the bottom
#define TICKER_LEN 112 // "ESTIMATED DEPARTURE FROM " + a stop name
#define SCROLL_DEFAULT 40    // ticker speed, px per second (a setting)
#define SCROLL_MIN     10
#define SCROLL_MAX    100
#define BADGE_DARK 0x40 // badge colors whose brightest channel is below this can't show a cut-out

// Colors (from the mockup). LEDs look brighter than a screen; tweak to taste.
#define RGB565(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))
static inline uint16_t rgb565(uint32_t rgb) { return RGB565((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF); }
static const uint16_t C_CLOCK    = RGB565(0xDD, 0xDD, 0xDD);
static const uint16_t C_LABEL    = RGB565(0xDD, 0xDD, 0xDD);
static const uint16_t C_LINE     = RGB565(0x33, 0x33, 0x33);
static const uint16_t C_CHEVRON  = RGB565(0x77, 0x77, 0x77);  // fresh data
static const uint16_t C_CHEV_OLD = RGB565(0x2A, 0x2A, 0x2A);  // showing cached data
static const uint16_t C_NEXT     = RGB565(0x99, 0x99, 0x99);
static const uint16_t C_DIM      = RGB565(0x77, 0x77, 0x77);
static const uint16_t C_GREEN    = RGB565(0x33, 0xEE, 0x55);
static const uint16_t C_AMBER    = RGB565(0xFF, 0xAA, 0x00);
static const uint16_t C_RED      = RGB565(0xFF, 0x33, 0x33);

// Anything that can light a pixel: the real panel, a test buffer, ...
struct Canvas {
  virtual void set(int x, int y, uint16_t c) = 0;
  virtual ~Canvas() {}
  uint8_t section = 0;   // which part of the screen is being drawn (SEC_*), for fades
};

// Parts of the screen that fade as a whole: when any pixel of one changes, the
// whole part fades out and back in. Each clock character is its own part, so
// 4:12 -> 4:14 fades only the "2"; the countdown is one part, so 12 -> 14 MIN
// fades the whole number.
enum Section : uint8_t {
  SEC_NONE = 0, SEC_DIVIDERS, SEC_BADGE,
  SEC_CLOCK,                       // one per character: SEC_CLOCK + 0 .. + 4 ("12:59")
  SEC_BIG = SEC_CLOCK + 5, SEC_UNIT, SEC_CHEVRON, SEC_NEXT,
  SEC_LINE1, SEC_LINE2, SEC_LINE3,
  SEC_TICKER,                      // scrolls every frame, so it never fades
  SEC_COUNT
};

// The parts that belong to one bus. Switching to another bus fades all of
// them, even when they look the same, so you can tell the page changed.
static inline bool busSection(uint8_t s) {
  return s == SEC_BADGE || s == SEC_BIG || s == SEC_UNIT || s == SEC_CHEVRON || s == SEC_NEXT;
}

// ------------------------------------------------------------------ font (3x5)
static const char FONT_CHARS[] = " !-.:0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const uint8_t FONT[][5] = {
  {0,0,0,0,0},{2,2,2,0,2},{0,0,7,0,0},{0,0,0,0,2},{0,2,0,2,0},           // space ! - . :
  {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},           // 0-4
  {7,4,7,1,7},{7,4,7,5,7},{7,1,2,2,2},{7,5,7,5,7},{7,5,7,1,7},           // 5-9
  {2,5,7,5,5},{6,5,6,5,6},{3,4,4,4,3},{6,5,5,5,6},{7,4,6,4,7},{7,4,6,4,4}, // A-F
  {3,4,5,5,3},{5,5,7,5,5},{7,2,2,2,7},{1,1,1,5,2},{5,5,6,5,5},{4,4,4,4,7}, // G-L
  {5,7,7,5,5},{6,5,5,5,5},{2,5,5,5,2},{6,5,6,4,4},{2,5,5,6,3},{6,5,6,5,5}, // M-R
  {3,4,2,1,6},{7,2,2,2,2},{5,5,5,5,7},{5,5,5,5,2},{5,5,7,7,5},{5,5,2,5,5}, // S-X
  {5,5,2,2,2},{7,1,2,4,7}                                                  // Y Z
};
static const uint8_t CHEVRON[5] = {0x48, 0x24, 0x12, 0x24, 0x48};  // 7 px wide, ">>"

static inline void px(Canvas& cv, int x, int y, uint16_t c) {
  if (x >= 0 && x < PANEL_W && y >= 0 && y < PANEL_H) cv.set(x, y, c);
}

// Width in pixels of `s` drawn at scale k (3 px glyphs + 1 px gap, no trailing gap).
static inline int textWidth(const char* s, int k) {
  int n = (int)strlen(s);
  return n ? n * 4 * k - k : 0;
}

// Unknown characters draw as a space. Lowercase is drawn as uppercase.
static inline void drawText(Canvas& cv, int x, int y, const char* s, uint16_t c, int k) {
  for (; *s; s++) {
    char ch = (char)toupper((unsigned char)*s);
    const char* p = ch ? strchr(FONT_CHARS, ch) : nullptr;
    int g = p ? (int)(p - FONT_CHARS) : 0;
    for (int r = 0; r < 5; r++)
      for (int col = 0; col < 3; col++)
        if (FONT[g][r] & (4 >> col))
          for (int dy = 0; dy < k; dy++)
            for (int dx = 0; dx < k; dx++) px(cv, x + col * k + dx, y + r * k + dy, c);
    x += 4 * k;
  }
}

// The countdown's digits: double width, BIG_H (11) rows tall. Each font row is
// 2 px tall except the middle one, which gets the extra pixel. Same width as
// drawText at k = 2.
static inline void drawTall(Canvas& cv, int x, int y, const char* s, uint16_t c) {
  static const uint8_t ROW_Y[5] = {0, 2, 4, 7, 9}, ROW_H[5] = {2, 2, 3, 2, 2};
  for (; *s; s++) {
    char ch = (char)toupper((unsigned char)*s);
    const char* p = ch ? strchr(FONT_CHARS, ch) : nullptr;
    int g = p ? (int)(p - FONT_CHARS) : 0;
    for (int r = 0; r < 5; r++)
      for (int col = 0; col < 3; col++)
        if (FONT[g][r] & (4 >> col))
          for (int dy = 0; dy < ROW_H[r]; dy++)
            for (int dx = 0; dx < 2; dx++) px(cv, x + col * 2 + dx, y + ROW_Y[r] + dy, c);
    x += 8;
  }
}

static inline void drawCentered(Canvas& cv, int y, const char* s, uint16_t c, int k) {
  drawText(cv, (PANEL_W - textWidth(s, k)) / 2, y, s, c, k);
}

// The clock with each character as its own section. Same pixels as drawText.
static inline void drawClock(Canvas& cv, int x, int y, const char* s, int k) {
  for (int i = 0; s[i] && i < 5; i++) {
    char one[2] = {s[i], 0};
    cv.section = (uint8_t)(SEC_CLOCK + i);
    drawText(cv, x + 4 * k * i, y, one, C_CLOCK, k);
  }
}

// ------------------------------------------------------------------ main screen
// Green: you have time. Amber: time to head out. Red: you'd have to run.
static inline uint16_t urgencyColor(long mins, int walk) {
  if (mins < walk) return C_RED;
  if (mins < walk + 3) return C_AMBER;
  return C_GREEN;
}

// What the main screen needs to know.
struct MainInput {
  int hour, minute;       // local time, 24 h
  const char* route;      // route badge text ("30"); null or "" for no badge
  uint16_t routeColor;    // badge color
  time_t now;
  const time_t* dep;      // upcoming departures (>= now), ascending
  int n;                  // how many in dep
  time_t fetched;         // when the bus tracker last answered, 0 = never
  bool hasStop;           // a stop is configured
  int walk;               // minutes to walk to the stop
  int maxAge;             // seconds before data counts as stale
  const char* stopName;   // for the ticker; null or "" for none (zero if left out)
  uint32_t scrollMs;      // time since this bus came on screen, for the ticker
  uint16_t msPerPx;       // ticker speed; 0 = SCROLL_DEFAULT
};

// What the main screen shows (separate from drawing so it's easy to test).
struct MainView {
  char clock[8];
  char route[8]; uint16_t routeColor;   // top-left badge, route[0] == 0 for none
  char big[6];  const char* unit;  uint16_t bigColor;   // bottom left
  char next[6]; uint16_t nextColor; uint16_t chevColor; // bottom right
  bool fresh;
  char ticker[TICKER_LEN]; int tickerX;  // bottom row, "" for none
};

// Milliseconds per pixel of ticker movement at pxPerS pixels per second.
static inline uint16_t scrollMsPerPx(int pxPerS) {
  if (pxPerS < SCROLL_MIN) pxPerS = SCROLL_MIN;
  if (pxPerS > SCROLL_MAX) pxPerS = SCROLL_MAX;
  return (uint16_t)(1000 / pxPerS);
}

// The ticker's text: "ESTIMATED DEPARTURE FROM <stop>". Saved stop names read
// "<stop> toward <direction>"; the ticker shows just the stop. "" for none.
static inline void tickerText(char* out, int size, bool hasStop, const char* stopName) {
  if (!hasStop || !stopName || !stopName[0]) { out[0] = 0; return; }
  const char* toward = strstr(stopName, " toward ");
  int len = toward ? (int)(toward - stopName) : (int)strlen(stopName);
  snprintf(out, size, "ESTIMATED DEPARTURE FROM %.*s", len, stopName);
}

// How long one pass of a w px wide ticker takes: in from the right edge until
// it's gone off the left. 0 for text that fits, which doesn't scroll.
static inline uint32_t tickerPassMs(int w, uint16_t msPerPx) {
  if (w <= PANEL_W - 2) return 0;
  return ((uint32_t)w + PANEL_W) * msPerPx;
}

// Where the ticker's left edge is, ms after its bus came on screen. Text that
// fits sits still, centered. Longer text comes in from the right edge, scrolls
// until it's gone off the left, and loops.
static inline int tickerX(int w, uint32_t ms, uint16_t msPerPx) {
  if (w <= PANEL_W - 2) return (PANEL_W - w) / 2;
  if (!msPerPx) msPerPx = scrollMsPerPx(SCROLL_DEFAULT);
  return PANEL_W - (int)((ms / msPerPx) % ((uint32_t)w + PANEL_W));
}

static inline MainView mainView(const MainInput& in) {
  MainView v;
  snprintf(v.clock, sizeof v.clock, "%d:%02d", in.hour % 12 ? in.hour % 12 : 12, in.minute);
  snprintf(v.route, sizeof v.route, "%.4s", in.route ? in.route : "");   // up to 4 characters fit
  v.routeColor = in.routeColor;
  v.fresh = in.fetched && in.now - in.fetched <= in.maxAge;

  if (!in.hasStop) {
    strcpy(v.big, "NO"); v.unit = "STOP"; v.bigColor = C_DIM;
  } else if (!in.fetched) {
    strcpy(v.big, "--"); v.unit = ""; v.bigColor = C_DIM;       // waiting for the first response
  } else if (in.n == 0 && !v.fresh) {
    strcpy(v.big, "NO"); v.unit = "DATA"; v.bigColor = C_DIM;   // offline and cached buses have left
  } else if (in.n == 0) {
    strcpy(v.big, "NO"); v.unit = "BUS"; v.bigColor = C_DIM;
  } else {
    long m = (long)(in.dep[0] - in.now) / 60;
    if (m < 100) {
      snprintf(v.big, sizeof v.big, "%ld", m); v.unit = "MIN"; v.bigColor = urgencyColor(m, in.walk);
    } else {
      long h = (m + 30) / 60;
      if (h > MAX_HOURS) { strcpy(v.big, "NO"); v.unit = "BUS"; v.bigColor = C_DIM; }
      else { snprintf(v.big, sizeof v.big, "%ld", h); v.unit = "HR"; v.bigColor = C_GREEN; }
    }
  }

  v.nextColor = C_NEXT;
  v.chevColor = v.fresh ? C_CHEVRON : C_CHEV_OLD;
  if (in.hasStop && in.n >= 2) {
    long m2 = (long)(in.dep[1] - in.now) / 60;
    if (m2 < 100) snprintf(v.next, sizeof v.next, "%ldM", m2);
    else {
      long h2 = (m2 + 30) / 60;
      if (h2 > MAX_HOURS) strcpy(v.next, "--");
      else snprintf(v.next, sizeof v.next, "%ldH", h2);
    }
  } else {
    strcpy(v.next, "--");
  }

  tickerText(v.ticker, sizeof v.ticker, in.hasStop, in.stopName);
  v.tickerX = tickerX(textWidth(v.ticker, 1), in.scrollMs, in.msPerPx);
  return v;
}

// Width of the route badge: the number plus BADGE_PAD on each side, and at
// least as wide as it is tall. "30" -> 13 px, "G101" -> 21 px.
static inline int badgeWidth(const char* route) {
  int w = textWidth(route, 1) + 2 * BADGE_PAD;
  return w < BADGE_H ? BADGE_H : w;
}

// The route number is cut out of the badge (unlit pixels), which reads bolder
// than thin lit strokes. A badge too dark to show a hole (black, like X90)
// gets the number drawn in the clock color instead.
static inline uint16_t badgeTextColor(uint16_t bg) {
  int r = ((bg >> 11) & 0x1F) << 3, g = ((bg >> 5) & 0x3F) << 2, b = (bg & 0x1F) << 3;
  int brightest = r > g ? (r > b ? r : b) : (g > b ? g : b);
  return brightest < BADGE_DARK ? C_CLOCK : 0;
}

// Route badge with its top-left corner at (x0, y0): filled in the route's
// color, number cut out.
static inline void drawBadge(Canvas& cv, int x0, int y0, const char* route, uint16_t bg) {
  uint16_t fg = badgeTextColor(bg);
  int w = badgeWidth(route);
  for (int y = 0; y < BADGE_H; y++)
    for (int x = 0; x < w; x++) px(cv, x0 + x, y0 + y, bg);
  drawText(cv, x0 + (w - textWidth(route, 1)) / 2, y0 + (BADGE_H - 5) / 2, route, fg, 1);
}

static inline void drawMain(Canvas& cv, const MainView& v) {
  // Top section: rows 0-11, the clock centered, 10 px tall with 1 px above and below.
  drawClock(cv, (PANEL_W - textWidth(v.clock, 2)) / 2, 1, v.clock, 2);

  // Dividers
  cv.section = SEC_DIVIDERS;
  for (int x = 0; x < PANEL_W; x++) px(cv, x, 12, C_LINE);
  for (int y = 13; y < 26; y++) px(cv, 44, y, C_LINE);
  for (int x = 0; x < PANEL_W; x++) px(cv, x, 26, C_LINE);

  // Countdown row, left (x 0-43, rows 13-25). The badge sits against the left
  // edge; what follows is centered in the space between it and the divider:
  //   [badge] 12 MIN        minutes: MIN, or just M when MIN doesn't fit
  //   [badge]  2 HR         hours (always one digit, see MAX_HOURS)
  //   [badge]   NO          other labels (BUS, DATA, STOP): two small lines
  //             BUS
  int x = LEFT_PAD;
  if (v.route[0]) {
    cv.section = SEC_BADGE;
    drawBadge(cv, x, BADGE_Y, v.route, v.routeColor);
    x += badgeWidth(v.route) + ROW_GAP;
  }
  bool isMin = strcmp(v.unit, "MIN") == 0, isHr = strcmp(v.unit, "HR") == 0;
  bool status = !isMin && !isHr && v.unit[0];
  int room = 44 - RIGHT_PAD - x;
  int bigW = textWidth(v.big, status ? 1 : 2);
  const char* unit = v.unit;
  if (isMin && bigW + ROW_GAP + textWidth(unit, 1) > room) unit = "M";
  int unitW = textWidth(unit, 1);
  int cw = status ? (bigW > unitW ? bigW : unitW) : bigW + (unitW ? ROW_GAP + unitW : 0);
  if (room > cw) x += (room - cw) / 2;
  if (status) {
    cv.section = SEC_BIG;
    drawText(cv, x, BADGE_Y, v.big, v.bigColor, 1);
    cv.section = SEC_UNIT;
    drawText(cv, x, BADGE_Y + BADGE_H - 5, unit, C_LABEL, 1);
  } else {
    cv.section = SEC_BIG;
    drawTall(cv, x, MID_Y, v.big, v.bigColor);
    if (unitW) {
      cv.section = SEC_UNIT;
      drawText(cv, x + bigW + ROW_GAP, MID_Y + BIG_H - 5, unit, C_LABEL, 1);
    }
  }

  // Countdown row, right (19 x 13): chevron over the bus after next, level
  // with the top and bottom of the badge.
  cv.section = SEC_CHEVRON;
  for (int r = 0; r < 5; r++)
    for (int c = 0; c < 7; c++)
      if (CHEVRON[r] & (0x40 >> c)) px(cv, 51 + c, BADGE_Y + r, v.chevColor);
  cv.section = SEC_NEXT;
  drawText(cv, 45 + (19 - textWidth(v.next, 1)) / 2, BADGE_Y + BADGE_H - 5, v.next, v.nextColor, 1);

  // Ticker along the bottom.
  cv.section = SEC_TICKER;
  drawText(cv, v.tickerX, TICKER_Y, v.ticker, C_NEXT, 1);
  cv.section = SEC_NONE;
}

// ------------------------------------------------------------------ other screens
// Largest scale (2 or 1) at which s fits across the panel. Double size fits 8 characters.
static inline int fitScale(const char* s) {
  return textWidth(s, 2) <= PANEL_W ? 2 : 1;
}

// Draw s centered in a 10 px tall row starting at y: double size when it fits,
// otherwise normal size centered vertically in the row.
static inline void drawFitted(Canvas& cv, int y, const char* s, uint16_t c) {
  int k = fitScale(s);
  drawCentered(cv, k == 2 ? y : y + 2, s, c, k);
}

// The setup network is open (no password), so the panel only names it.
//   JOIN WIFI      (small, amber)
//   BUSCLOCK       (network name, large when it fits)
//   192.168.4.1    (small; too long for large text)
static inline void drawSetupScreen(Canvas& cv, const char* ssid, const char* ip) {
  cv.section = SEC_LINE1;
  drawCentered(cv, 2, "JOIN WIFI", C_AMBER, 1);
  cv.section = SEC_LINE2;
  drawFitted(cv, 10, ssid, C_CLOCK);
  cv.section = SEC_LINE3;
  drawCentered(cv, 25, ip, C_NEXT, 1);
  cv.section = SEC_NONE;
}

// One line centered, or two lines when b is given. Lines of up to 8
// characters are drawn at double size.
static inline void drawMessage(Canvas& cv, const char* a, const char* b) {
  cv.section = SEC_LINE1;
  if (b) {
    drawFitted(cv, 4, a, C_CLOCK);
    cv.section = SEC_LINE2;
    drawFitted(cv, 18, b, C_NEXT);
  } else {
    drawFitted(cv, 11, a, C_CLOCK);
  }
  cv.section = SEC_NONE;
}

// ------------------------------------------------------------------ fades
// One whole screen, drawn off-panel so it can be compared with the last one.
// Each pixel remembers which section drew it.
// page says which bus the screen is for (0 = not a bus page).
struct Frame : Canvas {
  uint16_t px[PANEL_H][PANEL_W];
  uint8_t sec[PANEL_H][PANEL_W];
  uint8_t page = 0;
  Frame() { clear(); }
  void clear() { memset(px, 0, sizeof px); memset(sec, 0, sizeof sec); section = SEC_NONE; page = 0; }
  void set(int x, int y, uint16_t c) override { px[y][x] = c; sec[y][x] = section; }
  bool sameAs(const Frame& o) const { return page == o.page && memcmp(px, o.px, sizeof px) == 0; }
};

// Color c at k/256 of its brightness.
static inline uint16_t dim565(uint16_t c, uint32_t k) {
  if (k >= 256) return c;
  uint16_t r = (uint16_t)((((c >> 11) & 0x1F) * k) >> 8);
  uint16_t g = (uint16_t)((((c >> 5) & 0x3F) * k) >> 8);
  uint16_t b = (uint16_t)(((c & 0x1F) * k) >> 8);
  return (uint16_t)((r << 11) | (g << 5) | b);
}

// A pixel t ms into a fade lasting `total` ms. Pixels in a changed section
// fade: the old color out over the first half, then the new one in. Others
// stay as they are. Brightness follows a square curve, which looks even to the eye.
static inline uint16_t fadePixel(uint16_t from, uint16_t to, bool changed, uint32_t t, uint32_t total) {
  if (!changed || t >= total) return to;
  uint32_t half = total / 2;
  if (t < half) {
    uint32_t p = 256 - t * 256 / half;
    return dim565(from, p * p / 256);
  }
  uint32_t p = (t - half) * 256 / (total - half);
  return dim565(to, p * p / 256);
}

// Which sections differ anywhere between two frames, plus every bus section
// when the frames are for different buses. Unmarked background (SEC_NONE)
// never counts, so it can't make the whole screen fade, and neither does the ticker.
static inline void changedSections(const Frame& a, const Frame& b, bool out[SEC_COUNT]) {
  memset(out, 0, SEC_COUNT * sizeof(bool));
  for (int y = 0; y < PANEL_H; y++)
    for (int x = 0; x < PANEL_W; x++)
      if (a.px[y][x] != b.px[y][x] || a.sec[y][x] != b.sec[y][x]) {
        if (a.sec[y][x] < SEC_COUNT) out[a.sec[y][x]] = true;
        if (b.sec[y][x] < SEC_COUNT) out[b.sec[y][x]] = true;
      }
  if (a.page != b.page)   // another bus: its parts fade even if they look the same
    for (int i = 0; i < SEC_COUNT; i++) out[i] = out[i] || busSection((uint8_t)i);
  out[SEC_NONE] = false;
  out[SEC_TICKER] = false;
}

// True if anything besides the ticker differs (so a change needs a fade).
static inline bool needsFade(const Frame& a, const Frame& b) {
  bool changed[SEC_COUNT];
  changedSections(a, b, changed);
  for (int i = 0; i < SEC_COUNT; i++) if (changed[i]) return true;
  return false;
}

// Ticker pixels (and the background they scroll over) change at once, never fade.
static inline bool tickerOnly(uint8_t a, uint8_t b) {
  return (a == SEC_TICKER || a == SEC_NONE) && (b == SEC_TICKER || b == SEC_NONE);
}

// Draw the fade from `from` to `to`, t ms in, onto cv.
static inline void drawFade(Canvas& cv, const Frame& from, const Frame& to, uint32_t t, uint32_t total) {
  bool changed[SEC_COUNT];
  changedSections(from, to, changed);
  for (int y = 0; y < PANEL_H; y++)
    for (int x = 0; x < PANEL_W; x++) {
      uint8_t fs = from.sec[y][x], ts = to.sec[y][x];
      bool c = !tickerOnly(fs, ts) && (from.px[y][x] != to.px[y][x] || changed[fs] || changed[ts]);
      cv.set(x, y, fadePixel(from.px[y][x], to.px[y][x], c, t, total));
    }
}
