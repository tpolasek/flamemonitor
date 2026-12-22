#include "ui/gauge.h"

#include <math.h>

#include "core/zone.h"
#include "ui/dashboard.h"
#include "ui/layout.h"

#define DEG_TO_RAD 0.017453293f

/* The dial has three sections, not four zones: too hot and overfire share one, since
 * on a stove they are a single warning that gets more urgent, and that section runs
 * from orange to red across its sweep. Each section gets the same slice of the dial
 * whatever its temperature span, so the wedges are even and the needle moves at a
 * different rate through each. Boundaries: 0, the cold and optimal thresholds, then
 * the top of the scale. */
#define SECTION_COUNT 3
#define SECTION_ARC_DEG (180.0f / (float)SECTION_COUNT)

/* The last section's gradient is drawn as this many radial bands. RGB565 can only
 * show about twenty distinct steps between the two colours anyway. */
#define GRADIENT_STEPS 30

/* Half width of the needle at reach r: L_GAUGE_NEEDLE_W at the pivot, tapering to the
 * tip and rounding off over the last stretch of it. Table driven by whole pixels of
 * reach, because the row walk below asks for it at every pixel of every row the needle
 * covers. */
static float half_width[(int)L_GAUGE_NEEDLE_R + 1];
static bool half_width_ready;

static void half_width_init(void)
{
    if (half_width_ready) return;
    for (int i = 0; i <= (int)L_GAUGE_NEEDLE_R; i++) {
        float t = (float)i / L_GAUGE_NEEDLE_R;
        float t2 = t * t, t4 = t2 * t2;
        half_width[i] = (L_GAUGE_NEEDLE_W - (L_GAUGE_NEEDLE_W - L_GAUGE_NEEDLE_TIP_W) * t)
                        * sqrtf(1.0f - t4 * t4);
    }
    half_width_ready = true;
}

/* Section s spans bound[s]..bound[s+1]; the first three bounds are the zone bounds. */
static void section_bounds(float *bound)
{
    bound[0] = GRAPH_MIN_C;
    bound[1] = zone_upper_c(ZONE_COLD);
    bound[2] = zone_upper_c(ZONE_OPTIMAL);
    bound[3] = zone_upper_c(ZONE_OVERFIRE);
}

/* Degrees off twelve o'clock: -90 at GRAPH_MIN_C, +90 at GRAPH_MAX_C, linear within
 * a section so the needle rests on a boundary at one end and leaves it at the other. */
static float angle_for(float t, const float *bound)
{
    if (t < GRAPH_MIN_C) t = GRAPH_MIN_C;
    if (t > GRAPH_MAX_C) t = GRAPH_MAX_C;
    int s = 0;
    while (s < SECTION_COUNT - 1 && t >= bound[s + 1]) s++;
    return -90.0f + SECTION_ARC_DEG * ((float)s + (t - bound[s]) / (bound[s + 1] - bound[s]));
}

static gfx_color section_col(int s)
{
    return dash_zone_col((zone_t)s); /* cold, optimal, too hot: the first three zones */
}

/* Half the width of the circle of radius r on a row dy above its centre; 0 on rows
 * the circle does not reach, which is what joins the two sides of a ring once the
 * row is above the circle's top. */
static float chord(float r, float dy)
{
    if (dy >= r) return 0.0f;
    return sqrtf(r * r - dy * dy);
}

/* One horizontal run on row y, from dx0 to dx1 measured from the pivot. Rounded
 * half up rather than to nearest, so a run shifted by a whole pixel still rounds
 * to a whole pixel away: the needle's edge depends on that. */
static void hspan(gfx_t *g, int y, float dx0, float dx1, gfx_color c)
{
    if (dx1 < dx0) return;
    int x0 = L_GAUGE_CX + (int)floorf(dx0 + 0.5f);
    int x1 = L_GAUGE_CX + (int)floorf(dx1 + 0.5f);
    gfx_hline(g, x0, y, x1 - x0 + 1, c);
}

static float minf(float a, float b) { return (a < b) ? a : b; }
static float maxf(float a, float b) { return (a > b) ? a : b; }

