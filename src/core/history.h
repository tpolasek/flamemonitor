#ifndef FM_HISTORY_H
#define FM_HISTORY_H

#include <stdint.h>

#include "config.h"

#define HIST_SPAN_MS ((HISTORY_S * 1000) / HISTORY_BUCKETS)

/* One hour of filtered temperature, averaged into HISTORY_BUCKETS buckets
 * so the graph is one column per bucket. */
typedef struct {
    float bucket[HISTORY_BUCKETS];
    int count; /* committed buckets, <= HISTORY_BUCKETS */
    int head;  /* next write index */
    float acc;
    int acc_n;
    uint32_t span_start_ms;
    int primed;
} history_t;

void hist_init(history_t *h);
void hist_push(history_t *h, float celsius, uint32_t now_ms);
int hist_count(const history_t *h);
/* Bucket i oldest-first: 0 is the oldest, hist_count()-1 the newest. */
float hist_get(const history_t *h, int i);

#endif /* FM_HISTORY_H */
