# firemonitor
<img width="480" height="640" alt="image" src="https://github.com/user-attachments/assets/d98cfb4b-8caa-4f80-91a0-d997fbd5b617" />


Information/warning display for a wood stove, measuring exhaust temperature about
6 inches above the flue outlet with a K-type thermocouple.

The UI and all measurement logic are written once in `src/core/`, `src/gfx/` and `src/ui/`,
run on the desktop for development, and compile unchanged for an ESP32-2432S028R with a
2.8" 240x320 ILI9341 touch display.

## Build and run (macOS)

```sh
brew install raylib
cmake -S . -B build && cmake --build build
./build/firemonitor                 # live window: 480x640, 20C..600C sweep
./build/firemonitor --selftest      # core math checks
./build/firemonitor --shots-all     # render every UI state to shots/
./tools/shots.sh                    # build + shots in one go
```

Live keys: `ESC` quit, `SPACE` hold the sweep, `UP`/`DOWN` nudge the temperature,
a mouse click stands in for a tap on the panel (swap graph/gauge, light a dark screen,
wake from idle, mute the alarm).

## The device (ESP32)

The device is an ESP32-2432S028R ("CYD"): a classic ESP32 with 4 MB of flash and a
2.8" ILI9341 wired to the HSPI pins. The ESP-IDF project lives in `src/platform/esp32/`
and compiles the same `core/`, `gfx/` and `ui/` files as the desktop build:

```sh
. ~/esp/esp-idf/export.sh                         # ESP-IDF v6.1, installed under ~/esp
cd src/platform/esp32 && idf.py -B ../../build/esp32 build
```

### Updating it

**Over the air is the way to update the device.** Only the very first flash needs the USB
cable; after that it just has to be on the network and awake.

```sh
tools/ota.sh                    # build it, then push it to the device
```

That is the whole process. The script compiles the firmware, POSTs it to the device,
waits for the device to reboot into it, and says so - about ten seconds end to end for a
megabyte. Point it at another address with an argument or `FIREMONITOR_HOST`, skip the
build with `--no-build` after building by hand, and set `FIREMONITOR_TOKEN` if
`FM_OTA_TOKEN` is configured on the device.

