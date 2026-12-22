#include "platform/desktop/shot.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "config.h"

#define DEG "\xB0"
#include "core/engine.h"
#include "core/zone.h"
#include "gfx/font.h"
#include "gfx/gfx.h"
#include "platform/desktop/profile.h"
#include "platform/sensor.h"
#include "raylib.h"
#include "ui/dashboard.h"

#define STEP_MS (1000 / SAMPLE_HZ)

static void ensure_parent_dir(const char *path)
{
    const char *slash = strrchr(path, '/');
    if (!slash || slash == path) return;
    char dir[512];
    size_t n = (size_t)(slash - path);
    if (n >= sizeof dir) return;
    memcpy(dir, path, n);
    dir[n] = '\0';
    mkdir(dir, 0755);
}

static void replay(const shot_opts_t *opts, engine_t *e, app_state_t *st, uint32_t *now_ms)
{
    const profile_t *p = opts->sweep ? NULL : profile_find(opts->profile ? opts->profile : "burn");
    const sensor_driver_t *drv = opts->sweep ? sensor_driver() : NULL;

    uint32_t now = 0;
    unsigned steps = opts->at_s * SAMPLE_HZ;

    engine_init(e);
    if (drv) drv->init();
    for (unsigned i = 0; i < steps; i++) {
        sensor_reading_t r;
        if (drv) drv->read(&r, now);
        else profile_sample(p, now, &r);
        engine_sample(e, &r, now);
        now += STEP_MS;
    }
    engine_publish(e, st, now);
    *now_ms = now;
}

static void apply_set(app_state_t *st, const char *spec, int *flash_phase, uint32_t *clock_s)
{
    if (!spec) return;

    char buf[256];
    size_t len = strlen(spec);
    if (len >= sizeof buf) return;
    memcpy(buf, spec, len + 1);

    char *save = NULL;
    for (char *tok = strtok_r(buf, " ,\t", &save); tok; tok = strtok_r(NULL, " ,\t", &save)) {
        char *eq = strchr(tok, '=');
        if (!eq) continue;
        *eq = '\0';
        const char *key = tok;
        const char *val = eq + 1;

        if (strcmp(key, "temp") == 0) {
            st->temp_c = (float)atof(val);
            st->temp_valid = true;
            st->zone = zone_from_temp(st->temp_c);
        } else if (strcmp(key, "rate") == 0) {
            st->rate_fast_cpm = (float)atof(val);
            st->rate_fast_valid = true;
        } else if (strcmp(key, "rate15") == 0) {
            st->rate_slow_cpm = (float)atof(val);
            st->rate_slow_valid = true;
        } else if (strcmp(key, "dwell_s") == 0) {
            st->zone_dwell_ms = (uint32_t)(atof(val) * 1000.0);
        } else if (strcmp(key, "reload") == 0) {
            if (strcmp(val, "now") == 0) st->reload = RELOAD_NOW;
            else if (strcmp(val, "none") == 0) st->reload = RELOAD_NONE;
            else {
                st->reload_minutes = (float)atof(val);
                st->reload = RELOAD_ESTIMATE;
            }
        } else if (strcmp(key, "fault") == 0) {
            st->sensor_fault = atoi(val) != 0;
        } else if (strcmp(key, "flash") == 0) {
            *flash_phase = atoi(val) ? 1 : 0;
        } else if (strcmp(key, "clock_s") == 0) {
            *clock_s = (uint32_t)atof(val) % 86400u;
        } else if (strcmp(key, "view") == 0) {
            st->view = (strcmp(val, "gauge") == 0) ? VIEW_GAUGE : VIEW_HISTORY;
        } else {
            fprintf(stderr, "shot: unknown override '%s'\n", key);
        }
    }
}

static void draw_grid(gfx_t *g)
{
    gfx_color minor = RGB565(30, 34, 52);
    gfx_color major = RGB565(60, 70, 110);
    for (int y = 0; y < SCREEN_H; y += 10) {
        gfx_hline(g, 0, y, SCREEN_W, (y % 50 == 0) ? major : minor);
    }
    for (int x = 0; x < SCREEN_W; x += 10) {
        gfx_vline(g, x, 0, SCREEN_H, (x % 50 == 0) ? major : minor);
    }
    for (int y = 50; y < SCREEN_H; y += 50) {
        char label[8];
        snprintf(label, sizeof label, "%d", y);
        gfx_text(g, 1, y + 1, label, COL_FG, COL_BG, 1);
    }
}

