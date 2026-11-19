#include "color_blob.h"

#define COLOR_BLOB_MAX_WIDTH  (160U)
#define COLOR_BLOB_MAX_HEIGHT (120U)
#define COLOR_BLOB_MAX_PIXELS (COLOR_BLOB_MAX_WIDTH * COLOR_BLOB_MAX_HEIGHT)
#define COLOR_BLOB_LUT_BYTES  (65536U / 8U)
#define COLOR_BLOB_CARD_IGNORE_BOTTOM_ROWS (10U)
#define COLOR_BLOB_CARD_WHITE_LUMA_MIN    (165U)
#define COLOR_BLOB_CARD_BLACK_LUMA_MAX    (120U)
#define COLOR_BLOB_CARD_WHITE_CHROMA_MAX  (100U)
#define COLOR_BLOB_CARD_BLACK_CHROMA_MAX  (90U)
#define COLOR_BLOB_CARD_MIN_UNION_PIXELS  (420U)
#define COLOR_BLOB_CARD_MIN_WHITE_PIXELS  (80U)
#define COLOR_BLOB_CARD_MIN_BLACK_PIXELS  (20U)
#define COLOR_BLOB_CARD_MIN_SIDE          (8U)
#define COLOR_BLOB_CARD_MIN_ASPECT_PC     (35U)
#define COLOR_BLOB_CARD_MAX_ASPECT_PC     (285U)
#define COLOR_BLOB_CARD_MIN_UNION_FILL_PC  (25U)
#define COLOR_BLOB_CARD_MIN_WHITE_FILL_PC  (20U)
#define COLOR_BLOB_CARD_MAX_BLACK_FILL_PC (55U)
#define COLOR_BLOB_CARD_MIN_QUAD_EDGE      (12U)
#define COLOR_BLOB_CARD_MAX_QUAD_EDGE_RATIO_PC (250U)
#define COLOR_BLOB_CARD_MIN_QUAD_AREA      (500U)

static uint8 g_colorBlobVisited[(COLOR_BLOB_MAX_PIXELS + 7U) / 8U];
static uint8 g_colorBlobMatch[(COLOR_BLOB_MAX_PIXELS + 7U) / 8U];
static uint16 g_colorBlobQueue[COLOR_BLOB_MAX_PIXELS];
static uint8 g_colorBlobLut[2U][COLOR_BLOB_LUT_BYTES];
static ColorBlobThreshold g_colorBlobLutThreshold[2U];
static boolean g_colorBlobLutValid[2U];

static boolean color_blob_is_visited(uint16 index)
{
    return (g_colorBlobVisited[index >> 3U] & (uint8)(1U << (index & 7U))) != 0U;
}

static void color_blob_mark_visited(uint16 index)
{
    g_colorBlobVisited[index >> 3U] |= (uint8)(1U << (index & 7U));
}

static boolean color_blob_is_match(uint16 index)
{
    return (g_colorBlobMatch[index >> 3U] &
            (uint8)(1U << (index & 7U))) != 0U;
}

static void color_blob_mark_match(uint16 index)
{
    g_colorBlobMatch[index >> 3U] |= (uint8)(1U << (index & 7U));
}

