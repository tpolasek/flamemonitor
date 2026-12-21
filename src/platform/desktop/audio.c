#include "platform/audio.h"

/* A preview window has no speaker, so this driver does nothing at all - the alarm
 * policy still runs on the same app_state_t the device sees, and its decisions are
 * logged by the loop that applies them, the way the idle transitions are. */
static void desktop_init(void) {}
static void desktop_amp(bool on)
{
    (void)on;
}
static void desktop_tone(unsigned hz)
{
    (void)hz;
}
static void desktop_quiet(void) {}

const audio_driver_t *audio_driver(void)
{
    static const audio_driver_t driver = {"desktop-silent", desktop_init, desktop_amp,
                                          desktop_tone, desktop_quiet};
    return &driver;
}
