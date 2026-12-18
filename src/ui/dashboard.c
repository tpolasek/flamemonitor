#include "ui/dashboard.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "core/history.h"
#include "ui/flame.h"
#include "ui/gauge.h"
#include "ui/layout.h"

#define DEG "\xB0"

static const gfx_color ZONE_COL[ZONE_COUNT] = {
    COL_COLD, COL_OPTIMAL, COL_TOO_HOT, COL_OVERFIRE
};

gfx_color dash_zone_col(zone_t z)
{
    if ((unsigned)z >= ZONE_COUNT) return COL_FG;
    return ZONE_COL[z];
}

static int graph_y_for(float t)
{
    if (t < GRAPH_MIN_C) t = GRAPH_MIN_C;
    if (t > GRAPH_MAX_C) t = GRAPH_MAX_C;
    float f = (GRAPH_MAX_C - t) / (GRAPH_MAX_C - GRAPH_MIN_C);
    return L_GRAPH_Y + (int)(f * (float)(L_GRAPH_H - 1) + 0.5f);
}

static void fmt_duration(char *buf, int cap, uint32_t ms)
{
    if (ms < 60000u) snprintf(buf, (size_t)cap, "%us", (unsigned)(ms / 1000u));
    else snprintf(buf, (size_t)cap, "%um", (unsigned)(ms / 60000u));
}

static void fmt_reload(char *buf, int cap, const app_state_t *st)
{
    switch (st->reload) {
    case RELOAD_NOW:
        snprintf(buf, (size_t)cap, "NOW");
        break;
    case RELOAD_ESTIMATE:
        snprintf(buf, (size_t)cap, "%um", (unsigned)(st->reload_minutes + 0.5f));
        break;
    default:
        snprintf(buf, (size_t)cap, "--");
        break;
    }
}

/* A degree sign and the trend triangles are single byte aliases into the font. */
#define TRI_UP "\x80"
#define TRI_DOWN "\x81"

/* Whole degrees only. A rate that rounds to zero prints a bare 0 rather than the
 * -0 or +0 the sign flag would leave behind. */
static void fmt_rate(char *buf, int cap, float rate, bool valid)
{
    if (!valid) {
        snprintf(buf, (size_t)cap, "--");
        return;
    }
    const char *tri = (rate > RATE_FLAT_CPM)  ? TRI_UP
                      : (rate < -RATE_FLAT_CPM) ? TRI_DOWN
                                                : "";
    if (fabsf(rate) < 0.5f) snprintf(buf, (size_t)cap, "%s0" DEG "C", tri);
    else snprintf(buf, (size_t)cap, "%s%+.0f" DEG "C", tri, rate);
}

static gfx_color rate_col(float rate, bool valid)
{
    if (!valid) return COL_DIM;
    if (rate > RATE_FLAT_CPM) return COL_RATE_UP;
    if (rate < -RATE_FLAT_CPM) return COL_RATE_DOWN;
    return COL_FG;
}

/* The number wears the zone colour, and in overfire blinks between bright and dim
 * the way the banner it replaced used to. A sensor fault takes its slot. */
