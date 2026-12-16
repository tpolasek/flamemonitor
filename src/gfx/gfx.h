#ifndef FM_GFX_H
#define FM_GFX_H

#include <stdint.h>

#include "config.h"

/* Platform independent software renderer into an RGB565 framebuffer.
 * The desktop build uploads this buffer to a raylib texture, the ESP32 pushes
 * it to the ILI9341; neither changes this file. */

typedef uint16_t gfx_color;

#define GFX_TRANSPARENT 0x10000u /* bg argument, one bit wider than gfx_color */

typedef struct {
    uint16_t *pix;
    int w;
    int h;
    int clipped; /* pixels dropped by the screen edge, for layout self-checks */
} gfx_t;

void gfx_init(gfx_t *g, uint16_t *pix, int w, int h);
void gfx_clip_reset(gfx_t *g);

void gfx_clear(gfx_t *g, gfx_color c);
void gfx_fill_rect(gfx_t *g, int x, int y, int w, int h, gfx_color c);
void gfx_rect(gfx_t *g, int x, int y, int w, int h, gfx_color c);
void gfx_hline(gfx_t *g, int x, int y, int w, gfx_color c);
void gfx_vline(gfx_t *g, int x, int y, int h, gfx_color c);

/* Visible width of a string, in screen pixels. */
int gfx_text_w(const char *s, int scale);
void gfx_text(gfx_t *g, int x, int y, const char *s, gfx_color fg, uint32_t bg, int scale);
/* Centered on cx. */
void gfx_text_c(gfx_t *g, int cx, int y, const char *s, gfx_color fg, uint32_t bg,
                int scale);

#endif /* FM_GFX_H */
