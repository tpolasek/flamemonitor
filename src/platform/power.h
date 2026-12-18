#ifndef FM_POWER_H
#define FM_POWER_H

#include <stdbool.h>

/* Shared contract for parking the CPU between idle checks (see core/idle.h).
 * The desktop has nothing to gain from sleeping, so its driver is a no-op that
 * reports it cannot sleep; the ESP32 implements this with light sleep, which keeps
 * RAM, so the loop resumes exactly where it parked with the engine intact. */

typedef struct {
    const char *name;
    /* Parks for up to ms milliseconds. Returns false if the platform cannot sleep,
     * in which case the caller just carries on. May return early: the caller sleeps
     * in slices no longer than IDLE_TOUCH_POLL_MS and checks the panel between them
     * for the tap that ends the doze. */
    bool (*sleep_for)(unsigned ms);
    /* Blanks the panel: on the ILI9341, SLPIN plus backlight off. */
    void (*display_off)(void);
    /* Wakes the panel. SLPIN drops the panel's GRAM, so this must be followed by a
     * full repaint - and it has to respect the panel's own start up delays before
     * that repaint, 5 ms to the next command and 120 ms to frame data. */
    void (*display_on)(void);
} power_driver_t;

const power_driver_t *power_driver(void);

#endif /* FM_POWER_H */
