#include "platform/esp32/main/ili9341.h"

#include <stddef.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "config.h"

/* ESP32-2432S028R wiring. SCLK 14, MOSI 13 and CS 15 are the HSPI IOMUX pins, which
 * is what lets the bus run at 40 MHz full duplex; the same clock on matrix routed
 * pins is capped at 26.7 MHz. The panel has no reset line of its own, so it is reset
 * through SWRESET alone. The microSD slot shares this bus and would talk over the
 * panel if its chip select were left floating. */
#define PIN_SCLK 14
#define PIN_MOSI 13
#define PIN_CS 15
#define PIN_DC 2
#define PIN_BL 21 /* high = lit; the two-USB "v3" boards use GPIO 4, inverted */
#define PIN_SD_CS 5

#define SPI_HOST SPI2_HOST
#define SPI_HZ (40 * 1000 * 1000)

/* Rotation 0 (MX): the UI reads upright with the board's USB edge at the bottom.
 * The other three, in TFT_eSPI's convention: 1 = 0x28 (landscape), 2 = 0x88 (USB
 * edge at the top), 3 = 0xE8. BGR is set in all of them because these panels are
 * wired BGR. */
#define MADCTL 0x48

#define CMD_SWRESET 0x01
#define CMD_DISPOFF 0x28
#define CMD_CASET 0x2A
#define CMD_PASET 0x2B
#define CMD_RAMWR 0x2C
#define CMD_MADCTL 0x36
#define CMD_SLPIN 0x10
#define CMD_SLPOUT 0x11
#define CMD_DISPON 0x29

static const char *TAG = "ili9341";
static spi_device_handle_t panel;

typedef struct {
    uint8_t cmd;
    uint8_t n;
    const uint8_t *params;
    uint16_t delay_ms;
} panel_cmd_t;

static const uint8_t GAMMA_POS[] = {0x0F, 0x31, 0x2B, 0x0C, 0x0E, 0x08, 0x4E, 0xF1,
                                    0x37, 0x07, 0x10, 0x03, 0x0E, 0x09, 0x00};
static const uint8_t GAMMA_NEG[] = {0x00, 0x0E, 0x14, 0x03, 0x11, 0x07, 0x31, 0xC1,
                                    0x48, 0x08, 0x0F, 0x0C, 0x31, 0x36, 0x0F};

static const panel_cmd_t INIT[] = {
    {CMD_SWRESET, 0, NULL, 150},
    {CMD_DISPOFF, 0, NULL, 0},
    {0xCF, 3, (const uint8_t[]){0x00, 0xC1, 0x30}, 0},
    {0xED, 4, (const uint8_t[]){0x64, 0x03, 0x12, 0x81}, 0},
    {0xE8, 3, (const uint8_t[]){0x85, 0x00, 0x78}, 0},
    {0xCB, 5, (const uint8_t[]){0x39, 0x2C, 0x00, 0x34, 0x02}, 0},
    {0xF7, 1, (const uint8_t[]){0x20}, 0},
    {0xEA, 2, (const uint8_t[]){0x00, 0x00}, 0},
    {0xC0, 1, (const uint8_t[]){0x23}, 0},             /* power control 1 */
    {0xC1, 1, (const uint8_t[]){0x10}, 0},             /* power control 2 */
    {0xC5, 1, (const uint8_t[]){0x2B}, 0},             /* VCOM */
    {0xC7, 1, (const uint8_t[]){0xAA}, 0},             /* VCOM control */
    {CMD_MADCTL, 1, (const uint8_t[]){MADCTL}, 0},
    {0x3A, 1, (const uint8_t[]){0x55}, 0},             /* COLMOD: RGB565 */
    {0xB1, 2, (const uint8_t[]){0x00, 0x18}, 0},       /* frame rate 70 Hz */
    {0xB6, 3, (const uint8_t[]){0x08, 0x82, 0x27}, 0}, /* display function */
    {0xF2, 1, (const uint8_t[]){0x00}, 0},             /* 3 gamma off */
    {0x26, 1, (const uint8_t[]){0x01}, 0},             /* gamma curve 1 */
    {0xE0, 15, GAMMA_POS, 0},
    {0xE1, 15, GAMMA_NEG, 0},
    {CMD_SLPOUT, 0, NULL, 120},
    {CMD_DISPON, 0, NULL, 20},
};