static boolean color_blob_pixel_matches_uncached(
    uint16 rawPixel, const ColorBlobThreshold *threshold)
{
    uint16 pixel = (uint16)((rawPixel >> 8U) | (rawPixel << 8U));
    sint32 red = (sint32)((pixel >> 8U) & 0xF8U);
    sint32 green = (sint32)((pixel >> 3U) & 0xFCU);
    sint32 blue = (sint32)((pixel << 3U) & 0xF8U);
    sint32 maximum;
    sint32 minimum;
    sint32 difference;
    sint32 sum;
    sint32 hue = 0;
    sint32 saturation = 0;
    sint32 luminance;
    boolean hueMatches;

    red |= red >> 5U;
    green |= green >> 6U;
    blue |= blue >> 5U;
    maximum = (red > green) ? red : green;
    if (blue > maximum) maximum = blue;
    minimum = (red < green) ? red : green;
    if (blue < minimum) minimum = blue;
    difference = maximum - minimum;
    sum = maximum + minimum;
    luminance = (sum * 240) / 510;

    /* Reject most background pixels before the more expensive hue division. */
    if (((uint8)luminance < threshold->luminanceMin) ||
        ((uint8)luminance > threshold->luminanceMax))
    {
        return FALSE;
    }

    if (difference != 0)
    {
        sint32 saturationDenominator =
            (sum <= 255) ? sum : (510 - sum);

        if (saturationDenominator > 0)
        {
            saturation = (difference * 240) / saturationDenominator;
            if (saturation > 240) saturation = 240;
        }

        if (((uint8)saturation < threshold->saturationMin) ||
            ((uint8)saturation > threshold->saturationMax))
        {
            return FALSE;
        }

        if (maximum == red)
        {
            hue = (40 * (green - blue)) / difference;
        }
        else if (maximum == green)
        {
            hue = 80 + (40 * (blue - red)) / difference;
        }
        else
        {
            hue = 160 + (40 * (red - green)) / difference;
        }
        if (hue < 0) hue += 240;
        if (hue > 240) hue -= 240;

    }
    else if (threshold->saturationMin > 0U)
    {
        return FALSE;
    }

    if (threshold->hueMax >= threshold->hueMin)
    {
        hueMatches = ((uint8)hue >= threshold->hueMin) &&
                     ((uint8)hue <= threshold->hueMax);
    }
    else
    {
        hueMatches = ((uint8)hue >= threshold->hueMin) ||
                     ((uint8)hue <= threshold->hueMax);
    }

    return hueMatches;
}

static boolean color_blob_threshold_equal(const ColorBlobThreshold *first,
                                          const ColorBlobThreshold *second)
{
    return (first->hueMin == second->hueMin) &&
           (first->hueMax == second->hueMax) &&
           (first->saturationMin == second->saturationMin) &&
           (first->saturationMax == second->saturationMax) &&
           (first->luminanceMin == second->luminanceMin) &&
           (first->luminanceMax == second->luminanceMax) &&
           (first->minArea == second->minArea) &&
           (first->maxArea == second->maxArea);
}

static void color_blob_copy_threshold(ColorBlobThreshold *destination,
                                      const ColorBlobThreshold *source)
{
    destination->hueMin = source->hueMin;
    destination->hueMax = source->hueMax;
    destination->saturationMin = source->saturationMin;
    destination->saturationMax = source->saturationMax;
    destination->luminanceMin = source->luminanceMin;
    destination->luminanceMax = source->luminanceMax;
    destination->minArea = source->minArea;
    destination->maxArea = source->maxArea;
}

static const uint8 *color_blob_prepare_lut(
    const ColorBlobThreshold *threshold)
{
    uint8 slot;
    uint32 rawPixel;

    for (slot = 0U; slot < 2U; ++slot)
    {
        if ((g_colorBlobLutValid[slot] != FALSE) &&
            color_blob_threshold_equal(&g_colorBlobLutThreshold[slot],
                                       threshold))
        {
            return g_colorBlobLut[slot];
        }
    }

    slot = (g_colorBlobLutValid[0U] == FALSE) ? 0U :
           ((g_colorBlobLutValid[1U] == FALSE) ? 1U : 0U);
    for (rawPixel = 0U; rawPixel < 65536U; ++rawPixel)
    {
        uint32 lutIndex = rawPixel >> 3U;
        uint8 lutMask = (uint8)(1U << (rawPixel & 7U));

        if (color_blob_pixel_matches_uncached((uint16)rawPixel, threshold))
        {
            g_colorBlobLut[slot][lutIndex] |= lutMask;
        }
        else
        {
            g_colorBlobLut[slot][lutIndex] &= (uint8)~lutMask;
        }
    }
    color_blob_copy_threshold(&g_colorBlobLutThreshold[slot], threshold);
    g_colorBlobLutValid[slot] = TRUE;
    return g_colorBlobLut[slot];
}

static boolean color_blob_lut_matches(const uint8 *lut, uint16 rawPixel)
{
    return (lut[rawPixel >> 3U] &
            (uint8)(1U << (rawPixel & 7U))) != 0U;
}

boolean color_blob_pixel_matches(uint16 rawPixel,
                                 const ColorBlobThreshold *threshold)
{
    if (threshold == NULL_PTR)
    {
        return FALSE;
    }
    return color_blob_lut_matches(color_blob_prepare_lut(threshold), rawPixel);
}