static gfx_color lerp565(gfx_color a, gfx_color b, float t)
{
    int ar = (a >> 11) & 0x1F, ag = (a >> 5) & 0x3F, ab = a & 0x1F;
    int br = (b >> 11) & 0x1F, bg = (b >> 5) & 0x3F, bb = b & 0x1F;
    int r = ar + (int)(((br - ar) * t) + 0.5f);
    int gn = ag + (int)(((bg - ag) * t) + 0.5f);
    int bl = ab + (int)(((bb - ab) * t) + 0.5f);
    return (gfx_color)((r << 11) | (gn << 5) | bl);
}

/* A wedge's run on one row, with the pivot's hole cut out of its middle; the hub
 * covers that hole afterwards. */
static void wedge_span(gfx_t *g, int y, float x_lo, float x_hi, float c_inner, gfx_color c)
{
    if (x_lo > x_hi) return;
    if (c_inner <= 0.0f) {
        hspan(g, y, x_lo, x_hi, c);
        return;
    }
    if (x_lo < -c_inner) hspan(g, y, x_lo, minf(x_hi, -c_inner), c);
    if (x_hi > c_inner) hspan(g, y, maxf(x_lo, c_inner), x_hi, c);
}

/* The needle's runs on one row, tested pixel by pixel against the axis rather than
 * taken as one span. One span cannot work at the ends of the scale: a needle lying along
 * the baseline puts its whole length on a single row, and both its taper and its tip live
 * along that row. dx and dy are measured from the pivot, dy upwards, and the axis points
 * sin_a across and cos_a up, so reach is dx * sin_a + dy * cos_a and the distance off the
 * axis is dx * cos_a - dy * sin_a. */
static void needle_runs(gfx_t *g, int y, float dy, float sin_a, float cos_a, float inset,
                        gfx_color c)
{
    const int reach = (int)L_GAUGE_NEEDLE_R;
    int run = 0;
    bool in_run = false;
    for (int dx = -reach - 1; dx <= reach + 1; dx++) {
        float r = (float)dx * sin_a + dy * cos_a;
        bool inside = false;
        if (r >= 0.0f && r <= L_GAUGE_NEEDLE_R) {
            float hw = half_width[(int)r] - inset;
            float off = (float)dx * cos_a - dy * sin_a;
            inside = (hw > 0.0f) && (off >= -hw) && (off <= hw);
        }
        if (inside) {
            if (!in_run) {
                run = dx;
                in_run = true;
            }
        } else if (in_run) {
            hspan(g, y, (float)run, (float)(dx - 1), c);
            in_run = false;
        }
    }
    if (in_run) hspan(g, y, (float)run, (float)(reach + 1), c);
}

/* The needle on one row, wide at the pivot and tapering to a point. The edge is taken
 * out of that width, not added to it: black goes down at full width and the fill sits a
 * pixel inside on each side, so the needle keeps its size and the last stretch of the
 * tip is all edge. */
static void needle_row(gfx_t *g, int y, float dy, float sin_a, float cos_a, gfx_color fill)
{
    half_width_init();
    needle_runs(g, y, dy, sin_a, cos_a, 0.0f, COL_GAUGE_NEEDLE_EDGE);
    needle_runs(g, y, dy, sin_a, cos_a, (float)L_GAUGE_NEEDLE_EDGE, fill);
}

