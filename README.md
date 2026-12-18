# firemonitor
<img width="480" height="640" alt="image" src="https://github.com/user-attachments/assets/d98cfb4b-8caa-4f80-91a0-d997fbd5b617" />


Information/warning display for a wood stove, measuring exhaust temperature about
6 inches above the flue outlet with a K-type thermocouple.

The UI and all measurement logic run on the desktop now and move to an
ESP32 + 2.8" 240x320 ILI9341 touch display later with a platform-layer swap only.

## Build and run (macOS)

```sh
brew install raylib
cmake -S . -B build && cmake --build build
./build/firemonitor                 # live window: 480x640, 20C..600C sweep
./build/firemonitor --selftest      # core math checks
./build/firemonitor --shots-all     # render every UI state to shots/
./tools/shots.sh                    # build + shots in one go
```

Live keys: `ESC` quit, `SPACE` hold the sweep, `UP`/`DOWN` nudge the temperature.

## Build and flash (ESP32)

The device is an ESP32-2432S028R ("CYD"): a classic ESP32 with 4 MB of flash and a
2.8" ILI9341 wired to the HSPI pins. The ESP-IDF project lives in `src/platform/esp32/`
and compiles the same `core/`, `gfx/` and `ui/` files as the desktop build:

```sh
. ~/esp/esp-idf/export.sh                         # ESP-IDF v6.1, installed under ~/esp
cd src/platform/esp32
idf.py -B ../../build/esp32 build
idf.py -B ../../build/esp32 -p /dev/ttyUSB0 flash monitor
```

The sensor is a MAX6675 K-type converter on its own VSPI bus (SCLK 18, MISO 19, CS 27),
behind the same `sensor_driver_t` the desktop sweep implements. A MAX6675 only converts
while its chip select is high and needs up to 220 ms to finish, so `main/max6675.c`
reads the chip every 250 ms and serves the cached value between reads while the engine
keeps sampling at `SAMPLE_HZ`; polling it faster would starve the conversion and freeze
the reading at its boot value. The engine runs on the wall clock - a real flue cannot be
accelerated - and an open thermocouple raises `fault`, which the big number's slot shows as
`SENSOR FAULT`. The idle watchdog is left out (`core/idle.c` is not compiled in) until
the deep sleep path is wanted, and the graph's clock label runs on `DEMO_CLOCK_START_S`
because there is no SNTP yet. `main/ili9341.c` owns the panel wiring and its MADCTL
rotation; the loop logs fps and free heap every 10 s.

### WiFi and MQTT

The device joins the LAN as a station and publishes the 10 s median as a plain number on
`<prefix>/temperature` (default `flamemonitor/temperature`): on a 15 s heartbeat, or
sooner once it has moved more than 1 °C since the last send, but never more than once a
second so a fast ramp cannot flood the broker. On every connect it also announces
itself in Home Assistant's discovery format, retained,
on `homeassistant/sensor/<prefix>/temperature/config`: Gladys's MQTT service listens
under `homeassistant/#` and turns that into a discovered device with a Celsius
temperature feature, so there is no device to create by hand. The state is retained
too, so a device created on the far side shows a value at once. A sensor fault, or a
filter that has not warmed up yet, publishes -1, below anything a flue can read, so the
far side shows the fault rather than a stale reading. QoS 1.

Credentials never enter the tree: they live in the generated `sdkconfig` under the
"firemonitor" menu (`idf.py menuconfig`), or as plain lines in it:

```
CONFIG_FM_WIFI_SSID="..."        CONFIG_FM_MQTT_URI="mqtt://192.168.1.1:1883"
CONFIG_FM_WIFI_PASSWORD="..."    CONFIG_FM_MQTT_USERNAME="admin"
                                 CONFIG_FM_MQTT_PASSWORD="..."
```

With no SSID set the device runs offline and only logs that it has no credentials.
Bring up is event driven and never blocks the render loop: the station retries the AP
on its own, the MQTT client (the `espressif/mqtt` managed component, pinned in
`dependencies.lock`) reconnects every 5 s, and the heartbeat reports the link: `20 fps,
191 KB free heap, wifi -41 dBm, mqtt up`. WiFi plus the MQTT client take about 90 KB of
heap and the binary grows to 910 KB, leaving 11% of the 1 MB factory partition.

