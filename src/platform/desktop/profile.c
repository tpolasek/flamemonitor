#include "platform/desktop/profile.h"

#include <string.h>

static const profile_pt_t PTS_BURN[] = {
    {0, 20},     {60, 40},    {300, 180},  {600, 290},  {900, 325},
    {1200, 312}, {1500, 285}, {1800, 242}, {2100, 190}, {2400, 140},
    {2700, 62},  {3000, 25},
};

static const profile_pt_t PTS_OVERFIRE[] = {
    {0, 20}, {120, 200}, {300, 420}, {420, 560}, {600, 520}, {900, 300},
};

static const profile_pt_t PTS_TOOHOT[] = {
    {0, 60}, {300, 330}, {600, 410}, {900, 398}, {1200, 360}, {1500, 300},
};

static const profile_pt_t PTS_COOLDOWN[] = {
    {0, 300}, {600, 255}, {1200, 215}, {1800, 165}, {2400, 110},
};

static const profile_pt_t PTS_STARTUP[] = {
    {0, 20}, {30, 26}, {90, 48}, {300, 120}, {900, 240},
};

static const profile_pt_t PTS_FLATLINE[] = {
    {0, 280}, {3600, 274},
};

static const profile_pt_t PTS_FAULT[] = {
    {0, 20}, {600, 265}, {3600, 265},
};

static const profile_t PROFILES[] = {
    {"burn", PTS_BURN, (int)(sizeof PTS_BURN / sizeof PTS_BURN[0]), 0},
    {"overfire", PTS_OVERFIRE, (int)(sizeof PTS_OVERFIRE / sizeof PTS_OVERFIRE[0]), 0},
    {"toohot", PTS_TOOHOT, (int)(sizeof PTS_TOOHOT / sizeof PTS_TOOHOT[0]), 0},
    {"cooldown", PTS_COOLDOWN, (int)(sizeof PTS_COOLDOWN / sizeof PTS_COOLDOWN[0]), 0},
    {"startup", PTS_STARTUP, (int)(sizeof PTS_STARTUP / sizeof PTS_STARTUP[0]), 0},
    {"flatline", PTS_FLATLINE, (int)(sizeof PTS_FLATLINE / sizeof PTS_FLATLINE[0]), 0},
    {"fault", PTS_FAULT, (int)(sizeof PTS_FAULT / sizeof PTS_FAULT[0]), 900},
};

#define PROFILE_COUNT ((int)(sizeof PROFILES / sizeof PROFILES[0]))

const profile_t *profile_find(const char *name)
{
    for (int i = 0; i < PROFILE_COUNT; i++) {
        if (strcmp(PROFILES[i].name, name) == 0) return &PROFILES[i];
    }
    return NULL;
}

const char *const *profile_names(int *count)
{
    static const char *names[PROFILE_COUNT];
    for (int i = 0; i < PROFILE_COUNT; i++) names[i] = PROFILES[i].name;
    *count = PROFILE_COUNT;
    return names;
}

void profile_sample(const profile_t *p, uint32_t now_ms, sensor_reading_t *out)
{
    float t = (float)now_ms * 0.001f;

    out->valid = true;
    out->celsius = p->pts[0].c;

    for (int i = 1; i < p->npts; i++) {
        float t0 = (float)p->pts[i - 1].t_s;
        float t1 = (float)p->pts[i].t_s;
        if (t <= t0) break;
        if (t >= t1) {
            out->celsius = p->pts[i].c;
            continue;
        }
        float f = (t - t0) / (t1 - t0);
        out->celsius = p->pts[i - 1].c + f * (p->pts[i].c - p->pts[i - 1].c);
        break;
    }

    out->fault = (p->fault_from_s != 0u) && (now_ms >= p->fault_from_s * 1000u);
    if (out->fault) out->valid = false;
}