static void draw_temp(gfx_t *g, const app_state_t *st, uint32_t now_ms)
{
    if (st->sensor_fault) {
        gfx_text_c(g, SCREEN_W / 2, L_TEXT_Y(L_FAULT_CAP_Y, L_FAULT_SCALE), "SENSOR FAULT",
                   COL_OVERFIRE, GFX_TRANSPARENT, L_FAULT_SCALE);
        return;
    }

    char digits[8];
    if (st->temp_valid) snprintf(digits, sizeof digits, "%d", (int)(st->temp_c + 0.5f));
    else snprintf(digits, sizeof digits, "--");

    const char *unit = DEG "C";
    int dw = gfx_text_w(digits, L_TEMP_SCALE);
    /* centre the ink, not the glyph cells: at this scale a column of bearing is 11 px */
    int ink_x0 = gfx_text_ink_x0(digits, L_TEMP_SCALE);
    int span = dw + L_TEMP_UNIT_GAP + gfx_text_ink_x0(unit, L_TEMP_UNIT_SCALE)
               + gfx_text_ink_w(unit, L_TEMP_UNIT_SCALE) - ink_x0;
    int x = (SCREEN_W - span) / 2 - ink_x0;
    /* sit the unit on the same baseline as the digits */
    int unit_y = L_TEMP_DIGIT_Y + FONT_BASELINE * (L_TEMP_SCALE - L_TEMP_UNIT_SCALE);
    gfx_color col = COL_FG;
    bool off = false; /* the dim half of the overfire blink */

    if (st->temp_valid) {
        col = dash_zone_col(st->zone);
        if (st->zone == ZONE_OVERFIRE) {
            off = ((now_ms / FLASH_PERIOD_MS) & 1u) != 0u;
            col = off ? COL_OVERFIRE_DIM : COL_OVERFIRE;
        }
    }

    gfx_text(g, x, L_TEMP_DIGIT_Y, digits, col, GFX_TRANSPARENT, L_TEMP_SCALE);
    if (!off) {
        gfx_text(g, x + dw + L_TEMP_UNIT_GAP, unit_y, unit, COL_DIM, GFX_TRANSPARENT,
                 L_TEMP_UNIT_SCALE);
    }
}

static void draw_rates(gfx_t *g, const app_state_t *st)
{
    char fast[16], slow[16];
    fmt_rate(fast, sizeof fast, st->rate_fast_cpm, st->rate_fast_valid);
    fmt_rate(slow, sizeof slow, st->rate_slow_cpm, st->rate_slow_valid);

    gfx_text_c(g, L_COL1_CX, L_RATE_LABEL_Y, "RATE 5MIN", COL_DIM, GFX_TRANSPARENT, 1);
    gfx_text_c(g, L_COL2_CX, L_RATE_LABEL_Y, "RATE 15MIN", COL_DIM, GFX_TRANSPARENT, 1);
    gfx_text_c(g, L_COL1_CX, L_RATE_VAL_Y, fast, rate_col(st->rate_fast_cpm, st->rate_fast_valid),
               GFX_TRANSPARENT, L_RATE_VAL_SCALE);
    gfx_text_c(g, L_COL2_CX, L_RATE_VAL_Y, slow, rate_col(st->rate_slow_cpm, st->rate_slow_valid),
               GFX_TRANSPARENT, L_RATE_VAL_SCALE);
}

/* Flame height at each zone boundary, interpolated linearly in between. The climb
 * per degree roughly triples once the stove leaves the optimal zone, so the fire
 * visibly takes off exactly when the readout starts warning. */
static const float FLAME_T[5] = {
    L_FLAME_LIGHT_C, ZONE_COLD_MAX_C, ZONE_OPTIMAL_MAX_C, ZONE_TOO_HOT_MAX_C, GRAPH_MAX_C
};
static const float FLAME_H[5] = {
    0.0f, L_FLAME_OPTIMAL_H, L_FLAME_TOO_HOT_H, L_FLAME_OVERFIRE_H, L_FLAME_MAX_H
};

static float interp(const float *ts, const float *vs, int n, float t)
{
    if (t <= ts[0]) return vs[0];
    for (int i = 1; i < n; i++) {
        if (t <= ts[i]) {
            return vs[i - 1] + (vs[i] - vs[i - 1]) * (t - ts[i - 1]) / (ts[i] - ts[i - 1]);
        }
    }
    return vs[n - 1];
}

/* The flame is drawn after the graph so a hot fire licks up over it, but before the
 * stats, so their text always stays on top of the widest flames. */
static void draw_flame(gfx_t *g, const app_state_t *st, uint32_t now_ms)
{
    if (!st->temp_valid) return;
    flame_draw(g, L_FLAME_CX, L_FLAME_BASE_Y,
               (int)(interp(FLAME_T, FLAME_H, 5, st->temp_c) + 0.5f), now_ms);
}

