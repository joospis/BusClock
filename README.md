# BusClock: PVTA bus countdown sign

ESP32 + 64×32 P5 HUB75 panel. Shows the time with the temperature and weather, minutes until the next bus at your stop, and the bus after that, on any PVTA route. A badge in the route's color sits next to the countdown, like the orange **30** for Route 30. A line along the bottom scrolls "Estimated departure from" and the stop's name. Track up to 4 buses, each with its own stop and walk time; the panel switches to the next bus each time the stop name finishes scrolling.

Everything comes from PVTA's bus tracker (`bustracker.pvta.com/InfoPoint/rest/`): departures for your stop (`StopDepartures/Get/<stop>`), and the route's name and colors for the badge (`RouteDetails/Get/<route>`), re-checked daily. The setup page loads the route and stop lists straight from the tracker in your phone's browser. No timetable is stored on the ESP32, so schedule changes show up without re-flashing. The clock fetches every stop together, then waits 30 seconds for each request it made, so it averages at most one request every 30 seconds. Buses at the same stop share a request. With one stop, times update every 30 seconds; with 4 buses at 4 stops, all of them update together about every 2 minutes. If the tracker can't be reached, it keeps counting down to the departures it last received and dims the **>>** icon after 3 minutes. Until you choose, it uses Route 30 at Puffton Village Apts, southbound (toward Old Belchertown Rd).

