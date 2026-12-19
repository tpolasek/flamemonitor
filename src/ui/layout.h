#ifndef FM_LAYOUT_H
#define FM_LAYOUT_H

#include "config.h"
#include "gfx/font.h"

/* Every pixel of the 240x320 dashboard lives here.
 *
 * Text is placed by the top of its cap ink (the *_CAP_Y values) rather than by
 * the glyph cell top, so the numbers below mean what they say and survive a
 * font swap: Cozette's cell is 13 rows tall but only 8 carry cap ink. */

#define L_TEXT_Y(cap_y, scale) ((cap_y) - FONT_CAP_TOP * (scale))

/* current temperature. It owns the top of the screen now that the zone banner is
 * gone. Three digits (up to 600C) plus the unit cap the scale at 11 inside 240 px. */
#define L_TEMP_SCALE 11
#define L_TEMP_CAP_Y 10
#define L_TEMP_DIGIT_Y L_TEXT_Y(L_TEMP_CAP_Y, L_TEMP_SCALE)
#define L_TEMP_UNIT_SCALE 3
#define L_TEMP_UNIT_GAP 12       /* gap between the digits and the unit; a trailing
                                  * '4' overhangs its cell by a scale's width, eating
                                  * into this */
/* a sensor fault prints here in place of the number, vertically centred in its slot */
#define L_FAULT_SCALE 3
#define L_FAULT_CAP_Y \
    (L_TEMP_CAP_Y + FONT_CAP_H * (L_TEMP_SCALE - L_FAULT_SCALE) / 2)

/* rate row, two columns */
#define L_RATE_LABEL_CAP_Y 113
#define L_RATE_LABEL_Y L_TEXT_Y(L_RATE_LABEL_CAP_Y, 1)
#define L_RATE_VAL_SCALE 2
#define L_RATE_CAP_Y 124
#define L_RATE_VAL_Y L_TEXT_Y(L_RATE_CAP_Y, L_RATE_VAL_SCALE)
#define L_COL1_CX 60
#define L_COL2_CX 180

/* the flame stands on the bottom edge, between the two stat columns. There is no
 * fire at room temperature, it barely grows inside the optimal zone, then each zone
 * past that climbs faster than the one before, until the flame is licking well up
 * over the graph. Heights are at each zone's lower boundary, temperature ascending. */
#define L_FLAME_CX 120
#define L_FLAME_BASE_Y SCREEN_H
#define L_FLAME_LIGHT_C 20.0f    /* at or below this the fire is out */
#define L_FLAME_OPTIMAL_H 23.0f  /* at ZONE_COLD_MAX_C */
#define L_FLAME_TOO_HOT_H 35.0f  /* at ZONE_OPTIMAL_MAX_C */
#define L_FLAME_OVERFIRE_H 53.0f /* at ZONE_TOO_HOT_MAX_C */
#define L_FLAME_MAX_H 82.0f      /* at GRAPH_MAX_C */

/* border fire: licks on all four screen edges, pointing inward. It switches on
 * the moment the burn leaves the optimal zone and deepens slowly through too
 * hot; overfire adds roughly three times the depth per degree and whips the
 * flicker up. Depths at each zone's lower boundary, temperature ascending. */
#define L_BORDER_LIGHT_C ZONE_OPTIMAL_MAX_C /* at or below this there is no border fire */
#define L_BORDER_TOO_HOT_H 8.0f             /* at ZONE_OPTIMAL_MAX_C, entering too hot */
#define L_BORDER_OVERFIRE_H 14.0f           /* at ZONE_TOO_HOT_MAX_C, entering overfire */
#define L_BORDER_MAX_H 36.0f                /* at GRAPH_MAX_C */

/* history graph */
#define L_GRAPH_LABEL_CAP_Y 146
#define L_GRAPH_LABEL_Y L_TEXT_Y(L_GRAPH_LABEL_CAP_Y, 1)
#define L_GRAPH_Y 158
#define L_GRAPH_H 127
#define L_GRAPH_W SCREEN_W
#define L_GRAPH_X 0
#define L_GRAPH_PLOT_W (L_GRAPH_W - 1) /* keep the frame's right border clear */
#define L_MARKER_SIZE 5

/* in-zone time / reload estimate, packed tight under the graph */
#define L_STAT_LABEL_CAP_Y 287
#define L_STAT_LABEL_Y L_TEXT_Y(L_STAT_LABEL_CAP_Y, 1)
#define L_STAT_VAL_SCALE 2
#define L_STAT_CAP_Y 298
#define L_STAT_VAL_Y L_TEXT_Y(L_STAT_CAP_Y, L_STAT_VAL_SCALE)

/* labels printed over the graph's bands: white text on a black chip */
#define L_CHIP_PAD_Y 1
#define L_CHIP_PAD_L 1
#define L_CHIP_PAD_R 4
#define L_CHIP_BG COL_BG
#define L_CHIP_COL COL_FG

/* the zone boundary temperatures sit against the graph's left edge */
#define L_BOUND_X (L_GRAPH_X + 1)

/* half gauge, drawn in the graph's slot once a tap switches to it: a 180 degree dial
 * standing on the slot's bottom edge, three sections left to right in temperature
 * order (cold, optimal, and too hot through overfire as one sweep from orange to red)
 * running in to the hub, a slim slate bezel around them and a red needle edged in
 * black on a white hub. Radii are from the pivot; the dial is as wide as the screen. */
#define L_GAUGE_CX (SCREEN_W / 2)
#define L_GAUGE_CY (L_GRAPH_Y + L_GRAPH_H - 8) /* leaves the stats their air */
#define L_GAUGE_R (L_GAUGE_CY - L_GRAPH_Y)     /* the arc's top sits on L_GRAPH_Y */
#define L_GAUGE_ZONE_R 107             /* outer edge of the zone wedges: a 12 px bezel */
#define L_GAUGE_INNER_R L_GAUGE_HUB_R  /* the wedges run in to the hub */
#define L_GAUGE_GAP_W 2      /* slate separator between neighbouring wedges */
#define L_GAUGE_NEEDLE_R 75  /* the tip reaches well into the wedges */
#define L_GAUGE_NEEDLE_W 7   /* half width at the pivot, tapering to ... */
#define L_GAUGE_NEEDLE_TIP_W 2
#define L_GAUGE_NEEDLE_EDGE 1 /* edge width, inside the width above */
#define L_GAUGE_HUB_R 26     /* white disc at the pivot, flat along the baseline */
#define L_GAUGE_HUB_IN_R 16  /* slate disc the needle comes out of */
#define L_GAUGE_HUB_DOT_R 4

#endif /* FM_LAYOUT_H */
