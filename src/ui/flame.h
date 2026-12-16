#ifndef FM_FLAME_H
#define FM_FLAME_H

#include <stdint.h>

#include "gfx/gfx.h"

/* A teardrop flame in three nested layers, wobbling on a clock driven phase.
 * cx is the flame's centre, base_y the row just below its base, h its height in
 * pixels; the caller scales h with the burn so the fire grows with the stove. */
void flame_draw(gfx_t *g, int cx, int base_y, int h, uint32_t now_ms);

#endif /* FM_FLAME_H */
