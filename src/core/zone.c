#include "core/zone.h"

static const char *const ZONE_NAMES[ZONE_COUNT] = {
    "COLD/CREOSOTE",
    "OPTIMAL",
    "TOO HOT",
    "OVERFIRE!"
};

zone_t zone_from_temp(float celsius)
{
    if (celsius < ZONE_COLD_MAX_C) return ZONE_COLD;
    if (celsius < ZONE_OPTIMAL_MAX_C) return ZONE_OPTIMAL;
    if (celsius < ZONE_TOO_HOT_MAX_C) return ZONE_TOO_HOT;
    return ZONE_OVERFIRE;
}

const char *zone_name(zone_t z)
{
    if ((unsigned)z >= ZONE_COUNT) return "?";
    return ZONE_NAMES[z];
}

float zone_upper_c(zone_t z)
{
    switch (z) {
    case ZONE_COLD:
        return ZONE_COLD_MAX_C;
    case ZONE_OPTIMAL:
        return ZONE_OPTIMAL_MAX_C;
    case ZONE_TOO_HOT:
        return ZONE_TOO_HOT_MAX_C;
    default:
        return GRAPH_MAX_C;
    }
}

void zone_init(zone_state_t *zs)
{
    zs->zone = ZONE_COLD;
    zs->entered_ms = 0;
    zs->started = false;
}

void zone_update(zone_state_t *zs, zone_t now, uint32_t now_ms)
{
    if (!zs->started || zs->zone != now) {
        zs->zone = now;
        zs->entered_ms = now_ms;
        zs->started = true;
    }
}

uint32_t zone_dwell_ms(const zone_state_t *zs, uint32_t now_ms)
{
    if (!zs->started || now_ms < zs->entered_ms) return 0;
    return now_ms - zs->entered_ms;
}

reload_status_t reload_estimate(float temp_c, float rate_cpm, bool rate_valid,
                                float *minutes)
{
    *minutes = 0.0f;
    if (temp_c <= RELOAD_TARGET_C) return RELOAD_NOW;
    if (!rate_valid || rate_cpm > -RELOAD_FALL_MIN_CPM) return RELOAD_NONE;

    float m = (temp_c - RELOAD_TARGET_C) / -rate_cpm;
    if (m > RELOAD_MAX_MIN) m = RELOAD_MAX_MIN;
    *minutes = m;
    return RELOAD_ESTIMATE;
}
