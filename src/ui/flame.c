#include "ui/flame.h"

#include <math.h>

#include "config.h"

#define FLAME_FRAME_MS 80u   /* the flicker advances one step this often */
#define FLAME_ASPECT 0.68f   /* width as a fraction of height */
#define FLAME_SHOULDER 0.70f /* fraction of the height at which the flame is widest */

/* Outside in: deep orange, orange, hot core. */
static const gfx_color LAYER_COL[3] = {
    RGB565(230, 40, 0),
    RGB565(255, 140, 0),
    RGB565(255, 232, 120),
};

static const float LAYER_SIZE[3] = {1.0f, 0.74f, 0.46f};

/* Half width of the flame at t, where t runs 0 at the tip and 1 at the base: a
 * taper up to a point, then a base that stays wide so the fire has something to
 * sit on instead of ending in a cut off wedge. */
static float profile(float t)
{
    if (t < FLAME_SHOULDER) return powf(t / FLAME_SHOULDER, 0.58f);
    float cap = (t - FLAME_SHOULDER) / (1.0f - FLAME_SHOULDER);
    return 1.0f - 0.26f * cap * cap;
}

/* Two incommensurate sine terms: cheap deterministic noise with no visible
 * period, used to roughen the silhouette into licks rather than a staircase. */
static float rough(float t, float phase, float seed)
{
    return 0.6f * sinf(t * 6.3f + phase * 1.4f + seed)
         + 0.4f * sinf(t * 11.1f - phase * 2.3f + seed * 2.7f);
}

/* Per flame shape knobs. The border gives every tongue its own values so no two
 * flames share a silhouette or a rhythm; the centre flame uses the defaults. */
typedef struct {
    float aspect;   /* width as a fraction of height */
    float sway;     /* how far the tongue leans */
    float breathe;  /* depth of its slow height pulse */
} flame_style_t;

static const flame_style_t FLAME_DEFAULT = { FLAME_ASPECT, 1.0f, 0.08f };

/* One teardrop. dir is the way the tip points; along is the base position on
 * that axis (the row or column just past the base, so the flame sits on it),
 * center the flame's centre on the perpendicular axis, phase the animation
 * clock and seed a per flame offset so no two flames flick in step.
 *
 * Span ends are clamped to the screen, so a lick anchored on an edge can never
 * draw a pixel the layout check would count. */
static void flame_core(gfx_t *g, flame_dir_t dir, int along, int center, int h,
                       float phase, float seed, const flame_style_t *st)
{
    if (h < 6) return;

    /* whole flame bounds on the y axis: if this band does not intersect them,
     * nothing here can draw, and the row loops are not worth running */
    int ylo, yhi;
    if (dir == FLAME_UP)        { ylo = along - h - h / 8 - 2; yhi = along - 1; }
    else if (dir == FLAME_DOWN) { ylo = along;                  yhi = along + h + h / 8 + 2; }
    else                        { int span = (int)(h * st->aspect * 0.6f) + 10;
                                  ylo = center - span;          yhi = center + span; }
    if (yhi < g->band_y || ylo >= g->band_y + g->band_h) return;

    for (int i = 0; i < 3; i++) {
        /* each layer breathes on its own phase, so they never pulse in step */
        float breathe = 1.0f + st->breathe * sinf(phase * 1.6f + (float)i * 2.1f + seed * 0.5f);
        float lh = (float)h * LAYER_SIZE[i] * breathe;
        float lw = lh * st->aspect;
        int rows = (int)lh;

        for (int row = 0; row < rows; row++) {
            float t = (float)row / lh;
            int half = (int)(lw * 0.5f * profile(t) + 0.5f);
            if (half < 1) half = 1;

            /* the tip wanders far more than the base, and the wave travels up */
            float wander = (1.0f - t) * (1.0f - t);
            float sway = st->sway * (2.6f * wander * sinf(phase + 3.1f * t + seed)
                                   + 1.2f * wander * sinf(phase * 2.4f + 6.7f * t + seed * 1.3f));
            int mid = center + (int)(sway + 0.5f);
            int lo = mid - half - (int)(0.9f * rough(t, phase, seed + (float)i * 3.0f) + 0.5f);
            int hi = mid + half + (int)(0.9f * rough(t, phase, seed + 5.0f + (float)i * 3.0f) + 0.5f);

            int d = rows - 1 - row; /* distance from the base */

            if (dir == FLAME_UP || dir == FLAME_DOWN) {
                int y = (dir == FLAME_UP) ? along - 1 - d : along + d;
                if (y < g->band_y || y >= g->band_y + g->band_h) continue;
                if (lo < 0) lo = 0;
                if (hi > SCREEN_W - 1) hi = SCREEN_W - 1;
                if (hi < lo) continue;
                gfx_fill_rect(g, lo, y, hi - lo + 1, 1, LAYER_COL[i]);
            } else {
                int x = (dir == FLAME_RIGHT) ? along + d : along - 1 - d;
                if (x < 0 || x > SCREEN_W - 1) continue;
                if (lo < 0) lo = 0;
                if (hi > SCREEN_H - 1) hi = SCREEN_H - 1;
                if (hi < lo) continue;
                gfx_fill_rect(g, x, lo, 1, hi - lo + 1, LAYER_COL[i]);
            }
        }
    }
}

void flame_draw(gfx_t *g, int cx, int base_y, int h, uint32_t now_ms)
{
    float phase = (float)(now_ms / FLAME_FRAME_MS) * 0.7f;
    flame_core(g, FLAME_UP, base_y, cx, h, phase, 0.0f, &FLAME_DEFAULT);
}

