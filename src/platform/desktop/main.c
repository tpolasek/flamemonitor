#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "raylib.h"

#include "config.h"
#include "core/alarm.h"
#include "core/blank.h"
#include "core/engine.h"
#include "core/idle.h"
#include "core/tap.h"
#include "platform/audio.h"
#include "platform/desktop/sensor_sweep.h"
#include "platform/power.h"
#include "platform/desktop/shot.h"
#include "platform/desktop/selftest.h"
#include "platform/sensor.h"
#include "platform/touch.h"

#define SAMPLE_MS (1000 / SAMPLE_HZ)
#define WINDOW_W (SCREEN_W * WINDOW_SCALE)
#define WINDOW_H (SCREEN_H * WINDOW_SCALE)

static uint16_t framebuffer[SCREEN_W * SCREEN_H];

static void usage(void)
{
    printf("firemonitor - wood stove exhaust monitor (desktop preview)\n\n"
           "  firemonitor                       live window, 20..600C sweep\n"
           "  firemonitor --selftest            core math checks\n"
           "  firemonitor --shots-all [dir]     render every state to png\n"
           "  firemonitor --shot out.png [opts] headless render of one state\n"
           "  firemonitor --shot-window out.png [opts]  render through the real window\n\n"
           "opts: --profile burn|overfire|toohot|cooldown|startup|flatline|fault\n"
           "      --sweep (use the live sweep instead of a profile)\n"
           "      --at <seconds> --scale 1|2 --grid --flash 0|1\n"
           "      --set temp=310 rate=-4.5 rate15=-20 dwell_s=360 reload=12.5 fault=0\n"
           "           view=gauge (the lower panel a tap switches to)\n"
           "      --asleep (the dozing device's blank screen)\n\n"
           "live keys: ESC quit, SPACE hold the sweep, UP/DOWN nudge the temperature,\n"
           "           click = tap the panel (swap graph/gauge, light the screen, wake from\n"
           "           idle, mute the alarm)\n");
}

/* The demo burn starts at DEMO_CLOCK_START_S and runs on the virtual clock, so the
 * graph's time label follows the simulated burn rather than the wall clock. */
static uint32_t demo_clock_s(uint32_t sim_ms)
{
    return (DEMO_CLOCK_START_S + sim_ms / 1000u) % 86400u;
}

static Image framebuffer_image(void)
{
    Image img;
    img.width = SCREEN_W;
    img.height = SCREEN_H;
    img.mipmaps = 1;
    img.format = PIXELFORMAT_UNCOMPRESSED_R5G6B5;
    img.data = framebuffer;
    return img;
}

static void blit(Texture2D tex)
{
    BeginDrawing();
    ClearBackground(BLACK);
    DrawTexturePro(tex, (Rectangle){0.0f, 0.0f, (float)SCREEN_W, (float)SCREEN_H},
                   (Rectangle){0.0f, 0.0f, (float)WINDOW_W, (float)WINDOW_H},
                   (Vector2){0.0f, 0.0f}, 0.0f, WHITE);
    EndDrawing();
}

/* Parks until the next temperature poll in slices no longer than
 * IDLE_TOUCH_POLL_MS, checking the panel between them so a tap ends the doze while
 * the finger is still down. Where the platform cannot sleep the first slice reports
 * it and this returns at once. */
static void doze(const touch_driver_t *touch, const power_driver_t *power)
{
    const unsigned period_ms = IDLE_POLL_S * 1000u;
    for (unsigned slept = 0; slept < period_ms; slept += IDLE_TOUCH_POLL_MS) {
        unsigned slice = period_ms - slept;
        if (slice > IDLE_TOUCH_POLL_MS) slice = IDLE_TOUCH_POLL_MS;
        if (!power->sleep_for(slice)) return;
        touch_point_t p;
        if (touch->read(&p)) return;
    }
}

