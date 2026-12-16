#include "platform/power.h"

/* A desktop has no battery to save and has to keep painting the preview window, so
 * this driver never sleeps: it reports that the platform cannot, and the caller keeps
 * running. The idle policy still runs, so its decisions can be watched in the log. */
static bool desktop_sleep_for(unsigned seconds)
{
    (void)seconds;
    return false;
}

/* Nothing to blank: the preview window is raylib's, so the caller draws an "asleep"
 * screen instead to stand in for a panel whose backlight is off. */
static void desktop_display_off(void) {}
static void desktop_display_on(void) {}

const power_driver_t *power_driver(void)
{
    static const power_driver_t driver = {"desktop-noop", desktop_sleep_for,
                                          desktop_display_off, desktop_display_on};
    return &driver;
}