static const float BORDER_T[3] = { L_BORDER_LIGHT_C, ZONE_TOO_HOT_MAX_C, GRAPH_MAX_C };
static const float BORDER_H[3] = { L_BORDER_TOO_HOT_H, L_BORDER_OVERFIRE_H, L_BORDER_MAX_H };

/* Border fire depth at each boundary, same interpolation. The depth table starts
 * at the switch on temperature, so anything below it is off rather than clamped
 * to the entry depth. */
static void draw_border(gfx_t *g, const app_state_t *st, uint32_t now_ms)
{
    if (!st->temp_valid || st->temp_c < L_BORDER_LIGHT_C) return;
    int reach = (int)(interp(BORDER_T, BORDER_H, 3, st->temp_c) + 0.5f);
    if (reach < 6) return;
    flame_border(g, reach, now_ms, st->zone == ZONE_OVERFIRE ? 2 : 1);
}

/* "5:00pm" style clock label for a time of day given in seconds. */
static void fmt_clock(char *buf, size_t cap, uint32_t day_s)
{
    day_s %= 86400u;
    unsigned hour = day_s / 3600u;
    unsigned h12 = hour % 12u;
    if (h12 == 0u) h12 = 12u;
    snprintf(buf, cap, "%u:%02u%s", h12, (unsigned)((day_s / 60u) % 60u),
             (hour < 12u) ? "am" : "pm");
}

/* White text on a black chip: everything printed over the saturated bands uses this,
 * because neither the dim greys nor an outline stay legible on all four hues.
 * cap_y is the top of the digit ink, so the chip straddles that row. */
static void draw_chip(gfx_t *g, int x, int cap_y, const char *s)
{
    int w = gfx_text_w(s, 1);
    gfx_fill_rect(g, x, cap_y - L_CHIP_PAD_Y, w + L_CHIP_PAD_L + L_CHIP_PAD_R,
                  FONT_CAP_H + 2 * L_CHIP_PAD_Y, L_CHIP_BG);
    gfx_text(g, x + L_CHIP_PAD_L, L_TEXT_Y(cap_y, 1), s, L_CHIP_COL, GFX_TRANSPARENT, 1);
}

static int chip_w(const char *s)
{
    return gfx_text_w(s, 1) + L_CHIP_PAD_L + L_CHIP_PAD_R;
}