void gauge_draw(gfx_t *g, const app_state_t *st, uint32_t now_ms)
{
    /* The wedges meet along radial lines: on a row dy above the pivot the boundary
     * at angle a crosses at dx = dy * tan(a), and the slate gap around it is
     * L_GAUGE_GAP_W / cos(a) wide in x. The two ends of the scale get no gap. */
    float bound[SECTION_COUNT + 1];
    float edge_tan[SECTION_COUNT + 1], edge_gap[SECTION_COUNT + 1];
    section_bounds(bound);
    for (int i = 0; i <= SECTION_COUNT; i++) {
        float a = angle_for(bound[i], bound) * DEG_TO_RAD;
        edge_tan[i] = tanf(a);
        edge_gap[i] = (i == 0 || i == SECTION_COUNT) ? 0.0f : (0.5f * L_GAUGE_GAP_W) / cosf(a);
    }

    /* the last section's gradient, as radial bands of equal angle from orange to red.
     * The bands stop at the section's own edge rather than at the tan of 90 degrees,
     * which in float lands a hair past pi/2 and comes back negative. */
    float band_tan[GRADIENT_STEPS];
    gfx_color band_col[GRADIENT_STEPS];
    float from = angle_for(bound[SECTION_COUNT - 1], bound);
    for (int k = 0; k < GRADIENT_STEPS; k++) {
        band_tan[k] = tanf((from + SECTION_ARC_DEG * (float)k / (float)GRADIENT_STEPS) * DEG_TO_RAD);
    }
    for (int k = 0; k < GRADIENT_STEPS; k++) {
        band_col[k] = lerp565(section_col(SECTION_COUNT - 1), dash_zone_col(ZONE_OVERFIRE),
                              ((float)k + 0.5f) / (float)GRADIENT_STEPS);
    }

    /* the full sweep: flat along the baseline at GRAPH_MIN_C and GRAPH_MAX_C, with no
     * clamp at either end */
    float needle_rad = angle_for(st->temp_c, bound) * DEG_TO_RAD;
    float needle_sin = sinf(needle_rad), needle_cos = cosf(needle_rad);
    /* in overfire the needle dims on the same half period as the number */
    gfx_color needle_fill = COL_GAUGE_NEEDLE;
    if (st->zone == ZONE_OVERFIRE && ((now_ms / FLASH_PERIOD_MS) & 1u) != 0u) {
        needle_fill = COL_OVERFIRE_DIM;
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
        for (int s = 0; c_zone > 0.0f && s < SECTION_COUNT; s++) {
            float x_lo = (s == 0) ? -c_zone : dy * edge_tan[s] + edge_gap[s];
            float x_hi = (s == SECTION_COUNT - 1) ? c_zone : dy * edge_tan[s + 1] - edge_gap[s + 1];
            if (x_lo > c_zone || x_hi < -c_zone) continue; /* the row misses this section */
            x_lo = maxf(x_lo, -c_zone);
            x_hi = minf(x_hi, c_zone);
            if (x_lo > x_hi) continue;

            if (s < SECTION_COUNT - 1) {
                wedge_span(g, y, x_lo, x_hi, c_inner, section_col(s));
                continue;
            }
            for (int k = 0; k < GRADIENT_STEPS; k++) {
                /* the last band runs to the section's edge, flat end included */
                float b = (k == GRADIENT_STEPS - 1) ? x_hi : minf(x_hi, dy * band_tan[k + 1]);
                wedge_span(g, y, maxf(x_lo, dy * band_tan[k]), b, c_inner, band_col[k]);
            }
        }

        /* the needle is drawn over the white hub and disappears under the slate one */
        float c_hub = chord(L_GAUGE_HUB_R, dy);
        if (c_hub > 0.0f) hspan(g, y, -c_hub, c_hub, COL_FG);
        if (st->temp_valid) needle_row(g, y, dy, needle_sin, needle_cos, needle_fill);
        float c_in = chord(L_GAUGE_HUB_IN_R, dy);
        if (c_in > 0.0f) hspan(g, y, -c_in, c_in, COL_GAUGE_FRAME);
        float c_dot = chord(L_GAUGE_HUB_DOT_R, dy);
        if (c_dot > 0.0f) hspan(g, y, -c_dot, c_dot, COL_FG);
    }

    /* The needle is the one part that crosses the baseline. Everything else about the
     * pivot is a half disc cut off at the bottom, but a needle lying flat at 0C or
     * GRAPH_MAX_C is as thick below its axis as above it, and clipping it there leaves it
     * looking like a scratch rather than like the same needle that points up the dial.
     * L_GAUGE_CY sits L_GRAPH_H - (L_GAUGE_CY - L_GRAPH_Y) above the bottom of the graph
     * slot, which is room for exactly its thickness. */
    int b0 = (g->band_y > L_GAUGE_CY + 1) ? g->band_y : L_GAUGE_CY + 1;
    int b1 = g->band_y + g->band_h;
    int below = L_GAUGE_CY + 1 + (int)L_GAUGE_NEEDLE_W;
    if (b1 > below) b1 = below;
    if (!st->temp_valid) return;
    for (int y = b0; y < b1; y++) {
        needle_row(g, y, (float)(L_GAUGE_CY - y), needle_sin, needle_cos, needle_fill);
    }
}
