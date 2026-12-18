#include "core/tap.h"

#include "config.h"

void tap_init(tap_state_t *st)
{
    st->down = false;
    st->tapped_before = false;
    st->last_tap_ms = 0u;
}

bool tap_update(tap_state_t *st, bool pressed, uint32_t now_ms)
{
    bool edge = pressed && !st->down;
    st->down = pressed;
    if (!edge) return false;

    if (st->tapped_before && (uint32_t)(now_ms - st->last_tap_ms) < TAP_REPEAT_MS) return false;
    st->tapped_before = true;
    st->last_tap_ms = now_ms;
    return true;
}
