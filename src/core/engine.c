#include "core/engine.h"

void engine_init(engine_t *e)
{
    tf_init(&e->filter);
    re_init(&e->rate);
    hist_init(&e->hist);
    zone_init(&e->zs);
    e->sensor_fault = false;
}

void engine_sample(engine_t *e, const sensor_reading_t *r, uint32_t now_ms)
{
    e->sensor_fault = (r == NULL) || !r->valid || r->fault;
    if (e->sensor_fault) return;

    tf_push(&e->filter, r->celsius);
    if (!tf_valid(&e->filter)) return;

    float median = tf_median(&e->filter);
    re_push(&e->rate, median, now_ms);
    hist_push(&e->hist, median, now_ms);
    zone_update(&e->zs, zone_from_temp(median), now_ms);
}

void engine_publish(const engine_t *e, app_state_t *out, uint32_t now_ms)
{
    out->temp_valid = tf_valid(&e->filter) && !e->sensor_fault;
    out->temp_c = tf_median(&e->filter);

    /* rates are stale while the sensor is faulted, so stop showing them */
    out->rate_fast_valid = !e->sensor_fault && re_fast(&e->rate, &out->rate_fast_cpm);
    out->rate_slow_valid = !e->sensor_fault && re_slow(&e->rate, &out->rate_slow_cp5m);

    out->zone = e->zs.zone;
    out->zone_dwell_ms = zone_dwell_ms(&e->zs, now_ms);

    /* The 5 min rate is the steadier predictor: a least squares slope over 300
     * points is far less noisy than one over 60, so the estimate stops jumping.
     * re_slow() is degC per RATE_SLOW_S seconds; reload_estimate() wants per minute. */
    float slow_cpm = out->rate_slow_cp5m * (60.0f / (float)RATE_SLOW_S);
    out->reload = reload_estimate(out->temp_c, slow_cpm,
                                  out->rate_slow_valid && out->temp_valid,
                                  &out->reload_minutes);

    out->sensor_fault = e->sensor_fault;
    out->hist = &e->hist;
}
