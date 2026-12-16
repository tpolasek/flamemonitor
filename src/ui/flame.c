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

void flame_draw(gfx_t *g, int cx, int base_y, int h, uint32_t now_ms)
{
    if (h < 6) return;

    float phase = (float)(now_ms / FLAME_FRAME_MS) * 0.7f;

    for (int i = 0; i < 3; i++) {
        /* each layer breathes on its own phase, so they never pulse in step */
        float breathe = 1.0f + 0.08f * sinf(phase * 1.6f + (float)i * 2.1f);
        float lh = (float)h * LAYER_SIZE[i] * breathe;
        float lw = lh * FLAME_ASPECT;
        int rows = (int)lh;

        for (int row = 0; row < rows; row++) {
            float t = (float)row / lh;
            int half = (int)(lw * 0.5f * profile(t) + 0.5f);
            if (half < 1) half = 1;

            /* the tip wanders far more than the base, and the wave travels up */
            float wander = (1.0f - t) * (1.0f - t);
            float sway = 2.6f * wander * sinf(phase + 3.1f * t)
                       + 1.2f * wander * sinf(phase * 2.4f + 6.7f * t);

            int y = base_y - rows + row;
            int x0 = cx + (int)(sway + 0.5f) - half
                     - (int)(0.9f * rough(t, phase, (float)i * 3.0f) + 0.5f);
            int x1 = cx + (int)(sway + 0.5f) + half
                     + (int)(0.9f * rough(t, phase, 5.0f + (float)i * 3.0f) + 0.5f);
            gfx_fill_rect(g, x0, y, x1 - x0 + 1, 1, LAYER_COL[i]);
        }
    }
}
