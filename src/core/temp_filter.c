#include "core/temp_filter.h"

#define TF_MIN_VALID 5

void tf_init(temp_filter_t *tf)
{
    tf->count = 0;
    tf->head = 0;
    for (int i = 0; i < TF_CAP; i++) tf->buf[i] = 0.0f;
}

void tf_push(temp_filter_t *tf, float celsius)
{
    tf->buf[tf->head] = celsius;
    tf->head = (tf->head + 1 == TF_CAP) ? 0 : tf->head + 1;
    if (tf->count < TF_CAP) tf->count++;
}

bool tf_valid(const temp_filter_t *tf)
{
    return tf->count >= TF_MIN_VALID;
}

float tf_median(const temp_filter_t *tf)
{
    float sorted[TF_CAP];
    int n = tf->count;
    if (n == 0) return 0.0f;

    for (int i = 0; i < n; i++) {
        /* walk from the oldest sample */
        int idx = tf->head - n + i;
        if (idx < 0) idx += TF_CAP;
        sorted[i] = tf->buf[idx];
    }

    /* insertion sort: n is small and mostly ordered between calls */
    for (int i = 1; i < n; i++) {
        float key = sorted[i];
        int j = i - 1;
        while (j >= 0 && sorted[j] > key) {
            sorted[j + 1] = sorted[j];
            j--;
        }
        sorted[j + 1] = key;
    }

    if (n & 1) return sorted[n / 2];
    return 0.5f * (sorted[n / 2 - 1] + sorted[n / 2]);
}
