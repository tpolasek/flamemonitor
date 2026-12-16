#include "ui/dashboard.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "core/history.h"
#include "ui/layout.h"

#define DEG "\xB0"

/* Upper bound of each zone, temperature ascending. */
static const float ZONE_BOUND[ZONE_COUNT] = {
    ZONE_COLD_MAX_C, ZONE_OPTIMAL_MAX_C, ZONE_TOO_HOT_MAX_C, GRAPH_MAX_C
};

static const gfx_color ZONE_COL[ZONE_COUNT] = {
    COL_COLD, COL_OPTIMAL, COL_TOO_HOT, COL_OVERFIRE
};

static int graph_y_for(float t)
{
    if (t < GRAPH_MIN_C) t = GRAPH_MIN_C;
    if (t > GRAPH_MAX_C) t = GRAPH_MAX_C;
    float f = (GRAPH_MAX_C - t) / (GRAPH_MAX_C - GRAPH_MIN_C);
    return L_GRAPH_Y + (int)(f * (float)(L_GRAPH_H - 1) + 0.5f);
}

static int bar_x_for(float t)
{
    if (t < GRAPH_MIN_C) t = GRAPH_MIN_C;
    if (t > GRAPH_MAX_C) t = GRAPH_MAX_C;
    return (int)((t - GRAPH_MIN_C) * (float)(SCREEN_W - 1) / (GRAPH_MAX_C - GRAPH_MIN_C) + 0.5f);
}

/* Units are upper case: Cozette's lower case 'm' is three stems with one pixel
 * arches, which reads as "III" once it is scaled up. */
static void fmt_duration(char *buf, int cap, uint32_t ms)
{
    if (ms < 60000u) snprintf(buf, (size_t)cap, "%uS", (unsigned)(ms / 1000u));
    else snprintf(buf, (size_t)cap, "%uM", (unsigned)(ms / 60000u));
}

static void fmt_reload(char *buf, int cap, const app_state_t *st)
{
    switch (st->reload) {
    case RELOAD_NOW:
        snprintf(buf, (size_t)cap, "NOW");
        break;
    case RELOAD_ESTIMATE:
        if (st->reload_minutes < 9.95f) snprintf(buf, (size_t)cap, "~%.1fM", st->reload_minutes);
        else snprintf(buf, (size_t)cap, "~%uM", (unsigned)(st->reload_minutes + 0.5f));
        break;
    default:
        snprintf(buf, (size_t)cap, "--");
        break;
    }
}

/* A degree sign and the trend triangles are single byte aliases into the font. */
#define TRI_UP "\x80"
#define TRI_DOWN "\x81"

/* One decimal only for single digit rates: 5.0 reads better than 5, while
 * 10.0 is noise next to 10. */
static void fmt_rate(char *buf, int cap, float rate, bool valid)
{
    if (!valid) {
        snprintf(buf, (size_t)cap, "--");
        return;
    }
    const char *tri = (rate > RATE_FLAT_CPM)  ? TRI_UP
                      : (rate < -RATE_FLAT_CPM) ? TRI_DOWN
                                                : "";
    snprintf(buf, (size_t)cap, "%s%+.*f", tri, (fabsf(rate) < 10.0f) ? 1 : 0, rate);
}

static gfx_color rate_col(float rate, bool valid)
{
    if (!valid) return COL_DIM;
    if (rate > RATE_FLAT_CPM) return COL_RATE_UP;
    if (rate < -RATE_FLAT_CPM) return COL_RATE_DOWN;
    return COL_FG;
}

static void draw_banner(gfx_t *g, const app_state_t *st, uint32_t now_ms)
{
    const char *name = zone_name(st->zone);
    gfx_color fill = ZONE_COL[st->zone];
    gfx_color text = COL_BG;

    if (st->sensor_fault) {
        name = "SENSOR FAULT";
        fill = COL_OVERFIRE;
        text = COL_BG;
    } else if (st->zone == ZONE_OVERFIRE) {
        bool on = ((now_ms / FLASH_PERIOD_MS) & 1u) == 0u;
        fill = on ? COL_OVERFIRE : COL_OVERFIRE_DIM;
        text = on ? COL_BG : COL_OVERFIRE;
    }

    gfx_fill_rect(g, 0, L_BANNER_Y, SCREEN_W, L_BANNER_H, fill);
    gfx_text_c(g, SCREEN_W / 2, L_BANNER_TEXT_Y, name, text, GFX_TRANSPARENT, L_BANNER_SCALE);
}

static void draw_temp(gfx_t *g, const app_state_t *st)
{
    char digits[8];
    if (st->temp_valid) snprintf(digits, sizeof digits, "%d", (int)(st->temp_c + 0.5f));
    else snprintf(digits, sizeof digits, "--");

    const char *unit = DEG "C";
    int dw = gfx_text_w(digits, L_TEMP_SCALE);
    int uw = gfx_text_w(unit, L_TEMP_UNIT_SCALE);
    int total = dw + L_TEMP_UNIT_TUCK + uw;
    int x = (SCREEN_W - total) / 2;
    /* sit the unit on the same baseline as the digits */
    int unit_y = L_TEMP_DIGIT_Y + FONT_BASELINE * (L_TEMP_SCALE - L_TEMP_UNIT_SCALE);
    gfx_color col = st->temp_valid ? ZONE_COL[st->zone] : COL_FG;

    gfx_text(g, x, L_TEMP_DIGIT_Y, digits, col, GFX_TRANSPARENT, L_TEMP_SCALE);
    gfx_text(g, x + dw + L_TEMP_UNIT_GAP, unit_y, unit, COL_DIM, GFX_TRANSPARENT,
             L_TEMP_UNIT_SCALE);
}

