#include "ui/gauge.h"

#include <math.h>

#include "core/zone.h"
#include "ui/dashboard.h"
#include "ui/layout.h"

#define DEG_TO_RAD 0.017453293f

/* The needle never lies flat along the baseline: near the ends of the scale a strip
 * L_GAUGE_NEEDLE_W wide seen across a row is wide enough to stick out past the hub,
 * so it stops a little short of horizontal. */
#define NEEDLE_MAX_DEG 72.0f

/* Degrees off twelve o'clock: -90 at GRAPH_MIN_C, +90 at GRAPH_MAX_C, clamped. */
static float angle_for(float t)
{
    if (t < GRAPH_MIN_C) t = GRAPH_MIN_C;
    if (t > GRAPH_MAX_C) t = GRAPH_MAX_C;
    return -90.0f + 180.0f * (t - GRAPH_MIN_C) / (GRAPH_MAX_C - GRAPH_MIN_C);
}

/* Half the width of the circle of radius r on a row dy above its centre; 0 on rows
 * the circle does not reach, which is what joins the two sides of a ring once the
 * row is above the circle's top. */
static float chord(float r, float dy)
{
    if (dy >= r) return 0.0f;
    return sqrtf(r * r - dy * dy);
}

/* One horizontal run on row y, from dx0 to dx1 measured from the pivot. */
static void hspan(gfx_t *g, int y, float dx0, float dx1, gfx_color c)
{
    if (dx1 < dx0) return;
    int x0 = L_GAUGE_CX + (int)lrintf(dx0);
    int x1 = L_GAUGE_CX + (int)lrintf(dx1);
    gfx_hline(g, x0, y, x1 - x0 + 1, c);
}

static float minf(float a, float b) { return (a < b) ? a : b; }
static float maxf(float a, float b) { return (a > b) ? a : b; }

/* The needle on one row: a run centred on its axis, wide at the pivot and tapering
 * to the tip. The width is divided by cos(angle) so the needle is as thick across
 * the dial as it is pointing straight up, and the last stretch narrows to a point
 * rather than ending in a flat. */
static void needle_row(gfx_t *g, int y, float dy, float tan_a, float cos_a, gfx_color c)
{
    float r = dy / cos_a;
    if (r > L_GAUGE_NEEDLE_R) return;
    float t = r / L_GAUGE_NEEDLE_R;
    float w = L_GAUGE_NEEDLE_W - (L_GAUGE_NEEDLE_W - L_GAUGE_NEEDLE_TIP_W) * t;
    float t2 = t * t, t4 = t2 * t2, t8 = t4 * t4;
    float half = w * sqrtf(1.0f - t8) / cos_a;
    float x = dy * tan_a;
    hspan(g, y, x - half, x + half, c);
}

void gauge_draw(gfx_t *g, const app_state_t *st, uint32_t now_ms)
{
    /* The wedges meet along radial lines: on a row dy above the pivot the boundary
     * at angle a crosses at dx = dy * tan(a), and the slate gap around it is
     * L_GAUGE_GAP_W / cos(a) wide in x. The two ends of the scale get no gap. */
    float bound[ZONE_COUNT + 1];
    float edge_tan[ZONE_COUNT + 1], edge_gap[ZONE_COUNT + 1];
    bound[0] = GRAPH_MIN_C;
    for (int z = 0; z < ZONE_COUNT; z++) bound[z + 1] = zone_upper_c((zone_t)z);
    for (int i = 0; i <= ZONE_COUNT; i++) {
        float a = angle_for(bound[i]) * DEG_TO_RAD;
        edge_tan[i] = tanf(a);
        edge_gap[i] = (i == 0 || i == ZONE_COUNT) ? 0.0f : (0.5f * L_GAUGE_GAP_W) / cosf(a);
    }

    float needle_deg = angle_for(st->temp_c);
    if (needle_deg < -NEEDLE_MAX_DEG) needle_deg = -NEEDLE_MAX_DEG;
    if (needle_deg > NEEDLE_MAX_DEG) needle_deg = NEEDLE_MAX_DEG;
    float needle_rad = needle_deg * DEG_TO_RAD;
    float needle_tan = tanf(needle_rad), needle_cos = cosf(needle_rad);
    /* in overfire the needle dims on the same half period as the number */
    gfx_color needle_col = COL_OVERFIRE;
    if (st->zone == ZONE_OVERFIRE && ((now_ms / FLASH_PERIOD_MS) & 1u) != 0u) {
        needle_col = COL_OVERFIRE_DIM;
    }

    /* only the rows of this band that the dial covers */
    int y0 = (g->band_y > L_GAUGE_CY - L_GAUGE_R) ? g->band_y : L_GAUGE_CY - L_GAUGE_R;
    int y1 = g->band_y + g->band_h;
    if (y1 > L_GAUGE_CY + 1) y1 = L_GAUGE_CY + 1;

    for (int y = y0; y < y1; y++) {
        float dy = (float)(L_GAUGE_CY - y);
        float c_bezel = chord(L_GAUGE_R, dy);
        if (c_bezel <= 0.0f) continue;
        float c_zone = chord(L_GAUGE_ZONE_R, dy);
        float c_inner = chord(L_GAUGE_INNER_R, dy);

        /* the bezel: two runs that meet over the top of the wedges */
        hspan(g, y, -c_bezel, -c_zone, COL_GAUGE_FRAME);
        hspan(g, y, c_zone, c_bezel, COL_GAUGE_FRAME);

        /* above the wedges' top there is nothing for them to fill; clipping them to
         * the collapsed chord would leave a one pixel column through the bezel */
        for (int z = 0; c_zone > 0.0f && z < ZONE_COUNT; z++) {
            float x_lo = (z == 0) ? -c_zone : dy * edge_tan[z] + edge_gap[z];
            float x_hi = (z == ZONE_COUNT - 1) ? c_zone : dy * edge_tan[z + 1] - edge_gap[z + 1];
            if (x_lo > c_zone || x_hi < -c_zone) continue; /* the row misses this zone */
            x_lo = maxf(x_lo, -c_zone);
            x_hi = minf(x_hi, c_zone);
            if (x_lo > x_hi) continue;

            gfx_color c = dash_zone_col((zone_t)z);
            if (c_inner <= 0.0f) {
                hspan(g, y, x_lo, x_hi, c);
            } else {
                /* the dark floor inside cuts the middle out of the row */
                if (x_lo < -c_inner) hspan(g, y, x_lo, minf(x_hi, -c_inner), c);
                if (x_hi > c_inner) hspan(g, y, maxf(x_lo, c_inner), x_hi, c);
            }
        }

        /* the needle is drawn over the white hub and disappears under the slate one */
        float c_hub = chord(L_GAUGE_HUB_R, dy);
        if (c_hub > 0.0f) hspan(g, y, -c_hub, c_hub, COL_FG);
        if (st->temp_valid) needle_row(g, y, dy, needle_tan, needle_cos, needle_col);
        float c_in = chord(L_GAUGE_HUB_IN_R, dy);
        if (c_in > 0.0f) hspan(g, y, -c_in, c_in, COL_GAUGE_FRAME);
        float c_dot = chord(L_GAUGE_HUB_DOT_R, dy);
        if (c_dot > 0.0f) hspan(g, y, -c_dot, c_dot, COL_FG);
    }
}
