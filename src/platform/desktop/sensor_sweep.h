#ifndef FM_SENSOR_SWEEP_H
#define FM_SENSOR_SWEEP_H

#include <stdbool.h>

/* Live dev harness: triangle wave SWEEP_MIN_C -> SWEEP_MAX_C -> SWEEP_MIN_C.
 * Pausing holds the temperature so a zone can be inspected. */
void sweep_set_paused(bool paused);
bool sweep_paused(void);
void sweep_nudge(float delta_c);

#endif /* FM_SENSOR_SWEEP_H */