static void draw_rates(gfx_t *g, const app_state_t *st)
{
    char fast[16], slow[16];
    fmt_rate(fast, sizeof fast, st->rate_fast_cpm, st->rate_fast_valid);
    fmt_rate(slow, sizeof slow, st->rate_slow_cpm, st->rate_slow_valid);

    gfx_text_c(g, L_COL1_CX, L_RATE_LABEL_Y, "RATE " DEG "C/MIN", COL_DIM, GFX_TRANSPARENT, 1);
    gfx_text_c(g, L_COL2_CX, L_RATE_LABEL_Y, "RATE " DEG "C/5MIN", COL_DIM, GFX_TRANSPARENT, 1);
    gfx_text_c(g, L_COL1_CX, L_RATE_VAL_Y, fast, rate_col(st->rate_fast_cpm, st->rate_fast_valid),
               GFX_TRANSPARENT, L_RATE_VAL_SCALE);
    gfx_text_c(g, L_COL2_CX, L_RATE_VAL_Y, slow, rate_col(st->rate_slow_cpm, st->rate_slow_valid),
               GFX_TRANSPARENT, L_RATE_VAL_SCALE);
}

static void draw_graph(gfx_t *g, const app_state_t *st)
{
    char range[24];
    snprintf(range, sizeof range, "%d-%d" DEG "C", (int)GRAPH_MIN_C, (int)GRAPH_MAX_C);
    gfx_text(g, 2, L_GRAPH_LABEL_Y, "LAST HOUR", COL_DIM, GFX_TRANSPARENT, 1);
    gfx_text(g, SCREEN_W - 2 - gfx_text_w(range, 1), L_GRAPH_LABEL_Y, range, COL_DIM,
             GFX_TRANSPARENT, 1);

    /* zone bands, in the same colours as the bar along the bottom */
    float lo = GRAPH_MIN_C;
    for (int z = 0; z < ZONE_COUNT; z++) {
        int yt = graph_y_for(ZONE_BOUND[z]);
        int yb = graph_y_for(lo);
        gfx_fill_rect(g, L_GRAPH_X, yt, L_GRAPH_W, yb - yt + 1, ZONE_COL[z]);
        lo = ZONE_BOUND[z];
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
}

static void draw_stats(gfx_t *g, const app_state_t *st)
{
    char dwell[16], reload[16];
    fmt_duration(dwell, sizeof dwell, st->zone_dwell_ms);
    fmt_reload(reload, sizeof reload, st);

    gfx_color reload_col = COL_DIM;
    if (st->reload == RELOAD_ESTIMATE) reload_col = ZONE_COL[st->zone];
    else if (st->reload == RELOAD_NOW) reload_col = COL_OVERFIRE;

    gfx_text_c(g, L_COL1_CX, L_STAT_LABEL_Y, "IN ZONE", COL_DIM, GFX_TRANSPARENT, 1);
    gfx_text_c(g, L_COL2_CX, L_STAT_LABEL_Y, "RELOAD EST", COL_DIM, GFX_TRANSPARENT, 1);
    gfx_text_c(g, L_COL1_CX, L_STAT_VAL_Y, dwell, COL_FG, GFX_TRANSPARENT, L_STAT_VAL_SCALE);
    gfx_text_c(g, L_COL2_CX, L_STAT_VAL_Y, reload, reload_col, GFX_TRANSPARENT, L_STAT_VAL_SCALE);
}

static void draw_zone_bar(gfx_t *g, const app_state_t *st)
{
    for (int z = 0; z < ZONE_COUNT; z++) {
        int x = bar_x_for((z == 0) ? GRAPH_MIN_C : ZONE_BOUND[z - 1]);
        int x_end = (z == ZONE_COUNT - 1) ? SCREEN_W : bar_x_for(ZONE_BOUND[z]);
        gfx_fill_rect(g, x, L_BAR_Y, x_end - x, L_BAR_H, ZONE_COL[z]);
    }

    for (int z = 0; z < ZONE_COUNT - 1; z++) {
        char label[8];
        snprintf(label, sizeof label, "%d", (int)ZONE_BOUND[z]);
        gfx_text_c(g, bar_x_for(ZONE_BOUND[z]), L_BAR_LABEL_Y, label, COL_DIM, GFX_TRANSPARENT, 1);
    }

    if (st->temp_valid) {
        gfx_vline(g, bar_x_for(st->temp_c), L_BAR_Y - 2, L_BAR_H + 4, COL_FG);
    }
}

void dashboard_draw(gfx_t *g, const app_state_t *st, uint32_t now_ms)
{
    gfx_clear(g, COL_BG);
    draw_banner(g, st, now_ms);
    draw_temp(g, st);
    draw_rates(g, st);
    draw_graph(g, st);
    draw_stats(g, st);
    draw_zone_bar(g, st);
}