static int run_live(void)
{
    InitWindow(WINDOW_W, WINDOW_H, "Fireplace Stove Monitor - 240x320 @2x");
    SetTargetFPS(60);

    Image img = framebuffer_image();
    Texture2D tex = LoadTextureFromImage(img);
    SetTextureFilter(tex, TEXTURE_FILTER_POINT);

    const sensor_driver_t *drv = sensor_driver();
    drv->init();
    const touch_driver_t *touch = touch_driver();
    touch->init();
    const audio_driver_t *audio = audio_driver();
    audio->init();

    engine_t engine;
    app_state_t st;
    engine_init(&engine);
    memset(&st, 0, sizeof st); /* view is the platform's, not the engine's */

    const power_driver_t *power = power_driver();
    idle_state_t idle;
    tap_state_t tap;
    alarm_state_t alarm;
    blank_state_t blank;
    idle_init(&idle);
    tap_init(&tap);
    alarm_init(&alarm);
    blank_init(&blank);
    idle_action_t idle_last = IDLE_RUN;
    bool asleep = false, amp_on = false, panel_lit = true;
    unsigned sounding_hz = 0;
    sensor_reading_t raw = {false, false, 0.0f};

    uint32_t next_sample = 0;
    while (!WindowShouldClose()) {
        double wall_s = GetTime();
        uint32_t wall_ms = (uint32_t)(wall_s * 1000.0);
        /* the engine runs on the virtual clock; the overfire flash on the wall
         * clock, otherwise SWEEP_TIME_SCALE would strobe it */
        uint32_t sim_ms = (uint32_t)(wall_s * 1000.0 * SWEEP_TIME_SCALE);

        if (IsKeyPressed(KEY_SPACE)) sweep_set_paused(!sweep_paused());
        if (IsKeyPressed(KEY_UP)) sweep_nudge(5.0f);
        if (IsKeyPressed(KEY_DOWN)) sweep_nudge(-5.0f);

        /* a tap wakes a dozing device and leaves the view as it was, and so does a tap
         * that lights a dark panel; otherwise it swaps the hour graph for the gauge */
        touch_point_t point;
        if (tap_update(&tap, touch->read(&point), wall_ms)) {
            bool lit_it = blank_touch(&blank, wall_ms);
            if (idle_touch(&idle, sim_ms / 1000u) == IDLE_WAKE) {
                fprintf(stderr, "power: tapped, resuming\n");
            } else if (lit_it) {
                fprintf(stderr, "screen: tapped on for %us\n",
                        (unsigned)(BLANK_PEEK_MS / 1000u));
            } else {
                st.view = (st.view == VIEW_GAUGE) ? VIEW_HISTORY : VIEW_GAUGE;
            }
            if (alarm_mute(&alarm, wall_ms)) {
                fprintf(stderr, "audio: alarm muted for %us\n",
                        (unsigned)(ALARM_MUTE_MS / 1000u));
            }
        }

        /* skip ahead rather than catch up thousands of samples after a stall. Signed,
         * because next_sample normally sits one sample ahead of now and a loop that
         * lands early must not read as five seconds of catching up to do */
        if ((int32_t)(sim_ms - next_sample) > 5000) next_sample = sim_ms;

        while ((int32_t)(sim_ms - next_sample) >= 0) {
            /* a read that fails is a fault rather than a gap, so a dead sensor reaches
             * the engine instead of leaving the display frozen on its last median */
            sensor_reading_t r;
            if (!drv->read(&r, next_sample)) {
                r.valid = false;
                r.fault = true;
                r.celsius = 0.0f;
            }
            raw = r;
            engine_sample(&engine, &r, next_sample);
            next_sample += SAMPLE_MS;
        }

        engine_publish(&engine, &st, sim_ms);

        /* the watchdog runs on the raw reading, not the 10 s median: a device that
         * has been dozing feeds the filter one sample a poll, so the median would
         * take many polls to notice a relight */
        idle_action_t act = idle_update(&idle, raw.valid && !raw.fault, raw.celsius,
                                        sim_ms / 1000u);
        if (act != idle_last) {
            fprintf(stderr, "power: %s\n",
                   (act == IDLE_SLEEP) ? "flue cold for the threshold, dozing"
                                       : (act == IDLE_WAKE) ? "flue warm again, resuming"
                                                            : "running");
            idle_last = act;
        }

        if (act == IDLE_SLEEP && !asleep) {
            asleep = true;
        } else if (asleep && act != IDLE_SLEEP) {
            /* the engine would otherwise blend samples taken minutes apart into
             * windows measured in seconds: it starts over, as it does at boot */
            engine_init(&engine);
            blank_init(&blank);
            asleep = false;
        }

        /* One flag drives the panel: a doze blanks it for its whole length, and while
         * the device runs core/blank.c decides, and it only ever blanks a burn with
         * nothing to watch. On the wall clock like the alarm - at SWEEP_TIME_SCALE the
         * virtual clock would run a ten minute dark phase past in twelve seconds */
        bool lit = !asleep && blank_update(&blank, &st, wall_ms);
        if (lit != panel_lit) {
            if (lit) power->display_on();
            else power->display_off();
            fprintf(stderr, "screen: %s\n", lit ? "on" : "off");
            panel_lit = lit;
        }

        /* the pattern runs on the wall clock like the overfire blink does: at
         * SWEEP_TIME_SCALE the virtual clock would run the alarm 48x too fast. The
         * desktop driver is silent, so this only logs the policy's decisions */
        alarm_sound_t snd = alarm_update(&alarm, &st, wall_ms);
        if (asleep) {
            snd.amp_on = false;
            snd.hz = 0;
        }
        if (snd.hz != sounding_hz) {
            if (snd.hz) audio->tone(snd.hz);
            else audio->quiet();
            sounding_hz = snd.hz;
        }
        if (snd.amp_on != amp_on) {
            fprintf(stderr, "audio: amplifier %s\n", snd.amp_on ? "on" : "off");
            audio->amp(snd.amp_on);
            amp_on = snd.amp_on;
        }

        if (asleep) {
            shot_render_dark(framebuffer, &st, "ASLEEP");
            doze(touch, power);
        } else if (!panel_lit) {
            shot_render_dark(framebuffer, &st, "SCREEN OFF");
        } else {
            shot_render_frame(framebuffer, &st, wall_ms, demo_clock_s(sim_ms), false, NULL);
        }
        UpdateTexture(tex, framebuffer);
        blit(tex);
    }

    UnloadTexture(tex);
    CloseWindow();
    return 0;
}

