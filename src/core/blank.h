#ifndef FM_BLANK_H
#define FM_BLANK_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"
#include "core/engine.h"

/* Runs the panel's duty cycle while the device keeps working. This is not the idle
 * watchdog: nothing sleeps here. The sensor is still sampled at SAMPLE_HZ, the flue
 * is still published, an overfire still alarms - only the backlight goes out.
 *
 * The policy is the table in core/blank.c: a row per zone and a column per 5 min
 * trend, each cell a duty cycle. A cell with off_ms 0 never blanks; any other cell
 * blanks for off_ms and lights for on_ms, repeating, and always opens on its lit
 * phase, so entering a state never blinks the panel off. To give another state its
 * own duty cycle, change that cell and nothing else. */

typedef struct {
    uint32_t off_ms; /* 0 = the panel is never blanked */
    uint32_t on_ms;
} blank_duty_t;

typedef struct {
    blank_duty_t duty;  /* the cell in force */
    bool lit;           /* the cycle is in its lit phase */
    uint32_t since_ms;  /* when the current phase began */
    bool peek;          /* a tap lit the panel and the look is still running */
    uint32_t peek_until_ms;
} blank_state_t;

void blank_init(blank_state_t *bs);

/* True while the panel should be lit. Call it once a frame, like alarm_update(). */
bool blank_update(blank_state_t *bs, const app_state_t *st, uint32_t now_ms);

/* Someone tapped the panel: light it for BLANK_PEEK_MS whatever the policy says, so a
 * tap that swaps the view is not cut off mid read. Returns true if the panel was dark,
 * meaning the tap was a request to see the screen rather than to change it. */
bool blank_touch(blank_state_t *bs, uint32_t now_ms);

#endif /* FM_BLANK_H */