static bool export_png(const char *path, const uint16_t *pix, int scale)
{
    int w = SCREEN_W, h = SCREEN_H;
    Image img;
    img.width = w;
    img.height = h;
    img.mipmaps = 1;
    img.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    img.data = MemAlloc(w * h * 4);
    if (!img.data) return false;

    uint8_t *dst = (uint8_t *)img.data;
    for (int i = 0; i < w * h; i++) {
        uint16_t c = pix[i];
        uint8_t r5 = (uint8_t)((c >> 11) & 0x1F);
        uint8_t g6 = (uint8_t)((c >> 5) & 0x3F);
        uint8_t b5 = (uint8_t)(c & 0x1F);
        dst[i * 4 + 0] = (uint8_t)((r5 << 3) | (r5 >> 2));
        dst[i * 4 + 1] = (uint8_t)((g6 << 2) | (g6 >> 4));
        dst[i * 4 + 2] = (uint8_t)((b5 << 3) | (b5 >> 2));
        dst[i * 4 + 3] = 0xFF;
    }

    if (scale != 1) ImageResizeNN(&img, w * scale, h * scale);

    ensure_parent_dir(path);
    bool ok = ExportImage(img, path);
    UnloadImage(img);
    return ok;
}

void shot_build_state(const shot_opts_t *opts, app_state_t *st, uint32_t *draw_ms,
                      uint32_t *clock_s)
{
    /* static: st->hist points into this engine after publish */
    static engine_t engine;
    uint32_t now_ms = 0;
    int flash_phase = opts->flash_phase;

    /* engine_publish() leaves the view alone: it is the platform's to set */
    memset(st, 0, sizeof *st);
    replay(opts, &engine, st, &now_ms);
    uint32_t clock = (DEMO_CLOCK_START_S + now_ms / 1000u) % 86400u;
    if (opts->set) apply_set(st, opts->set, &flash_phase, &clock);

    *draw_ms = (flash_phase >= 0) ? (flash_phase ? FLASH_PERIOD_MS : 0u) : now_ms;
    *clock_s = clock;
}

void shot_render_frame(uint16_t *fb, const app_state_t *st, uint32_t draw_ms,
                       uint32_t clock_s, bool grid, int *clipped)
{
    static uint16_t band[SCREEN_W * FB_BAND_H];
    gfx_t g;
    gfx_init(&g, band, SCREEN_W, FB_BAND_H);

    for (int y = 0; y < SCREEN_H; y += FB_BAND_H) {
        gfx_set_band(&g, y);
        dashboard_draw(&g, st, draw_ms, clock_s);
        if (grid) draw_grid(&g);
        memcpy(fb + (size_t)y * SCREEN_W, band, sizeof band);
    }
    /* every band pass issues the same draw calls, so the last pass reports exactly
     * what a single full screen pass would have */
    if (clipped) *clipped = g.clipped;
}

/* What the preview shows while the device would be showing nothing. On the hardware
 * the backlight is off and this is literally nothing, but an all black window looks
 * exactly like a hung app, so it says why and shows the reading it is still taking. */
void shot_render_dark(uint16_t *fb, const app_state_t *st, const char *why)
{
    static uint16_t band[SCREEN_W * FB_BAND_H];
    char line[32];
    if (st->temp_valid) {
        snprintf(line, sizeof line, "%s   %d" DEG "C", why, (int)(st->temp_c + 0.5f));
    } else {
        snprintf(line, sizeof line, "%s", why);
    }

    gfx_t g;
    gfx_init(&g, band, SCREEN_W, FB_BAND_H);
    int y = (SCREEN_H - FONT_CELL_H) / 2;
    for (int row = 0; row < SCREEN_H; row += FB_BAND_H) {
        gfx_set_band(&g, row);
        gfx_clear(&g, COL_BG);
        gfx_text_c(&g, SCREEN_W / 2, y, line, COL_DIM, GFX_TRANSPARENT, 1);
        memcpy(fb + (size_t)row * SCREEN_W, band, sizeof band);
    }
}

int shot_render(const shot_opts_t *opts, int *clipped)
{
    static uint16_t framebuffer[SCREEN_W * SCREEN_H];
    app_state_t st;
    uint32_t draw_ms, clock_s;

    shot_build_state(opts, &st, &draw_ms, &clock_s);
    if (opts->dark) shot_render_dark(framebuffer, &st, opts->dark);
    else shot_render_frame(framebuffer, &st, draw_ms, clock_s, opts->grid, clipped);

    if (!export_png(opts->out, framebuffer, (opts->scale == 2) ? 2 : 1)) {
        fprintf(stderr, "shot: failed to write %s\n", opts->out);
        return 1;
    }
    return 0;
}