Two things can get in the way. If the panel is dark the device is dozing, and a dozing
device drops its WiFi - tap the panel to wake it, then push again. And nothing is at risk
if a push goes wrong: the old firmware stays in the other slot as a fallback, so the worst
case is one reboot. The details, and what to do when it misbehaves, are in
[Updating over the air](#updating-over-the-air).

### First flash (once, on the cable)

The partition table and the bootloader can only go on over USB, so the first flash is the
one that needs the cable - and every one after it does not:

```sh
cd src/platform/esp32
idf.py -B ../../build/esp32 -p /dev/ttyUSB0 flash monitor
```

The sensor is a MAX6675 K-type converter on the VSPI pins (SCLK 18, MISO 19, CS 27),
behind the same `sensor_driver_t` the desktop sweep implements. A MAX6675 only converts
while its chip select is high and needs up to 220 ms to finish, so `main/max6675.c`
reads the chip every 250 ms and serves the cached value between reads while the engine
keeps sampling at `SAMPLE_HZ` (20 - one sample per 50 ms frame) into a median over
`MEDIAN_WINDOW_S` (5 s); polling it faster would starve the conversion and freeze
the reading at its boot value. The engine runs on the wall clock - a real flue cannot be
accelerated - and an open thermocouple raises `fault`, which the big number's slot shows as
`SENSOR FAULT`. A read that *fails* is fed to the engine as a fault too, and for the same
reason: the engine only ever learns the sensor is dead through a sample, so a driver that
cannot read the chip raises `SENSOR FAULT` and the chirp rather than leaving the display
frozen on its last median while the flue climbs unheard. The idle watchdog puts the
device into light sleep once the flue has been cold for `IDLE_AFTER_S` (see below), the
graph's clock label runs on `DEMO_CLOCK_START_S` because there is no SNTP yet, and
`main/ili9341.c` owns the panel wiring and its MADCTL rotation; the loop logs fps and
free heap every 10 s.

### Touch

The panel's resistive touch is an XPT2046 (SCLK 25, MOSI 32, MISO 39, CS 33, pen IRQ 36)
behind `touch_driver_t`, the way the MAX6675 sits behind `sensor_driver_t`. Its pins are a
third set of SPI pins on a board with two free SPI hosts, both taken (HSPI for the panel,
VSPI for the MAX6675), so `main/xpt2046.c` bit-bangs it: a press check is one 8 bit
command and 16 clocks of reply, about 70 µs, and the position two more of the same, which
is nothing next to the 35 ms pushing a frame costs. The clock runs at about 400 kHz against
the chip's 2.5 MHz rating. Pressure on the chip's Z1 channel above 400 counts (12 bit)
means a finger is down; the raw axes are scaled from the panel's 300..3800 usable span
into screen pixels, with the axis swap and flips that the mounted panel needs
(`TOUCH_SWAP_XY` etc. in the file). `core/tap.c` turns contact into taps: the first poll
that sees a press is the tap, a finger held down never repeats, and a press within
`TAP_REPEAT_MS` of the last tap is the same touch, because a resistive panel chatters as
pressure varies.

A tap does one of three things. On a running device it swaps the lower panel between the
hour graph and the half gauge (`ui/gauge.c`): a 180° dial in the graph's slot in three
equal wedges - yellow for cold, green for optimal, and one from orange to red that
covers too hot and overfire together, since on a stove they are one warning that gets
more urgent. Each wedge is 60° whatever its temperature span, so the needle moves at a
different rate through each, linear within a wedge. The wedges run in to the white hub
inside a slim slate bezel, with a red needle edged in black pointing at the live
temperature, dimming in step with the number's overfire blink and hidden on a sensor
fault. On a dozing device it only wakes the display and restarts the idle countdown,
leaving the view as it was, so the tap that wakes it does not also switch it. And if an
alarm is active, the same tap silences it for five minutes (see Alarm below).

### WiFi and MQTT

The device joins the LAN as a station and publishes the median as a plain number on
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
heap, the update endpoint and its task another 10 KB or so, and the binary grows to
1015 KB into a 1984 KB app slot (see Updating over the air below). While the
device dozes the link is down on purpose (light sleep powers the radio anyway), so the
broker sees it go offline between polls and the far side shows the last retained value.

To read it in Gladys: Settings -> Services -> MQTT pointed at the same broker
(`mqtt://192.168.1.1:1883`, user `admin`), then the MQTT discovery page lists "Flue
monitor" with its temperature feature.

### Updating over the air

This is the reference for [the two-line update above](#updating-it). `main/ota.c` serves
one endpoint - `POST /ota` - that takes a whole firmware over the LAN, writes it into the
app slot that is *not* running and reboots into it:

```sh
tools/ota.sh                     # build, then push to $FIREMONITOR_HOST or 192.168.1.183
tools/ota.sh 192.168.1.50        # build, then push to that address
tools/ota.sh --no-build          # push what is already built
```

The push is a plain `curl`, so any machine on the network will do:

```sh
curl -X POST --data-binary @src/build/esp32/firemonitor.bin http://192.168.1.183/ota
```

On the device it looks like this - about six seconds for a megabyte, then a reboot:

```
I (00:00:14.243) ota: uploading 1015232 bytes into ota_1
I (00:00:20.723) ota: uploaded 1015232 bytes into ota_1, rebooting
rst:0xc (SW_CPU_RESET),boot:0x17 (SPI_FAST_FLASH_BOOT)
I (470) boot: Loaded app from partition at offset 0x200000
I (00:00:33.174) ota: ota_1 kept: the previous slot stays as the fallback
```

What it comes down to:

- **Two app slots, not one.** `partitions.csv` splits the 4 MB into NVS, the OTA data and
  two 0x1F0000 slots, where the build used to have a single 1 MB factory partition. The
  binary is 1015 KB, so either slot has half its space free.
- **The old firmware is the fallback.** `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` boots a
  freshly uploaded app as "pending verify"; the loop calls `ota_mark_valid()` at its
  first heartbeat, ten seconds in, and if the device resets before that the bootloader
  goes back to the previous slot. So a bad upload costs one reboot, not the device - this
  was tested by accident, by opening the console and resetting the board inside the
  ten seconds.
- **A push is itself proof of life, and has to count as one.** IDF refuses to start an
  update while the running app is still pending verify
  (`ESP_ERR_OTA_ROLLBACK_INVALID_STATE`), which leaves a ten second window after every
  update where the next push is thrown back - exactly where a second push lands. So the
  handler calls `ota_mark_valid()` before `esp_ota_begin()`: a device that booted, joined
  the network and is answering HTTP has confirmed itself, and marking it also makes it
  the fallback the next boot rolls back to. Three pushes back to back is the test.
- **`esp_ota_end()` validates the image.** A truncated or corrupt upload stops there and
  the running firmware is never touched; a client that vanishes half way aborts and
  leaves the slot exactly as it was.
- **The token is optional but not pointless.** With `FM_OTA_TOKEN` set, the POST has to
  carry it in an `X-OTA-Token` header or it is turned away with a 403. Leave it empty and
  the endpoint is open to the whole network - which is also anyone who can reach the
  device being able to replace its firmware. `tools/ota.sh` reads `FIREMONITOR_TOKEN`.
- **A dozing device cannot be updated**, because the doze takes the radio down. Tap the
  panel to wake it first, then push. An upload in flight holds the doze off
  (`ota_busy()`), so a flue going cold mid-transfer cannot pull the link out from under
  it, and the endpoint is brought back up on every resume rather than trusting the
  listening socket to have survived the link going down.
- **A cabled flash after an OTA can look like it did not take.** `idf.py flash` writes
  ota_0, and it also writes `ota_data_initial.bin` at 0xd000, which puts the bootloader
  back on ota_0. A hand-run esptool that skips that address writes the app while the OTA
  data still points at the *other* slot, and the device keeps booting the old one: erase
  0xd000, or use `idf.py flash`.

### Board reference

The whole board, because "is that pin still free" comes up every time something gets
added. The interfaces on it:

| Interface | What it is |
|---|---|
| ESP32-WROOM-32E | The main control: everything below hangs off it |
| microSD slot | Storage for characters, pictures and audio files |
| RGB LED | Red, green and blue, each on its own IO |
| Serial port | 1.25 mm 4P for an external USB-serial module: debugging and downloading |
| Battery | 1.25 mm 2P for a 3.7 V polymer lithium cell, charged on board - mind the polarity |
| BOOT key | Held at power on (or held while RESET is tapped) it enters download mode; otherwise an ordinary button |
| Type-C | Power and downloading, wired to the one-click download circuit |
| RESET key | Resets the ESP32 and, with it, the LCD |
| Expand pin | 1.25 mm 2P: GND, 3.3V and IO35, which is input only |
| Speaker | 1.25 mm 2P into the audio power amplifier |
| SPI peripheral | 1.25 mm 4P for SPI devices - the same bus as the microSD slot - or ordinary IO |

And every device on the board against the pin it takes, with what this build does with
it:

| Onboard device | Pin | Use here |
|---|---|---|
| LCD | IO15 | chip select, low active - `ili9341.c` |
| | IO2 | command/data: high data, low command |
| | IO14 | SPI clock |
| | IO13 | SPI write data |
| | IO12 | SPI read data - unused, the panel is only ever written |
| | EN | panel reset, shared with the module's own reset, so `ili9341.c` resets it through SWRESET |
| | IO21 | backlight, high = lit |
| Touch | IO25 | SPI clock - `xpt2046.c`, bit-banged |
| | IO32 | write data |
| | IO39 | read data |
| | IO33 | chip select, low active |
| | IO36 | pen interrupt, low active, and the wake source a tap ends the doze through |
| RGB LED | IO22 | red, common anode so low = on - unused |
| | IO16 | green, likewise - unused |
| | IO17 | blue, likewise - unused |
| microSD | IO5 | card select, low active - `ili9341_init()` parks it high, see below |
| | IO23 | write data - free, the thermocouple has nothing to write |
| | IO18 | SPI clock - the MAX6675's clock |
| | IO19 | read data - the MAX6675's MISO |
| Audio | IO4 | amplifier enable, low = on - `main/audio.c` gates it on the alarm |
| | IO26 | square wave into the amplifier - `main/audio.c` |
| KEY | IO0 | the BOOT key: download mode select |
| | EN | the RESET key |
| Serial port | TXD0 (IO1) | the console the log goes out on |
| | RXD0 (IO3) | the console the log comes in on |
| Battery | IO34 | battery voltage ADC, input only - unused |
| SPI peripheral | IO27 | chip select, low active - the MAX6675's CS; the rest of the header is IO18/IO19/IO23 above |
| Expand pin | IO35 | input only - unused |

What that comes down to for this build:

- **The thermocouple sits on the SPI peripheral header**, the 1.25 mm 4P beside the
  slot, and that header is the microSD's own bus: clock and read data are IO18 and IO19,
  with the chip select on the header's own IO27. A card left in the slot would talk over
  the MAX6675, which is why `ili9341_init()` drives IO5 high before the first frame.
- **Almost every pin is spoken for.** The RGB LED has IO22, IO16 and IO17; the slot and
  its header have IO5, IO18, IO19 and IO23; IO34 and IO35 are input only; the keys have
  IO0 and EN; the log has IO1 and IO3; the alarm has IO4 and IO26. Nothing is left over,
  so the next peripheral has to share a bus or a pin.
- **The speaker header is an amplifier output, not a buzzer header.** It is a bridge
  output from an 8002-series amp (marked `8002ECQD824`), so the two pins are the two
  halves of the bridge: neither is ground, and the load goes across them. It wants a
  4-8 Ω speaker; a passive piezo will sound, an active buzzer will not, because the
  amp's input is AC-coupled and no DC reaches the output. Driving it takes both audio
  pins - IO26 for the signal, IO4 held low to enable the amp - which is what
  `main/audio.c` does behind `audio_driver_t` (see Alarm below).
- **The Type-C socket will not take a C-to-C cable.** The board has no 5.1 kΩ pull-downs
  on CC1/CC2, so a C-to-C source - a charger, a monitor, a computer - never turns VBUS
  on and the board does not power up at all. Any A-to-C cable works, from any source.

## What it shows

| Panel | Content |
|---|---|
| Big number | Exhaust temperature, median over the last 5 s, in the zone's colour. In overfire it blinks red at 2 Hz, between bright and a dim ghost; a sensor fault prints `SENSOR FAULT` in its place |
| Two columns | `RATE 5MIN` and `RATE 15MIN`: the average rate of change over the last 5 and the last 15 minutes in °C/min (least squares over 1 Hz points), each with an up/down triangle and a `°C` suffix, orange for rising, blue for falling |
| Graph | Last hour (15 s per column) with the zone bands as horizontal bars, labelled with the temperature at each boundary, the live temperature beside the newest sample, and the clock span it covers |
| Gauge | In the graph's slot once the panel is tapped: a 180° dial in three equal 60° wedges - yellow, green, and orange fading to red across too hot and overfire - running in to the hub inside a slim slate bezel, with a red needle edged in black on the white hub at the live temperature, moving at a different rate through each wedge. A second tap brings the graph back |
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
              history ring, zone/dwell/reload, idle watchdog, tap detection, screen
              blanking policy, alarm policy, engine that publishes app_state_t
src/gfx/      software renderer into an RGB565 framebuffer + the embedded font
src/ui/       dashboard layout and drawing, consumes app_state_t only, plus the
              procedural flame and edge fire in flame.c and the half gauge in gauge.c
src/platform/ sensor.h, touch.h, power.h and audio.h (shared driver contracts) +
              desktop/ (raylib window, sweep sensor, mouse as the panel, no-op power
              and audio drivers, burn profiles, screenshot harness, selftest) and
              esp32/ (ESP-IDF project: MAX6675 sensor, XPT2046 touch, ILI9341 panel
              driver, LEDC speaker driver, light sleep power driver, the OTA endpoint
              and the device render loop)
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
below `IDLE_OFF_C` (40) for `IDLE_AFTER_S`, the device stops driving the display and
only wakes every `IDLE_POLL_S` (60 s) to re-check the temperature; the first reading
back above 40 C wakes it fully. The count is measured from the last time the flue was
warm, so a stove flapping around the threshold as it dies down is not left alone
early. A sensor fault is not treated as evidence the fire is out: the device stays
awake and shows the fault rather than sleeping through it. A tap on the panel wakes it
too (`idle_touch()`), and restarts the count from the tap, so a display someone is
looking at stays on for another full `IDLE_AFTER_S` even though the flue is still cold.

`IDLE_AFTER_S` is ten minutes: the flue has to sit at or below 40 °C that long before
the display goes dark.

The policy is pure C and fully covered by `--selftest`. The actual sleeping lives
behind `platform/power.h`, mirroring `sensor_driver_t`: the desktop driver is a no-op
that reports it cannot sleep, so the live window only logs the transitions, the doze's
and the panel's -

```
power: flue cold for the threshold, dozing
screen: off
power: tapped, resuming
power: running
screen: on
```

- and the ESP32 build (`main/power.c`) supplies the real one: `sleep_for()` on light
sleep, plus `display_off()`/`display_on()` to blank and restore the panel. Blanking is
the whole point of the exercise - the backlight is 20-80 mA against the controller's
under a milliamp in sleep - and the display follows the action for the entire doze
rather than blinking once at the transition. The desktop cannot blank a raylib window,
so its drivers are no-ops and the preview draws an `ASLEEP <temp>` screen instead,
because an all black window is indistinguishable from a hung app. That screen is
`asleep_2x.png` in the shot matrix.

On the device a doze looks like this in the log:

```
I (00:10:00.910) net: link down for the doze
I (00:10:00.911) firemonitor: flue cold for 600s, dozing: poll every 60s
I (00:11:00.976) firemonitor: 0 fps, 199 KB free heap, wifi down, mqtt down, dozing
I (00:12:01.237) firemonitor: 0 fps, 199 KB free heap, wifi down, mqtt down, dozing
```

What it comes down to:

- **Light sleep, not deep sleep.** RAM and the `esp_timer` clock survive light sleep,
  so the loop resumes exactly where it parked - the engine, the history, the panel
  driver and the idle state are all still there, and `now_ms` still reads wall time
  because IDF corrects `esp_timer` for the time spent asleep on wake. Deep sleep would
  be a reboot on every poll, with the panel bring-up, the 250 ms MAX6675 warm-up and a
  cold engine each time. The power difference between the two is lost next to the
  backlight and a 20 fps render loop. (Log timestamps come from the system timer for
  the same reason: the FreeRTOS tick stops in light sleep, so tick stamps would read
  minutes behind across a doze.)
- **The doze sleeps in 100 ms slices** (`IDLE_TOUCH_POLL_MS`) and checks the panel
  between them, so a tap ends it while the finger is still down rather than at the
  next temperature poll. On top of that the XPT2046's pen interrupt line (GPIO 36) is
  an ext0 wake source: the chip holds it low from a touch until a conversion reads it,
  so a tap wakes the ESP32 at once. If the line ever wakes the chip without a touch
  three times running - a board without its pull-up - the driver stops trusting it and
  relies on the slices alone.
- **WiFi and MQTT are stopped for the doze** (`net_suspend()`): light sleep powers the
  radio down and the connection cannot survive it. A poll that finds the flue still
  cold goes straight back to sleep without bringing the link up; a resume does, and
  the first reading goes out as soon as the broker is back.
- **The engine starts over on resume.** While dozing the loop feeds it one sample a
  poll, so the median would take dozens of polls to notice a relight (the idle
  watchdog runs on the raw reading for that reason) and the rate windows would blend
  samples taken a minute apart into windows measured in seconds. Resuming re-inits it
  exactly as at boot: `--` for ten seconds, then the number, rates appearing as their
  windows fill, and the graph filling from the right.
- **Time of day is still a different clock.** The graph header needs SNTP over WiFi,
  which the device does not have yet.

To watch it doze in the live window, hold the sweep cold with `SPACE` (or nudge it
down with `DOWN`): the virtual clock keeps running while the sweep is paused, so ten
simulated cold minutes pass in about 12 real seconds; a click on the window wakes it.
The transitions are logged to stderr, which is unbuffered; logging them to stdout
instead means nothing appears when output is redirected or the process is killed.

## Screen blanking

The idle watchdog is about a fire that has gone out. This is the other case: the fire is
fine, the device is fine, and the panel is still lit in the corner of the room for no
reason. `core/blank.c` runs the panel on a duty cycle while **everything else carries on
exactly as before** - the sensor is still sampled at `SAMPLE_HZ`, the median is still
published, the graph still fills, and an overfire still alarms. Nothing sleeps. Only the
backlight and the panel's own drive go out.

| State | Panel |
|---|---|
| Optimal, and falling on the 5 min rate | Dark for 10 min, then lit for 10 s, repeating |
| Optimal, rising or flat | Lit |
| Cold - bringing the fire up, or dying down | Lit |
| Too hot, either way | Lit |
| Overfire | Lit |
| A sensor fault, or a filter still warming up | Lit |

That is one table in `core/blank.c` - a row per zone, a column per 5 min trend, each cell
a duty cycle - so giving another state its own cycle is a change to that one cell:

```c
static const blank_duty_t POLICY[ZONE_COUNT][3] = {
    /*                falling  flat     rising */
    [ZONE_COLD]     = {LIT,     LIT,     LIT},
    [ZONE_OPTIMAL]  = {CYCLE,   LIT,     LIT},
    [ZONE_TOO_HOT]  = {LIT,     LIT,     LIT},
    [ZONE_OVERFIRE] = {LIT,     LIT,     LIT},
};
```

`LIT` is `{0, 0}` - never blank - and `CYCLE` is `{BLANK_OFF_MS, BLANK_ON_MS}`. A new
`CYCLE` for "optimal and rising" is a new cell with its own two numbers, and nothing
else in the tree changes. The three timings live in `src/config.h` next to the zones:

```c
#define BLANK_OFF_MS 600000u /* dark for this long between looks */
#define BLANK_ON_MS 10000u   /* then lit for this long, and repeat */
#define BLANK_PEEK_MS 60000u /* a tap lights the panel for this long, whatever else */
```

Three properties the policy has that are worth keeping if you touch it:

- **Every cycle opens lit.** Entering a dimmable state runs its lit phase first, so a
  burn whose 5 min rate flaps around flat can keep the panel on but can never blink it
  off. Leaving the state lights the panel at once, and coming back starts a fresh cycle
  rather than resuming the old one.
- **A state the policy cannot read stays lit.** No temperature, no rate yet, or a fault,
  means there is no zone or trend to look up, and blanking on a guess would hide the
  very reading - or the fault - the device is still taking.
- **The dark phase still watches the fire.** The 10 s look is only the display; if the
  burn leaves optimal while the panel is dark, the policy changes and the panel lights
  at once. Overfire lights it immediately, and it alarms as usual either way.

**A tap on a dark panel lights it for `BLANK_PEEK_MS` (60 s)** and does nothing else: the
view stays as it was, exactly as it does for the tap that ends an idle doze, so the tap
that wakes the screen does not also switch it. A tap while the panel is already lit
swaps the graph for the gauge as usual *and* arms the same 60 s, so a tap that arrives
near the end of a 10 s look is not cut off mid read. The tap restarts the cycle as well,
so the dark that follows the look is the same span every time rather than whatever
happened to be left of the old phase: `BLANK_OFF_MS` less the part of the look that
outlasted the lit window, which is 550 s with the defaults.

On the device the panel is genuinely off, not showing black: `display_off()` is
`ili9341_sleep(true)`, which drops the backlight pin (IO21) and sends `SLPIN`, so the
controller shuts its own drive down. That is the same call the idle doze makes, and
`display_on()` pays the same price - `SLPOUT`'s 120 ms before frame data is accepted,
and GRAM is gone, so the loop repaints a full frame before it relights the backlight.
Once per 610 s that is nothing. The log marks both ends:

```
I (01:12:03.401) firemonitor: screen off
I (01:12:13.401) firemonitor: 0 fps, 189 KB free heap, wifi -44 dBm, mqtt up, screen off
I (01:22:03.519) firemonitor: screen on
```

The heartbeat reads `0 fps` for as long as the panel is dark because the loop has
nothing to push; the device is still sampling, still publishing, and still ready to
alarm.

The policy is pure C and covered by `--selftest`: the whole table, the cycle's phases at
both edges, the tap's look and its expiry, and every state that has to stay lit. In the
live window it runs on the wall clock like the alarm does - at `SWEEP_TIME_SCALE` the
virtual clock would run a ten minute dark phase past in twelve seconds and the preview
would strobe. What that means in practice: the sweep crosses the optimal band falling in
about 17 s of real time, so the panel goes dark for the last 7 s of that descent, every
two minutes. The transitions are logged to stderr (`screen: off`), and a click buys the
60 s look. `screen_off_2x.png` is the stand-in screen in the shot matrix, next to
`asleep_2x.png`.

## Alarm

Two states are worth hearing and not only seeing, and `core/alarm.c` is the policy for
both: a **sensor fault**, which would otherwise sit unnoticed on a display nobody is
looking at, chirps every ten seconds, and **overfire** plays a two tone alarm for as long
as it lasts. The fault wins if both are true - with no reading, the zone is not a
measurement - and a filter that is still warming up is not a fault.

| State | Sound |
|---|---|
| Sensor fault | Two 3000 Hz blips, 400 ms each with a 100 ms gap, every 10 s |
| Overfire | 800 Hz and 1000 Hz alternating, 250 ms each, for as long as it lasts |
| Anything else | Silent, and the amplifier is powered down |

The amplifier is only powered while there is something to say. It idles at a few
milliamps and hisses, so that is worth doing for its own sake, and it is also what keeps
the speaker silent through the idle doze: nothing sounds while the panel is blank. The
first sound of an episode waits `ALARM_AMP_LEAD_MS` after the amplifier is enabled,
because the chip needs that long to come out of shutdown and would otherwise swallow the
start of the chirp.

Patterns are computed from `now_ms` rather than played for a duration, so nothing ever
blocks the render loop: `alarm_update()` says what should be sounding now and the
platform makes it so. The loop applies the **tone before the amplifier**: on the way
down the note stops before the amp is powered off, so it is not cut off mid tone, and
when a mute expires the amp comes back onto a signal that is already running. The start
of an episode is the other way round on purpose - the amplifier first, the tone
`ALARM_AMP_LEAD_MS` later. Since all of it is sampled once a frame, the blips and gaps
are quantised to the frame period - which is why the blips run to hundreds of
milliseconds rather than something the loop could step straight over.

The waveform lives behind `platform/audio.h`, mirroring `power.h` and `touch.h`. The
desktop has no speaker, so its driver does nothing and the live window logs the policy's
decisions instead (`audio: amplifier on`); the ESP32 drives a square wave on IO26 with
LEDC into the 8002 amplifier behind the speaker header, with the amp's enable on IO4.

```
I (00:00:00.639) audio: speaker on IO26, amplifier enable on IO4 (low = on)
I (00:00:00.842) max6675: first frame 0x7FFD -> 1023.75C (thermocouple open)
I (00:00:00.851) firemonitor: amplifier on
```

The policy is pure C and covered by `--selftest`: the chirp's phases and period, the
alarm's alternation, the lead before the first sound, a fault on top of an overfire
still reading as the fault, and the mute falling due and running out.

**A tap on the panel silences it for five minutes** (`ALARM_MUTE_MS`), amplifier
included. The tap counts whenever an alarm is active rather than only while a tone is
audible: during a fault the chirp occupies 0.9 s of every 10, and insisting the tap
land inside one of them would make the one control the panel has nearly unusable. So a
tap that swaps the view during a fault silences the chirp with it, and a tap while it is
already muted starts the five minutes over, so repeated taps keep pushing the silence
out. The mute is a window rather than a reprieve for the episode that caused it, so a
second overfire inside it stays silent too; when it runs out, whatever is sounding
picks up again mid-pattern.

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

# the gauge instead of the graph, as a tap would switch it
./build/firemonitor --shot out.png --profile burn --at 900 --set temp=300 view=gauge

./build/firemonitor --shot out.png --profile burn --at 900 --scale 1 --grid
./build/firemonitor --shot-window out.png --profile burn --at 1800   # via the real window
```

`--shots-all` renders the whole matrix (each zone, both overfire blink phases, the
exact 205/370/470 thresholds, startup with a partial graph, sensor fault, the widest
and narrowest strings in every field, both 12-hour clock boundaries, three points
along the live sweep, and the gauge with its needle in every zone, in both blink
phases, hidden on a fault and clamped at both ends of the scale, the two blank screens
- the idle doze and the blank policy's dark phase) at both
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
