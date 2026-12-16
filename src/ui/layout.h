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

/* zone banner */
#define L_BANNER_Y 0
#define L_BANNER_H 24
#define L_BANNER_SCALE 2
#define L_BANNER_CAP_Y 4
#define L_BANNER_TEXT_Y L_TEXT_Y(L_BANNER_CAP_Y, L_BANNER_SCALE)

/* current temperature */
#define L_TEMP_SCALE 8
#define L_TEMP_CAP_Y 30
#define L_TEMP_DIGIT_Y L_TEXT_Y(L_TEMP_CAP_Y, L_TEMP_SCALE)
#define L_TEMP_UNIT_SCALE 2
#define L_TEMP_UNIT_GAP 14       /* drawn gap between the digits and the unit */
#define L_TEMP_UNIT_TUCK 6       /* gap assumed when centreing, so widening
                                  * L_TEMP_UNIT_GAP moves only the unit */

/* rate row, two columns */
#define L_RATE_LABEL_CAP_Y 99
#define L_RATE_LABEL_Y L_TEXT_Y(L_RATE_LABEL_CAP_Y, 1)
#define L_RATE_VAL_SCALE 2
#define L_RATE_CAP_Y 111
#define L_RATE_VAL_Y L_TEXT_Y(L_RATE_CAP_Y, L_RATE_VAL_SCALE)
#define L_COL1_CX 60
#define L_COL2_CX 180

/* history graph */
#define L_GRAPH_LABEL_CAP_Y 131
#define L_GRAPH_LABEL_Y L_TEXT_Y(L_GRAPH_LABEL_CAP_Y, 1)
#define L_GRAPH_Y 141
#define L_GRAPH_H 117
#define L_GRAPH_W SCREEN_W
#define L_GRAPH_X 0
#define L_GRAPH_PLOT_W (L_GRAPH_W - 1) /* keep the frame's right border clear */
#define L_MARKER_SIZE 5

/* in-zone time / reload estimate */
#define L_STAT_LABEL_CAP_Y 262
#define L_STAT_LABEL_Y L_TEXT_Y(L_STAT_LABEL_CAP_Y, 1)
#define L_STAT_VAL_SCALE 2
#define L_STAT_CAP_Y 274
#define L_STAT_VAL_Y L_TEXT_Y(L_STAT_CAP_Y, L_STAT_VAL_SCALE)

/* zone boundary temperatures, each on a tab at the graph's left edge */
#define L_BOUND_X (L_GRAPH_X + 1)
#define L_BOUND_PAD_Y 1
#define L_BOUND_PAD_L 1
#define L_BOUND_PAD_R 4
#define L_BOUND_BG COL_BG
#define L_BOUND_COL COL_FG

#endif /* FM_LAYOUT_H */