static int run_window_shot(const shot_opts_t *opts)
{
    app_state_t st;
    uint32_t draw_ms, clock_s;
    shot_build_state(opts, &st, &draw_ms, &clock_s);

    if (opts->grid) {
        /* the grid is a headless-only aid, so keep it out of the window path */
        fprintf(stderr, "shot-window: --grid is headless only, rendering without a window\n");
        return shot_render(opts, NULL);
    }
    shot_render_frame(framebuffer, &st, draw_ms, clock_s, false, NULL);

    InitWindow(WINDOW_W, WINDOW_H, "firemonitor capture");
    SetTargetFPS(60);
    Image img = framebuffer_image();
    Texture2D tex = LoadTextureFromImage(img);
    SetTextureFilter(tex, TEXTURE_FILTER_POINT);

    for (int i = 0; i < 3; i++) blit(tex);

    Image shot = LoadImageFromScreen();
    bool ok = ExportImage(shot, opts->out);
    if (!ok) fprintf(stderr, "shot: failed to write %s\n", opts->out);

    UnloadImage(shot);
    UnloadTexture(tex);
    CloseWindow();
    return ok ? 0 : 1;
}

static const char *next_arg(int argc, char **argv, int *i, const char *flag)
{
    if (*i + 1 >= argc) {
        fprintf(stderr, "%s needs a value\n", flag);
        exit(2);
    }
    return argv[++*i];
}

int main(int argc, char **argv)
{
    SetTraceLogLevel(LOG_NONE);

    const char *shot_out = NULL;
    const char *win_out = NULL;
    const char *all_dir = NULL;
    shot_opts_t opts;
    memset(&opts, 0, sizeof opts);
    opts.scale = 2;
    opts.flash_phase = -1;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--selftest") == 0) return selftest_run() ? 1 : 0;
        else if (strcmp(a, "--shots-all") == 0) {
            all_dir = (i + 1 < argc && argv[i + 1][0] != '-') ? argv[++i] : "shots";
        } else if (strcmp(a, "--shot") == 0) shot_out = next_arg(argc, argv, &i, a);
        else if (strcmp(a, "--shot-window") == 0) win_out = next_arg(argc, argv, &i, a);
        else if (strcmp(a, "--profile") == 0) opts.profile = next_arg(argc, argv, &i, a);
        else if (strcmp(a, "--sweep") == 0) opts.sweep = true;
        else if (strcmp(a, "--at") == 0) opts.at_s = (unsigned)atoi(next_arg(argc, argv, &i, a));
        else if (strcmp(a, "--scale") == 0) opts.scale = atoi(next_arg(argc, argv, &i, a));
        else if (strcmp(a, "--set") == 0) opts.set = next_arg(argc, argv, &i, a);
        else if (strcmp(a, "--flash") == 0) opts.flash_phase = atoi(next_arg(argc, argv, &i, a));
        else if (strcmp(a, "--grid") == 0) opts.grid = true;
        else if (strcmp(a, "--asleep") == 0) opts.dark = "ASLEEP";
        else if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            usage();
            return 0;
        } else {
            fprintf(stderr, "unknown argument: %s\n\n", a);
            usage();
            return 2;
        }
    }

    if (all_dir) {
        int clipped = shot_render_all(all_dir);
        return clipped ? 1 : 0;
    }
    if (shot_out) {
        opts.out = shot_out;
        int clipped = 0;
        int rc = shot_render(&opts, &clipped);
        printf("%s  %d clipped px\n", shot_out, clipped);
        return rc ? 1 : (clipped ? 1 : 0);
    }
    if (win_out) {
        opts.out = win_out;
        return run_window_shot(&opts);
    }
    return run_live();
}
