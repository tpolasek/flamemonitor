#include "platform/desktop/selftest.h"

#include <math.h>
#include <stdio.h>

#include "config.h"
#include "core/engine.h"
#include "core/history.h"
#include "core/idle.h"
#include "core/rate_est.h"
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
    check_near("median over the 10s window", tf_median(&tf), 30.0f, 0.001f);
}

static void test_rate(void)
{
    rate_est_t re;
    re_init(&re);
    /* 1 degC per second for two minutes */
    for (int s = 0; s < 120; s++) re_push(&re, (float)s, (uint32_t)(s * 1000));
    float fast = 0.0f, slow = 0.0f;
    check("fast rate valid", re_fast(&re, &fast));
    check("slow rate valid", re_slow(&re, &slow));
    check_near("1 degC/s ramp is 60 degC/min", fast, 60.0f, 0.5f);
    check_near("1 degC/s ramp is 300 degC/5min", slow, 300.0f, 2.0f);

    re_init(&re);
    for (int s = 0; s < 120; s++) re_push(&re, 250.0f, (uint32_t)(s * 1000));
    re_fast(&re, &fast);
    check_near("flat temp gives zero rate", fast, 0.0f, 0.01f);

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

/* The engine feeds the estimate from the 5 min window, converted to degC per minute.
 * re_slow() reports degC per 5 minutes, so a missing conversion would be off 5x. */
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

    /* 240 s of steep fall then a minute flat: the 1 min rate has died, but the
     * 5 min one still sees the fall */
    engine_init(&e);
    for (int i = 0; i < 310 * SAMPLE_HZ; i++) {
        float t = (float)i / (float)SAMPLE_HZ;
        sensor_reading_t r = {true, false, (t < 240.0f) ? 400.0f - 0.2f * t : 352.0f};
        engine_sample(&e, &r, (uint32_t)(i * (1000 / SAMPLE_HZ)));
    }
    engine_publish(&e, &st, 310000u);

    check("a flat minute kills the 1 min rate",
          st.rate_fast_valid && st.rate_fast_cpm > -RELOAD_FALL_MIN_CPM);
    check("the 5 min rate still estimates",
          st.reload == RELOAD_ESTIMATE && st.reload_minutes > 0.0f);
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
    for (int i = 0; i < 60 * SAMPLE_HZ; i++) engine_sample(&e, &r, (uint32_t)(i * 100));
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

    check("a lit fire runs", idle_update(&id, true, 300.0f, 1000u) == IDLE_RUN);
    check("a cold flue still runs at first",
          idle_update(&id, true, 20.0f, 2000u) == IDLE_RUN);
    check("cold for 59 minutes still runs",
          idle_update(&id, true, 20.0f, 5599u) == IDLE_RUN);
    check("cold for an hour dozes off",
          idle_update(&id, true, 20.0f, 5600u) == IDLE_SLEEP);
    check("still cold on the next poll dozes again",
          idle_update(&id, true, 20.0f, 5660u) == IDLE_SLEEP);
    check("a warm reading wakes it",
          idle_update(&id, true, 41.0f, 5720u) == IDLE_WAKE);
    check("staying warm just runs",
          idle_update(&id, true, 41.0f, 5780u) == IDLE_RUN);

    /* the hour is measured from the last time the flue was warm, so a stove flapping
     * around the threshold as it dies down is not left alone too early */
    idle_init(&id);
    idle_update(&id, true, 20.0f, 0u);
    check("half an hour cold is not enough",
          idle_update(&id, true, 20.0f, 1800u) == IDLE_RUN);
    check("a brief relight restarts the hour",
          idle_update(&id, true, 60.0f, 1801u) == IDLE_RUN &&
              idle_update(&id, true, 20.0f, 1802u) == IDLE_RUN &&
              idle_update(&id, true, 20.0f, 1802u + IDLE_AFTER_S - 1u) == IDLE_RUN &&
              idle_update(&id, true, 20.0f, 1802u + IDLE_AFTER_S) == IDLE_SLEEP);

    /* a fault is not evidence the fire is out, and it also restarts the hour */
    idle_init(&id);
    idle_update(&id, true, 20.0f, 0u);
    check("a sensor fault keeps the device awake",
          idle_update(&id, false, 0.0f, 7200u) == IDLE_RUN);
    check("the fault restarted the off timer",
          idle_update(&id, true, 20.0f, 7201u) == IDLE_RUN &&
              idle_update(&id, true, 20.0f, 7201u + IDLE_AFTER_S - 1u) == IDLE_RUN &&
              idle_update(&id, true, 20.0f, 7201u + IDLE_AFTER_S) == IDLE_SLEEP);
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
    printf("engine\n");
    test_engine();

    printf("\n%s\n", failures ? "SELFTEST FAILED" : "selftest ok");
    return failures;
}
