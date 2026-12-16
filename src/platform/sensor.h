#ifndef FM_SENSOR_H
#define FM_SENSOR_H

#include <stdbool.h>
#include <stdint.h>

/* Shared contract between the core (which consumes readings) and each platform
 * (desktop harness now, MAX6675 on the ESP32 later). */

typedef struct {
    bool valid;   /* false when the read failed */
    bool fault;   /* true on a hardware fault, e.g. open thermocouple */
    float celsius;
} sensor_reading_t;

typedef struct {
    const char *name;
    bool (*init)(void);
    /* Called at SAMPLE_HZ. now_ms is injected so drivers stay clock agnostic. */
    bool (*read)(sensor_reading_t *out, uint32_t now_ms);
} sensor_driver_t;

const sensor_driver_t *sensor_driver(void);

#endif /* FM_SENSOR_H */
