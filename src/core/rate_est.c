#include "core/rate_est.h"

#define RE_WINDOW_MS 1000

void re_init(rate_est_t *re)
{
    re->count = 0;
    re->head = 0;
    re->acc = 0.0f;
    re->acc_n = 0;
    re->window_start_ms = 0;
    re->primed = false;
    for (int i = 0; i < RATE_SLOW_S; i++) re->v[i] = 0.0f;
}

void re_push(rate_est_t *re, float celsius, uint32_t now_ms)
{
    if (!re->primed) {
        re->window_start_ms = now_ms;
        re->primed = true;
    }

    /* close the finished window before this sample, so it cannot leak across */
    if (re->acc_n > 0 && now_ms - re->window_start_ms >= RE_WINDOW_MS) {
        re->v[re->head] = re->acc / (float)re->acc_n;
        re->head = (re->head + 1 == RATE_SLOW_S) ? 0 : re->head + 1;
        if (re->count < RATE_SLOW_S) re->count++;

        re->acc = 0.0f;
        re->acc_n = 0;
        re->window_start_ms += RE_WINDOW_MS;
        /* resync if we skipped whole windows (fault, paused clock, ...) */
        if (now_ms - re->window_start_ms >= RE_WINDOW_MS) re->window_start_ms = now_ms;
    }

    re->acc += celsius;
    re->acc_n++;
}

/* Points are uniformly spaced at 1 Hz, so time can be the sample index. */
static bool slope_per_sec(const rate_est_t *re, int window, float *per_sec)
{
    int m = (re->count < window) ? re->count : window;
    if (m < RE_MIN_POINTS) return false;

    int start = re->head - m;
    if (start < 0) start += RATE_SLOW_S;

    float sum = 0.0f;
    for (int k = 0; k < m; k++) sum += re->v[(start + k) % RATE_SLOW_S];
    float mean_v = sum / (float)m;
    float mean_t = 0.5f * (float)(m - 1);

    float num = 0.0f, den = 0.0f;
    for (int k = 0; k < m; k++) {
        float dt = (float)k - mean_t;
        float dv = re->v[(start + k) % RATE_SLOW_S] - mean_v;
        num += dt * dv;
        den += dt * dt;
    }
    if (den <= 0.0f) return false;

    *per_sec = num / den;
    return true;
}

bool re_fast(const rate_est_t *re, float *c_per_min)
{
    float s;
    if (!slope_per_sec(re, RATE_FAST_S, &s)) return false;
    *c_per_min = s * 60.0f;
    return true;
}

bool re_slow(const rate_est_t *re, float *c_per_5min)
{
    float s;
    if (!slope_per_sec(re, RATE_SLOW_S, &s)) return false;
    *c_per_5min = s * (float)RATE_SLOW_S;
    return true;
}