typedef struct {
    const char *name;
    const char *profile;
    unsigned at_s;
    const char *set;
    int flash;
    const char *dark;
} shot_case_t;

static const shot_case_t CASES[] = {
    {"startup_30", "startup", 30, NULL, -1, NULL},
    {"startup_90", "startup", 90, NULL, -1, NULL},
    {"cold", "burn", 60, NULL, -1, NULL},
    {"rising", "burn", 420, NULL, -1, NULL},
    {"optimal", "burn", 900, NULL, -1, NULL},
    {"falling", "burn", 1800, NULL, -1, NULL},
    {"cooldown", "cooldown", 1800, NULL, -1, NULL},
    {"toohot", "toohot", 600, NULL, -1, NULL},
    {"overfire_a", "overfire", 420, NULL, 0, NULL},
    {"overfire_b", "overfire", 420, NULL, 1, NULL},
    {"fault", "fault", 1200, NULL, -1, NULL},
    {"boundary_205", "burn", 900, "temp=205.0 rate=-2.0 dwell_s=60", -1, NULL},
    {"boundary_370", "burn", 900, "temp=370.0 rate=+2.0 dwell_s=60", -1, NULL},
    {"boundary_470", "overfire", 420, "temp=470.0 rate=+2.0 dwell_s=60", 0, NULL},
    {"fmt_wide", "overfire", 420,
     "temp=600 rate=+600.0 rate15=-999.0 dwell_s=11100 reload=185.5", 0, NULL},
    {"fmt_narrow", "startup", 30, "temp=20 rate=-0.1 rate15=+0.0 dwell_s=45", -1, NULL},
    /* the gauge, once a tap has switched to it: the needle in each zone, both
     * overfire blink phases, no needle on a fault, and the clamped ends of the scale */
    {"gauge_cold", "burn", 60, "temp=150 view=gauge", -1, NULL},
    {"gauge_optimal", "burn", 900, "temp=300 view=gauge", -1, NULL},
    {"gauge_toohot", "toohot", 600, "temp=420 view=gauge", -1, NULL},
    {"gauge_overfire_a", "overfire", 420, "temp=520 view=gauge", 0, NULL},
    {"gauge_overfire_b", "overfire", 420, "temp=520 view=gauge", 1, NULL},
    {"gauge_fault", "fault", 1200, "view=gauge", -1, NULL},
    {"gauge_min", "burn", 60, "temp=0 view=gauge", -1, NULL},
    {"gauge_max", "overfire", 420, "temp=600 view=gauge", 0, NULL},
    {"asleep", "burn", 900, "temp=33", -1, "ASLEEP"},
    /* the blank policy's dark phase: the device is awake and still taking this */
    {"screen_off", "burn", 1800, "temp=300 rate=-4.0", -1, "SCREEN OFF"},
    {"clock_midnight", "burn", 900, "temp=300 clock_s=0", -1, NULL},
    {"clock_noon", "burn", 900, "temp=300 clock_s=43200", -1, NULL},
    {"sweep_600", "sweep", 600, NULL, -1, NULL},
    {"sweep_3000", "sweep", 3000, NULL, -1, NULL},
    {"sweep_4800", "sweep", 4800, NULL, -1, NULL},
};

#define CASE_COUNT ((int)(sizeof CASES / sizeof CASES[0]))

int shot_render_all(const char *outdir)
{
    char path[512];
    int total = 0;

    mkdir(outdir, 0755);

    for (int i = 0; i < CASE_COUNT; i++) {
        for (int scale = 1; scale <= 2; scale++) {
            int clipped = 0;
            snprintf(path, sizeof path, "%s/%s_%dx.png", outdir, CASES[i].name, scale);
            shot_opts_t o;
            o.out = path;
            /* "sweep" in the profile column means the live sweep driver */
            o.sweep = strcmp(CASES[i].profile, "sweep") == 0;
            o.profile = o.sweep ? NULL : CASES[i].profile;
            o.at_s = CASES[i].at_s;
            o.scale = scale;
            o.grid = false;
            o.flash_phase = CASES[i].flash;
            o.dark = CASES[i].dark;
            o.set = CASES[i].set;
            if (shot_render(&o, &clipped) != 0) return -1;
            total += clipped;
            if (scale == 2) {
                printf("%-14s %s%s\n", CASES[i].name, path,
                       clipped ? "  CLIPPED" : "  ok");
            }
            if (clipped) printf("               %d px drawn off screen\n", clipped);
        }
    }

    printf("\n%s (%d clipped pixels total)\n", total ? "LAYOUT OVERFLOW" : "layout clean",
           total);
    return total;
}
