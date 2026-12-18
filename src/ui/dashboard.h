#ifndef FM_DASHBOARD_H
#define FM_DASHBOARD_H

#include <stdint.h>

#include "core/engine.h"
#include "gfx/gfx.h"

/* Draws the whole dashboard. now_ms only drives the overfire flash; clock_s is the
 * local time of day in seconds, which labels the graph's time span. */
void dashboard_draw(gfx_t *g, const app_state_t *st, uint32_t now_ms, uint32_t clock_s);

/* The zone's colour everywhere it appears: the big number, the graph bands, the
 * gauge wedges and the reload estimate. */
gfx_color dash_zone_col(zone_t z);

#endif /* FM_DASHBOARD_H */