void color_blob_prepare(const ColorBlobThreshold *threshold)
{
    if (threshold != NULL_PTR)
    {
        (void)color_blob_prepare_lut(threshold);
    }
}

static uint8 color_blob_card_luminance(uint16 rawPixel, uint8 *chroma)
{
    uint16 pixel = (uint16)((rawPixel >> 8U) | (rawPixel << 8U));
    uint8 red = (uint8)((pixel >> 8U) & 0xF8U);
    uint8 green = (uint8)((pixel >> 3U) & 0xFCU);
    uint8 blue = (uint8)((pixel << 3U) & 0xF8U);
    uint8 maximum;
    uint8 minimum;

    red = (uint8)(red | (red >> 5U));
    green = (uint8)(green | (green >> 6U));
    blue = (uint8)(blue | (blue >> 5U));
    maximum = red > green ? red : green;
    if (blue > maximum) maximum = blue;
    minimum = red < green ? red : green;
    if (blue < minimum) minimum = blue;
    *chroma = (uint8)(maximum - minimum);
    return (uint8)(((uint32)red * 77U +
                    (uint32)green * 150U +
                    (uint32)blue * 29U + 128U) >> 8U);
}

static boolean color_blob_card_is_white(uint16 rawPixel)
{
    uint8 chroma;
    uint8 luminance = color_blob_card_luminance(rawPixel, &chroma);

    return (luminance >= COLOR_BLOB_CARD_WHITE_LUMA_MIN) &&
           (chroma <= COLOR_BLOB_CARD_WHITE_CHROMA_MAX);
}

static boolean color_blob_card_is_black(uint16 rawPixel)
{
    uint8 chroma;
    uint8 luminance = color_blob_card_luminance(rawPixel, &chroma);

    return (luminance <= COLOR_BLOB_CARD_BLACK_LUMA_MAX) &&
           (chroma <= COLOR_BLOB_CARD_BLACK_CHROMA_MAX);
}

static boolean color_blob_card_is_black_or_white(uint16 rawPixel)
{
    return color_blob_card_is_white(rawPixel) ||
           color_blob_card_is_black(rawPixel);
}

boolean color_blob_card_pixel_is_bw(uint16 rawPixel)
{
    return color_blob_card_is_black_or_white(rawPixel);
}

uint8 color_blob_pixel_luminance(uint16 rawPixel)
{
    uint8 chroma;
    return color_blob_card_luminance(rawPixel, &chroma);
}

boolean color_blob_build_bw_mask(const uint16 *image,
                                 uint16 width,
                                 uint16 height,
                                 uint8 *mask,
                                 uint16 maskStrideBytes)
{
    uint16 row;
    uint16 column;
    uint16 requiredStride;

    if ((image == NULL_PTR) || (mask == NULL_PTR) ||
        (width == 0U) || (height == 0U) ||
        (width > COLOR_BLOB_MAX_WIDTH) ||
        (height > COLOR_BLOB_MAX_HEIGHT))
    {
        return FALSE;
    }

    requiredStride = (uint16)((width + 7U) / 8U);
    if (maskStrideBytes < requiredStride)
    {
        return FALSE;
    }

    for (row = 0U; row < height; ++row)
    {
        uint8 *maskRow = &mask[(uint32)row * maskStrideBytes];

        for (column = 0U; column < requiredStride; ++column)
        {
            maskRow[column] = 0U;
        }
        /* Keep the displayed mask consistent with card localization: the
         * bottom guard band is excluded from the connected-component scan. */
        if (row >= ((height > COLOR_BLOB_CARD_IGNORE_BOTTOM_ROWS) ?
                    (height - COLOR_BLOB_CARD_IGNORE_BOTTOM_ROWS) : 0U))
        {
            continue;
        }
        for (column = 0U; column < width; ++column)
        {
            if (color_blob_card_is_black_or_white(
                    image[(uint32)row * width + column]))
            {
                maskRow[column >> 3U] |=
                    (uint8)(1U << (7U - (column & 7U)));
            }
        }
    }
    return TRUE;
}

