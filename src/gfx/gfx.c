#include "gfx/gfx.h"

#include <stdbool.h>
#include <stddef.h>

#include "gfx/font.h"

_Static_assert(SCREEN_H % FB_BAND_H == 0, "FB_BAND_H must divide SCREEN_H");

void gfx_init(gfx_t *g, uint16_t *pix, int w, int band_h)
{
    g->pix = pix;
    g->w = w;
    g->band_h = band_h;
    g->band_y = 0;
    g->clipped = 0;
}

void gfx_set_band(gfx_t *g, int y)
{
    g->band_y = y;
    g->clipped = 0;
}

void gfx_clip_reset(gfx_t *g)
{
    g->clipped = 0;
}

/* Pixels lost to the screen edge are counted, because that is a layout bug. Pixels
 * lost to the band window are not, because another pass draws them. */
static bool clip_rect(gfx_t *g, int *x, int *y, int *w, int *h)
{
    int x1 = *x + *w, y1 = *y + *h;
    int cx = (*x < 0) ? 0 : *x;
    int cy = (*y < 0) ? 0 : *y;
    int cx1 = (x1 > g->w) ? g->w : x1;
    int cy1 = (y1 > SCREEN_H) ? SCREEN_H : y1;
    int cw = cx1 - cx, ch = cy1 - cy;
    if (cw < 0) cw = 0;
    if (ch < 0) ch = 0;

    long want = (long)(*w) * (long)(*h);
    long kept = (long)cw * (long)ch;
    if (kept < want) g->clipped += (int)(want - kept);

    if (cw == 0) return false;
    if (cy < g->band_y) cy = g->band_y;
    if (cy1 > g->band_y + g->band_h) cy1 = g->band_y + g->band_h;
    if (cy1 <= cy) return false;

    *x = cx;
    *y = cy;
    *w = cw;
    *h = cy1 - cy;
    return true;
}

void gfx_clear(gfx_t *g, gfx_color c)
{
    int n = g->w * g->band_h;
    for (int i = 0; i < n; i++) g->pix[i] = c;
}

void gfx_fill_rect(gfx_t *g, int x, int y, int w, int h, gfx_color c)
{
    if (w <= 0 || h <= 0) return;
    if (!clip_rect(g, &x, &y, &w, &h)) return;
    for (int j = 0; j < h; j++) {
        uint16_t *row = g->pix + (size_t)(y - g->band_y + j) * g->w + x;
        for (int i = 0; i < w; i++) row[i] = c;
    }
}

void gfx_hline(gfx_t *g, int x, int y, int w, gfx_color c)
{
    gfx_fill_rect(g, x, y, w, 1, c);
}

void gfx_vline(gfx_t *g, int x, int y, int h, gfx_color c)
{
    gfx_fill_rect(g, x, y, 1, h, c);
}

void gfx_rect(gfx_t *g, int x, int y, int w, int h, gfx_color c)
{
    gfx_hline(g, x, y, w, c);
    gfx_hline(g, x, y + h - 1, w, c);
    gfx_vline(g, x, y, h, c);
    gfx_vline(g, x + w - 1, y, h, c);
}

int gfx_text_w(const char *s, int scale)
{
    int n = 0;
    while (s[n]) n++;
    if (n == 0) return 0;
    return ((n - 1) * FONT_ADV + FONT_INK_W) * scale;
}

/* First and last ink column of a glyph, or -1 for a blank one. */
static void glyph_ink_cols(unsigned char ch, int *first, int *last)
{
    const uint8_t *rows = FONT[font_glyph_index(ch)];
    int f = -1, l = -1;
    for (int col = 0; col < FONT_INK_COLS; col++) {
        for (int r = 0; r < FONT_CELL_H; r++) {
            if (rows[r] & (1u << col)) {
                if (f < 0) f = col;
                l = col;
                break;
            }
        }
    }
    *first = f;
    *last = l;
}

int gfx_text_ink_x0(const char *s, int scale)
{
    int f, l;
    if (!s[0]) return 0;
    glyph_ink_cols((unsigned char)s[0], &f, &l);
    return (f < 0) ? 0 : f * scale;
}

int gfx_text_ink_w(const char *s, int scale)
{
    int n = 0;
    while (s[n]) n++;
    if (n == 0) return 0;
    int ff, fl, lf, ll;
    glyph_ink_cols((unsigned char)s[0], &ff, &fl);
    glyph_ink_cols((unsigned char)s[n - 1], &lf, &ll);
    if (ff < 0 || lf < 0) return gfx_text_w(s, scale);
    return ((n - 1) * FONT_ADV + ll + 1 - ff) * scale;
}

void gfx_text(gfx_t *g, int x, int y, const char *s, gfx_color fg, uint32_t bg, int scale)
{
    /* backgrounds first: the next character's cell would otherwise erase the
     * one column some glyphs overhang into */
    if (bg != GFX_TRANSPARENT) {
        for (int i = 0; s[i]; i++) {
            gfx_fill_rect(g, x + i * FONT_ADV * scale, y, FONT_ADV * scale, FONT_CELL_H * scale,
                          (gfx_color)bg);
        }
    }

    int cx = x;
    for (int i = 0; s[i]; i++) {
        const uint8_t *rows = FONT[font_glyph_index((unsigned char)s[i])];
        for (int r = 0; r < FONT_CELL_H; r++) {
            uint8_t bits = rows[r];
            if (!bits) continue;
            for (int col = 0; col < FONT_INK_COLS; col++) {
                if (bits & (1u << col)) gfx_fill_rect(g, cx + col * scale, y + r * scale, scale, scale, fg);
            }
        }
        cx += FONT_ADV * scale;
    }
}

void gfx_text_c(gfx_t *g, int cx, int y, const char *s, gfx_color fg, uint32_t bg, int scale)
{
    gfx_text(g, cx - gfx_text_w(s, scale) / 2, y, s, fg, bg, scale);
}
