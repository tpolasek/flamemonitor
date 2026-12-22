#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "config.h"
#include "core/alarm.h"
#include "core/blank.h"
#include "core/engine.h"
#include "core/idle.h"
#include "core/tap.h"
#include "gfx/gfx.h"
#include "platform/audio.h"
#include "platform/esp32/main/ili9341.h"
#include "platform/esp32/main/net.h"
#include "platform/esp32/main/ota.h"
#include "platform/power.h"
#include "platform/sensor.h"
#include "platform/touch.h"
#include "ui/dashboard.h"

#define SAMPLE_MS (1000 / SAMPLE_HZ)
/* The flame flickers at 12 fps (FLAME_FRAME_MS), so 20 fps shows every flicker
 * without spinning the core for nothing. */
#define FRAME_MS 50
#define HEARTBEAT_S 10
#define POLL_MS (IDLE_POLL_S * 1000u)

static const char *TAG = "firemonitor";

/* .bss, not the main task stack: the engine is 2.6 KB and the band 9.6 KB. The band
 * is word aligned so the SPI driver can DMA it straight off this buffer. */
static engine_t engine;
static app_state_t st;
__attribute__((aligned(4))) static uint16_t band[SCREEN_W * FB_BAND_H];

/* No SNTP yet, so the graph's clock label runs on the demo clock exactly as the
 * preview does; the device build hands the RTC time over once WiFi is up. */
static uint32_t demo_clock_s(uint32_t sim_ms)
{
    return (DEMO_CLOCK_START_S + sim_ms / 1000u) % 86400u;
}

/* Parks until the next temperature poll in slices no longer than IDLE_TOUCH_POLL_MS,
 * checking the panel between them so a tap ends the doze while the finger is still
 * down. If the chip cannot sleep, the slice is waited out instead so the loop does
 * not spin against a blank panel. */
static void doze(const touch_driver_t *touch, const power_driver_t *power)
{
    for (unsigned slept = 0; slept < POLL_MS; slept += IDLE_TOUCH_POLL_MS) {
        unsigned slice = POLL_MS - slept;
        if (slice > IDLE_TOUCH_POLL_MS) slice = IDLE_TOUCH_POLL_MS;
        if (!power->sleep_for(slice)) {
            vTaskDelay(pdMS_TO_TICKS(IDLE_TOUCH_POLL_MS));
            return;
        }
        touch_point_t p;
        if (touch->read(&p)) return;
    }
}

