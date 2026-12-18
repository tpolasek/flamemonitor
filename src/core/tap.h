#ifndef FM_TAP_H
#define FM_TAP_H

#include <stdbool.h>
#include <stdint.h>

#include "platform/touch.h"

/* Turns raw contact from a touch_driver_t into taps. The panel is polled, so the
 * first poll that sees a finger is the tap: the action fires the moment the panel
 * is touched rather than when the finger lifts, and a finger held down never
 * repeats. A resistive panel also chatters as the pressure varies across one
 * touch, so a press within TAP_REPEAT_MS of the last tap is the same touch. */

typedef struct {
    bool down;           /* the panel was pressed on the previous poll */
    bool tapped_before;  /* a tap has fired, so last_tap_ms is meaningful */
    uint32_t last_tap_ms;
} tap_state_t;

void tap_init(tap_state_t *st);
/* Feed this each poll. Returns true on the poll where a new tap starts. */
bool tap_update(tap_state_t *st, bool pressed, uint32_t now_ms);

#endif /* FM_TAP_H */
