#ifndef FM_ZONE_H
#define FM_ZONE_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"

typedef enum {
    ZONE_COLD = 0,
    ZONE_OPTIMAL,
    ZONE_TOO_HOT,
    ZONE_OVERFIRE
} zone_t;

typedef struct {
    zone_t zone;
    uint32_t entered_ms;
    bool started;
} zone_state_t;

zone_t zone_from_temp(float celsius);
const char *zone_name(zone_t z);
/* Where zone z ends, temperature ascending. The first three are the ZONE_*_MAX_C
 * thresholds; overfire is capped at GRAPH_MAX_C so the scales that draw it have an
 * end. */
float zone_upper_c(zone_t z);

void zone_init(zone_state_t *zs);
/* Re-stamps entered_ms when the zone changes. */
void zone_update(zone_state_t *zs, zone_t now, uint32_t now_ms);
uint32_t zone_dwell_ms(const zone_state_t *zs, uint32_t now_ms);

typedef enum {
    RELOAD_NONE = 0, /* rising or flat: no estimate */
    RELOAD_NOW,      /* already at or below the target */
    RELOAD_ESTIMATE
} reload_status_t;

/* Minutes until temp_c falls to RELOAD_TARGET_C at the current fall rate.
 * rate_cpm is degC per minute and negative while falling. */
reload_status_t reload_estimate(float temp_c, float rate_cpm, bool rate_valid,
                                float *minutes);

#endif /* FM_ZONE_H */
