#include "platform/power.h"

#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"

#include "platform/esp32/main/ili9341.h"
#include "platform/esp32/main/xpt2046.h"

/* The doze is light sleep rather than deep sleep: RAM and the esp_timer clock both
 * survive it, so the loop resumes exactly where it parked with the engine, the
 * history and the panel driver intact and now_ms still reading wall time, where deep
 * sleep would be a reboot on every poll. What it buys is the same either way: the
 * chip drops to under a milliamp between polls, next to the tens the backlight and
 * a 20 fps render loop draw. */

/* A pen interrupt with no finger behind it this many times running means the board
 * has no pull-up on the line and it picks up noise; from then on the doze relies on
 * polling the panel between slices alone. */
#define SPURIOUS_MAX 3

static const char *TAG = "power";

static bool pen_irq_trusted = true;
static unsigned spurious;

static bool esp_sleep_for(unsigned ms)
{
    int64_t deadline_us = esp_timer_get_time() + (int64_t)ms * 1000LL;
    for (;;) {
        int64_t left_us = deadline_us - esp_timer_get_time();
        if (left_us <= 0) return true;

        esp_sleep_enable_timer_wakeup((uint64_t)left_us);
        /* the XPT2046 holds its pen line down from a touch until a conversion reads
         * it, so the chip is woken by the tap itself, not just by the next slice */
        if (pen_irq_trusted) esp_sleep_enable_ext0_wakeup((gpio_num_t)XPT2046_PIN_IRQ, 0);
        else esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT0);

        esp_err_t err = esp_light_sleep_start();
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "light sleep: %s", esp_err_to_name(err));
            return false;
        }
        if (!(esp_sleep_get_wakeup_causes() & BIT(ESP_SLEEP_WAKEUP_EXT0))) {
            continue; /* the slice ran out */
        }
        if (xpt2046_pressed()) {
            spurious = 0;
            return true; /* a finger: the caller checks the panel right after */
        }
        if (pen_irq_trusted && ++spurious >= SPURIOUS_MAX) {
            pen_irq_trusted = false;
            ESP_LOGW(TAG, "pen irq line wakes without a touch, polling the panel instead");
        }
    }
}

static void esp_display_off(void)
{
    ili9341_sleep(true);
}

static void esp_display_on(void)
{
    ili9341_sleep(false);
}

const power_driver_t *power_driver(void)
{
    static const power_driver_t driver = {"esp32-light-sleep", esp_sleep_for, esp_display_off,
                                          esp_display_on};
    return &driver;
}
