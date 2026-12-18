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
    ESP_LOGI(TAG, "%dx%d in %d row bands, sweep %d..%dC, idle watchdog off", SCREEN_W,
             SCREEN_H, FB_BAND_H, (int)SWEEP_MIN_C, (int)SWEEP_MAX_C);

    ESP_ERROR_CHECK(ili9341_init());

    const sensor_driver_t *drv = sensor_driver();
    drv->init();

    static gfx_t g;
    engine_init(&engine);
    gfx_init(&g, band, SCREEN_W, FB_BAND_H);

    const int64_t t0_us = esp_timer_get_time();
    int64_t next_frame_us = t0_us;
    int64_t next_beat_us = t0_us + HEARTBEAT_S * 1000000LL;
    uint32_t next_sample = 0;
    unsigned frames = 0;
    bool backlit = false, layout_reported = false;

    for (;;) {
        int64_t wall_ms = (esp_timer_get_time() - t0_us) / 1000;
        /* the engine runs on the virtual clock; the overfire flash on the wall clock */
        uint32_t sim_ms = (uint32_t)((double)wall_ms * (double)SWEEP_TIME_SCALE);
        uint32_t flash_ms = (uint32_t)wall_ms;

        /* skip ahead rather than catch up thousands of samples after a stall */
        if ((uint32_t)(sim_ms - next_sample) > 5000u) next_sample = sim_ms;
        while ((int32_t)(sim_ms - next_sample) >= 0) {
            sensor_reading_t r;
            if (drv->read(&r, next_sample)) engine_sample(&engine, &r, next_sample);
            next_sample += SAMPLE_MS;
        }
        engine_publish(&engine, &st, sim_ms);

        for (int y = 0; y < SCREEN_H; y += FB_BAND_H) {
            gfx_set_band(&g, y);
            dashboard_draw(&g, &st, flash_ms, demo_clock_s(sim_ms));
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
            ESP_LOGI(TAG, "%u fps, %u KB free heap", frames / HEARTBEAT_S,
                     (unsigned)(esp_get_free_heap_size() / 1024));
            frames = 0;
            next_beat_us += HEARTBEAT_S * 1000000LL;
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
