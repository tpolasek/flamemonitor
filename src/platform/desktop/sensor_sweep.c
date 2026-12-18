#include "platform/desktop/sensor_sweep.h"

#include <stdint.h>

#include "config.h"
#include "platform/sensor.h"

static bool paused;
static bool have_hold;
static float hold_c = SWEEP_MIN_C;
static uint32_t rng_state = 0x2A5F1E3Du;

static float noise_unit(void)
{
    rng_state = rng_state * 1103515245u + 12345u;
    /* map a 15 bit slice to [-1, 1) */
    return (float)(int32_t)((rng_state >> 13) & 0x7FFFu) / 16384.0f * 2.0f - 1.0f;
}

/* One full up+down cycle. Integer maths: the period is far longer than a float
 * mantissa stays accurate for once the virtual clock runs for hours. */
#define SWEEP_PERIOD_MS \
    ((uint32_t)(2000.0f * (SWEEP_MAX_C - SWEEP_MIN_C) / SWEEP_RATE_C_PER_S))

static float sweep_temp(uint32_t now_ms)
{
    float span = SWEEP_MAX_C - SWEEP_MIN_C;
    uint32_t t = now_ms % SWEEP_PERIOD_MS;
    float pos = (float)t * 0.001f * SWEEP_RATE_C_PER_S; /* 0 .. 2*span */
    if (pos > span) pos = 2.0f * span - pos;
    return SWEEP_MIN_C + pos;
}

void sweep_set_paused(bool p)
{
    paused = p;
    have_hold = false;
}

bool sweep_paused(void)
{
    return paused;
}

void sweep_nudge(float delta_c)
{
    hold_c += delta_c;
    if (hold_c < SWEEP_MIN_C) hold_c = SWEEP_MIN_C;
    if (hold_c > SWEEP_MAX_C) hold_c = SWEEP_MAX_C;
    have_hold = true;
    paused = true;
}

static bool sweep_init(void)
{
    paused = false;
    have_hold = false;
    hold_c = SWEEP_MIN_C;
    return true;
}

static bool sweep_read(sensor_reading_t *out, uint32_t now_ms)
{
    float t = sweep_temp(now_ms);
    if (paused) {
        if (!have_hold) {
            hold_c = t;
            have_hold = true;
        }
        t = hold_c;
    } else {
        have_hold = false;
    }

    out->valid = true;
    out->fault = false;
    out->celsius = t + noise_unit() * SWEEP_NOISE_C;
    return true;
}

const sensor_driver_t *sensor_driver(void)
{
    static const sensor_driver_t driver = { "sweep", sweep_init, sweep_read };
    return &driver;
}