void app_main(void)
{
    const sensor_driver_t *drv = sensor_driver();
    const touch_driver_t *touch = touch_driver();
    const power_driver_t *power = power_driver();
    const audio_driver_t *audio = audio_driver();
    idle_state_t idle;
    tap_state_t tap;
    alarm_state_t alarm;
    blank_state_t blank;

    ESP_LOGI(TAG, "%dx%d in %d row bands, idle after %us cold", SCREEN_W, SCREEN_H,
             FB_BAND_H, (unsigned)IDLE_AFTER_S);

    ESP_ERROR_CHECK(ili9341_init());

    /* a failed sensor still leaves the dashboard running with a fault on screen */
    drv->init();
    touch->init();
    audio->init();

    /* bring up is asynchronous: the panel and the sensor do not wait for the network */
    ESP_ERROR_CHECK(net_start());

    /* the update endpoint listens before the link is up, so it is reachable the moment
     * WiFi connects. A device that cannot start it is still a working monitor */
    esp_err_t ota_err = ota_start();
    if (ota_err != ESP_OK) ESP_LOGW(TAG, "no update endpoint: %s", esp_err_to_name(ota_err));

    static gfx_t g;
    engine_init(&engine);
    idle_init(&idle);
    tap_init(&tap);
    alarm_init(&alarm);
    blank_init(&blank);
    gfx_init(&g, band, SCREEN_W, FB_BAND_H);

    const int64_t t0_us = esp_timer_get_time();
    int64_t next_frame_us = t0_us;
    int64_t next_beat_us = t0_us + HEARTBEAT_S * 1000000LL;
    uint32_t next_sample = 0;
    uint32_t last_sent_ms = 0;
    float last_sent = 0.0f;
    unsigned frames = 0;
    bool backlit = false, layout_reported = false, was_online = false, have_sent = false;
    bool asleep = false, amp_on = false, panel_lit = true;
    unsigned sounding_hz = 0;
    sensor_reading_t raw = {false, false, 0.0f};

    for (;;) {
        uint32_t now_ms = (uint32_t)((esp_timer_get_time() - t0_us) / 1000);

        /* a tap wakes a dozing device and leaves the view as it was, and so does a tap
         * that lights a dark panel; otherwise it swaps the hour graph for the gauge.
         * Either way it silences a sounding alarm */
        touch_point_t point;
        if (tap_update(&tap, touch->read(&point), now_ms)) {
            bool lit_it = blank_touch(&blank, now_ms);
            if (idle_touch(&idle, now_ms / 1000u) == IDLE_WAKE) {
                ESP_LOGI(TAG, "tap at (%d, %d), resuming", point.x, point.y);
            } else if (lit_it) {
                ESP_LOGI(TAG, "tap at (%d, %d), screen on for %us", point.x, point.y,
                         (unsigned)(BLANK_PEEK_MS / 1000u));
            } else {
                st.view = (st.view == VIEW_GAUGE) ? VIEW_HISTORY : VIEW_GAUGE;
                ESP_LOGI(TAG, "tap at (%d, %d), %s", point.x, point.y,
                         (st.view == VIEW_GAUGE) ? "gauge" : "graph");
            }
            if (alarm_mute(&alarm, now_ms)) {
                ESP_LOGI(TAG, "alarm muted for %us", (unsigned)(ALARM_MUTE_MS / 1000u));
            }
        }

        /* skip ahead rather than catch up thousands of samples after a stall - and
         * after a 60 s doze, which is a stall by construction. Signed, because
         * next_sample normally sits one sample ahead of now and a frame that lands
         * early must not read as five seconds of catching up to do */
        if ((int32_t)(now_ms - next_sample) > 5000) next_sample = now_ms;
        while ((int32_t)(now_ms - next_sample) >= 0) {
            /* a read that fails is a fault rather than a gap: the engine only ever
             * learns the sensor is dead through a sample, and without one the display
             * would freeze on the last median while the flue climbed unheard */
            sensor_reading_t r;
            if (!drv->read(&r, next_sample)) {
                r.valid = false;
                r.fault = true;
                r.celsius = 0.0f;
            }
            raw = r;
            engine_sample(&engine, &r, next_sample);
            next_sample += SAMPLE_MS;
        }
        engine_publish(&engine, &st, now_ms);

        /* the watchdog runs on the raw reading, not the 10 s median: a device that
         * has been dozing feeds the filter one sample a poll, so the median would
         * take many polls to notice a relight */
        idle_action_t act = idle_update(&idle, raw.valid && !raw.fault, raw.celsius,
                                        now_ms / 1000u);
        /* a firmware is landing over the link the doze would take down with it */
        if (ota_busy()) act = IDLE_RUN;

        /* the link is dropped for the whole doze, not just at the transition, so it
         * follows the action rather than the log */
        if (act == IDLE_SLEEP && !asleep) {
            net_suspend();
            asleep = true;
            ESP_LOGI(TAG, "flue cold for %us, dozing: poll every %us", (unsigned)IDLE_AFTER_S,
                     (unsigned)IDLE_POLL_S);
        } else if (asleep && act != IDLE_SLEEP) {
            net_resume();
            /* the socket may not have survived the link going down, and a device that
             * has dozed once must still be updatable */
            esp_err_t ota_err = ota_start();
            if (ota_err != ESP_OK) ESP_LOGW(TAG, "update endpoint back up: %s",
                                            esp_err_to_name(ota_err));
            /* the engine would otherwise blend samples taken a minute apart into
             * windows measured in seconds: it starts over, as it does at boot, and so
             * does the blank policy, which has a whole new burn to look at */
            engine_init(&engine);
            blank_init(&blank);
            asleep = false;
            ESP_LOGI(TAG, "resuming");
        }

        /* One flag drives the panel. A doze blanks it for its whole length; while the
         * device runs, core/blank.c decides, and it only ever blanks a burn with
         * nothing to watch. Everything else carries on regardless - the sensor, the
         * publisher and the alarm - so the device is never asleep here */
        bool lit = !asleep && blank_update(&blank, &st, now_ms);
        if (lit != panel_lit) {
            if (lit) power->display_on();
            else power->display_off();
            /* sleep in drops the panel's GRAM, so relight only once a whole frame is
             * back on it */
            if (lit) backlit = false;
            panel_lit = lit;
            ESP_LOGI(TAG, "screen %s", lit ? "on" : "off");
        }

        /* nothing sounds while the device dozes, so the amplifier is powered down with
         * everything else rather than left hissing through the doze */
        alarm_sound_t snd = alarm_update(&alarm, &st, now_ms);
        if (asleep) {
            snd.amp_on = false;
            snd.hz = 0;
        }
        /* the tone before the amplifier: on the way up the amp wakes onto a signal that
         * is already running, and on the way down it is not cut off mid note */
        if (snd.hz != sounding_hz) {
            if (snd.hz) audio->tone(snd.hz);
            else audio->quiet();
            sounding_hz = snd.hz;
        }
        if (snd.amp_on != amp_on) {
            audio->amp(snd.amp_on);
            amp_on = snd.amp_on;
            ESP_LOGI(TAG, "amplifier %s", amp_on ? "on" : "off");
        }

        /* nothing to push while the panel is blanked */
        if (panel_lit) {
            for (int y = 0; y < SCREEN_H; y += FB_BAND_H) {
                gfx_set_band(&g, y);
                dashboard_draw(&g, &st, now_ms, demo_clock_s(now_ms));
                ili9341_write(y, band, FB_BAND_H);
            }
            frames++;

            /* the same layout self-check --shots-all runs on the desktop */
            if (!layout_reported) {
                layout_reported = true;
                if (g.clipped) ESP_LOGW(TAG, "LAYOUT OVERFLOW: %d px drawn off screen", g.clipped);
            }
            /* only light the panel once a whole frame is on it */
            if (!backlit) {
                ili9341_backlight(true);
                backlit = true;
            }
        }

        int64_t beat_us = esp_timer_get_time();
        if (beat_us >= next_beat_us) {
            /* one full heartbeat of sampling, rendering and publishing is what it takes
             * to trust a newly uploaded firmware; until then a reset rolls it back */
            ota_mark_valid();
            char link[40];
            net_status(link, sizeof link);
            ESP_LOGI(TAG, "%u fps, %u KB free heap, %s%s", frames / HEARTBEAT_S,
                     (unsigned)(esp_get_free_heap_size() / 1024), link,
                     asleep ? ", dozing" : (panel_lit ? "" : ", screen off"));
            frames = 0;
            next_beat_us += HEARTBEAT_S * 1000000LL;
            /* a doze skips whole beats; do not replay them on resume */
            if (beat_us >= next_beat_us) next_beat_us = beat_us + HEARTBEAT_S * 1000000LL;
        }

        /* publish the median, not the raw sample: on the heartbeat, or as soon as it
         * has moved more than a degree since the last send, but never more than once a
         * second. A fault, or a filter that has not warmed up yet, publishes -1, below
         * anything a flue can read, so the far side shows the fault rather than a stale
         * reading. A (re)connect publishes straight away */
        bool online = net_mqtt_online();
        if (online && !was_online) have_sent = false;
        was_online = online;

        float value = st.temp_valid ? st.temp_c : -1.0f;
        uint32_t since_ms = now_ms - last_sent_ms;
        bool moved = !have_sent || fabsf(value - last_sent) > NET_PUBLISH_DELTA_C;
        if ((since_ms >= NET_PUBLISH_S * 1000u || moved) && since_ms >= NET_PUBLISH_MIN_MS) {
            if (net_publish_temperature(value)) {
                last_sent = value;
                last_sent_ms = now_ms;
                have_sent = true;
            }
        }

        if (asleep) {
            doze(touch, power);
            continue;
        }

        next_frame_us += FRAME_MS * 1000LL;
        int64_t now_us = esp_timer_get_time();
        if (now_us < next_frame_us) {
            vTaskDelay(pdMS_TO_TICKS((TickType_t)((next_frame_us - now_us) / 1000)));
        } else {
            /* the frame overran its slot: resync and still yield to the idle task */
            next_frame_us = now_us;
            vTaskDelay(1);
        }
    }
}
