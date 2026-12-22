#include "core/blank.h"

/* The whole policy. Rows are zones, columns the 5 min trend, and a cell is what the
 * panel does there: LIT never blanks, anything else blanks for off_ms and lights for
 * on_ms. Only the optimal zone falling is worth leaving alone - a coasting burn has
 * nothing to watch, and the lit moment every BLANK_OFF_MS still shows the temperature
 * and the reload estimate. Bringing the fire up, a rising burn, too hot and overfire
 * all stay lit, and so does anything the policy cannot read. */
#define LIT {0u, 0u}
#define CYCLE {BLANK_OFF_MS, BLANK_ON_MS}

static const blank_duty_t POLICY[ZONE_COUNT][3] = {
    /*                falling  flat     rising */
    [ZONE_COLD]    = {LIT,     LIT,     LIT},
    [ZONE_OPTIMAL] = {CYCLE,   LIT,     LIT},
    [ZONE_TOO_HOT] = {LIT,     LIT,     LIT},
    [ZONE_OVERFIRE] = {LIT,    LIT,     LIT},
};

static const blank_duty_t NEVER = {0u, 0u};

enum { TREND_FALLING = 0, TREND_FLAT, TREND_RISING };

static int trend_of(float rate_cpm)
{
    if (rate_cpm < -RATE_FLAT_CPM) return TREND_FALLING;
    if (rate_cpm > RATE_FLAT_CPM) return TREND_RISING;
    return TREND_FLAT;
}

static const blank_duty_t *policy_for(const app_state_t *st)
{
    /* a state the policy cannot read keeps the panel lit: with no temperature or no
     * rate there is no zone or trend to look up, and blanking on a guess would hide a
     * reading that is still being taken - or a fault */
    if (!st->temp_valid || st->sensor_fault || !st->rate_fast_valid) return &NEVER;
    return &POLICY[st->zone][trend_of(st->rate_fast_cpm)];
}

static bool dark(const blank_state_t *bs)
{
    return bs->duty.off_ms != 0u && !bs->lit && !bs->peek;
}

void blank_init(blank_state_t *bs)
{
    bs->duty = NEVER;
    bs->lit = true;
    bs->since_ms = 0u;
    bs->peek = false;
    bs->peek_until_ms = 0u;
}

bool blank_update(blank_state_t *bs, const app_state_t *st, uint32_t now_ms)
{
    const blank_duty_t *d = policy_for(st);

    /* a new policy opens on its lit phase, so a burn whose rate flaps around flat can
     * at worst keep the panel on - it can never blink it off */
    if (d->off_ms != bs->duty.off_ms || d->on_ms != bs->duty.on_ms) {
        bs->duty = *d;
        bs->lit = true;
        bs->since_ms = now_ms;
    } else if (bs->duty.off_ms != 0u) {
        uint32_t span = bs->lit ? bs->duty.on_ms : bs->duty.off_ms;
        if (now_ms - bs->since_ms >= span) {
            bs->lit = !bs->lit;
            bs->since_ms = now_ms;
        }
    }

    if (bs->peek && (int32_t)(now_ms - bs->peek_until_ms) >= 0) bs->peek = false;
    return !dark(bs);
}

bool blank_touch(blank_state_t *bs, uint32_t now_ms)
{
    bool was_dark = dark(bs);
    bs->peek = true;
    bs->peek_until_ms = now_ms + BLANK_PEEK_MS;
    /* the cycle opens lit again too, so the dark that follows the look is the same
     * span every time - BLANK_OFF_MS less the part of the look that outlasted the lit
     * window - rather than whatever happened to be left of the old phase */
    bs->lit = true;
    bs->since_ms = now_ms;
    return was_dark;
}
