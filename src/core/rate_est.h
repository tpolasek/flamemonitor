#ifndef FM_RATE_EST_H
#define FM_RATE_EST_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"

/* Holds one second means of the filtered temperature for the last
 * RATE_SLOW_S seconds; both rate windows are regressions over it. */
typedef struct {
    float v[RATE_SLOW_S];
    int count; /* valid 1 Hz points, <= RATE_SLOW_S */
    int head;  /* next write index */
    float acc;
    int acc_n;
    uint32_t window_start_ms;
    bool primed;
} rate_est_t;

void re_init(rate_est_t *re);
void re_push(rate_est_t *re, float celsius, uint32_t now_ms);
/* Least squares slope over the newest RATE_FAST_S points, in degC per minute. */
bool re_fast(const rate_est_t *re, float *c_per_min);
/* Least squares slope over the newest RATE_SLOW_S points, in degC per 5 minutes. */
bool re_slow(const rate_est_t *re, float *c_per_5min);

#endif /* FM_RATE_EST_H */