/* ---- border fire ----
 * A continuous ribbon of fire around all four screen edges, with tongues of
 * flame standing on it: the ring is never broken, every tongue is attached, and
 * the corners flare where the ribbons meet. The ribbon's inner edge scallops on
 * the shared clock, while every tongue gets its own hashed shape, size, speed
 * and lean, so the border reads as one uneven, restless fire rather than one
 * flame copied around the frame. */

#define BORDER_MARGIN 10    /* first and last tongue stay this far from the corners */
#define BORDER_GAP_MIN 16   /* gap to the next tongue, px */
#define BORDER_GAP_VAR 22   /* ...plus up to this much, hashed */
#define BAND_FRACTION 0.30f /* ribbon depth as a fraction of reach */
#define BAND_MIN_H 3.0f     /* the ribbon is always a visible flame once the fire is on */
#define BAND_SCALLOP 24.0f  /* px per scallop of the ribbon's inner edge */
#define BAND_END_TAPER 24   /* px over which the ribbon deepens toward each corner */

/* edges 0..3: top, bottom, left, right */
static const flame_dir_t EDGE_DIR[4] = { FLAME_DOWN, FLAME_UP, FLAME_RIGHT, FLAME_LEFT };

static unsigned hash_u(unsigned x)
{
    x ^= x >> 16;
    x *= 0x45d9f3bu;
    x ^= x >> 16;
    x *= 0x45d9f3bu;
    x ^= x >> 16;
    return x;
}

static float hash01(unsigned x)
{
    return (float)(hash_u(x) & 0xFFFFu) / 65536.0f;
}

/* The unbroken ribbon one edge is made of: a strip whose depth from the screen
 * edge undulates along its length, in the same three layers as the tongues, so
 * it reads as their fused bases. Layer depths are clamped to at least one pixel,
 * which is what keeps the ring continuous. */
static void band_core(gfx_t *g, flame_dir_t dir, int len, float band_h, float phase,
                      float seed)
{
    int ymax = (int)(band_h * 1.4f) + 2;
    if (dir == FLAME_DOWN) {
        if (g->band_y > ymax) return;
    } else if (dir == FLAME_UP) {
        if (g->band_y + g->band_h <= SCREEN_H - ymax) return;
    }
    /* the side ribbons run the full height; their rows are skipped below */

    for (int p = 0; p < len; p++) {
        if (dir == FLAME_LEFT || dir == FLAME_RIGHT) {
            if (p < g->band_y || p >= g->band_y + g->band_h) continue;
        }

        /* the corner flare: deepen toward the last scallop at each end */
        float ends = 0.0f;
        if (p < BAND_END_TAPER) ends += 1.0f - (float)p / (float)BAND_END_TAPER;
        if (p > len - 1 - BAND_END_TAPER) {
            ends += 1.0f - (float)(len - 1 - p) / (float)BAND_END_TAPER;
        }
        float scale = 1.0f + 0.4f * ends;

        float t = (float)p / BAND_SCALLOP;
        for (int i = 0; i < 3; i++) {
            float wig = rough(t, phase, seed + (float)i * 3.0f);
            int d = (int)(band_h * LAYER_SIZE[i] * scale + band_h * 0.35f * wig + 0.5f);
            if (d < 1) d = 1;

            if (dir == FLAME_DOWN)        gfx_fill_rect(g, p, 0, 1, d, LAYER_COL[i]);
            else if (dir == FLAME_UP)     gfx_fill_rect(g, p, SCREEN_H - d, 1, d, LAYER_COL[i]);
            else if (dir == FLAME_RIGHT)  gfx_fill_rect(g, 0, p, d, 1, LAYER_COL[i]);
            else                          gfx_fill_rect(g, SCREEN_W - d, p, d, 1, LAYER_COL[i]);
        }
    }
}

void flame_border(gfx_t *g, int reach, uint32_t now_ms, int flicker)
{
    if (reach < 6) return;

    float base = (float)(now_ms / FLAME_FRAME_MS) * 0.7f * (float)flicker;
    float band_h = (float)reach * BAND_FRACTION + BAND_MIN_H;

    for (int edge = 0; edge < 4; edge++) {
        int len = (edge < 2) ? SCREEN_W : SCREEN_H;
        unsigned rng = 0x9E37u + (unsigned)edge * 517u;
        flame_dir_t dir = EDGE_DIR[edge];
        int anchor = (dir == FLAME_UP) ? SCREEN_H : ((dir == FLAME_LEFT) ? SCREEN_W : 0);

        /* the ribbon first, so the tongues stand on it. It undulates slower than
         * the tongues flicker, on its own per edge phase */
        float bh = band_h * (0.9f + 0.2f * hash01(rng++));
        float bph = base * 0.8f + 7.0f * hash01(rng++);
        float bsd = 9.0f * hash01(rng++);
        band_core(g, dir, len, bh, bph, bsd);

        int pos = BORDER_MARGIN + (int)(hash01(rng++) * 10.0f);
        while (pos <= len - 1 - BORDER_MARGIN) {
            flame_style_t st;
            st.aspect = 0.45f + 0.45f * hash01(rng++);
            st.sway = 0.5f + 1.3f * hash01(rng++);
            st.breathe = 0.04f + 0.08f * hash01(rng++);

            /* squared bias: mostly small and mid tongues, a few tall ones */
            float u = hash01(rng++);
            int h = (int)((float)reach * (0.55f + 0.5f * u * u) + 0.5f);

            /* its own flicker rate, so the tongues never move in lockstep */
            float speed = 0.7f + 0.9f * hash01(rng++);
            float ph = base * speed + 7.0f * hash01(rng++);
            float sd = 9.0f * hash01(rng++);

            flame_core(g, dir, anchor, pos, h, ph, sd, &st);

            pos += BORDER_GAP_MIN + (int)(hash01(rng++) * (float)BORDER_GAP_VAR);
        }
    }
}
