#include "color_lane.h"

typedef struct
{
    uint16 x;
    uint16 y;
    uint16 yMin;
    uint16 yMax;
} ColorLanePoint;

static ColorBlobResult g_redBlobs[COLOR_BLOB_MAX_RESULTS];
static ColorBlobResult g_yellowBlobs[COLOR_BLOB_MAX_RESULTS];
static ColorLanePoint g_lanePoints[COLOR_BLOB_MAX_RESULTS];
static uint16 g_laneSmoothScratch[COLOR_LANE_MAX_HEIGHT];
static uint8 g_laneValidScratch[COLOR_LANE_MAX_HEIGHT];

#define COLOR_LANE_MIN_RUN_PIXELS (2U)
#define COLOR_LANE_OUTLIER_RADIUS (6)
#define COLOR_LANE_OUTLIER_MIN_NEIGHBORS (4U)
#define COLOR_LANE_OUTLIER_MAX_DEVIATION (14U)
#define COLOR_LANE_IGNORE_TOP_ROWS (30U)

static void color_lane_sort_blobs(ColorBlobResult *blobs, uint8 count)
{
    uint8 index;

    for (index = 1U; index < count; ++index)
    {
        ColorBlobResult value = blobs[index];
        uint8 position = index;

        while ((position > 0U) &&
               (blobs[position - 1U].centerY > value.centerY))
        {
            blobs[position] = blobs[position - 1U];
            --position;
        }
        blobs[position] = value;
    }
}

static boolean color_lane_blob_is_on_side(const ColorBlobResult *blob,
                                           uint16 width,
                                           boolean redSide)
{
    if (redSide != FALSE)
    {
        return blob->centerX < (uint16)(((uint32)width * 4U) / 5U);
    }
    return blob->centerX > (uint16)(width / 5U);
}

static uint8 color_lane_select_points(ColorBlobResult *blobs,
                                      uint8 blobCount,
                                      uint16 width,
                                      boolean redSide)
{
    uint8 blobIndex = 0U;
    uint8 pointCount = 0U;

    color_lane_sort_blobs(blobs, blobCount);
    while ((blobIndex < blobCount) &&
           (pointCount < COLOR_BLOB_MAX_RESULTS))
    {
        uint8 bestIndex;
        uint8 nextIndex;
        uint16 groupY;

        while ((blobIndex < blobCount) &&
               ((blobs[blobIndex].centerY < COLOR_LANE_IGNORE_TOP_ROWS) ||
                !color_lane_blob_is_on_side(&blobs[blobIndex], width,
                                             redSide)))
        {
            ++blobIndex;
        }
        if (blobIndex >= blobCount)
        {
            break;
        }

        bestIndex = blobIndex;
        groupY = blobs[blobIndex].centerY;
        nextIndex = (uint8)(blobIndex + 1U);
        while ((nextIndex < blobCount) &&
               ((uint16)(blobs[nextIndex].centerY - groupY) <=
                COLOR_LANE_BLOB_ROW_MERGE))
        {
            if (color_lane_blob_is_on_side(&blobs[nextIndex], width,
                                            redSide))
            {
                boolean isMoreInner = (redSide != FALSE) ?
                    (blobs[nextIndex].centerX > blobs[bestIndex].centerX) :
                    (blobs[nextIndex].centerX < blobs[bestIndex].centerX);
                if (isMoreInner != FALSE)
                {
                    bestIndex = nextIndex;
                }
            }
            ++nextIndex;
        }

        /* Use a stable point inside the cone, biased toward the lane. */
        g_lanePoints[pointCount].x = (redSide != FALSE) ?
            (uint16)(((uint32)blobs[bestIndex].centerX +
                      blobs[bestIndex].xMax) / 2U) :
            (uint16)(((uint32)blobs[bestIndex].centerX +
                      blobs[bestIndex].xMin) / 2U);
        g_lanePoints[pointCount].y = blobs[bestIndex].centerY;
        g_lanePoints[pointCount].yMin = blobs[bestIndex].yMin;
        g_lanePoints[pointCount].yMax = blobs[bestIndex].yMax;
        ++pointCount;
        blobIndex = nextIndex;
    }

    return pointCount;
}

