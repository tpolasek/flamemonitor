#ifndef FIREMONITOR_CONFIG_H
#define FIREMONITOR_CONFIG_H

#include <stdint.h>

/* ---------------- display ---------------- */
#define SCREEN_W 240
#define SCREEN_H 320
#define WINDOW_SCALE 2
/* Rows rendered per pass. The device draws one band at a time and pushes it to the
 * panel, so its framebuffer is SCREEN_W * FB_BAND_H * 2 bytes instead of a full
 * 150 KB one. Must divide SCREEN_H. Raise it to trade heap for fewer draw passes. */
#define FB_BAND_H 20

/* ---------------- zones ----------------
 * Zone i spans from the previous bound (or -inf for the first) up to this bound.
 * Change these three numbers and every panel follows. */
#define ZONE_COLD_MAX_C 205.0f     /* Cold/Creosote below this */
#define ZONE_OPTIMAL_MAX_C 370.0f  /* Optimal below this */
#define ZONE_TOO_HOT_MAX_C 470.0f  /* Too Hot below this; above = Overfire */
#define ZONE_COUNT 4

/* ---------------- signal processing ----------------
 * The device samples once per 50 ms frame, and the median runs over the last 5 s of
 * that rather than a longer span: the filter is there to shake off thermocouple noise,
 * not to smooth away the moment a burn runs away, and 100 samples is plenty for the
 * first job while costing half the delay of a 10 s window. */
#define SAMPLE_HZ 20           /* sensor sampling rate */
#define MEDIAN_WINDOW_S 5      /* displayed temp = median over this span */
/* Both rates are least squares slopes over 1 Hz points, reported in degC per minute;
 * the windows only differ in how far back they look. */
#define RATE_FAST_S 300        /* 5 minute window */
#define RATE_SLOW_S 900        /* 15 minute window */
#define RE_MIN_POINTS 10       /* regression needs at least this many 1 Hz points */
#define HISTORY_S 3600         /* graph history span */
#define HISTORY_BUCKETS 240    /* one bucket per graph column */
#define GRAPH_MIN_C 0.0f
#define GRAPH_MAX_C 600.0f
#define RELOAD_FALL_MIN_CPM 0.5f           /* ignore |rate| below this */
#define RELOAD_TARGET_C ZONE_COLD_MAX_C    /* "exit optimal" threshold */
#define RELOAD_MAX_MIN 999.0f

/* ---------------- idle ----------------
 * Once the flue has stayed below IDLE_OFF_C for IDLE_AFTER_S the device stops
 * driving the display and only wakes every IDLE_POLL_S to re-check the temperature.
 * The first reading back above IDLE_OFF_C wakes it fully, and so does a tap on the
 * panel, which also starts the countdown over. */
#define IDLE_OFF_C 40.0f     /* at or below this the fire counts as out */
#define IDLE_AFTER_S 600u    /* cold for this long before the device dozes off */
#define IDLE_POLL_S 60u      /* while dozing, wake and re-check this often */
#define IDLE_TOUCH_POLL_MS 100u /* the doze sleeps in slices this long, checking the
                                 * panel between them, so a tap does not wait for
                                 * the next temperature poll */

/* ---------------- screen blanking ----------------
 * The device keeps running normally - sampling, publishing, alarming - but the panel
 * does not always have to be lit. A coasting burn in the optimal zone is the one state
 * with nothing to watch, so there the panel runs on a duty cycle: dark for
 * BLANK_OFF_MS, then lit for BLANK_ON_MS to show the temperature it has been taking
 * the whole time. Every other state keeps it lit, and so does a tap, which buys a
 * longer look. Which state gets which duty cycle is the table in core/blank.c. */
#define BLANK_OFF_MS 600000u /* dark for this long between looks */
#define BLANK_ON_MS 10000u   /* then lit for this long, and repeat */
#define BLANK_PEEK_MS 60000u /* a tap lights the panel for this long, whatever else */

