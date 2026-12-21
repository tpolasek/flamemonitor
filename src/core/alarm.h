#ifndef FM_ALARM_H
#define FM_ALARM_H

#include <stdbool.h>
#include <stdint.h>

#include "core/engine.h"

/* What the speaker should be doing right now. hz is 0 while it should be silent. The
 * amplifier gets a say of its own because it idles at a few milliamps and hisses: it is
 * powered only while there is something to say, which is also what keeps it off through
 * the idle doze. */
typedef struct {
    bool amp_on;
    unsigned hz; /* 0 = silent */
} alarm_sound_t;

typedef struct {
    bool active;       /* in a fault or an overfire episode */
    bool fault;        /* the episode is a fault rather than an overfire */
    uint32_t since_ms; /* when this episode began, meaningful only while active */
    bool muted;        /* a tap silenced it */
    uint32_t muted_until_ms;
} alarm_state_t;

void alarm_init(alarm_state_t *as);

/* Someone tapped the panel: silence whatever is sounding for ALARM_MUTE_MS, amplifier
 * included. Returns false if nothing was sounding, in which case the tap arms nothing -
 * otherwise every tap that swaps the graph for the gauge would quietly disarm the alarm
 * for the next five minutes. */
bool alarm_mute(alarm_state_t *as, uint32_t now_ms);

/* Two states are worth hearing and not just seeing: a sensor fault, which would
 * otherwise sit unnoticed on a display nobody is looking at, and overfire. The fault
 * wins when both are true - with no reading, the zone is not a measurement.
 *
 * Patterns run off now_ms rather than on delays, so this never blocks and never plays
 * anything for a duration: it says what should be sounding now and the platform makes
 * it so. Unsigned subtraction is wrap safe as long as the clock is monotonic. */
alarm_sound_t alarm_update(alarm_state_t *as, const app_state_t *st, uint32_t now_ms);

#endif /* FM_ALARM_H */
