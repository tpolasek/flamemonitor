#ifndef FM_PROFILE_H
#define FM_PROFILE_H

#include <stdbool.h>

#include "platform/sensor.h"

/* Scripted burn curves used to put the dashboard into a coherent state for
 * screenshots. Piecewise linear degrees C over seconds, replayed on a virtual
 * clock, so the temp, rates, dwell and graph all agree with each other. */

typedef struct {
    unsigned t_s;
    float c;
} profile_pt_t;

typedef struct {
    const char *name;
    const profile_pt_t *pts;
    int npts;
    unsigned fault_from_s; /* 0 = never report a fault */
} profile_t;

const profile_t *profile_find(const char *name);
const char *const *profile_names(int *count);

void profile_sample(const profile_t *p, uint32_t now_ms, sensor_reading_t *out);

#endif /* FM_PROFILE_H */
