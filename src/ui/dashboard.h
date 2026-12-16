#ifndef FM_DASHBOARD_H
#define FM_DASHBOARD_H

#include <stdint.h>

#include "core/engine.h"
#include "gfx/gfx.h"

/* Draws the whole dashboard. now_ms only drives the overfire flash. */
void dashboard_draw(gfx_t *g, const app_state_t *st, uint32_t now_ms);

#endif /* FM_DASHBOARD_H */
