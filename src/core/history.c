#include "core/history.h"

void hist_init(history_t *h)
{
    h->count = 0;
    h->head = 0;
    h->acc = 0.0f;
    h->acc_n = 0;
    h->span_start_ms = 0;
    h->primed = 0;
    for (int i = 0; i < HISTORY_BUCKETS; i++) h->bucket[i] = 0.0f;
}

void hist_push(history_t *h, float celsius, uint32_t now_ms)
{
    if (!h->primed) {
        h->span_start_ms = now_ms;
        h->primed = 1;
    }

    /* close the finished bucket before this sample, so it cannot leak across */
    if (h->acc_n > 0 && now_ms - h->span_start_ms >= HIST_SPAN_MS) {
        h->bucket[h->head] = h->acc / (float)h->acc_n;
        h->head = (h->head + 1 == HISTORY_BUCKETS) ? 0 : h->head + 1;
        if (h->count < HISTORY_BUCKETS) h->count++;

        h->acc = 0.0f;
        h->acc_n = 0;
        h->span_start_ms += HIST_SPAN_MS;
        /* resync if we skipped whole spans (fault, paused clock, ...) */
        if (now_ms - h->span_start_ms >= HIST_SPAN_MS) h->span_start_ms = now_ms;
    }

    h->acc += celsius;
    h->acc_n++;
}

int hist_count(const history_t *h)
{
    return h->count;
}

float hist_get(const history_t *h, int i)
{
    if (i < 0 || i >= h->count) return 0.0f;
    int idx = h->head - h->count + i;
    if (idx < 0) idx += HISTORY_BUCKETS;
    return h->bucket[idx];
}
