#ifndef FM_ILI9341_H
#define FM_ILI9341_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

/* ILI9341 panel on the ESP32-2432S028R ("CYD"), RGB565 over SPI. The panel comes up
 * with its backlight off so the GRAM's power-on noise is never shown: push a full
 * frame first, then ili9341_backlight(true). */
esp_err_t ili9341_init(void);

/* Pushes SCREEN_W x rows pixels that belong at screen row y. The buffer is RGB565 as
 * the renderer wrote it and is byteswapped in place, which is safe because every band
 * is redrawn before it is pushed again. */
void ili9341_write(int y, uint16_t *pix, int rows);

void ili9341_backlight(bool on);

#endif /* FM_ILI9341_H */