boolean color_blob_find_largest_bw_card(const uint16 *image,
                                        uint16 width,
                                        uint16 height,
                                        ColorBlobCard *card)
{
    uint32 index;
    uint32 pixelCount;
    uint32 scanPixelCount;
    uint32 visitedBytes;
    uint16 scanHeight;
    boolean found = FALSE;

    if ((image == NULL_PTR) || (card == NULL_PTR) ||
        (width == 0U) || (height == 0U) ||
        (width > COLOR_BLOB_MAX_WIDTH) ||
        (height > COLOR_BLOB_MAX_HEIGHT))
    {
        return FALSE;
    }

    card->valid = FALSE;
    card->xMin = 0U;
    card->yMin = 0U;
    card->xMax = 0U;
    card->yMax = 0U;
    card->centerX = 0U;
    card->centerY = 0U;
    card->whitePixels = 0U;
    card->blackPixels = 0U;
    card->boundingArea = 0U;
    card->cornersValid = FALSE;
    for (index = 0U; index < 4U; ++index)
    {
        card->cornerX[index] = 0U;
        card->cornerY[index] = 0U;
    }

    scanHeight = (height > COLOR_BLOB_CARD_IGNORE_BOTTOM_ROWS) ?
                 (uint16)(height - COLOR_BLOB_CARD_IGNORE_BOTTOM_ROWS) : 0U;
    if (scanHeight == 0U)
    {
        return FALSE;
    }

    pixelCount = (uint32)width * (uint32)height;
    scanPixelCount = (uint32)width * (uint32)scanHeight;
    visitedBytes = (pixelCount + 7U) / 8U;
    for (index = 0U; index < visitedBytes; ++index)
    {
        g_colorBlobVisited[index] = 0U;
    }

    for (index = 0U; index < scanPixelCount; ++index)
    {
        uint16 startX;
        uint16 startY;
        uint16 head;
        uint16 tail;
        uint32 area = 0U;
        uint32 sumX = 0U;
        uint32 sumY = 0U;
        uint16 xMin;
        uint16 yMin;
        uint16 xMax;
        uint16 yMax;
        uint16 boxWidth;
        uint16 boxHeight;
        uint32 boundingArea;
        uint32 whitePixels = 0U;
        uint32 blackPixels = 0U;
        uint16 cornerX[4] = {0U, 0U, 0U, 0U};
        uint16 cornerY[4] = {0U, 0U, 0U, 0U};
        uint16 minimumSum = 0xFFFFU;
        uint16 maximumSum = 0U;
        sint16 minimumDifference = 32767;
        sint16 maximumDifference = -32768;
        boolean cornersValid;

        if (color_blob_is_visited((uint16)index) ||
            !color_blob_card_is_black_or_white(image[index]))
        {
            continue;
        }

        startX = (uint16)(index % width);
        startY = (uint16)(index / width);
        head = 0U;
        tail = 1U;
        g_colorBlobQueue[0] =
            (uint16)(((uint16)startY << 8U) | startX);
        color_blob_mark_visited((uint16)index);
        xMin = startX;
        xMax = startX;
        yMin = startY;
        yMax = startY;

        while (head < tail)
        {
            uint16 packed = g_colorBlobQueue[head++];
            uint16 x = (uint16)(packed & 0x00FFU);
            uint16 currentY = (uint16)(packed >> 8U);
            uint16 current = (uint16)((uint32)currentY * width + x);
            uint16 neighbor;
            uint16 neighborPacked;

            ++area;
            sumX += x;
            sumY += currentY;
            if (x < xMin) xMin = x;
            if (x > xMax) xMax = x;
            if (currentY < yMin) yMin = currentY;
            if (currentY > yMax) yMax = currentY;

            if (color_blob_card_is_white(image[current]))
            {
                uint16 coordinateSum = (uint16)(x + currentY);
                sint16 coordinateDifference = (sint16)x -
                                               (sint16)currentY;

                ++whitePixels;
                if ((coordinateSum < minimumSum) ||
                    ((coordinateSum == minimumSum) &&
                     (coordinateDifference <
                      ((sint16)cornerX[0] - (sint16)cornerY[0]))))
                {
                    minimumSum = coordinateSum;
                    cornerX[0] = x;
                    cornerY[0] = currentY;
                }
                if ((coordinateDifference > maximumDifference) ||
                    ((coordinateDifference == maximumDifference) &&
                     (coordinateSum <
                      (uint16)(cornerX[1] + cornerY[1]))))
                {
                    maximumDifference = coordinateDifference;
                    cornerX[1] = x;
                    cornerY[1] = currentY;
                }
                if ((coordinateSum > maximumSum) ||
                    ((coordinateSum == maximumSum) &&
                     (coordinateDifference >
                      ((sint16)cornerX[2] - (sint16)cornerY[2]))))
                {
                    maximumSum = coordinateSum;
                    cornerX[2] = x;
                    cornerY[2] = currentY;
                }
                if ((coordinateDifference < minimumDifference) ||
                    ((coordinateDifference == minimumDifference) &&
                     (coordinateSum >
                      (uint16)(cornerX[3] + cornerY[3]))))
                {
                    minimumDifference = coordinateDifference;
                    cornerX[3] = x;
                    cornerY[3] = currentY;
                }
            }
            else
            {
                ++blackPixels;
            }

            if ((x > 0U) && !color_blob_is_visited((uint16)(current - 1U)) &&
                color_blob_card_is_black_or_white(image[current - 1U]))
            {
                neighbor = (uint16)(current - 1U);
                neighborPacked = (uint16)(((uint16)currentY << 8U) |
                                          (x - 1U));
                color_blob_mark_visited(neighbor);
                g_colorBlobQueue[tail++] = neighborPacked;
            }
            if ((x + 1U < width) &&
                !color_blob_is_visited((uint16)(current + 1U)) &&
                color_blob_card_is_black_or_white(image[current + 1U]))
            {
                neighbor = (uint16)(current + 1U);
                neighborPacked = (uint16)(((uint16)currentY << 8U) |
                                          (x + 1U));
                color_blob_mark_visited(neighbor);
                g_colorBlobQueue[tail++] = neighborPacked;
            }
            if ((currentY > 0U) &&
                !color_blob_is_visited((uint16)(current - width)) &&
                color_blob_card_is_black_or_white(image[current - width]))
            {
                neighbor = (uint16)(current - width);
                neighborPacked = (uint16)(((uint16)(currentY - 1U) << 8U) |
                                          x);
                color_blob_mark_visited(neighbor);
                g_colorBlobQueue[tail++] = neighborPacked;
            }
            if ((currentY + 1U < scanHeight) &&
                !color_blob_is_visited((uint16)(current + width)) &&
                color_blob_card_is_black_or_white(image[current + width]))
            {
                neighbor = (uint16)(current + width);
                neighborPacked = (uint16)(((uint16)(currentY + 1U) << 8U) |
                                          x);
                color_blob_mark_visited(neighbor);
                g_colorBlobQueue[tail++] = neighborPacked;
            }
            if ((x > 0U) && (currentY > 0U) &&
                !color_blob_is_visited(
                    (uint16)(current - width - 1U)) &&
                color_blob_card_is_black_or_white(
                    image[current - width - 1U]))
            {
                neighbor = (uint16)(current - width - 1U);
                neighborPacked = (uint16)(
                    ((uint16)(currentY - 1U) << 8U) | (x - 1U));
                color_blob_mark_visited(neighbor);
                g_colorBlobQueue[tail++] = neighborPacked;
            }
            if ((x + 1U < width) && (currentY > 0U) &&
                !color_blob_is_visited(
                    (uint16)(current - width + 1U)) &&
                color_blob_card_is_black_or_white(
                    image[current - width + 1U]))
            {
                neighbor = (uint16)(current - width + 1U);
                neighborPacked = (uint16)(
                    ((uint16)(currentY - 1U) << 8U) | (x + 1U));
                color_blob_mark_visited(neighbor);
                g_colorBlobQueue[tail++] = neighborPacked;
            }
            if ((x > 0U) && (currentY + 1U < scanHeight) &&
                !color_blob_is_visited(
                    (uint16)(current + width - 1U)) &&
                color_blob_card_is_black_or_white(
                    image[current + width - 1U]))
            {
                neighbor = (uint16)(current + width - 1U);
                neighborPacked = (uint16)(
                    ((uint16)(currentY + 1U) << 8U) | (x - 1U));
                color_blob_mark_visited(neighbor);
                g_colorBlobQueue[tail++] = neighborPacked;
            }
            if ((x + 1U < width) && (currentY + 1U < scanHeight) &&
                !color_blob_is_visited(
                    (uint16)(current + width + 1U)) &&
                color_blob_card_is_black_or_white(
                    image[current + width + 1U]))
            {
                neighbor = (uint16)(current + width + 1U);
                neighborPacked = (uint16)(
                    ((uint16)(currentY + 1U) << 8U) | (x + 1U));
                color_blob_mark_visited(neighbor);
                g_colorBlobQueue[tail++] = neighborPacked;
            }
        }

        boxWidth = (uint16)(xMax - xMin + 1U);
        boxHeight = (uint16)(yMax - yMin + 1U);
        boundingArea = (uint32)boxWidth * boxHeight;
        if ((area < COLOR_BLOB_CARD_MIN_UNION_PIXELS) ||
            (whitePixels < COLOR_BLOB_CARD_MIN_WHITE_PIXELS) ||
            (blackPixels < COLOR_BLOB_CARD_MIN_BLACK_PIXELS) ||
            (boxWidth < COLOR_BLOB_CARD_MIN_SIDE) ||
            (boxHeight < COLOR_BLOB_CARD_MIN_SIDE) ||
            ((uint32)boxWidth * 100U /
             boxHeight < COLOR_BLOB_CARD_MIN_ASPECT_PC) ||
            ((uint32)boxWidth * 100U /
             boxHeight > COLOR_BLOB_CARD_MAX_ASPECT_PC) ||
            ((area * 100U) / boundingArea <
             COLOR_BLOB_CARD_MIN_UNION_FILL_PC))
        {
            continue;
        }

        if (((blackPixels * 100U) / boundingArea) >
            COLOR_BLOB_CARD_MAX_BLACK_FILL_PC)
        {
            continue;
        }

        /* A valid card must contain a substantial white surface. */
        if (((whitePixels * 100U) / boundingArea) <
            COLOR_BLOB_CARD_MIN_WHITE_FILL_PC)
        {
            continue;
        }

        cornersValid =
            (cornerX[0] != cornerX[1] || cornerY[0] != cornerY[1]) &&
            (cornerX[1] != cornerX[2] || cornerY[1] != cornerY[2]) &&
            (cornerX[2] != cornerX[3] || cornerY[2] != cornerY[3]) &&
            (cornerX[3] != cornerX[0] || cornerY[3] != cornerY[0]);

        if (cornersValid != FALSE)
        {
            uint32 minimumEdgeSquared = 0xFFFFFFFFU;
            uint32 maximumEdgeSquared = 0U;
            sint32 twiceArea = 0;
            uint8 corner;

            /* Reject a degenerate extreme-point quadrilateral before the
             * perspective warp can stretch a short edge into a line. */
            for (corner = 0U; corner < 4U; ++corner)
            {
                uint8 next = (uint8)((corner + 1U) % 4U);
                sint32 dx = (sint32)cornerX[next] - cornerX[corner];
                sint32 dy = (sint32)cornerY[next] - cornerY[corner];
                uint32 edgeSquared = (uint32)(dx * dx + dy * dy);
                sint32 cross = dx *
                    ((sint32)cornerY[(uint8)((next + 1U) % 4U)] -
                     cornerY[next]) -
                    dy *
                    ((sint32)cornerX[(uint8)((next + 1U) % 4U)] -
                     cornerX[next]);

                if (edgeSquared < minimumEdgeSquared)
                {
                    minimumEdgeSquared = edgeSquared;
                }
                if (edgeSquared > maximumEdgeSquared)
                {
                    maximumEdgeSquared = edgeSquared;
                }
                twiceArea += (sint32)cornerX[corner] * cornerY[next] -
                             (sint32)cornerX[next] * cornerY[corner];

                if (cross <= 0)
                {
                    cornersValid = FALSE;
                }
            }

            if (twiceArea < 0)
            {
                twiceArea = -twiceArea;
            }
            if ((minimumEdgeSquared <
                 (uint32)COLOR_BLOB_CARD_MIN_QUAD_EDGE *
                 COLOR_BLOB_CARD_MIN_QUAD_EDGE) ||
                 /* Match the dataset script's max/min edge ratio of 2.5. */
                 ((maximumEdgeSquared * 4U) >
                  (minimumEdgeSquared * 25U)) ||
                ((uint32)twiceArea <
                 (2U * COLOR_BLOB_CARD_MIN_QUAD_AREA)))
            {
                cornersValid = FALSE;
            }
        }

        if (cornersValid == FALSE)
        {
            continue;
        }

        {
            uint16 candidateCenterX = (uint16)(sumX / area);
            uint16 candidateCenterY = (uint16)(sumY / area);
            uint16 imageCenterX = (uint16)(width / 2U);
            uint16 imageBottomY = (uint16)(scanHeight - 1U);
            uint16 candidateDeltaX =
                candidateCenterX >= imageCenterX ?
                (uint16)(candidateCenterX - imageCenterX) :
                (uint16)(imageCenterX - candidateCenterX);
            uint16 candidateDeltaY =
                (uint16)(imageBottomY - candidateCenterY);
            uint32 candidateBottomCenterDistanceSquared =
                (uint32)candidateDeltaX * candidateDeltaX +
                (uint32)candidateDeltaY * candidateDeltaY;
            uint32 selectedBottomCenterDistanceSquared = 0xFFFFFFFFU;

            if (found != FALSE)
            {
                uint16 selectedDeltaX = card->centerX >= imageCenterX ?
                    (uint16)(card->centerX - imageCenterX) :
                    (uint16)(imageCenterX - card->centerX);
                uint16 selectedDeltaY =
                    (uint16)(imageBottomY - card->centerY);

                selectedBottomCenterDistanceSquared =
                    (uint32)selectedDeltaX * selectedDeltaX +
                    (uint32)selectedDeltaY * selectedDeltaY;
            }

            /* Match the dataset tie-break order after bottom-center distance. */
            {
                boolean replace = (found == FALSE) ||
                    (candidateBottomCenterDistanceSquared <
                     selectedBottomCenterDistanceSquared);

                if ((found != FALSE) &&
                    (candidateBottomCenterDistanceSquared ==
                     selectedBottomCenterDistanceSquared))
                {
                    uint32 candidateBoxArea = boundingArea;
                    uint32 selectedBoxArea = card->boundingArea;

                    replace = (yMax > card->yMax) ||
                              ((yMax == card->yMax) &&
                               ((candidateBoxArea > selectedBoxArea) ||
                                ((candidateBoxArea == selectedBoxArea) &&
                                 (blackPixels > card->blackPixels))));
                }

                if (replace)
                {
                    found = TRUE;
                    card->valid = TRUE;
                    card->xMin = xMin;
                    card->yMin = yMin;
                    card->xMax = xMax;
                    card->yMax = yMax;
                    card->centerX = candidateCenterX;
                    card->centerY = candidateCenterY;
                    card->whitePixels = whitePixels;
                    card->blackPixels = blackPixels;
                    card->boundingArea = boundingArea;
                    card->cornersValid = cornersValid;
                    for (uint8 corner = 0U; corner < 4U; ++corner)
                    {
                        card->cornerX[corner] = cornerX[corner];
                        card->cornerY[corner] = cornerY[corner];
                    }
                }
            }
        }
    }

    return found;
}