/* ---------------- touch ----------------
 * A press counts as one tap. A resistive panel chatters as the pressure varies
 * across a single touch, so a new press within TAP_REPEAT_MS of the last tap is
 * the same touch, not another one. */
#define TAP_REPEAT_MS 400u

/* ---------------- presentation ---------------- */
#define FLASH_PERIOD_MS 500   /* overfire blink, half period */

/* ---------------- alarm ----------------
 * Two states are worth hearing and not just seeing, and only those two power the
 * amplifier: a dead thermocouple chirps now and then so it is not silently showing a
 * fault on a display nobody is looking at, and overfire plays a two tone alarm for as
 * long as it lasts. */
#define ALARM_CHIRP_PERIOD_MS 10000u  /* sensor fault: chirp this often */
#define ALARM_CHIRP_HZ 3000u
#define ALARM_TONE_A_HZ 800u          /* overfire: these two alternate */
#define ALARM_TONE_B_HZ 1000u
#define ALARM_AMP_LEAD_MS 100u        /* the amplifier needs this long out of shutdown
                                      * before it passes anything, so the first sound of
                                      * an episode waits for it */
#define ALARM_MUTE_MS 300000u         /* a tap on the panel silences a sounding alarm for
                                      * this long */

/* ---------------- live dev harness (desktop sweep) ----------------
 * The sweep runs on a virtual clock: the engine sees SWEEP_TIME_SCALE simulated
 * seconds for every wall clock second, so rates, zone dwell and the hour graph
 * look like a real burn while a full cycle still passes in ~2 minutes.
 * 12 degC/min over 20..600..600..20C = 96.7 simulated minutes per cycle. */
#define SWEEP_MIN_C 20.0f
#define SWEEP_MAX_C 600.0f
#define SWEEP_RATE_C_PER_MIN 12.0f                       /* simulated ramp rate */
#define SWEEP_RATE_C_PER_S (SWEEP_RATE_C_PER_MIN / 60.0f)
#define SWEEP_TIME_SCALE 48.0f                           /* sim seconds per real second */
#define SWEEP_NOISE_C 0.0f                               /* set > 0 to exercise the median filter */
#define DEMO_CLOCK_START_S (17u * 3600u)                 /* time of day the demo burn starts, 5:00pm */

/* ---------------- RGB565 palette ---------------- */
#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

#define COL_BG RGB565(12, 12, 16)
#define COL_FG RGB565(235, 235, 235)
#define COL_DIM RGB565(120, 120, 130)

#define COL_COLD RGB565(255, 220, 0)     /* yellow */
#define COL_OPTIMAL RGB565(0, 230, 80)   /* green  */
#define COL_TOO_HOT RGB565(255, 110, 0)  /* red-orange: the panel renders anything
                                          * yellower, like 255,150,0, as yellow */
#define COL_OVERFIRE RGB565(255, 40, 40) /* red    */

/* rate of change: rising is orange, falling is blue #6666FF */
#define COL_RATE_UP COL_TOO_HOT
#define COL_RATE_DOWN RGB565(0x66, 0x66, 0xFF)
#define RATE_FLAT_CPM 0.05f /* below this the rate counts as flat */

/* graph band tints: same hue, low intensity */
#define COL_COLD_DIM RGB565(52, 45, 0)
#define COL_OPTIMAL_DIM RGB565(0, 48, 16)
#define COL_TOO_HOT_DIM RGB565(52, 30, 0)
#define COL_OVERFIRE_DIM RGB565(52, 8, 8)

/* the half gauge: a slate bezel around the zone wedges and the same slate inside
 * the white hub at the pivot. The needle is red with a near-black edge, so it
 * reads on the red overfire band as well as on the white hub */
#define COL_GAUGE_FRAME RGB565(50, 64, 76)
#define COL_GAUGE_NEEDLE COL_OVERFIRE
#define COL_GAUGE_NEEDLE_EDGE COL_BG

#endif /* FIREMONITOR_CONFIG_H */
