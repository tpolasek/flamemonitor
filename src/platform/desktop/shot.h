#ifndef FM_SHOT_H
#define FM_SHOT_H

#include <stdbool.h>
#include <stdint.h>

#include "core/engine.h"

typedef struct {
    const char *out;     /* output png path */
    const char *profile; /* profile name, NULL = "burn" */
    bool sweep;          /* drive the state from the live sweep driver instead */
    unsigned at_s;       /* fast-forward (virtual clock) seconds */
    int scale;           /* 1 = device pixels, 2 = window size */
    bool grid;           /* overlay a 10 px grid for alignment checks */
    int flash_phase;     /* -1 automatic, 0 or 1 forces the overfire blink phase */
    const char *dark;    /* stand in for a blanked panel with this line on it, instead
                          * of rendering the dashboard */
    const char *set;     /* "k=v,..." overrides applied to the published state */
} shot_opts_t;

/* Builds the dashboard state for the options without rendering. draw_ms is the
 * timestamp to hand dashboard_draw() so the flash phase comes out as requested, and
 * clock_s is the time of day to label the graph with. */
void shot_build_state(const shot_opts_t *opts, app_state_t *st, uint32_t *draw_ms,
                      uint32_t *clock_s);

/* Renders one frame into a full size buffer, one band at a time - the same loop the
 * device runs, except that it hands each band to the panel instead of copying it.
 * Running the desktop through it means every screenshot exercises the band path. */
void shot_render_frame(uint16_t *fb, const app_state_t *st, uint32_t draw_ms,
                       uint32_t clock_s, bool grid, int *clipped);

/* Stands in for a blanked panel - the idle doze, or the blank policy's dark phase:
 * black, with one dim line saying why, so the preview does not look like a hung app. */
void shot_render_dark(uint16_t *fb, const app_state_t *st, const char *why);

/* 0 on success; *clipped receives pixels the dashboard drew off screen. */
int shot_render(const shot_opts_t *opts, int *clipped);

/* Renders the standard state matrix into outdir, printing one line per shot.
 * Returns the total number of clipped pixels (0 means no layout overflow). */
int shot_render_all(const char *outdir);
#endif