static void color_lane_limit_steps(ColorLaneCurve *curve, uint16 height)
{
    uint16 row;

    for (row = 1U; row < height; ++row)
    {
        if ((curve->rowValid[row - 1U] != 0U) &&
            (curve->rowValid[row] != 0U))
        {
            sint32 previous = curve->x[row - 1U];
            sint32 current = curve->x[row];

            if (current > previous + (sint32)COLOR_LANE_MAX_STEP_PER_ROW)
            {
                curve->x[row] = (uint16)(previous +
                    (sint32)COLOR_LANE_MAX_STEP_PER_ROW);
            }
            else if (current + (sint32)COLOR_LANE_MAX_STEP_PER_ROW < previous)
            {
                curve->x[row] = (uint16)(previous -
                    (sint32)COLOR_LANE_MAX_STEP_PER_ROW);
            }
        }
    }

    for (row = (uint16)(height - 1U); row > 0U; --row)
    {
        if ((curve->rowValid[row] != 0U) &&
            (curve->rowValid[row - 1U] != 0U))
        {
            sint32 next = curve->x[row];
            sint32 current = curve->x[row - 1U];

            if (current > next + (sint32)COLOR_LANE_MAX_STEP_PER_ROW)
            {
                curve->x[row - 1U] = (uint16)(next +
                    (sint32)COLOR_LANE_MAX_STEP_PER_ROW);
            }
            else if (current + (sint32)COLOR_LANE_MAX_STEP_PER_ROW < next)
            {
                curve->x[row - 1U] = (uint16)(next -
                    (sint32)COLOR_LANE_MAX_STEP_PER_ROW);
            }
        }
    }
}

static void color_lane_smooth_curve(ColorLaneCurve *curve,
                                    uint16 height,
                                    uint8 radius)
{
    uint16 row;

    for (row = 0U; row < height; ++row)
    {
        sint16 offset;
        uint32 sum = 0U;
        uint16 count = 0U;

        if (curve->rowValid[row] == 0U)
        {
            g_laneSmoothScratch[row] = curve->x[row];
            continue;
        }

        for (offset = -(sint16)radius; offset <= (sint16)radius; ++offset)
        {
            sint16 neighbor = (sint16)row + offset;
            if ((neighbor >= 0) && (neighbor < (sint16)height) &&
                (curve->rowValid[(uint16)neighbor] != 0U))
            {
                sum += curve->x[(uint16)neighbor];
                ++count;
            }
        }
        g_laneSmoothScratch[row] = (count == 0U) ? curve->x[row] :
            (uint16)(sum / count);
    }

    for (row = 0U; row < height; ++row)
    {
        if (curve->rowValid[row] != 0U)
        {
            curve->x[row] = g_laneSmoothScratch[row];
        }
    }
}

static void color_lane_build_curve(uint8 pointCount,
                                   uint16 height,
                                   uint8 smoothRadius,
                                   ColorLaneCurve *curve)
{
    uint16 row;
    uint8 pointIndex;

    curve->valid = pointCount != 0U;
    curve->pointCount = pointCount;
    curve->firstY = 0U;
    curve->lastY = (uint16)(height - 1U);
    for (row = 0U; row < height; ++row)
    {
        curve->x[row] = 0U;
        curve->rowValid[row] = 0U;
    }
    if (pointCount == 0U)
    {
        return;
    }

    for (pointIndex = 0U; pointIndex < pointCount; ++pointIndex)
    {
        uint16 firstRow = g_lanePoints[pointIndex].yMin;
        uint16 lastRow = g_lanePoints[pointIndex].yMax;

        if (firstRow < COLOR_LANE_IGNORE_TOP_ROWS)
        {
            firstRow = COLOR_LANE_IGNORE_TOP_ROWS;
        }
        if (lastRow >= height) lastRow = (uint16)(height - 1U);
        for (row = firstRow; (firstRow <= lastRow) &&
                             (row <= lastRow); ++row)
        {
            curve->x[row] = g_lanePoints[pointIndex].x;
            curve->rowValid[row] = 1U;
        }
    }

    for (pointIndex = 1U; pointIndex < pointCount; ++pointIndex)
    {
        ColorLanePoint *previous = &g_lanePoints[pointIndex - 1U];
        ColorLanePoint *current = &g_lanePoints[pointIndex];
        uint16 rowDistance = (uint16)(current->y - previous->y);

        if ((rowDistance != 0U) &&
            (rowDistance <= COLOR_LANE_MAX_INTERPOLATION_GAP))
        {
            sint32 startX = previous->x;
            sint32 deltaX = (sint32)current->x - startX;

            for (row = previous->y; row <= current->y; ++row)
            {
                curve->x[row] = (uint16)(startX +
                    (deltaX * (sint32)(row - previous->y)) /
                    (sint32)rowDistance);
                curve->rowValid[row] = 1U;
            }
        }
    }

    color_lane_smooth_curve(curve, height, smoothRadius);
    color_lane_limit_steps(curve, height);
}

