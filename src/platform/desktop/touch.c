#include "platform/touch.h"

#include "config.h"
#include "raylib.h"

/* The preview has no panel, so the mouse stands in for a finger: the left button
 * held over the 240x320 image is a press at that pixel, whatever the window scale. */
static bool desktop_touch_init(void)
{
    return true;
}

static bool desktop_touch_read(touch_point_t *p)
{
    if (!IsMouseButtonDown(MOUSE_LEFT_BUTTON)) return false;
    p->x = GetMouseX() / WINDOW_SCALE;
    p->y = GetMouseY() / WINDOW_SCALE;
    return p->x >= 0 && p->x < SCREEN_W && p->y >= 0 && p->y < SCREEN_H;
}

const touch_driver_t *touch_driver(void)
{
    static const touch_driver_t driver = {"desktop-mouse", desktop_touch_init,
                                          desktop_touch_read};
    return &driver;
}
