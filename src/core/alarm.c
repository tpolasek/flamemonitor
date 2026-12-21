#include "core/alarm.h"

#include "config.h"

/* The chirp: two long blips, the gap between them being what makes it read as a
 * notification rather than a fault in the amplifier. Everything here is sampled once a
 * frame, so these want to be comfortably longer than the frame period or the loop can
 * step straight over a blip. */
#define CHIRP_ON_MS 400u
#define CHIRP_GAP_MS 100u
#define CHIRP_TOTAL_MS (CHIRP_ON_MS + CHIRP_GAP_MS + CHIRP_ON_MS)

/* The alarm swaps tones on this beat for as long as overfire lasts. */
#define ALARM_STEP_MS 250u

void alarm_init(alarm_state_t *as)
{
    as->active = false;
    as->fault = false;
    as->since_ms = 0;
    as->muted = false;
    as->muted_until_ms = 0;
}

bool alarm_mute(alarm_state_t *as, uint32_t now_ms)
{
    if (!as->active) return false;
    as->muted = true;
    as->muted_until_ms = now_ms + ALARM_MUTE_MS;
    return true;
}

alarm_sound_t alarm_update(alarm_state_t *as, const app_state_t *st, uint32_t now_ms)
{
    /* a filter still warming up is not a fault, so the zone is only trusted once there
     * is a reading behind it */
    bool fault = st->sensor_fault;
    bool active = fault || (st->temp_valid && st->zone == ZONE_OVERFIRE);

    if (active != as->active || fault != as->fault) {
        as->active = active;
        as->fault = fault;
        as->since_ms = now_ms;
    }

    alarm_sound_t snd = {false, 0};
    /* the mute is a window rather than a reprieve for this episode, so a second overfire
     * inside it stays silent too; whatever is sounding fades back in when it expires */
    if (as->muted && (int32_t)(now_ms - as->muted_until_ms) >= 0) as->muted = false;
    if (!as->active || as->muted) return snd;
    snd.amp_on = true;

    uint32_t t = now_ms - as->since_ms;
    if (t < ALARM_AMP_LEAD_MS) return snd; /* the amplifier is still waking */
    t -= ALARM_AMP_LEAD_MS;

    if (as->fault) {
        uint32_t phase = t % ALARM_CHIRP_PERIOD_MS;
        if (phase < CHIRP_ON_MS || (phase >= CHIRP_ON_MS + CHIRP_GAP_MS && phase < CHIRP_TOTAL_MS))
            snd.hz = ALARM_CHIRP_HZ;
    } else {
        snd.hz = ((t / ALARM_STEP_MS) & 1u) ? ALARM_TONE_B_HZ : ALARM_TONE_A_HZ;
    }
    return snd;
}