static boolean color_lane_select_row_run(
    const uint16 *rowPixels,
    uint16 width,
    const ColorBlobThreshold *threshold,
    boolean redSide,
    uint16 *selectedX)
{
    boolean found = FALSE;
    uint16 bestX = 0U;
    uint16 x = 0U;

    while (x < width)
    {
        uint16 first;
        uint16 last;
        uint16 candidate;
        boolean onSide;

        if (!color_blob_pixel_matches(rowPixels[x], threshold))
        {
            ++x;
            continue;
        }

        first = x;
        do
        {
            ++x;
        }
        while ((x < width) &&
               color_blob_pixel_matches(rowPixels[x], threshold));
        last = (uint16)(x - 1U);
        if ((uint16)(last - first + 1U) < COLOR_LANE_MIN_RUN_PIXELS)
        {
            continue;
        }

        /* Bias each run toward the lane interior without following the
         * unstable outermost color pixel. */
        candidate = (redSide != FALSE) ?
            (uint16)(((uint32)first + 2U * last) / 3U) :
            (uint16)((2U * (uint32)first + last) / 3U);
        onSide = (redSide != FALSE) ?
            (candidate < (uint16)(((uint32)width * 4U) / 5U)) :
            (candidate > (uint16)(width / 5U));
        if (onSide == FALSE)
        {
            continue;
        }

        if ((found == FALSE) ||
            ((redSide != FALSE) && (candidate > bestX)) ||
            ((redSide == FALSE) && (candidate < bestX)))
        {
            bestX = candidate;
            found = TRUE;
        }
    }

    if (found != FALSE)
    {
        *selectedX = bestX;
    }
    return found;
}

static void color_lane_sort_samples(uint16 *samples, uint8 count)
{
    uint8 index;

    for (index = 1U; index < count; ++index)
    {
        uint16 value = samples[index];
        uint8 position = index;

        while ((position > 0U) && (samples[position - 1U] > value))
        {
            samples[position] = samples[position - 1U];
            --position;
        }
        samples[position] = value;
    }
}

static void color_lane_reject_row_outliers(ColorLaneCurve *curve,
                                           uint16 height)
{
    uint16 row;

    for (row = 0U; row < height; ++row)
    {
        uint16 samples[COLOR_LANE_OUTLIER_RADIUS * 2];
        uint8 count = 0U;
        sint16 offset;

        g_laneValidScratch[row] = curve->rowValid[row];
        if (curve->rowValid[row] == 0U)
        {
            continue;
        }

        for (offset = -COLOR_LANE_OUTLIER_RADIUS;
             offset <= COLOR_LANE_OUTLIER_RADIUS; ++offset)
        {
            sint16 neighbor = (sint16)row + offset;

            if ((offset != 0) && (neighbor >= 0) &&
                (neighbor < (sint16)height) &&
                (curve->rowValid[(uint16)neighbor] != 0U))
            {
                samples[count++] = curve->x[(uint16)neighbor];
            }
        }

        if (count >= COLOR_LANE_OUTLIER_MIN_NEIGHBORS)
        {
            uint16 median;
            uint16 deviation;

            color_lane_sort_samples(samples, count);
            median = samples[count / 2U];
            deviation = (curve->x[row] >= median) ?
                (uint16)(curve->x[row] - median) :
                (uint16)(median - curve->x[row]);
            if (deviation > COLOR_LANE_OUTLIER_MAX_DEVIATION)
            {
                g_laneValidScratch[row] = 0U;
            }
        }
    }

    curve->pointCount = 0U;
    for (row = 0U; row < height; ++row)
    {
        curve->rowValid[row] = g_laneValidScratch[row];
        if ((curve->rowValid[row] != 0U) &&
            ((row == 0U) || (curve->rowValid[row - 1U] == 0U)) &&
            (curve->pointCount < 255U))
        {
            ++curve->pointCount;
        }
    }
}

