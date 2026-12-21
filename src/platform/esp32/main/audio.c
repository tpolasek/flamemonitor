#include "platform/audio.h"

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_err.h"
#include "esp_log.h"

#include "config.h"

/* ESP32-2432S028R audio path: IO26 is the DAC pin feeding an 8002 bridge amplifier and
 * IO4 is that amplifier's enable, held low to pass sound. The amp's input is AC coupled,
 * so a tone has to be a square wave - a DC level never reaches the speaker - and at 50%
 * duty a square wave delivers the most power it can. LEDC rather than the DAC on the
 * same pin: an alarm needs a frequency and nothing else, and LEDC costs nothing to leave
 * running between frames. */

#define PIN_SIGNAL 26
#define PIN_ENABLE 4 /* low = on */

#define DUTY_RESOLUTION LEDC_TIMER_10_BIT
#define DUTY 512 /* half of 2^10: the loudest a square wave gets */

static const char *TAG = "audio";

static void esp_amp(bool on)
{
    gpio_set_level(PIN_ENABLE, on ? 0 : 1);
}

static void esp_tone(unsigned hz)
{
    ledc_set_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_0, hz);
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, DUTY);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static void esp_quiet(void)
{
    ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0);
}

static void esp_init(void)
{
    const gpio_config_t enable = {
        .pin_bit_mask = 1ULL << PIN_ENABLE,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&enable);
    gpio_set_level(PIN_ENABLE, 1); /* silent until something is worth saying */

    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = DUTY_RESOLUTION,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = ALARM_CHIRP_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    const ledc_channel_config_t channel = {
        .gpio_num = PIN_SIGNAL,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
    ESP_LOGI(TAG, "speaker on IO%d, amplifier enable on IO%d (low = on)", PIN_SIGNAL,
             PIN_ENABLE);
}

const audio_driver_t *audio_driver(void)
{
    static const audio_driver_t driver = {"esp32-ledc", esp_init, esp_amp, esp_tone,
                                          esp_quiet};
    return &driver;
}
