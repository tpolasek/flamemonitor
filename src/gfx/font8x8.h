#ifndef FM_FONT8X8_H
#define FM_FONT8X8_H

#include <stdint.h>

#define FONT_FIRST_CHAR 32
#define FONT_LAST_CHAR 126
#define FONT_ASCII_COUNT (FONT_LAST_CHAR - FONT_FIRST_CHAR + 1)
#define FONT_DEGREE_CHAR 0xB0 /* '°' lives in the extra slot after ASCII */
#define FONT_GLYPH_COUNT (FONT_ASCII_COUNT + 1)

#define FONT_ADV 6 /* horizontal advance, unscaled pixels */
#define FONT_W 5   /* visible ink width */
#define FONT_H 8   /* cell height; rows 0..6 are the cap height, row 7 is a descender */

/* One byte per row, row 0 on top, bit 0 = leftmost column. */
extern const uint8_t FONT8X8[FONT_GLYPH_COUNT][8];

int font_glyph_index(int ch);

#endif /* FM_FONT8X8_H */
