#ifndef FM_ENGINE_H
#define FM_ENGINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "core/history.h"
#include "core/rate_est.h"
#include "core/temp_filter.h"
#include "core/zone.h"
#include "platform/sensor.h"

typedef struct {
    temp_filter_t filter;
    rate_est_t rate;
    history_t hist;
    zone_state_t zs;
    bool sensor_fault;
} engine_t;

/* Which lower panel the dashboard shows. A tap on the panel switches it, so it is UI
 * state rather than engine output: the platform sets it and engine_publish() leaves
 * it alone. */
typedef enum {
    VIEW_HISTORY = 0, /* the hour graph */
    VIEW_GAUGE,       /* the half gauge */
} dash_view_t;

/* Flat read model: the only thing the UI looks at. */
typedef struct {
    bool temp_valid;
    float temp_c; /* MEDIAN_WINDOW_S median */

    bool rate_fast_valid;
    float rate_fast_cpm; /* degC per minute over the last 5 minutes */

    bool rate_slow_valid;
    float rate_slow_cpm; /* degC per minute over the last 15 minutes */

    zone_t zone;
    uint32_t zone_dwell_ms;

    reload_status_t reload;
    float reload_minutes;

    bool sensor_fault;
    const history_t *hist;

    dash_view_t view;
} app_state_t;

void engine_init(engine_t *e);
void engine_sample(engine_t *e, const sensor_reading_t *r, uint32_t now_ms);
void engine_publish(const engine_t *e, app_state_t *out, uint32_t now_ms);

#endif /* FM_ENGINE_H */
