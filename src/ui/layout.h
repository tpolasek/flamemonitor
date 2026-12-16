#ifndef FM_LAYOUT_H
#define FM_LAYOUT_H

#include "config.h"

/* Every pixel of the 240x320 dashboard lives here. */

/* zone banner */
#define L_BANNER_Y 0
#define L_BANNER_H 24
#define L_BANNER_SCALE 2
#define L_BANNER_TEXT_Y 4

/* current temperature */
#define L_TEMP_LABEL_Y 28
#define L_TEMP_DIGIT_Y 38
#define L_TEMP_SCALE 7
#define L_TEMP_UNIT_SCALE 2
#define L_TEMP_UNIT_GAP 6

/* rate row, two columns */
#define L_RATE_LABEL_Y 92
#define L_RATE_VAL_Y 102
#define L_RATE_VAL_SCALE 2
#define L_COL1_CX 60
#define L_COL2_CX 180

/* history graph */
#define L_GRAPH_LABEL_Y 120
#define L_GRAPH_Y 128
#define L_GRAPH_H 132
#define L_GRAPH_W SCREEN_W
#define L_GRAPH_X 0
#define L_GRAPH_PLOT_W (L_GRAPH_W - 1) /* keep the frame's right border clear */
#define L_MARKER_SIZE 5

/* in-zone time / reload estimate */
#define L_STAT_LABEL_Y 264
#define L_STAT_VAL_Y 274
#define L_STAT_VAL_SCALE 2

/* zone map bar */
#define L_BAR_Y 294
#define L_BAR_H 6
#define L_BAR_LABEL_Y 304

#endif /* FM_LAYOUT_H */
