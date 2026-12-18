#ifndef FM_IDLE_H
#define FM_IDLE_H

#include <stdbool.h>
#include <stdint.h>

/* Watches for a fire that has gone out. Once the flue has stayed below IDLE_OFF_C for
 * IDLE_AFTER_S, the device stops driving the display and only wakes every IDLE_POLL_S
 * to re-check the temperature; the first reading back above IDLE_OFF_C wakes it fully,
 * and so does a tap on the panel (idle_touch), which also starts the countdown over.
 *
 * Everything here works in elapsed seconds the platform supplies rather than in
 * uptime, because a deep sleep resets the uptime clock and the off timer has to
 * survive one. Unsigned subtraction is wrap safe as long as the clock is monotonic. */

typedef enum {
    IDLE_RUN,   /* the fire is lit, or the reading is unusable: run normally */
    IDLE_SLEEP, /* off for over the threshold: park until the next poll */
    IDLE_WAKE,  /* dozing and the device should resume: the flue is warm, or the
                 * panel was tapped */
} idle_action_t;

typedef struct {
    bool off;             /* the flue has been cold since off_since_s */
    bool dozing;          /* cold long enough that the device is sleeping between checks */
    uint32_t off_since_s; /* when the fire went out, meaningful only while off */
} idle_state_t;

void idle_init(idle_state_t *st);

/* Feed this a raw reading rather than the engine's 10 s median: a device that has
 * been asleep has no warmed up filter to publish from. */
idle_action_t idle_update(idle_state_t *st, bool temp_valid, float temp_c, uint32_t now_s);

/* Someone tapped the panel: the countdown runs again from now, whether or not the
 * flue has warmed, so the display stays on for another full IDLE_AFTER_S. Returns
 * IDLE_WAKE if the device was dozing and should resume, IDLE_RUN otherwise. */
idle_action_t idle_touch(idle_state_t *st, uint32_t now_s);

#endif /* FM_IDLE_H */
