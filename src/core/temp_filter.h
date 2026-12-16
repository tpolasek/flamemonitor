#ifndef FM_TEMP_FILTER_H
#define FM_TEMP_FILTER_H

#include <stdbool.h>

#include "config.h"

#define TF_CAP (SAMPLE_HZ * MEDIAN_WINDOW_S)

typedef struct {
    float buf[TF_CAP];
    int count; /* valid samples, <= TF_CAP */
    int head;  /* next write index */
} temp_filter_t;

void tf_init(temp_filter_t *tf);
void tf_push(temp_filter_t *tf, float celsius);
bool tf_valid(const temp_filter_t *tf);
/* Median of the window. Only meaningful when tf_valid(). */
float tf_median(const temp_filter_t *tf);

#endif /* FM_TEMP_FILTER_H */