To read it in Gladys: Settings -> Services -> MQTT pointed at the same broker
(`mqtt://192.168.1.1:1883`, user `admin`), then the MQTT discovery page lists "Flue
monitor" with its temperature feature.

## What it shows

| Panel | Content |
|---|---|
| Big number | Exhaust temperature, median over the last 10 s, in the zone's colour. In overfire it blinks red at 2 Hz, between bright and a dim ghost; a sensor fault prints `SENSOR FAULT` in its place |
| Two columns | `RATE 5MIN` and `RATE 15MIN`: the average rate of change over the last 5 and the last 15 minutes in °C/min (least squares over 1 Hz points), each with an up/down triangle and a `°C` suffix, orange for rising, blue for falling |
| Graph | Last hour (15 s per column) with the zone bands as horizontal bars, labelled with the temperature at each boundary, the live temperature beside the newest sample, and the clock span it covers |
| Two columns | Time in the current zone, and the estimated reload time |
| Flame | Between those two columns: out at room temperature, then growing with the temperature - slowly through the optimal zone, faster once it is too hot, and fastest in overfire, when it licks up over the bottom of the graph |
| Border fire | A continuous ribbon of flame around all four screen edges, switched on the moment the burn leaves the optimal zone and deepening with temperature, with separate tongues standing on it; the corners flare where the ribbons meet. Every tongue has its own hashed shape, size, spacing and flicker rate, and the ribbon undulates on a slower clock, so the frame reads as one uneven fire rather than one flame copied around. In overfire the depth per degree roughly triples and the flicker runs at double speed. The big number and the bottom stats are drawn over the flames so the readings stay legible |

Rates show whole degrees only (`5`, `22`), and the graph trace is drawn dark rather
than white because the zone bands behind it are fully saturated.

The graph's header is the wall clock span it covers: the start time sits at the left of
the graph and the end time at the right, both computed from the time of day the platform
hands `dashboard_draw()`. The desktop harness pretends the demo burn starts at
`DEMO_CLOCK_START_S` and advances it on the virtual clock; the device build passes the
real time from its RTC instead.

Reload estimate = minutes until the temperature falls out of the optimal zone at the
current rate of fall: `(temp - 205C) / |rate per min|`. It is driven by the 5 min rate
rather than the 15 min one: a regression over 300 samples is far steadier than a short
window, so the estimate holds still instead of jumping, while the 15 min window would
trail a change in the burn by several minutes. It keeps counting through the short flat
spots a real burn has. It shows `--` while the temperature is rising or flat, and `NOW`
once it is already below the optimal zone.

## Adjusting the temperature ranges

Everything hangs off three numbers in `src/config.h`:

```c
#define ZONE_COLD_MAX_C     205.0f   /* Cold/Creosote below this */
#define ZONE_OPTIMAL_MAX_C  370.0f   /* Optimal below this */
#define ZONE_TOO_HOT_MAX_C  470.0f   /* Too Hot below this, above = Overfire */
```

Zone names, colours, graph bands and the boundary labels inside the graph all derive
from them. `GRAPH_MIN_C`/`GRAPH_MAX_C` set the graph's vertical scale, and the
sampling, median window, rate windows and history span live in the same file. All
screen geometry is in `src/ui/layout.h`.

## Layout

```
src/core/     measurement logic, pure C, no I/O: median filter, rate regression,
              history ring, zone/dwell/reload, idle watchdog, engine that publishes
              app_state_t
src/gfx/      software renderer into an RGB565 framebuffer + the embedded font
src/ui/       dashboard layout and drawing, consumes app_state_t only, plus the
              procedural flame and edge fire in flame.c
src/platform/ sensor.h and power.h (shared driver contracts) + desktop/ (raylib
              window, sweep sensor, no-op power driver, burn profiles, screenshot
              harness, selftest) and esp32/ (ESP-IDF project: MAX6675 sensor, ILI9341
              panel driver and the device render loop)
```

## Font

