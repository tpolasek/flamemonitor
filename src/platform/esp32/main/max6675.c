#include "platform/sensor.h"

#include <stdint.h>

#include "driver/spi_master.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* MAX6675 K-type converter on its own VSPI bus, nothing shared with the panel.
 * Frame: 16 bits MSB first, 13 signed bits of temperature at 0.25C spanning D15..D3
 * and the open thermocouple flag in D2, the mapping the Linux IIO driver uses. */
#define PIN_SCLK 18
#define PIN_MISO 19
#define PIN_CS 27

#define SPI_HOST SPI3_HOST
#define SPI_HZ (2 * 1000 * 1000) /* the chip allows 4.3 MHz; jumper wires allow less */

/* A conversion only runs while CS is high and takes up to 220 ms. Polling faster than
 * that just re-reads the previous result and starves the next conversion, so read()
 * touches the chip at most this often and serves the cached value in between while the
 * engine keeps sampling at SAMPLE_HZ. */
#define READ_PERIOD_MS 250

static const char *TAG = "max6675";

static spi_device_handle_t chip;
static bool ready;
static bool have;
static bool reported;
static uint32_t last_read_ms;
static sensor_reading_t cached;

static bool max6675_init(void)
{
    /* no DMA: the whole transaction is two bytes, which go through the FIFO */
    const spi_bus_config_t bus = {
        .mosi_io_num = -1,
        .miso_io_num = PIN_MISO,
        .sclk_io_num = PIN_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
    };
    esp_err_t err = spi_bus_initialize(SPI_HOST, &bus, SPI_DMA_DISABLED);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_initialize: %s", esp_err_to_name(err));
        return false;
    }

    const spi_device_interface_config_t dev = {
        .clock_speed_hz = SPI_HZ,
        .mode = 0,
        .spics_io_num = PIN_CS,
        .queue_size = 2,
    };
    err = spi_bus_add_device(SPI_HOST, &dev, &chip);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_add_device: %s", esp_err_to_name(err));
        return false;
    }

    /* CS idles high from here on, so the first conversion starts now; let it finish
     * so the first sample is a real reading rather than the chip's reset value */
    vTaskDelay(pdMS_TO_TICKS(READ_PERIOD_MS));
    ready = true;
    ESP_LOGI(TAG, "MAX6675 on SCLK %d, MISO %d, CS %d", PIN_SCLK, PIN_MISO, PIN_CS);
    return true;
}

static bool max6675_read(sensor_reading_t *out, uint32_t now_ms)
{
    if (!ready) return false;

    if (!have || (uint32_t)(now_ms - last_read_ms) >= READ_PERIOD_MS) {
        spi_transaction_t t = {
            .flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_USE_RXDATA,
            .length = 16,
            .rxlength = 16,
        };
        if (spi_device_polling_transmit(chip, &t) != ESP_OK) {
            have = false;
            return false;
        }

        uint16_t raw = (uint16_t)((t.rx_data[0] << 8) | t.rx_data[1]);
        int16_t t13 = (int16_t)(raw >> 3);
        if (t13 & 0x1000) t13 = (int16_t)(t13 | 0xE000);

        cached.fault = (raw & 0x4u) != 0;
        cached.celsius = (float)t13 * 0.25f;
        cached.valid = true;
        have = true;
        last_read_ms = now_ms;

        if (!reported) {
            reported = true;
            ESP_LOGI(TAG, "first frame 0x%04X -> %.2fC%s", raw, cached.celsius,
                     cached.fault ? " (thermocouple open)" : "");
        }
    }

    *out = cached;
    return true;
}

const sensor_driver_t *sensor_driver(void)
{
    static const sensor_driver_t driver = {"max6675", max6675_init, max6675_read};
    return &driver;
}