static void color_lane_build_row_curve(
    const uint16 *image,
    uint16 width,
    uint16 height,
    const ColorBlobThreshold *threshold,
    boolean redSide,
    uint8 smoothRadius,
    ColorLaneCurve *curve)
{
    sint16 previousValidRow = -1;
    boolean previousSourceValid = FALSE;
    uint16 row;

    curve->valid = FALSE;
    curve->pointCount = 0U;
    curve->firstY = 0U;
    curve->lastY = (uint16)(height - 1U);

    for (row = 0U; row < height; ++row)
    {
        uint16 selectedX;
        boolean sourceValid = (row >= COLOR_LANE_IGNORE_TOP_ROWS) ?
            color_lane_select_row_run(
                &image[(uint32)row * width], width, threshold,
                redSide, &selectedX) : FALSE;

        curve->x[row] = sourceValid != FALSE ? selectedX : 0U;
        curve->rowValid[row] = sourceValid != FALSE ? 1U : 0U;
        if ((sourceValid != FALSE) && (previousSourceValid == FALSE) &&
            (curve->pointCount < 255U))
        {
            ++curve->pointCount;
        }
        previousSourceValid = sourceValid;
    }

    color_lane_reject_row_outliers(curve, height);

    for (row = 0U; row < height; ++row)
    {
        if (curve->rowValid[row] != 0U)
        {
            if (previousValidRow < 0)
            {
                curve->firstY = row;
            }
            else
            {
                uint16 gap = (uint16)(row - (uint16)previousValidRow);

                if ((gap > 1U) &&
                    (gap <= COLOR_LANE_MAX_INTERPOLATION_GAP))
                {
                    sint32 startX = curve->x[(uint16)previousValidRow];
                    sint32 deltaX = (sint32)curve->x[row] - startX;
                    uint16 fillRow;

                    for (fillRow = (uint16)(previousValidRow + 1);
                         fillRow < row; ++fillRow)
                    {
                        curve->x[fillRow] = (uint16)(startX +
                            (deltaX * (sint32)(fillRow -
                                (uint16)previousValidRow)) / (sint32)gap);
                        curve->rowValid[fillRow] = 1U;
                    }
                }
            }
            previousValidRow = (sint16)row;
            curve->lastY = row;
        }
    }

    curve->valid = previousValidRow >= 0;
    if (curve->valid != FALSE)
    {
        color_lane_smooth_curve(curve, height, smoothRadius);
        color_lane_limit_steps(curve, height);
    }
}