Text is [Cozette](https://github.com/the-moonwitch/Cozette) (MIT, see
`src/gfx/LICENSE-Cozette`), a 6x13 bitmap font, embedded as a 1.2 KB table of
printable ASCII plus `°` and the two trend triangles. `src/gfx/font.{h,c}` are
generated - do not edit them:

```sh
curl -LO https://github.com/the-moonwitch/Cozette/releases/download/v.1.30.0/cozette.bdf
python3 tools/genfont.py cozette.bdf src/gfx/font.h src/gfx/font.c
```

`tools/genfont.py` renders every glyph into a fixed cell (advance wide, ascent +
descent tall) using each glyph's BBX offset, so all characters share one baseline
and the renderer can blit cells without per-glyph metrics. The header it emits
carries the metrics the layout depends on: `FONT_ADV` 6, cap height 8, cell height
13, and `FONT_CAP_TOP`/`FONT_BASELINE` for placing text by its ink rather than by
its cell.

Two Cozette quirks worth knowing before you change the UI:

- `4` and `q` **overhang their 6px cell by one column** into the next character's
  left bearing, so the stored rows are 7 bits wide (`FONT_INK_COLS`) and `gfx_text`
  paints every background cell before any ink, or the next cell would erase it.
- glyphs beyond ASCII (`°` and the trend triangles) are reached through single byte
  aliases (`FONT_CHAR_DEGREE`, `FONT_CHAR_TRIANGLE_UP`, ...), so C strings can name
  them without UTF-8 decoding. Add new ones to `EXTRA_CHARS` in `tools/genfont.py`.
- lower case `m` is three stems with single-pixel arches, which reads as `III` at
  large scales. It is still legible at 1x and 2x, so the duration and reload units
  use it (`23m`, `4m`); check the render before scaling those fields up.

`core/`, `gfx/` and `ui/` never include raylib and are reused verbatim by the ESP32
build. The app always draws at 240x320 1x; the desktop window blits that at 2x with
nearest-neighbour filtering, so the preview is pixel-identical to the device.

`src/platform/esp32/` is that port: it reads the sensor through `sensor_driver_t`,
provides `now_ms` and `clock_s`, and runs the render loop - one band at a time. `gfx`
draws into a buffer covering `FB_BAND_H` rows and clips everything else out, so the
device never needs a full framebuffer:

```c
static uint16_t band[SCREEN_W * FB_BAND_H];          /* 240x20x2 = 9.6 KB */
gfx_t g;
gfx_init(&g, band, SCREEN_W, FB_BAND_H);

for (int y = 0; y < SCREEN_H; y += FB_BAND_H) {
    gfx_set_band(&g, y);
    dashboard_draw(&g, &st, now_ms, clock_s);
    ili9341_write(y, band, FB_BAND_H);               /* push this band to the panel */
}
```

`shot_render_frame()` is that same loop with a copy into a full size buffer in place
of the panel write, so the live window and every screenshot exercise the band path.
Pixel output does not depend on `FB_BAND_H`: rendering 20 rows at a time and all 320
rows at once produce byte-identical PNGs. Bump `FB_BAND_H` to trade heap for fewer
draw passes; it must divide `SCREEN_H`. The border fire is the one effect that
touches every band, so each tongue is bounds-checked against the band before any per
row work runs: a 600C frame with the full border renders as fast as one without it.

That is what makes the display affordable next to WiFi. A full 240x320 RGB565
framebuffer is 150 KB, which fits in a classic ESP32's 520 KB of SRAM on paper but
leaves thin headroom once the WiFi stack has taken its share of the ~250-290 KB of
free heap. The band buffer is 9.6 KB, all measurement state is another 2.6 KB
(`engine_t`), and the whole app is about 15 KB of flash against the ~1 MB a WiFi
build costs on a 4 MB part. Pushing 150 KB to the panel over SPI at 40 MHz takes
about 35 ms, so full redraws top out near 25 fps - comfortably above the flame's
12 fps flicker.


## Idle watchdog

`core/idle.c` watches for a fire that has gone out. Once the flue has stayed at or
below `IDLE_OFF_C` (40) for `IDLE_AFTER_S` (an hour), the device stops driving the
display and only wakes every `IDLE_POLL_S` (60 s) to re-check the temperature; the
first reading back above 40 C wakes it fully. The hour is measured from the last time
the flue was warm, so a stove flapping around the threshold as it dies down is not
left alone early. A sensor fault is not treated as evidence the fire is out: the
device stays awake and shows the fault rather than sleeping through it.