The temperature and weather icon come from [Open-Meteo](https://open-meteo.com) (free, no account or key), every 15 minutes, for the first bus's stop or a place you enter. That request sends the location (rounded to about 10 m) to Open-Meteo. If it can't be reached for an hour, the weather is hidden and the time moves back to the middle.

```
platformio.ini            build, flash and test settings
src/main.cpp              the firmware: Wi-Fi, web server, fetching, wiring it together
src/display.h             everything drawn on the panel (pure C++, unit-tested)
src/live_parse.h          reads the PVTA bus tracker responses (pure C++, unit-tested)
src/logic.h               stop keys, colors, night and sleep windows, which screen to show (pure C++, unit-tested)
src/buses.h               the bus list, rotation (including every other screen), request scheduling (pure C++, unit-tested)
src/weather.h             reads Open-Meteo's current weather, picks the icon (pure C++, unit-tested)
src/web_page.h            the setup web page
test/                     native unit tests (Unity) and captured PVTA responses
sim/index.html            browser simulator for the panel
sim/panel.js              JavaScript port of display.h used by the simulator
tools/parity/             checks sim/panel.js draws exactly what display.h draws
```

## 1. Install

Open this folder in VS Code with the PlatformIO extension, or from a terminal:

```
pio run -t upload        # build and flash (libraries are fetched automatically)
pio device monitor       # serial log at 115200
```

## 2. Wiring (classic ESP32 dev board)

| Panel (HUB75) | ESP32 GPIO | | Panel (HUB75) | ESP32 GPIO |
|---|---|---|---|---|
| R1 | 32 | | A | 27 |
| G1 | 23 | | B | 21 |
| B1 | 33 | | C | 14 |
| R2 | 25 | | D | 19 |
| G2 | 22 | | LAT | 18 |
| B2 | 26 | | OE | 13 |
| CLK | 12 | | GND | GND |

E is unused on a 1/16-scan 64×32 panel. Power the panel from the 5 V supply, not the ESP32, and connect supply ground to ESP32 GND. To use different pins, change the `PIN_` lines at the top of the sketch.

GPIO 12 (CLK) is a boot-strapping pin. If the ESP32 won't boot while the panel is connected, move CLK to another free pin (for example 4 or 16) and update `PIN_CLK`.

## 3. Set up

1. Power on. The panel shows **JOIN WIFI** and the network name **BUSCLOCK**.
2. On your phone, join the open Wi-Fi network **BusClock** (no password). The setup page opens automatically; if it doesn't, go to http://192.168.4.1.
3. Choose your home network and enter its password, then tap **Save**.
4. The clock restarts and joins your Wi-Fi. Open **http://busclock.local** from your home network and set up your buses: for each one, choose the route, the stop and direction, and how many minutes it takes you to walk there. **+ Add a bus** adds another (up to 4). Each bus stays on screen while its stop name scrolls past once; **Stop name scroll speed** under Display sets how fast. The route and stop lists load from the bus tracker in your phone's browser, so the phone needs internet access. On the clock's own setup network they won't load, and your saved buses are kept. Use the same page to change settings later. If that address doesn't resolve on your device, use the IP address shown on the status page.

Hold the ESP32's **BOOT** button for 3 seconds to reopen the setup network.

**Every other screen:** tick **Show on every other screen** on one bus to have it come back between each of the others. With buses 30, B43 and 31 and the 30 ticked, the panel goes 30, B43, 30, 31, 30, B43… Every bus still counts down to its next departure as usual.

**No bus coming:** under Buses, **Skip buses that show NO BUS** takes those buses out of the rotation until the tracker lists one again (if every bus shows NO BUS, they all stay on screen). **Sleep when none of the buses are running** turns the panel off while every bus shows NO BUS. The clock keeps checking the tracker, so the panel comes back on its own; a short press of **BOOT** shows it for a minute. **NO DATA** (tracker unreachable) never counts as no bus.

**Weather:** on by default. Under Weather, choose °F or °C and whether it's for bus 1's stop or another place (latitude and longitude). The icons show clear (sun or moon), partly cloudy, cloudy, fog, rain, snow and thunderstorms. With a long reading like **-10** or **100** the degree sign is left off to fit.

**Sleep:** under Display on the setup page, turn on **Sleep** and choose when it starts and ends (for example 1 AM to 6 AM) to save power while nobody uses the clock. The panel fades to black and the clock stops checking for buses; it starts checking again 3 minutes before waking so the countdown is up to date. It stays on Wi-Fi, so the setup page keeps working. A short press of **BOOT** shows the clock for a minute.

**Last reset:** at power-up the panel scrolls why the clock last reset, before it joins Wi-Fi. **POWER ON** is normal after plugging it in. **BROWNOUT** means the 5 V supply sagged; so does **POWER ON** if nobody unplugged it. **CRASH** and **WATCHDOG** are firmware faults. It's skipped when the clock restarts itself after a settings change.

**Brightness fallback:** on a long or thin cord, a bright panel can pull the voltage low enough to stop the clock, sometimes leaving a single line lit until you unplug it. So any brightness above 20 is on trial each time the clock powers up, and when you raise it, until it has run for 5 minutes at that brightness on Wi-Fi. After a **BROWNOUT**, or if the clock loses power during a trial, it lowers its saved day and night brightness to 20 at most and adds **DIMMED** to the message above. Unplugging it yourself during a trial does the same. To go brighter again, raise it on the setup page.

If your Wi-Fi goes down, the panel alternates between the countdown (4 seconds, using the last departures it received) and **WIFI OFFLINE** (2 seconds). After 10 minutes without Wi-Fi it also reopens the setup network; the panel switches to the setup screen once a phone joins it.

**Colors:** green means you have time, amber means leave now, and red means you'd have to run. The thresholds are based on each bus's walk time. The big number is minutes (**MIN**, shortened to **M** next to a long route badge). **HR** means the next bus is more than 99 minutes away, counted in hours. **NO BUS** means the bus tracker lists no upcoming buses on your route at your stop, or none in the next 9 hours (for example, overnight). **NO DATA** means the tracker hasn't been reachable and every bus it last reported has left. **--** means the first response hasn't arrived yet.

Directions come from the tracker as they are: most routes run N/S or E/W, and the UMass campus shuttles (34, 35) use UP/DWN.

## 4. Tests

```
pio test -e native              # C++ unit tests for display.h, live_parse.h, logic.h, buses.h, weather.h
node --test sim/panel.test.js   # simulator's JS parsing, against real PVTA responses
sh tools/parity/check.sh        # simulator and firmware draw identical pixels
```

The parity check renders every scenario in `tools/parity/scenarios.json` with both `src/display.h` and `sim/panel.js` and diffs the pixels. If you change how the panel looks, change both files, then run it. To cover a new case, add a scenario.

## 5. Simulator

Open `sim/index.html` in a browser (double-clicking the file works; no server needed). It draws the panel with the same code and colors as the firmware.

- **Live**: real departures from the PVTA bus tracker for up to 4 buses, each with its own route, stop and walk time, one of them optionally on every other screen, switching on screen like the clock, with the weather from Open-Meteo for bus 1's stop. The skip and sleep options for buses with no bus coming work as on the clock. Each stop is polled every 30 seconds. Set **Connection** to *Internet down* to watch the **>>** dim while the countdown keeps going on cached data, or *Wi-Fi down* to see it alternate with **WIFI OFFLINE**.
- **Manual**: set the next two buses, data age, clock time, route badge, temperature and weather icon by hand to check colors and edge cases.
- **Other screens**: Wi-Fi setup, connecting and clock-sync screens.

The brightness slider works like the setup page's.