/* Polling transactions: the writes are sequential and the task has nothing else to
 * do meanwhile, so skipping the queue saves the ISR round trip per command. */
static esp_err_t tx(const void *buf, size_t bits)
{
    spi_transaction_t t = {.length = bits, .tx_buffer = buf};
    return spi_device_polling_transmit(panel, &t);
}

static esp_err_t command(uint8_t cmd, const uint8_t *params, size_t n)
{
    gpio_set_level(PIN_DC, 0);
    esp_err_t err = tx(&cmd, 8);
    if (err != ESP_OK || n == 0) return err;
    gpio_set_level(PIN_DC, 1);
    return tx(params, n * 8);
}

static void set_window(int x0, int y0, int x1, int y1)
{
    uint8_t col[] = {(uint8_t)(x0 >> 8), (uint8_t)x0, (uint8_t)(x1 >> 8), (uint8_t)x1};
    uint8_t page[] = {(uint8_t)(y0 >> 8), (uint8_t)y0, (uint8_t)(y1 >> 8), (uint8_t)y1};
    command(CMD_CASET, col, sizeof col);
    command(CMD_PASET, page, sizeof page);
}

void ili9341_write(int y, uint16_t *pix, int rows)
{
    size_t n = (size_t)SCREEN_W * (size_t)rows;
    for (size_t i = 0; i < n; i++) {
        uint16_t v = pix[i];
        pix[i] = (uint16_t)((v << 8) | (v >> 8));
    }
    set_window(0, y, SCREEN_W - 1, y + rows - 1);
    gpio_set_level(PIN_DC, 0);
    tx(&(uint8_t){CMD_RAMWR}, 8);
    gpio_set_level(PIN_DC, 1);
    tx(pix, n * 16);
}

void ili9341_backlight(bool on)
{
    gpio_set_level(PIN_BL, on ? 1 : 0);
}

void ili9341_sleep(bool on)
{
    if (on) {
        /* dark first, or the panel's own shutdown would show on it */
        gpio_set_level(PIN_BL, 0);
        command(CMD_SLPIN, NULL, 0);
        return;
    }
    /* frame memory is not retained across sleep in, and frame data is only accepted
     * 120 ms after sleep out: the caller repaints once this returns */
    command(CMD_SLPOUT, NULL, 0);
    vTaskDelay(pdMS_TO_TICKS(120));
}

esp_err_t ili9341_init(void)
{
    const gpio_config_t outs = {
        .pin_bit_mask = (1ULL << PIN_DC) | (1ULL << PIN_BL) | (1ULL << PIN_SD_CS),
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&outs);
    gpio_set_level(PIN_BL, 0);
    gpio_set_level(PIN_SD_CS, 1);

    const spi_bus_config_t bus = {
        .mosi_io_num = PIN_MOSI,
        .miso_io_num = -1, /* write only: nothing reads back from the panel */
        .sclk_io_num = PIN_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = SCREEN_W * FB_BAND_H * 2,
    };
    esp_err_t err = spi_bus_initialize(SPI_HOST, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_initialize: %s", esp_err_to_name(err));
        return err;
    }

    const spi_device_interface_config_t dev = {
        .clock_speed_hz = SPI_HZ,
        .mode = 0,
        .spics_io_num = PIN_CS,
        .queue_size = 2,
    };
    err = spi_bus_add_device(SPI_HOST, &dev, &panel);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_add_device: %s", esp_err_to_name(err));
        return err;
    }

    for (size_t i = 0; i < sizeof INIT / sizeof INIT[0]; i++) {
        err = command(INIT[i].cmd, INIT[i].params, INIT[i].n);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "init command 0x%02X: %s", INIT[i].cmd, esp_err_to_name(err));
            return err;
        }
        if (INIT[i].delay_ms) vTaskDelay(pdMS_TO_TICKS(INIT[i].delay_ms));
    }
    ESP_LOGI(TAG, "panel up, %d MHz SPI, MADCTL 0x%02X", SPI_HZ / 1000000, MADCTL);
    return ESP_OK;
}
