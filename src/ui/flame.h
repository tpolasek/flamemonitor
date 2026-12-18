#ifndef FM_FLAME_H
#define FM_FLAME_H

#include <stdint.h>

#include "gfx/gfx.h"

typedef enum {
    FLAME_UP,    /* stands on its base, tip at the top */
    FLAME_DOWN,  /* hangs from its base, tip at the bottom */
    FLAME_RIGHT, /* anchored on its left, tip pointing right */
    FLAME_LEFT   /* anchored on its right, tip pointing left */
} flame_dir_t;

/* A teardrop flame in three nested layers, wobbling on a clock driven phase.
 * cx is the flame's centre, base_y the row just below its base, h its height in
 * pixels; the caller scales h with the burn so the fire grows with the stove. */
void flame_draw(gfx_t *g, int cx, int base_y, int h, uint32_t now_ms);

/* Fire framing the display once the burn is past the optimal zone: a continuous
 * wavy ribbon of flame along all four screen edges with separate tongues
 * standing on it, so the ring is never broken. reach is the depth of the tallest
 * tongue in pixels; flicker is the phase speed multiplier, 1 when too hot and 2
 * in overfire, where the whole border whips up. */
void flame_border(gfx_t *g, int reach, uint32_t now_ms, int flicker);

#endif /* FM_FLAME_H */