The policy is pure C and fully covered by `--selftest`. The actual sleeping lives
behind `platform/power.h`, mirroring `sensor_driver_t`: the desktop driver is a no-op
that reports it cannot sleep, so the live window only logs the transitions -

```
power: flue cold for an hour, dozing
power: flue warm again, resuming
```

- and the ESP32 build supplies the other three: `sleep_for()` on a timed deep sleep,
plus `display_off()`/`display_on()` to blank and restore the panel. Blanking is the
whole point of the exercise - the backlight is 20-80 mA against the controller's
10-20 uA in sleep - and the display follows the action for the entire doze rather than
blinking once at the transition. The desktop cannot blank a raylib window, so its
drivers are no-ops and the preview draws an `ASLEEP <temp>` screen instead, because an
all black window is indistinguishable from a hung app. That screen is `asleep_2x.png`
in the shot matrix.

Three things matter when porting it:

- **No external RTC chip is needed.** The ESP32's own RTC timer keeps counting through
  deep sleep and resets only on power loss, which is exactly the clock the off timer
  wants. Its source is the internal ~150 kHz RC oscillator unless the board populates
  a 32 kHz crystal, so expect a few percent of drift - irrelevant against a one hour
  threshold, but not against a wall clock.
- **Time of day is a different clock.** The graph header's `5:00pm -> 6:00pm` needs
  SNTP over WiFi, and after a cold boot it is wrong until that sync lands. Store the
  offset in RTC slow memory across sleeps, or accept a stale label for the first second
  after wake.
- **`idle_update()` takes elapsed seconds rather than uptime, and a raw reading rather
  than the engine's 10 s median.** A deep sleep resets the uptime clock, so an uptime
  based off timer would never reach an hour; and a device that has just woken has no
  warmed up filter to publish from.

To watch it doze in the live window, hold the sweep cold with `SPACE` (or nudge it
down with `DOWN`) and wait - the virtual clock keeps running while the sweep is
paused, so a simulated hour passes in about 75 real seconds. The transitions are
logged to stderr, which is unbuffered; logging them to stdout instead means nothing
appears when output is redirected or the process is killed.

## Screenshot harness

Rendering is pure software, so a screenshot is just the framebuffer written to disk:
deterministic, no window manager, no screen-recording permission.

```sh
# a coherent state: replay a burn profile on a virtual clock, render at t=1800s
./build/firemonitor --shot out.png --profile burn --at 1800

# what the live window shows 50 minutes into its sweep
./build/firemonitor --shot out.png --sweep --at 3000

# override published values to check formatting and edge cases
./build/firemonitor --shot out.png --profile toohot --at 600 \
    --set temp=470 rate=+600.0 rate15=-999.0 dwell_s=7200 reload=185.5 flash=1

./build/firemonitor --shot out.png --profile burn --at 900 --scale 1 --grid
./build/firemonitor --shot-window out.png --profile burn --at 1800   # via the real window
```

`--shots-all` renders the whole matrix (each zone, both overfire blink phases, the
exact 205/370/470 thresholds, startup with a partial graph, sensor fault, the widest
and narrowest strings in every field, both 12-hour clock boundaries, and three points
along the live sweep) at both
1x and 2x, and fails if the dashboard drew any pixel off screen. That clip counter is
the automated layout check; the PNGs are for eyeballing.

## Live sweep timing

The window's triangle ramp runs on a virtual clock so it behaves like a real burn:
`SWEEP_RATE_C_PER_MIN` (12) is the simulated ramp rate and `SWEEP_TIME_SCALE` (48) is
how many simulated seconds pass per wall clock second. A full 20 → 600 → 20 °C cycle
therefore takes ~97 simulated minutes — both rate columns read a plausible ±12 °C/min,
zone dwell counts up in minutes, and the hour graph fills with one burn curve — while
still cycling in about two minutes of real time. The overfire blink is
driven by the wall clock, so it stays at a readable 2 Hz regardless of the time scale.
