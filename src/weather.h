// weather.h - current temperature and conditions from Open-Meteo (free, no
// account or key). Plain C++ plus ArduinoJson so it can be tested on a computer.
//
// https://api.open-meteo.com/v1/forecast?latitude=42.4059&longitude=-72.5325
//     &current=temperature_2m,weather_code,is_day
//   { "current": { "time": "2026-12-10T14:00", "interval": 900,
//                  "temperature_2m": -1.3, "weather_code": 3, "is_day": 1 }, ... }
// Temperatures come in Celsius; the panel converts when set to Fahrenheit.
// weather_code is a WMO code (0 clear ... 99 thunderstorm with hail).
#pragma once
#include <ArduinoJson.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include "display.h"

#define WX_HOST "https://api.open-meteo.com/v1/forecast"
// Puffton Village Apts, the default stop, until the setup page saves a location.
#define WX_DEFAULT_LAT  42.405875f
#define WX_DEFAULT_LON -72.532484f

struct Weather {
  float tempC;
  int code;      // WMO weather code
  bool day;      // false between sunset and sunrise (shows the moon)
};

// The request URL for a location (4 decimals is about 10 m).
static inline void wx_url(char* out, int size, float lat, float lon) {
  snprintf(out, size, WX_HOST "?latitude=%.4f&longitude=%.4f&current=temperature_2m,weather_code,is_day",
           (double)lat, (double)lon);
}

static inline bool wx_validLocation(float lat, float lon) {
  return lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180 && !(lat == 0 && lon == 0);
}

static inline void wx_buildFilter(JsonDocument& filter) {
  filter["current"]["temperature_2m"] = true;
  filter["current"]["weather_code"] = true;
  filter["current"]["is_day"] = true;
}

// Read a response. False unless it has a temperature and a weather code.
static inline bool wx_extract(JsonDocument& doc, Weather* out) {
  JsonVariant cur = doc["current"];
  if (!cur["temperature_2m"].is<float>() || !cur["weather_code"].is<int>()) return false;
  out->tempC = cur["temperature_2m"].as<float>();
  out->code = cur["weather_code"].as<int>();
  out->day = (cur["is_day"] | 1) != 0;
  return true;
}

// Whole degrees in the chosen unit, rounded to the nearest.
static inline int wx_degrees(float tempC, bool celsius) {
  float t = celsius ? tempC : tempC * 9.0f / 5.0f + 32.0f;
  return (int)lroundf(t);
}

// WMO weather code -> the icon that shows it.
static inline uint8_t wxIcon(int code, bool day) {
  switch (code) {
    case 0: case 1:                    return day ? WX_CLEAR : WX_CLEAR_NIGHT;    // clear, mainly clear
    case 2:                            return day ? WX_PARTLY : WX_PARTLY_NIGHT;  // partly cloudy
    case 3:                            return WX_CLOUDY;                          // overcast
    case 45: case 48:                  return WX_FOG;
    case 51: case 53: case 55: case 56: case 57:                                  // drizzle
    case 61: case 63: case 65: case 66: case 67:                                  // rain
    case 80: case 81: case 82:         return WX_RAIN;                            // showers
    case 71: case 73: case 75: case 77:                                           // snow
    case 85: case 86:                  return WX_SNOW;                            // snow showers
    case 95: case 96: case 99:         return WX_THUNDER;
    default:                           return WX_CLOUDY;
  }
}

// For the status page.
static inline const char* wxName(uint8_t icon) {
  switch (icon) {
    case WX_CLEAR: case WX_CLEAR_NIGHT:   return "clear";
    case WX_PARTLY: case WX_PARTLY_NIGHT: return "partly cloudy";
    case WX_CLOUDY:                       return "cloudy";
    case WX_FOG:                          return "fog";
    case WX_RAIN:                         return "rain";
    case WX_SNOW:                         return "snow";
    case WX_THUNDER:                      return "thunderstorm";
    default:                              return "";
  }
}
