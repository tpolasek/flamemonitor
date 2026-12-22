#include "platform/desktop/selftest.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "core/alarm.h"
#include "core/blank.h"
#include "core/engine.h"
#include "core/history.h"
#include "core/idle.h"
#include "core/rate_est.h"
#include "core/tap.h"
#include "core/temp_filter.h"
#include "core/zone.h"

static int failures;

static void check(const char *name, int ok)
{
    printf("  %s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) failures++;
}

static void check_near(const char *name, float got, float want, float tol)
{
    int ok = fabsf(got - want) <= tol;
    if (!ok) printf("       got %.3f want %.3f\n", got, want);
    check(name, ok);
}

static void test_median(void)
{
    temp_filter_t tf;
    tf_init(&tf);
    check("median invalid before warmup", !tf_valid(&tf));

    for (int i = 1; i <= 10; i++) tf_push(&tf, (float)i);
    check("median valid after warmup", tf_valid(&tf));
    check_near("median of 1..10", tf_median(&tf), 5.5f, 0.001f);

    tf_init(&tf);
    for (int i = 0; i < 9; i++) tf_push(&tf, 100.0f);
    tf_push(&tf, 900.0f);
    check_near("median rejects a spike", tf_median(&tf), 100.0f, 0.001f);

    tf_init(&tf);
    for (int i = 0; i < 50; i++) tf_push(&tf, 20.0f);
    for (int i = 0; i < 50; i++) tf_push(&tf, 40.0f);
    check_near("median over the whole window", tf_median(&tf), 30.0f, 0.001f);
}

static void test_rate(void)
{
    rate_est_t re;
    re_init(&re);
    /* 1 degC per second for a quarter of an hour fills both windows */
    for (int s = 0; s < 900; s++) re_push(&re, (float)s, (uint32_t)(s * 1000));
    float fast = 0.0f, slow = 0.0f;
    check("fast rate valid", re_fast(&re, &fast));
    check("slow rate valid", re_slow(&re, &slow));
    check_near("1 degC/s ramp is 60 degC/min over 5 min", fast, 60.0f, 0.5f);
    check_near("1 degC/s ramp is 60 degC/min over 15 min", slow, 60.0f, 0.5f);

    re_init(&re);
    for (int s = 0; s < 900; s++) re_push(&re, 250.0f, (uint32_t)(s * 1000));
    re_fast(&re, &fast);
    check_near("flat temp gives zero rate", fast, 0.0f, 0.01f);

    /* five minutes of steep fall, then ten minutes flat: the 5 min window sees only
     * the flat while the 15 min one still carries the fall */
    re_init(&re);
    for (int s = 0; s < 900; s++) {
        re_push(&re, (s < 300) ? 400.0f - 0.2f * (float)s : 340.0f, (uint32_t)(s * 1000));
    }
    re_fast(&re, &fast);
    re_slow(&re, &slow);
    check_near("the 5 min window has gone flat", fast, 0.0f, 0.01f);
    check_near("the 15 min window still sees the fall", slow, -3.1f, 0.2f);

    re_init(&re);
    check("rate invalid before warmup", !re_fast(&re, &fast));
}

static void test_zones(void)
{
    check("204.9 is cold", zone_from_temp(204.9f) == ZONE_COLD);
    check("205.0 is optimal", zone_from_temp(205.0f) == ZONE_OPTIMAL);
    check("369.9 is optimal", zone_from_temp(369.9f) == ZONE_OPTIMAL);
    check("370.0 is too hot", zone_from_temp(370.0f) == ZONE_TOO_HOT);
    check("469.9 is too hot", zone_from_temp(469.9f) == ZONE_TOO_HOT);
    check("470.0 is overfire", zone_from_temp(470.0f) == ZONE_OVERFIRE);
    check("600.0 is overfire", zone_from_temp(600.0f) == ZONE_OVERFIRE);
}

static void test_reload(void)
{
    float m = 0.0f;
    check("falling 5 degC/min from 305C estimates 20 min",
          reload_estimate(305.0f, -5.0f, true, &m) == RELOAD_ESTIMATE &&
              fabsf(m - 20.0f) < 0.01f);
    check("below target is RELOAD_NOW", reload_estimate(200.0f, -5.0f, true, &m) == RELOAD_NOW);
    check("rising has no estimate", reload_estimate(300.0f, 5.0f, true, &m) == RELOAD_NONE);
    check("noise level rate has no estimate",
          reload_estimate(300.0f, -0.2f, true, &m) == RELOAD_NONE);
    check("invalid rate has no estimate", reload_estimate(300.0f, -5.0f, false, &m) == RELOAD_NONE);
    check("estimate is clamped",
          reload_estimate(900.0f, -0.51f, true, &m) == RELOAD_ESTIMATE && m <= RELOAD_MAX_MIN);
}

/* The engine feeds the estimate from the 5 min window, never the 15 min one: a stove
 * that stopped falling five minutes ago has no estimate to give, however steeply it
 * fell before that. */
static void test_reload_rate_source(void)
{
    engine_t e;
    app_state_t st;
    engine_init(&e);

    /* steady -0.1 degC/s = -6 degC/min, from 305C down */
    for (int i = 0; i < 300 * SAMPLE_HZ; i++) {
        sensor_reading_t r = {true, false, 305.0f - 0.1f * (float)i / (float)SAMPLE_HZ};
        engine_sample(&e, &r, (uint32_t)(i * (1000 / SAMPLE_HZ)));
    }
    engine_publish(&e, &st, 300000u);

    check("steady fall estimates", st.reload == RELOAD_ESTIMATE);
    check_near("estimate is (temp - target) / 6 degC per min", st.reload_minutes,
               (st.temp_c - RELOAD_TARGET_C) / 6.0f, 0.15f);

    /* ten minutes of steep fall, then five minutes flat: the 15 min rate still sees
     * the fall, but the 5 min one has gone flat, so there is nothing to estimate from */
    engine_init(&e);
    for (int i = 0; i < 900 * SAMPLE_HZ; i++) {
        float t = (float)i / (float)SAMPLE_HZ;
        sensor_reading_t r = {true, false, (t < 600.0f) ? 400.0f - 0.1f * t : 340.0f};
        engine_sample(&e, &r, (uint32_t)(i * (1000 / SAMPLE_HZ)));
    }
    engine_publish(&e, &st, 900000u);

    check("the 15 min rate still sees the fall",
          st.rate_slow_valid && st.rate_slow_cpm < -1.0f);
    check("the 5 min rate has gone flat",
          st.rate_fast_valid && st.rate_fast_cpm > -RELOAD_FALL_MIN_CPM);
    check("no estimate once the 5 min rate is flat", st.reload == RELOAD_NONE);
}

static void test_dwell(void)
{
    zone_state_t zs;
    zone_init(&zs);
    zone_update(&zs, zone_from_temp(100.0f), 1000u);
    check("dwell starts at zero", zone_dwell_ms(&zs, 1000u) == 0u);
    check("dwell counts minutes", zone_dwell_ms(&zs, 61000u) == 60000u);
    zone_update(&zs, zone_from_temp(300.0f), 61000u);
    check("zone change resets dwell", zone_dwell_ms(&zs, 61000u) == 0u);
    check("dwell restarts after change", zone_dwell_ms(&zs, 121000u) == 60000u);
}

static void test_history(void)
{
    history_t h;
    hist_init(&h);
    check("history starts empty", hist_count(&h) == 0);

    /* 300 buckets of 15 identical samples each */
    for (int b = 0; b < 300; b++) {
        for (int k = 0; k < 15; k++) {
            hist_push(&h, (float)b, (uint32_t)(b * HIST_SPAN_MS + k * 1000 + 1));
        }
    }
    /* 300 buckets pushed, but the newest is still open: 299 commits, so the
     * retained window is buckets 59..298 */
    check("history caps at HISTORY_BUCKETS", hist_count(&h) == HISTORY_BUCKETS);
    check_near("oldest bucket rolled off", hist_get(&h, 0), 59.0f, 0.001f);
    check_near("newest bucket is last", hist_get(&h, HISTORY_BUCKETS - 1), 298.0f, 0.001f);
}

static void test_engine(void)
{
    engine_t e;
    app_state_t st;
    engine_init(&e);

    check("engine temp invalid at start", !tf_valid(&e.filter));

    /* 60 s of steady 300C at SAMPLE_HZ, sampled through the public API */
    sensor_reading_t r = {true, false, 300.0f};
    for (int i = 0; i < 60 * SAMPLE_HZ; i++) {
        engine_sample(&e, &r, (uint32_t)(i * (1000 / SAMPLE_HZ)));
    }
    engine_publish(&e, &st, 60000u);

    check("steady temp is valid", st.temp_valid);
    check_near("steady temp is 300C", st.temp_c, 300.0f, 0.01f);
    check("300C is optimal", st.zone == ZONE_OPTIMAL);
    check("dwell is about a minute", st.zone_dwell_ms >= 55000u);

    sensor_reading_t bad = {false, true, 0.0f};
    engine_sample(&e, &bad, 60000u);
    engine_publish(&e, &st, 60000u);
    check("fault propagates to the state", st.sensor_fault);
    check("fault clears the temperature", !st.temp_valid);
}

static void test_idle(void)
{
    idle_state_t id;
    idle_init(&id);
    const uint32_t off = 2000u; /* when the flue goes cold */

    check("a lit fire runs", idle_update(&id, true, 300.0f, 1000u) == IDLE_RUN);
    check("a cold flue still runs at first", idle_update(&id, true, 20.0f, off) == IDLE_RUN);
    check("cold for just under the threshold still runs",
          idle_update(&id, true, 20.0f, off + IDLE_AFTER_S - 1u) == IDLE_RUN);
    check("cold for the threshold dozes off",
          idle_update(&id, true, 20.0f, off + IDLE_AFTER_S) == IDLE_SLEEP);
    check("still cold on the next poll dozes again",
          idle_update(&id, true, 20.0f, off + IDLE_AFTER_S + IDLE_POLL_S) == IDLE_SLEEP);
    check("a warm reading wakes it",
          idle_update(&id, true, 41.0f, off + IDLE_AFTER_S + 2u * IDLE_POLL_S) == IDLE_WAKE);
    check("staying warm just runs",
          idle_update(&id, true, 41.0f, off + IDLE_AFTER_S + 3u * IDLE_POLL_S) == IDLE_RUN);

    /* the threshold is measured from the last time the flue was warm, so a stove
     * flapping around the threshold as it dies down is not left alone too early */
    idle_init(&id);
    idle_update(&id, true, 20.0f, 0u);
    check("half the threshold cold is not enough",
          idle_update(&id, true, 20.0f, IDLE_AFTER_S / 2u) == IDLE_RUN);
    check("a brief relight restarts the count",
          idle_update(&id, true, 60.0f, IDLE_AFTER_S / 2u + 1u) == IDLE_RUN &&
              idle_update(&id, true, 20.0f, IDLE_AFTER_S / 2u + 2u) == IDLE_RUN &&
              idle_update(&id, true, 20.0f, IDLE_AFTER_S / 2u + 2u + IDLE_AFTER_S - 1u) ==
                  IDLE_RUN &&
              idle_update(&id, true, 20.0f, IDLE_AFTER_S / 2u + 2u + IDLE_AFTER_S) ==
                  IDLE_SLEEP);

    /* a fault is not evidence the fire is out, and it also restarts the count */
    idle_init(&id);
    idle_update(&id, true, 20.0f, 0u);
    check("a sensor fault keeps the device awake",
          idle_update(&id, false, 0.0f, 2u * IDLE_AFTER_S) == IDLE_RUN);
    check("the fault restarted the off timer",
          idle_update(&id, true, 20.0f, 2u * IDLE_AFTER_S + 1u) == IDLE_RUN &&
              idle_update(&id, true, 20.0f, 3u * IDLE_AFTER_S) == IDLE_RUN &&
              idle_update(&id, true, 20.0f, 3u * IDLE_AFTER_S + 1u) == IDLE_SLEEP);
}

/* A tap on the panel counts as someone looking at it: the display comes back on
 * and the countdown runs again from the tap, whether or not the flue has warmed. */
static void test_idle_touch(void)
{
    idle_state_t id;
    idle_init(&id);
    idle_update(&id, true, 20.0f, 0u);

    check("a tap while counting is not a wake", idle_touch(&id, IDLE_AFTER_S / 2u) == IDLE_RUN);
    check("but the count starts over",
          idle_update(&id, true, 20.0f, IDLE_AFTER_S) == IDLE_RUN);
    check("and dozes a full threshold after the tap",
          idle_update(&id, true, 20.0f, IDLE_AFTER_S / 2u + IDLE_AFTER_S - 1u) == IDLE_RUN &&
              idle_update(&id, true, 20.0f, IDLE_AFTER_S / 2u + IDLE_AFTER_S) == IDLE_SLEEP);

    check("a tap wakes a dozing device",
          idle_touch(&id, IDLE_AFTER_S / 2u + IDLE_AFTER_S + 5u) == IDLE_WAKE);
    check("the display comes back on",
          idle_update(&id, true, 20.0f, IDLE_AFTER_S / 2u + IDLE_AFTER_S + 6u) == IDLE_RUN);
    check("still cold, it dozes again a threshold after the tap",
          idle_update(&id, true, 20.0f, IDLE_AFTER_S / 2u + 2u * IDLE_AFTER_S + 4u) ==
              IDLE_RUN &&
              idle_update(&id, true, 20.0f, IDLE_AFTER_S / 2u + 2u * IDLE_AFTER_S + 5u) ==
                  IDLE_SLEEP);

    /* a tap on a lit fire has nothing to restart */
    idle_init(&id);
    idle_update(&id, true, 300.0f, 0u);
    check("a tap on a lit fire just runs", idle_touch(&id, 10u) == IDLE_RUN &&
                                              idle_update(&id, true, 300.0f, 11u) == IDLE_RUN);
}

/* A cell only shows once its own on window has passed: every cell opens lit, so a
 * single call cannot tell "lit" from "cycling". Leaves the clock clear of the cell's
 * dark phase either way, so the next one starts from a known point. */
static bool cell_cycles(blank_state_t *bs, app_state_t *st, zone_t z, float rate,
                        uint32_t *t)
{
    st->zone = z;
    st->rate_fast_cpm = rate;
    blank_update(bs, st, *t);
    *t += BLANK_ON_MS;
    bool still_lit = blank_update(bs, st, *t);
    *t += BLANK_OFF_MS;
    return !still_lit;
}

/* Parks the panel in its dark phase on a coasting burn, and hands back a clock one
 * frame into it: the state every "it must still light up for this" case starts from. */
static uint32_t park_dark(blank_state_t *bs, app_state_t *st, uint32_t t)
{
    memset(st, 0, sizeof *st);
    st->temp_valid = true;
    st->rate_fast_valid = true;
    st->rate_fast_cpm = -4.0f;
    st->zone = ZONE_OPTIMAL;
    blank_init(bs);
    blank_update(bs, st, t);
    blank_update(bs, st, t + BLANK_ON_MS);
    return t + BLANK_ON_MS + 1u;
}

/* The panel runs on a duty cycle in exactly one state: the optimal zone and falling.
 * Everywhere else it stays lit, and every cycle opens lit, so a state that flaps can
 * keep the panel on but can never blink it off. */
static void test_blank(void)
{
    blank_state_t bs;
    app_state_t st;
    memset(&st, 0, sizeof st);
    blank_init(&bs);

    /* nothing read yet: the filter and the rate windows are still warming up */
    check("a state with nothing to read is lit", blank_update(&bs, &st, 0u));

    /* the whole table, every cell: only the optimal zone falling cycles */
    st.temp_valid = true;
    st.rate_fast_valid = true;
    static const float RATES[3] = {-4.0f, 0.0f, 4.0f};
    static const char *const TRENDS[3] = {"falling", "flat", "rising"};
    uint32_t t = 1000u;
    for (int z = 0; z < ZONE_COUNT; z++) {
        for (int r = 0; r < 3; r++) {
            bool cycles = cell_cycles(&bs, &st, (zone_t)z, RATES[r], &t);
            bool want = ((zone_t)z == ZONE_OPTIMAL && r == 0);
            char name[64];
            snprintf(name, sizeof name, "%s %s stays %s", zone_name((zone_t)z), TRENDS[r],
                     want ? "cycling" : "lit");
            check(name, cycles == want);
        }
    }
    /* the edges of the flat band count as flat, the way the dashboard counts them */
    check("the flat band's edges are flat",
          !cell_cycles(&bs, &st, ZONE_OPTIMAL, RATE_FLAT_CPM, &t) &&
              !cell_cycles(&bs, &st, ZONE_OPTIMAL, -RATE_FLAT_CPM, &t));

    /* the cycle itself: lit first, so entering the state never blinks the panel off,
     * then dark until the next look */
    st.rate_fast_cpm = -4.0f;
    t = 100000u;
    check("falling opens lit", blank_update(&bs, &st, t));
    check("lit for the whole on window", blank_update(&bs, &st, t + BLANK_ON_MS - 1u));
    check("then dark", !blank_update(&bs, &st, t + BLANK_ON_MS));
    check("dark until the off window runs out",
          !blank_update(&bs, &st, t + BLANK_ON_MS + BLANK_OFF_MS - 1u));
    check("then lit again", blank_update(&bs, &st, t + BLANK_ON_MS + BLANK_OFF_MS));
    check("and dark again after another on window",
          !blank_update(&bs, &st, t + 2u * BLANK_ON_MS + BLANK_OFF_MS));

    /* a tap while dark buys a look, and only for BLANK_PEEK_MS. It restarts the cycle
     * too, so the dark that follows runs a whole off window from where the cycle went
     * dark rather than to wherever the old phase had got to - with the defaults that
     * is 550 s, the look having eaten the first 50 s of it */
    uint32_t tap = 1000000u;
    check("a tap on a dark panel reports it", blank_touch(&bs, tap));
    check("the panel comes back on", blank_update(&bs, &st, tap + 1u));
    check("the look outlasts the cycle's own on window",
          blank_update(&bs, &st, tap + BLANK_ON_MS) &&
              blank_update(&bs, &st, tap + BLANK_PEEK_MS - 1u));
    check("and exactly the look, not a frame more",
          !blank_update(&bs, &st, tap + BLANK_PEEK_MS));
    check("then dark for a whole off window",
          !blank_update(&bs, &st, tap + BLANK_ON_MS + BLANK_OFF_MS - 1u) &&
              blank_update(&bs, &st, tap + BLANK_ON_MS + BLANK_OFF_MS));

    /* a tap while the panel is already lit is not a wake, but it arms the same look:
     * otherwise a tap that swaps the view would be cut off mid read */
    blank_init(&bs);
    check("a lit panel has nothing to wake",
          !blank_touch(&bs, 10u) && blank_update(&bs, &st, 10u));
    check("and the look outlasts the cycle's own on window",
          blank_update(&bs, &st, 10u + BLANK_ON_MS) &&
              blank_update(&bs, &st, 10u + BLANK_PEEK_MS - 1u) &&
              !blank_update(&bs, &st, 10u + BLANK_PEEK_MS));

    /* leaving the state lights the panel at once, and coming back starts a fresh
     * cycle rather than resuming the old one */
    st.rate_fast_cpm = 0.0f;
    check("leaving the cycle lights the panel at once", blank_update(&bs, &st, 70000u));
    st.rate_fast_cpm = -4.0f;
    check("coming back opens lit again", blank_update(&bs, &st, 80000u));
    check("with a whole on window to show for it",
          blank_update(&bs, &st, 80000u + BLANK_ON_MS - 1u));
    check("then the dark runs a whole off window",
          !blank_update(&bs, &st, 80000u + BLANK_ON_MS) &&
              !blank_update(&bs, &st, 80000u + BLANK_ON_MS + BLANK_OFF_MS - 1u) &&
              blank_update(&bs, &st, 80000u + BLANK_ON_MS + BLANK_OFF_MS));

    /* the states the policy cannot read, each arriving while the panel is dark: with
     * no temperature or no rate there is no zone or trend to look up, and blanking on
     * a guess would hide the very fault the device is still trying to report */
    uint32_t at = park_dark(&bs, &st, 400000u);
    check("the panel is dark to begin with", !blank_update(&bs, &st, at));
    st.temp_valid = false;
    check("losing the temperature lights a dark panel", blank_update(&bs, &st, at + 50u));
    at = park_dark(&bs, &st, 500000u);
    st.rate_fast_valid = false;
    check("losing the rate lights a dark panel", blank_update(&bs, &st, at));
    at = park_dark(&bs, &st, 600000u);
    st.sensor_fault = true;
    check("a fault lights a dark panel", blank_update(&bs, &st, at));
}

static void test_tap(void)
{
    tap_state_t t;
    tap_init(&t);

    check("no tap while untouched", !tap_update(&t, false, 0u));
    check("the first press is a tap", tap_update(&t, true, 100u));
    check("a finger held down is still one tap",
          !tap_update(&t, true, 150u) && !tap_update(&t, true, 200u));
    check("lifting and pressing again is another tap",
          !tap_update(&t, false, 250u) && tap_update(&t, true, 700u));
    /* a resistive panel chatters as the pressure varies across one touch */
    check("a press within the repeat window is the same touch",
          !tap_update(&t, false, 720u) && !tap_update(&t, true, 800u));
    check("after the window a press counts again",
          !tap_update(&t, false, 900u) && tap_update(&t, true, 700u + TAP_REPEAT_MS));
}

static void test_alarm(void)
{
    alarm_state_t a;
    alarm_init(&a);
    app_state_t st;
    memset(&st, 0, sizeof st);

    alarm_sound_t snd = alarm_update(&a, &st, 1000u);
    check("nothing sounds while the burn is fine", !snd.amp_on && snd.hz == 0u);
    check("a filter still warming up is not an alarm", !snd.amp_on && snd.hz == 0u);

    /* the amplifier comes on at once; the chirp itself waits for it to wake */
    st.sensor_fault = true;
    snd = alarm_update(&a, &st, 2000u);
    check("a sensor fault powers the amplifier", snd.amp_on);
    check("nothing sounds while the amplifier wakes", snd.hz == 0u);

    uint32_t chirp_at = 2000u + ALARM_AMP_LEAD_MS;
    check("the chirp starts once the amplifier is awake",
          alarm_update(&a, &st, chirp_at).hz == ALARM_CHIRP_HZ);
    check("then it goes quiet",
          alarm_update(&a, &st, chirp_at + ALARM_CHIRP_PERIOD_MS / 2u).hz == 0u);
    check("and chirps again one period later",
          alarm_update(&a, &st, chirp_at + ALARM_CHIRP_PERIOD_MS).hz == ALARM_CHIRP_HZ);
    check("the amplifier stays on between chirps",
          alarm_update(&a, &st, chirp_at + ALARM_CHIRP_PERIOD_MS / 2u).amp_on);

    /* overfire alternates its two tones for as long as it lasts */
    st.sensor_fault = false;
    st.temp_valid = true;
    st.zone = ZONE_OVERFIRE;
    snd = alarm_update(&a, &st, 70000u);
    check("overfire powers the amplifier", snd.amp_on);

    uint32_t alarm_at = 70000u + ALARM_AMP_LEAD_MS;
    unsigned first = alarm_update(&a, &st, alarm_at).hz;
    check("the alarm opens on the first tone", first == ALARM_TONE_A_HZ);
    bool swapped = false, only_two = true;
    for (uint32_t t = 0; t < 2000u; t += 50u) {
        unsigned hz = alarm_update(&a, &st, alarm_at + t).hz;
        if (hz != ALARM_TONE_A_HZ && hz != ALARM_TONE_B_HZ) only_two = false;
        if (hz != first) swapped = true;
    }
    check("the alarm alternates", swapped);
    check("and only ever plays its two tones", only_two);

    /* a probe can burn out during the overfire it is reporting */
    st.sensor_fault = true;
    check("a fault on top of overfire is still the fault",
          alarm_update(&a, &st, 90000u).hz == 0u &&
              alarm_update(&a, &st, 90000u + ALARM_AMP_LEAD_MS).hz == ALARM_CHIRP_HZ);

    st.sensor_fault = false;
    st.zone = ZONE_OPTIMAL;
    snd = alarm_update(&a, &st, 100000u);
    check("a healthy burn powers the amplifier down", !snd.amp_on && snd.hz == 0u);

    /* a tap silences a sounding alarm, but only a sounding one: otherwise every tap
     * that swaps the view would disarm the alarm for the next five minutes */
    check("a tap with no alarm active arms nothing", !alarm_mute(&a, 110000u));

    st.zone = ZONE_OVERFIRE;
    alarm_update(&a, &st, 120000u);
    uint32_t mute_at = 120000u + ALARM_AMP_LEAD_MS;
    check("a tap while it sounds arms the mute", alarm_mute(&a, mute_at));
    snd = alarm_update(&a, &st, mute_at + 250u);
    check("and the alarm falls silent", !snd.amp_on && snd.hz == 0u);
    check("for the whole five minutes",
          alarm_update(&a, &st, mute_at + ALARM_MUTE_MS - 1000u).hz == 0u);
    check("then it sounds again",
          alarm_update(&a, &st, mute_at + ALARM_MUTE_MS + 250u).hz != 0u);
}

int selftest_run(void)
{
    failures = 0;
    printf("median filter\n");
    test_median();
    printf("rate estimation\n");
    test_rate();
    printf("zone thresholds\n");
    test_zones();
    printf("reload estimate\n");
    test_reload();
    test_reload_rate_source();
    printf("zone dwell\n");
    test_dwell();
    printf("history buffer\n");
    test_history();
    printf("idle watchdog\n");
    test_idle();
    test_idle_touch();
    printf("touch\n");
    test_tap();
    printf("screen blanking\n");
    test_blank();
    printf("alarm\n");
    test_alarm();
    printf("engine\n");
    test_engine();

    printf("\n%s\n", failures ? "SELFTEST FAILED" : "selftest ok");
    return failures;
}