static void draw_graph(gfx_t *g, const app_state_t *st, uint32_t clock_s)
{
    char from[16], to[16];
    fmt_clock(from, sizeof from, clock_s + 86400u - (uint32_t)HISTORY_S);
    fmt_clock(to, sizeof to, clock_s);
    gfx_text(g, 2, L_GRAPH_LABEL_Y, from, COL_DIM, GFX_TRANSPARENT, 1);
    gfx_text(g, SCREEN_W - 2 - gfx_text_w(to, 1), L_GRAPH_LABEL_Y, to, COL_DIM,
             GFX_TRANSPARENT, 1);

    /* zone bands, in the same colours as the big number */
    float lo = GRAPH_MIN_C;
    for (int z = 0; z < ZONE_COUNT; z++) {
        float hi = zone_upper_c((zone_t)z);
        int yt = graph_y_for(hi);
        int yb = graph_y_for(lo);
        gfx_fill_rect(g, L_GRAPH_X, yt, L_GRAPH_W, yb - yt + 1, dash_zone_col((zone_t)z));
        lo = hi;
    }

    gfx_rect(g, L_GRAPH_X, L_GRAPH_Y, L_GRAPH_W, L_GRAPH_H, COL_DIM);

    int n = (st->hist != NULL) ? hist_count(st->hist) : 0;
    int total = n + (st->temp_valid ? 1 : 0);
    int first = total - L_GRAPH_PLOT_W;
    if (first < 0) first = 0;
    int pts = total - first;

    /* newest sample always sits against the right edge; the trace is dark
     * because the bands behind it are fully saturated */
    const gfx_color trace = COL_BG;
    int x = L_GRAPH_X + (L_GRAPH_PLOT_W - pts);
    int prev_y = -1;
    for (int k = first; k < total; k++, x++) {
        float v = (k < n) ? hist_get(st->hist, k) : st->temp_c;
        int y = graph_y_for(v);
        if (prev_y >= 0) {
            int a = (prev_y < y) ? prev_y : y;
            int b = (prev_y < y) ? y : prev_y;
            gfx_vline(g, x, a, b - a + 1, trace);
        }
        gfx_fill_rect(g, x, y, 1, 1, trace);
        prev_y = y;
    }

    if (st->temp_valid) {
        int half = L_MARKER_SIZE / 2;
        int y = graph_y_for(st->temp_c);
        int mx = L_GRAPH_X + L_GRAPH_PLOT_W - 1 - half;
        gfx_fill_rect(g, mx - half, y - half, L_MARKER_SIZE, L_MARKER_SIZE, trace);
    }

    /* the temperature each band boundary sits at, on a tab at the graph's left
     * edge, straddling the boundary line */
    for (int z = 0; z < ZONE_COUNT - 1; z++) {
        char label[12];
        float bound = zone_upper_c((zone_t)z);
        snprintf(label, sizeof label, "%d" DEG "C", (int)bound);
        draw_chip(g, L_BOUND_X, graph_y_for(bound) - FONT_CAP_H / 2, label);
    }

    /* the live temperature beside the marker, clamped so it stays inside the plot
     * when the reading is at either end of the scale */
    if (st->temp_valid) {
        char label[12];
        snprintf(label, sizeof label, "%d" DEG "C", (int)(st->temp_c + 0.5f));
        int cap_y = graph_y_for(st->temp_c) - FONT_CAP_H / 2;
        int top = L_GRAPH_Y + L_CHIP_PAD_Y;
        int bottom = L_GRAPH_Y + L_GRAPH_H - FONT_CAP_H - L_CHIP_PAD_Y;
        if (cap_y < top) cap_y = top;
        if (cap_y > bottom) cap_y = bottom;
        int x = L_GRAPH_X + L_GRAPH_PLOT_W - L_MARKER_SIZE - 1 - chip_w(label);
        draw_chip(g, x, cap_y, label);
    }
}

static void draw_stats(gfx_t *g, const app_state_t *st)
{
    char dwell[16], reload[16];
    fmt_duration(dwell, sizeof dwell, st->zone_dwell_ms);
    fmt_reload(reload, sizeof reload, st);

    gfx_color reload_col = COL_DIM;
    if (st->reload == RELOAD_ESTIMATE) reload_col = dash_zone_col(st->zone);
    else if (st->reload == RELOAD_NOW) reload_col = COL_OVERFIRE;

    gfx_text_c(g, L_COL1_CX, L_STAT_LABEL_Y, "IN ZONE", COL_DIM, GFX_TRANSPARENT, 1);
    gfx_text_c(g, L_COL2_CX, L_STAT_LABEL_Y, "RELOAD EST", COL_DIM, GFX_TRANSPARENT, 1);
    gfx_text_c(g, L_COL1_CX, L_STAT_VAL_Y, dwell, COL_FG, GFX_TRANSPARENT, L_STAT_VAL_SCALE);
    gfx_text_c(g, L_COL2_CX, L_STAT_VAL_Y, reload, reload_col, GFX_TRANSPARENT, L_STAT_VAL_SCALE);
}

void dashboard_draw(gfx_t *g, const app_state_t *st, uint32_t now_ms, uint32_t clock_s)
{
    gfx_clear(g, COL_BG);
    draw_rates(g, st);
    /* a tap on the panel swaps the hour graph for the half gauge */
    if (st->view == VIEW_GAUGE) gauge_draw(g, st, now_ms);
    else draw_graph(g, st, clock_s);
    draw_flame(g, st, now_ms);
    draw_border(g, st, now_ms);
    /* the number sits against the top edge now, inside the border fire's reach, so it
     * is drawn over the flames like the stats are */
    draw_temp(g, st, now_ms);
    draw_stats(g, st);
}
