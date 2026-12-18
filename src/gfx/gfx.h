#ifndef FM_GFX_H
#define FM_GFX_H

#include <stdint.h>

#include "config.h"

/* Platform independent software renderer into an RGB565 framebuffer.
 * The desktop build uploads this buffer to a raylib texture, the ESP32 pushes
 * it to the ILI9341; neither changes this file. */

typedef uint16_t gfx_color;

#define GFX_TRANSPARENT 0x10000u /* bg argument, one bit wider than gfx_color */

/* The renderer draws into a band: a buffer covering band_h rows of the screen.
 * A caller with room for a full framebuffer points the band at the whole screen and
 * pays nothing; the device renders one band at a time and pushes each to the display,
 * which is what keeps a 240x320 display inside a small heap next to WiFi. */
typedef struct {
    uint16_t *pix;
    int w;
    int band_h;  /* rows the buffer holds */
    int band_y;  /* screen row the buffer's row 0 maps to */
    int clipped; /* pixels dropped by the screen edge, for layout self-checks */
} gfx_t;

void gfx_init(gfx_t *g, uint16_t *pix, int w, int band_h);
/* Points the buffer at screen row y and restarts the clipped count. */
void gfx_set_band(gfx_t *g, int y);
void gfx_clip_reset(gfx_t *g);

void gfx_clear(gfx_t *g, gfx_color c);
void gfx_fill_rect(gfx_t *g, int x, int y, int w, int h, gfx_color c);
void gfx_rect(gfx_t *g, int x, int y, int w, int h, gfx_color c);
void gfx_hline(gfx_t *g, int x, int y, int w, gfx_color c);
void gfx_vline(gfx_t *g, int x, int y, int h, gfx_color c);

/* Visible width of a string, in screen pixels. */
int gfx_text_w(const char *s, int scale);
/* Where the first glyph's ink starts relative to the text origin, and how wide the
 * string's ink is, so a caller can centre what it draws rather than the glyph cells. */
int gfx_text_ink_x0(const char *s, int scale);
int gfx_text_ink_w(const char *s, int scale);
void gfx_text(gfx_t *g, int x, int y, const char *s, gfx_color fg, uint32_t bg, int scale);
/* Centered on cx. */
void gfx_text_c(gfx_t *g, int cx, int y, const char *s, gfx_color fg, uint32_t bg,
                int scale);

#endif /* FM_GFX_H */