uint8 color_blob_detect(const uint16 *image,
                        uint16 width,
                        uint16 height,
                        const ColorBlobThreshold *threshold,
                        ColorBlobResult *blobs,
                        uint8 maxResults)
{
    uint32 index;
    uint32 pixelCount;
    uint8 resultCount = 0U;
    const uint8 *matchLut;

    if ((image == NULL_PTR) || (threshold == NULL_PTR) ||
        (blobs == NULL_PTR) || (maxResults == 0U) ||
        (width == 0U) || (height == 0U) ||
        (width > COLOR_BLOB_MAX_WIDTH) || (height > COLOR_BLOB_MAX_HEIGHT))
    {
        return 0U;
    }

    matchLut = color_blob_prepare_lut(threshold);

    for (index = 0U; index < maxResults; ++index)
    {
        blobs[index].valid = FALSE;
        blobs[index].area = 0U;
    }
    pixelCount = (uint32)width * (uint32)height;
    for (index = 0U; index < ((pixelCount + 7U) / 8U); ++index)
    {
        g_colorBlobVisited[index] = 0U;
        g_colorBlobMatch[index] = 0U;
    }
    for (index = 0U; index < pixelCount; ++index)
    {
        if (color_blob_lut_matches(matchLut, image[index]))
        {
            color_blob_mark_match((uint16)index);
        }
    }

    for (index = 0U; index < pixelCount; ++index)
    {
        uint16 startX;
        uint16 startY;
        uint16 head;
        uint16 tail;
        uint32 area = 0U;
        uint32 sumX = 0U;
        uint32 sumY = 0U;
        uint16 xMin;
        uint16 yMin;
        uint16 xMax;
        uint16 yMax;

        if (color_blob_is_visited((uint16)index) ||
            !color_blob_is_match((uint16)index))
        {
            continue;
        }

        startX = (uint16)(index % width);
        startY = (uint16)(index / width);
        head = 0U;
        tail = 1U;
        /* Store x/y in one 16-bit queue entry.  The image width is limited to
         * 160, so the low byte is x and the high byte is y; this avoids a
         * division and modulo operation for every visited pixel. */
        g_colorBlobQueue[0] = (uint16)(((uint16)startY << 8U) | startX);
        color_blob_mark_visited((uint16)index);
        xMin = startX;
        xMax = startX;
        yMin = startY;
        yMax = startY;

        while (head < tail)
        {
            uint16 packed = g_colorBlobQueue[head++];
            uint16 x = (uint16)(packed & 0x00FFU);
            uint16 y = (uint16)(packed >> 8U);
            uint16 current = (uint16)((uint32)y * width + x);
            uint16 neighbor;
            uint16 neighborPacked;

            ++area;
            sumX += x;
            sumY += y;
            if (x < xMin) xMin = x;
            if (x > xMax) xMax = x;
            if (y < yMin) yMin = y;
            if (y > yMax) yMax = y;

            if (x > 0U)
            {
                neighbor = (uint16)(current - 1U);
                neighborPacked = (uint16)(((uint16)y << 8U) | (x - 1U));
                if (!color_blob_is_visited(neighbor) &&
                    color_blob_is_match(neighbor))
                {
                    color_blob_mark_visited(neighbor);
                    g_colorBlobQueue[tail++] = neighborPacked;
                }
            }
            if (x + 1U < width)
            {
                neighbor = (uint16)(current + 1U);
                neighborPacked = (uint16)(((uint16)y << 8U) | (x + 1U));
                if (!color_blob_is_visited(neighbor) &&
                    color_blob_is_match(neighbor))
                {
                    color_blob_mark_visited(neighbor);
                    g_colorBlobQueue[tail++] = neighborPacked;
                }
            }
            if (y > 0U)
            {
                neighbor = (uint16)(current - width);
                neighborPacked = (uint16)(((uint16)(y - 1U) << 8U) | x);
                if (!color_blob_is_visited(neighbor) &&
                    color_blob_is_match(neighbor))
                {
                    color_blob_mark_visited(neighbor);
                    g_colorBlobQueue[tail++] = neighborPacked;
                }
            }
            if (y + 1U < height)
            {
                neighbor = (uint16)(current + width);
                neighborPacked = (uint16)(((uint16)(y + 1U) << 8U) | x);
                if (!color_blob_is_visited(neighbor) &&
                    color_blob_is_match(neighbor))
                {
                    color_blob_mark_visited(neighbor);
                    g_colorBlobQueue[tail++] = neighborPacked;
                }
            }
        }

        if ((area >= threshold->minArea) &&
            ((threshold->maxArea == 0U) || (area <= threshold->maxArea)))
        {
            uint8 slot = resultCount;
            uint8 i;

            if (resultCount < maxResults)
            {
                ++resultCount;
            }
            else
            {
                slot = 0U;
                for (i = 1U; i < maxResults; ++i)
                {
                    if (blobs[i].area < blobs[slot].area)
                    {
                        slot = i;
                    }
                }
                if (area <= blobs[slot].area)
                {
                    continue;
                }
            }

            blobs[slot].valid = TRUE;
            blobs[slot].xMin = xMin;
            blobs[slot].yMin = yMin;
            blobs[slot].xMax = xMax;
            blobs[slot].yMax = yMax;
            blobs[slot].centerX = (uint16)(sumX / area);
            blobs[slot].centerY = (uint16)(sumY / area);
            blobs[slot].area = area;
        }
    }

    return resultCount;
}
