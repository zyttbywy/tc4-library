#ifndef COLOR_LANE_H
#define COLOR_LANE_H

#include "color_blob.h"

#define COLOR_LANE_MAX_HEIGHT (120U)
#define COLOR_LANE_MAX_INTERPOLATION_GAP (90U)
#define COLOR_LANE_MAX_STEP_PER_ROW       (6U)
#define COLOR_LANE_BLOB_ROW_MERGE          (6U)

typedef struct
{
    boolean valid;
    uint8 pointCount;
    uint16 firstY;
    uint16 lastY;
    uint16 x[COLOR_LANE_MAX_HEIGHT];
    uint8 rowValid[COLOR_LANE_MAX_HEIGHT];
} ColorLaneCurve;

boolean color_lane_extract_pair(const uint16 *image,
                                uint16 width,
                                uint16 height,
                                const ColorBlobThreshold *redThreshold,
                                const ColorBlobThreshold *yellowThreshold,
                                uint8 smoothRadius,
                                ColorLaneCurve *redCurve,
                                ColorLaneCurve *yellowCurve);

void color_lane_draw_rgb565(uint16 *image,
                            uint16 width,
                            uint16 height,
                            const ColorLaneCurve *curve,
                            uint16 color,
                            boolean swapBytes);

#endif
