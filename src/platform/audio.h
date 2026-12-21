#ifndef FM_AUDIO_H
#define FM_AUDIO_H

#include <stdbool.h>

/* Shared contract for the speaker, mirroring sensor.h and touch.h. The board drives an
 * amplifier from a square wave on a GPIO, so a tone is a frequency rather than a sample,
 * and it is started and stopped rather than played for a duration: the render loop must
 * never block on a sound, so how long a tone lasts and how often it repeats is
 * core/alarm.h's business and only the waveform is the driver's. The desktop has no
 * speaker and its driver does nothing. */

typedef struct {
    const char *name;
    void (*init)(void);
    /* Enables or disables the amplifier. It idles at a few milliamps and hisses, so it
     * is only powered while there is something to say - which also keeps it off
     * through the idle doze. */
    void (*amp)(bool on);
    /* Starts a square wave at hz, or retunes one that is already sounding. */
    void (*tone)(unsigned hz);
    /* Silences the speaker and leaves the amplifier as it was. */
    void (*quiet)(void);
} audio_driver_t;

const audio_driver_t *audio_driver(void);

#endif /* FM_AUDIO_H */
