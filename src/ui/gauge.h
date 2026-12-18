#ifndef FM_GAUGE_H
#define FM_GAUGE_H

#include <stdint.h>

#include "core/engine.h"
#include "gfx/gfx.h"

/* The half gauge the lower panel shows instead of the hour graph once a tap on the
 * panel switches to it: a 180 degree dial with the four zones as wedges, left to
 * right in temperature order, and the live temperature on a needle. now_ms only
 * drives the overfire blink, in step with the big number. */
void gauge_draw(gfx_t *g, const app_state_t *st, uint32_t now_ms);

#endif /* FM_GAUGE_H */
