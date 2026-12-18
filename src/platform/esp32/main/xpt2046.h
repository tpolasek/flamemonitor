#ifndef FM_XPT2046_H
#define FM_XPT2046_H

#include <stdbool.h>

/* The XPT2046 behind the panel implements platform/touch.h through touch_driver().
 * The power driver also needs two things from it directly: whether a finger is down
 * right now, and the pen interrupt line, which is the one way a sleeping chip can
 * learn that without being polled. */

/* True while the panel is pressed, without converting the position. */
bool xpt2046_pressed(void);

/* Active low, open drain: the XPT2046 pulls it down on a touch and leaves it there
 * until a conversion reads it. GPIO 36 is input only and has no internal pull-up, so
 * it depends on the board fitting one. */
#define XPT2046_PIN_IRQ 36

#endif /* FM_XPT2046_H */