boolean color_lane_extract_pair(const uint16 *image,
                                uint16 width,
                                uint16 height,
                                const ColorBlobThreshold *redThreshold,
                                const ColorBlobThreshold *yellowThreshold,
                                uint8 smoothRadius,
                                ColorLaneCurve *redCurve,
                                ColorLaneCurve *yellowCurve)
{
    uint8 redBlobCount;
    uint8 yellowBlobCount;
    uint8 pointCount;
    uint16 y;
    uint16 center;

    if ((image == NULL_PTR) || (redThreshold == NULL_PTR) ||
        (yellowThreshold == NULL_PTR) || (redCurve == NULL_PTR) ||
        (yellowCurve == NULL_PTR) || (width < 2U) || (height == 0U) ||
        (height > COLOR_LANE_MAX_HEIGHT))
    {
        return FALSE;
    }

    center = (uint16)(width / 2U);
    redBlobCount = color_blob_detect(image, width, height, redThreshold,
                                     g_redBlobs, COLOR_BLOB_MAX_RESULTS);
    pointCount = color_lane_select_points(g_redBlobs, redBlobCount,
                                          width, TRUE);
    color_lane_build_curve(pointCount, height, smoothRadius, redCurve);
    if (redCurve->valid == FALSE)
    {
        color_lane_build_row_curve(image, width, height, redThreshold,
                                   TRUE, smoothRadius, redCurve);
    }

    yellowBlobCount = color_blob_detect(image, width, height,
                                        yellowThreshold, g_yellowBlobs,
                                        COLOR_BLOB_MAX_RESULTS);
    pointCount = color_lane_select_points(g_yellowBlobs, yellowBlobCount,
                                          width, FALSE);
    color_lane_build_curve(pointCount, height, smoothRadius, yellowCurve);
    if (yellowCurve->valid == FALSE)
    {
        color_lane_build_row_curve(image, width, height, yellowThreshold,
                                   FALSE, smoothRadius, yellowCurve);
    }

    for (y = 0U; y < height; ++y)
    {
        boolean redValid = redCurve->rowValid[y] != 0U;
        boolean yellowValid = yellowCurve->rowValid[y] != 0U;

        if ((redValid == FALSE) && (yellowValid == FALSE))
        {
            redCurve->x[y] = center;
            yellowCurve->x[y] = center;
        }
        else if (redValid == FALSE)
        {
            redCurve->x[y] = 0U;
        }
        else if (yellowValid == FALSE)
        {
            yellowCurve->x[y] = (uint16)(width - 1U);
        }
        else if (redCurve->x[y] >= yellowCurve->x[y])
        {
            uint16 midpoint = (uint16)(((uint32)redCurve->x[y] +
                                        yellowCurve->x[y]) / 2U);
            if (midpoint == 0U)
            {
                redCurve->x[y] = 0U;
                yellowCurve->x[y] = 1U;
            }
            else if (midpoint >= (uint16)(width - 1U))
            {
                redCurve->x[y] = (uint16)(width - 2U);
                yellowCurve->x[y] = (uint16)(width - 1U);
            }
            else
            {
                redCurve->x[y] = (uint16)(midpoint - 1U);
                yellowCurve->x[y] = (uint16)(midpoint + 1U);
            }
        }
    }

    return TRUE;
}

static void color_lane_draw_segment(uint16 *image,
                                    uint16 width,
                                    uint16 x0,
                                    uint16 y0,
                                    uint16 x1,
                                    uint16 y1,
                                    uint16 color)
{
    sint32 x = x0;
    sint32 y = y0;
    sint32 dx = (x1 >= x0) ? (sint32)x1 - x0 : (sint32)x0 - x1;
    sint32 sx = (x0 < x1) ? 1 : -1;
    sint32 dy = (y1 >= y0) ? (sint32)y0 - y1 : (sint32)y1 - y0;
    sint32 sy = (y0 < y1) ? 1 : -1;
    sint32 error = dx + dy;

    for (;;)
    {
        sint32 doubledError;

        image[(uint32)y * width + (uint16)x] = color;
        if ((x == (sint32)x1) && (y == (sint32)y1))
        {
            break;
        }
        /* Both decisions must use the same pre-update error value. */
        doubledError = error << 1;
        if (doubledError >= dy)
        {
            error += dy;
            x += sx;
        }
        if (doubledError <= dx)
        {
            error += dx;
            y += sy;
        }
    }
}

void color_lane_draw_rgb565(uint16 *image,
                            uint16 width,
                            uint16 height,
                            const ColorLaneCurve *curve,
                            uint16 color,
                            boolean swapBytes)
{
    uint16 y;

    if ((image == NULL_PTR) || (curve == NULL_PTR) ||
        (curve->valid == FALSE) || (width == 0U) || (height == 0U) ||
        (curve->lastY >= height))
    {
        return;
    }

    if (swapBytes != FALSE)
    {
        color = (uint16)((color >> 8U) | (color << 8U));
    }

    for (y = (uint16)(curve->firstY + 1U); y <= curve->lastY; ++y)
    {
        if ((curve->rowValid[y - 1U] != 0U) &&
            (curve->rowValid[y] != 0U) &&
            (curve->x[y - 1U] < width) && (curve->x[y] < width))
        {
            color_lane_draw_segment(image, width,
                                    curve->x[y - 1U], (uint16)(y - 1U),
                                    curve->x[y], y, color);
        }
    }
}
