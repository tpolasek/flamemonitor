#ifndef FM_GAUGE_H
#define FM_GAUGE_H

#include <stdint.h>

#include "core/engine.h"
#include "gfx/gfx.h"

/* The half gauge the lower panel shows instead of the hour graph once a tap on the
 * panel switches to it: a 180 degree dial in three wedges, cold, optimal and one
 * running from orange to red across too hot and overfire, all the way in to the hub,
 * and the live temperature on a red needle edged in black. now_ms only drives the
 * overfire blink, in step with the big number; no needle while the reading is
 * unusable. */
void gauge_draw(gfx_t *g, const app_state_t *st, uint32_t now_ms);

#endif /* FM_GAUGE_H */
