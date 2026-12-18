#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "config.h"
#include "core/engine.h"
#include "gfx/gfx.h"
#include "platform/esp32/main/ili9341.h"
#include "platform/esp32/main/net.h"
#include "platform/sensor.h"
#include "ui/dashboard.h"

#define SAMPLE_MS (1000 / SAMPLE_HZ)
/* The flame flickers at 12 fps (FLAME_FRAME_MS), so 20 fps shows every flicker
 * without spinning the core for nothing. */
#define FRAME_MS 50
#define HEARTBEAT_S 10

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

void app_main(void)
{
    ESP_LOGI(TAG, "%dx%d in %d row bands, idle watchdog off", SCREEN_W, SCREEN_H,
             FB_BAND_H);

    ESP_ERROR_CHECK(ili9341_init());

    const sensor_driver_t *drv = sensor_driver();
    /* a failed sensor still leaves the dashboard running with a fault on screen */
    drv->init();

    /* bring up is asynchronous: the panel and the sensor do not wait for the network */
    ESP_ERROR_CHECK(net_start());

    static gfx_t g;
    engine_init(&engine);
    gfx_init(&g, band, SCREEN_W, FB_BAND_H);

    const int64_t t0_us = esp_timer_get_time();
    int64_t next_frame_us = t0_us;
    int64_t next_beat_us = t0_us + HEARTBEAT_S * 1000000LL;
    uint32_t next_sample = 0;
    uint32_t last_sent_ms = 0;
    float last_sent = 0.0f;
    unsigned frames = 0;
    bool backlit = false, layout_reported = false, was_online = false, have_sent = false;

    for (;;) {
        uint32_t now_ms = (uint32_t)((esp_timer_get_time() - t0_us) / 1000);

        /* skip ahead rather than catch up thousands of samples after a stall */
        if ((uint32_t)(now_ms - next_sample) > 5000u) next_sample = now_ms;
        while ((int32_t)(now_ms - next_sample) >= 0) {
            sensor_reading_t r;
            if (drv->read(&r, next_sample)) engine_sample(&engine, &r, next_sample);
            next_sample += SAMPLE_MS;
        }
        engine_publish(&engine, &st, now_ms);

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

        if (esp_timer_get_time() >= next_beat_us) {
            char link[40];
            net_status(link, sizeof link);
            ESP_LOGI(TAG, "%u fps, %u KB free heap, %s", frames / HEARTBEAT_S,
                     (unsigned)(esp_get_free_heap_size() / 1024), link);
            frames = 0;
            next_beat_us += HEARTBEAT_S * 1000000LL;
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
