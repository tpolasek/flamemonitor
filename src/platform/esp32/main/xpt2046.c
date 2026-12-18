#include "platform/esp32/main/xpt2046.h"

#include <stdint.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_rom_sys.h"

#include "config.h"
#include "platform/touch.h"

/* XPT2046 resistive touch behind the panel. Its pins are a third set of SPI pins on
 * a board with two free SPI hosts, both taken (HSPI for the panel, VSPI for the
 * MAX6675), so it is bit-banged: three bytes a read at a leisurely clock cost about
 * 200 us, nothing next to the 35 ms pushing a frame to the panel takes. */
#define PIN_SCLK 25
#define PIN_MOSI 32
#define PIN_MISO 39
#define PIN_CS 33

/* Half the clock period: 1 us is 500 kHz against the chip's 2.5 MHz rating, and the
 * pin calls on top of it only slow it further. */
#define HALF_PERIOD_US 1

/* Control byte: start bit, 3 channel bits, 12 bit mode, differential reference, and
 * power down between conversions, which leaves the pen interrupt armed. */
#define CMD(channel) ((uint8_t)(0x80 | ((channel) << 4)))
#define CH_Y 0x1 /* the chip's own axes; which way round they sit on the panel is */
#define CH_Z1 0x3 /* the calibration below */
#define CH_Z2 0x4
#define CH_X 0x5

/* 12 bit conversion: pressure above this on Z1 means a finger is down. */
#define Z_MIN 400

/* The panel's usable span in raw counts, and how the controller's axes map onto the
 * screen as the panel is mounted (MADCTL 0x48, USB edge at the bottom). */
#define RAW_MIN 300
#define RAW_MAX 3800
#define TOUCH_SWAP_XY 1
#define TOUCH_FLIP_X 1
#define TOUCH_FLIP_Y 0

static const char *TAG = "xpt2046";

static bool ready;

/* SPI mode 0 by hand: the chip takes MOSI on a rising edge and puts the next bit on
 * MISO on a falling one, so one clock is a low half setting the output, then a high
 * half reading the input. */
static int clock_bit(int mosi)
{
    gpio_set_level(PIN_SCLK, 0);
    gpio_set_level(PIN_MOSI, mosi ? 1 : 0);
    esp_rom_delay_us(HALF_PERIOD_US);
    gpio_set_level(PIN_SCLK, 1);
    esp_rom_delay_us(HALF_PERIOD_US);
    return gpio_get_level(PIN_MISO) ? 1 : 0;
}

/* One conversion: the control byte, then 16 clocks carrying a null bit, the 12 bit
 * result and three padding bits. */
static int convert(uint8_t cmd)
{
    gpio_set_level(PIN_CS, 0);
    uint16_t raw = 0;
    for (int i = 7; i >= 0; i--) clock_bit((cmd >> i) & 1u);
    for (int i = 0; i < 16; i++) raw = (uint16_t)((raw << 1) | (unsigned)clock_bit(0));
    gpio_set_level(PIN_CS, 1);
    return raw >> 3;
}

static int to_screen(int raw, int flip, int span)
{
    if (raw < RAW_MIN) raw = RAW_MIN;
    if (raw > RAW_MAX) raw = RAW_MAX;
    int t = (raw - RAW_MIN) * (span - 1) / (RAW_MAX - RAW_MIN);
    return flip ? span - 1 - t : t;
}

bool xpt2046_pressed(void)
{
    return ready && convert(CMD(CH_Z1)) >= Z_MIN;
}

static bool xpt2046_read(touch_point_t *p)
{
    if (!xpt2046_pressed()) return false;

    int rx = convert(CMD(CH_X)), ry = convert(CMD(CH_Y));
    int sx = TOUCH_SWAP_XY ? ry : rx;
    int sy = TOUCH_SWAP_XY ? rx : ry;
    p->x = to_screen(sx, TOUCH_FLIP_X, SCREEN_W);
    p->y = to_screen(sy, TOUCH_FLIP_Y, SCREEN_H);
    return true;
}

static bool xpt2046_init(void)
{
    const gpio_config_t outs = {
        .pin_bit_mask = (1ULL << PIN_SCLK) | (1ULL << PIN_MOSI) | (1ULL << PIN_CS),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&outs));
    gpio_set_level(PIN_CS, 1);
    gpio_set_level(PIN_SCLK, 0);
    gpio_set_level(PIN_MOSI, 0);

    /* the pen interrupt line is only read by the sleep logic, but it is this chip's
     * output, so it is configured here with the rest of it */
    const gpio_config_t ins = {
        .pin_bit_mask = (1ULL << PIN_MISO) | (1ULL << XPT2046_PIN_IRQ),
        .mode = GPIO_MODE_INPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&ins));

    ready = true;
    ESP_LOGI(TAG, "XPT2046 bit-banged on SCLK %d, MOSI %d, MISO %d, CS %d, IRQ %d",
             PIN_SCLK, PIN_MOSI, PIN_MISO, PIN_CS, XPT2046_PIN_IRQ);
    return true;
}

const touch_driver_t *touch_driver(void)
{
    static const touch_driver_t driver = {"xpt2046", xpt2046_init, xpt2046_read};
    return &driver;
}
