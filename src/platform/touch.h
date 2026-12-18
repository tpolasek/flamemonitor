#ifndef FM_TOUCH_H
#define FM_TOUCH_H

#include <stdbool.h>

/* Shared contract for the panel's touch input, mirroring sensor.h: the desktop maps
 * the mouse onto the screen so the preview can be tapped, the ESP32 reads the
 * XPT2046 behind the panel. It is polled, not interrupt driven: the render loop
 * asks once a frame whether a finger is down and where. What a press means is
 * core/tap.h's business, not the driver's. */

typedef struct {
    int x, y; /* screen pixels */
} touch_point_t;

typedef struct {
    const char *name;
    bool (*init)(void);
    /* True while the panel is pressed, and *p then holds where, in screen pixels. */
    bool (*read)(touch_point_t *p);
} touch_driver_t;

const touch_driver_t *touch_driver(void);

#endif /* FM_TOUCH_H */
