#include "card_matcher.h"

#define CARD_MATCHER_TEMPLATE_COUNT      (6U)
#define CARD_MATCHER_MAX_DISTANCE        (430U)
#define CARD_MATCHER_MIN_MARGIN          (14U)
#define CARD_MATCHER_MIN_BLACK_PIXELS    (80U)
#define CARD_MATCHER_MAX_BLACK_PIXELS    (700U)
#define CARD_MATCHER_PARKING_INDEX       (5U)
#define CARD_MATCHER_PARKING_HOLE_MIN    (12U)
#define CARD_MATCHER_PARKING_MAX_DISTANCE (520U)

/* The reference drawings are normalized to 32x32. White pixels are one bits.
 * The camera preview uses the same MSB-first convention. */
static const uint32 g_cardMatcherTemplates[CARD_MATCHER_TEMPLATE_COUNT]
                                           [CARD_MATCHER_SIZE] =
{
    {
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0xFFFFFFFFU, 0xFFFE7FFFU, 0xFFFC3FFFU, 0xFFF81FFFU,
        0xFFF00FFFU, 0xFFE007FFU, 0xFFC003FFU, 0xFF8001FFU,
        0xFF0000FFU, 0xFE00007FU, 0xFC00003FU, 0xF800001FU,
        0xF000000FU, 0xFFF007FFU, 0xFFF007FFU, 0xFFF007FFU,
        0xFFF007FFU, 0xFFF007FFU, 0xFFF007FFU, 0xFFF007FFU,
        0xFFF007FFU, 0xFFF007FFU, 0xFFF007FFU, 0xFFF00FFFU
    },
    {
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFEFFFFFU, 0xFFCFFFFFU,
        0xFF8FFFFFU, 0xFF0FFFFFU, 0xFE0003FFU, 0xFC0001FFU,
        0xF80001FFU, 0xFC0001FFU, 0xFE0001FFU, 0xFF0FC1FFU,
        0xFF8FC1FFU, 0xFFCFC1FFU, 0xFFEFC1FFU, 0xFFFFC1FFU,
        0xFFFFC1FFU, 0xFFFFC1FFU, 0xFFFFC1FFU, 0xFFFFC1FFU,
        0xFFFFC1FFU, 0xFFFFE1FFU, 0xFFFFF3FFU, 0xFFFFFFFFU,
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU
    },
    {
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFEFFFU,
        0xFFFFE7FFU, 0xFFFFE3FFU, 0xFFFFE1FFU, 0xFF8000FFU,
        0xFF00007FU, 0xFF00003FU, 0xFF00007FU, 0xFF0000FFU,
        0xFF07E1FFU, 0xFF07E3FFU, 0xFF07E7FFU, 0xFF07EFFFU,
        0xFF07FFFFU, 0xFF07FFFFU, 0xFF07FFFFU, 0xFF07FFFFU,
        0xFF07FFFFU, 0xFF07FFFFU, 0xFF0FFFFFU, 0xFFDFFFFFU,
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU
    },
    {
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0xC1FFFFFFU, 0xC00FFFFFU, 0xE001FFFFU, 0xE003FFFFU,
        0xE003FFFFU, 0xE007FF9FU, 0xF007FE0FU, 0xF003FC0FU,
        0xF001F83FU, 0xF001F07FU, 0xF8C0F0FFU, 0xF9E060FFU,
        0xFBF061FFU, 0xFFF003FFU, 0xFFF803FFU, 0xFFF807FFU,
        0xFFFC07FFU, 0xFFFC0FFFU, 0xFFFC0FFFU, 0xFFFE0FFFU,
        0xFFFE0FFFU, 0xFFFE0FFFU, 0xFFFE0FFFU, 0xFFFE0FFFU,
        0xFFFE0FFFU, 0xFFFE0FFFU, 0xFFFE0FFFU, 0xFFFE0FFFU
    },
    {
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0xFFFFFFC1U, 0xFFFFF803U, 0xFFFFC003U, 0xFFFFC003U,
        0xFFFFE003U, 0xFCFFF003U, 0xF83FF007U, 0xF81FE007U,
        0xFE0FC007U, 0xFF07C007U, 0xFF87818FU, 0xFF8303CFU,
        0xFFC107FFU, 0xFFE007FFU, 0xFFE00FFFU, 0xFFF00FFFU,
        0xFFF01FFFU, 0xFFF81FFFU, 0xFFF83FFFU, 0xFFF83FFFU,
        0xFFF83FFFU, 0xFFF83FFFU, 0xFFF83FFFU, 0xFFF83FFFU,
        0xFFF83FFFU, 0xFFF83FFFU, 0xFFF83FFFU, 0xFFF83FFFU
    },
    {
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0xFF8003FFU, 0xFF8000FFU, 0xFF8000FFU, 0xFF87C07FU,
        0xFF87F07FU, 0xFF87F87FU, 0xFF87F83FU, 0xFF87F83FU,
        0xFF87F83FU, 0xFF87F87FU, 0xFF87F07FU, 0xFF87E07FU,
        0xFF80007FU, 0xFF8000FFU, 0xFF8001FFU, 0xFF8007FFU,
        0xFF87FFFFU, 0xFF87FFFFU, 0xFF87FFFFU, 0xFF87FFFFU,
        0xFF87FFFFU, 0xFF87FFFFU, 0xFF87FFFFU, 0xFF87FFFFU,
        0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU
    }
};

static uint8 card_matcher_popcount32(uint32 value)
{
    uint8 count = 0U;

    while (value != 0U)
    {
        value &= value - 1U;
        ++count;
    }
    return count;
}

static boolean card_matcher_mask_get(const uint8 *mask,
                                     uint16 stride,
                                     uint16 x,
                                     uint16 y)
{
    uint32 bitIndex = (uint32)y * stride * 8U + x;
    return (mask[bitIndex >> 3U] &
            (uint8)(1U << (7U - (bitIndex & 7U)))) != 0U;
}

static uint32 card_matcher_make_input_row(const uint8 *mask,
                                          uint16 width,
                                          uint16 height,
                                          uint16 outputY)
{
    uint16 stride = (uint16)((width + 7U) / 8U);
    uint32 row = 0U;
    uint16 outputX;

    for (outputX = 0U; outputX < CARD_MATCHER_SIZE; ++outputX)
    {
        uint16 sourceX0 = (uint16)(((uint32)outputX * width) /
                                   CARD_MATCHER_SIZE);
        uint16 sourceX1 = (uint16)(((uint32)(outputX + 1U) * width) /
                                   CARD_MATCHER_SIZE);
        uint16 sourceY0 = (uint16)(((uint32)outputY * height) /
                                   CARD_MATCHER_SIZE);
        uint16 sourceY1 = (uint16)(((uint32)(outputY + 1U) * height) /
                                   CARD_MATCHER_SIZE);
        uint16 sourceX;
        uint16 sourceY;
        uint16 whiteCount = 0U;
        uint16 sampleCount = 0U;

        if (sourceX1 <= sourceX0) sourceX1 = (uint16)(sourceX0 + 1U);
        if (sourceY1 <= sourceY0) sourceY1 = (uint16)(sourceY0 + 1U);
        if (sourceX1 > width) sourceX1 = width;
        if (sourceY1 > height) sourceY1 = height;

        for (sourceY = sourceY0; sourceY < sourceY1; ++sourceY)
        {
            for (sourceX = sourceX0; sourceX < sourceX1; ++sourceX)
            {
                if (card_matcher_mask_get(mask, stride, sourceX, sourceY))
                {
                    ++whiteCount;
                }
                ++sampleCount;
            }
        }
        if ((whiteCount * 2U) >= sampleCount)
        {
            row |= (uint32)1U << (31U - outputX);
        }
    }
    return row;
}

static uint32 card_matcher_reverse_bits(uint32 value)
{
    value = ((value & 0x55555555U) << 1U) |
            ((value >> 1U) & 0x55555555U);
    value = ((value & 0x33333333U) << 2U) |
            ((value >> 2U) & 0x33333333U);
    value = ((value & 0x0F0F0F0FU) << 4U) |
            ((value >> 4U) & 0x0F0F0F0FU);
    value = (value << 24U) | ((value & 0x0000FF00U) << 8U) |
            ((value >> 8U) & 0x0000FF00U) | (value >> 24U);
    return value;
}

static uint16 card_matcher_distance(const uint32 input[CARD_MATCHER_SIZE],
                                    uint8 templateIndex,
                                    boolean rotated180)
{
    uint16 distance = 0U;
    uint8 row;

    for (row = 0U; row < CARD_MATCHER_SIZE; ++row)
    {
        uint32 reference;
        if (rotated180 != FALSE)
        {
            reference = card_matcher_reverse_bits(
                g_cardMatcherTemplates[templateIndex]
                    [CARD_MATCHER_SIZE - 1U - row]);
        }
        else
        {
            reference = g_cardMatcherTemplates[templateIndex][row];
        }
        distance = (uint16)(distance +
                            card_matcher_popcount32(input[row] ^ reference));
    }
    return distance;
}

static uint16 card_matcher_enclosed_white_pixels(
    const uint32 input[CARD_MATCHER_SIZE])
{
    /* Flood-fill white pixels connected to the ROI border.  The parking
     * symbol's counter is the only reference feature left enclosed. */
    uint32 exterior[CARD_MATCHER_SIZE];
    boolean changed;
    uint8 iteration = 0U;
    uint8 row;
    uint16 enclosed = 0U;

    exterior[0] = input[0];
    exterior[CARD_MATCHER_SIZE - 1U] = input[CARD_MATCHER_SIZE - 1U];
    for (row = 1U; row + 1U < CARD_MATCHER_SIZE; ++row)
    {
        exterior[row] = input[row] & 0x80000001U;
    }

    do
    {
        changed = FALSE;
        for (row = 0U; row < CARD_MATCHER_SIZE; ++row)
        {
            uint32 connected = exterior[row] |
                               (exterior[row] << 1U) |
                               (exterior[row] >> 1U);
            uint32 expanded;

            if (row > 0U)
            {
                connected |= exterior[row - 1U];
            }
            if (row + 1U < CARD_MATCHER_SIZE)
            {
                connected |= exterior[row + 1U];
            }
            expanded = connected & input[row];
            if (expanded != exterior[row])
            {
                exterior[row] = expanded;
                changed = TRUE;
            }
        }
        ++iteration;
    }
    while ((changed != FALSE) &&
           (iteration < (CARD_MATCHER_SIZE * 2U)));

    for (row = 0U; row < CARD_MATCHER_SIZE; ++row)
    {
        enclosed = (uint16)(enclosed +
            card_matcher_popcount32(input[row] & ~exterior[row]));
    }
    return enclosed;
}

const char *card_matcher_class_name(CardMatchClass type)
{
    switch (type)
    {
        case CardMatchClass_goStraight: return "STRAIGHT";
        case CardMatchClass_turnLeft:   return "LEFT";
        case CardMatchClass_turnRight:  return "RIGHT";
        case CardMatchClass_keepLeft:   return "KEEP LEFT";
        case CardMatchClass_keepRight:  return "KEEP RIGHT";
        case CardMatchClass_parking:    return "PARK";
        default:                        return "NONE";
    }
}

boolean card_matcher_match(const uint8 *mask,
                           uint16 width,
                           uint16 height,
                           CardMatchResult *result)
{
    uint32 input[CARD_MATCHER_SIZE];
    uint16 bestDistance = 0xFFFFU;
    uint16 secondDistance = 0xFFFFU;
    CardMatchClass bestType = CardMatchClass_none;
    boolean bestRotated = FALSE;
    uint16 classDistance[CARD_MATCHER_TEMPLATE_COUNT];
    boolean classRotated[CARD_MATCHER_TEMPLATE_COUNT];
    uint16 blackPixels = 0U;
    uint16 enclosedWhitePixels;
    uint8 row;
    uint8 templateIndex;

    if (result != NULL_PTR)
    {
        result->valid = FALSE;
        result->type = CardMatchClass_none;
        result->distance = 0xFFFFU;
        result->secondDistance = 0xFFFFU;
        result->confidence = 0U;
        result->rotated180 = FALSE;
    }
    if ((mask == NULL_PTR) || (result == NULL_PTR) ||
        (width == 0U) || (height == 0U))
    {
        return FALSE;
    }

    for (row = 0U; row < CARD_MATCHER_SIZE; ++row)
    {
        input[row] = card_matcher_make_input_row(mask, width, height, row);
        blackPixels = (uint16)(blackPixels +
            CARD_MATCHER_SIZE - card_matcher_popcount32(input[row]));
    }
    if ((blackPixels < CARD_MATCHER_MIN_BLACK_PIXELS) ||
        (blackPixels > CARD_MATCHER_MAX_BLACK_PIXELS))
    {
        return FALSE;
    }
    enclosedWhitePixels = card_matcher_enclosed_white_pixels(input);

    for (templateIndex = 0U;
         templateIndex < CARD_MATCHER_TEMPLATE_COUNT;
         ++templateIndex)
    {
        boolean tryRotation = (templateIndex == 1U) ||
                              (templateIndex == 2U);
        uint16 normalDistance = card_matcher_distance(input, templateIndex,
                                                      FALSE);

        classDistance[templateIndex] = normalDistance;
        classRotated[templateIndex] = FALSE;
        if (tryRotation != FALSE)
        {
            uint16 rotatedDistance = card_matcher_distance(input,
                                                            templateIndex,
                                                            TRUE);
            if (rotatedDistance < classDistance[templateIndex])
            {
                classDistance[templateIndex] = rotatedDistance;
                classRotated[templateIndex] = TRUE;
            }
        }
    }

    if (enclosedWhitePixels >= CARD_MATCHER_PARKING_HOLE_MIN)
    {
        bestDistance = classDistance[CARD_MATCHER_PARKING_INDEX];
        bestType = CardMatchClass_parking;
        bestRotated = FALSE;
        for (templateIndex = 0U;
             templateIndex < CARD_MATCHER_TEMPLATE_COUNT;
             ++templateIndex)
        {
            if ((templateIndex != CARD_MATCHER_PARKING_INDEX) &&
                (classDistance[templateIndex] < secondDistance))
            {
                secondDistance = classDistance[templateIndex];
            }
        }
    }
    else
    {
        for (templateIndex = 0U;
             templateIndex < CARD_MATCHER_TEMPLATE_COUNT;
             ++templateIndex)
        {
            if (classDistance[templateIndex] < bestDistance)
            {
                secondDistance = bestDistance;
                bestDistance = classDistance[templateIndex];
                bestType = (CardMatchClass)(templateIndex + 1U);
                bestRotated = classRotated[templateIndex];
            }
            else if (classDistance[templateIndex] < secondDistance)
            {
                secondDistance = classDistance[templateIndex];
            }
        }
    }

    result->distance = bestDistance;
    result->secondDistance = secondDistance;
    result->type = bestType;
    result->rotated180 = bestRotated;
    if (bestDistance < 1024U)
    {
        result->confidence = (uint8)(100U -
            ((uint32)bestDistance * 100U) / 1024U);
    }
    else
    {
        result->confidence = 0U;
    }
    if (enclosedWhitePixels >= CARD_MATCHER_PARKING_HOLE_MIN)
    {
        result->valid = bestDistance <= CARD_MATCHER_PARKING_MAX_DISTANCE;
    }
    else
    {
        result->valid = (bestDistance <= CARD_MATCHER_MAX_DISTANCE) &&
                        ((secondDistance == 0xFFFFU) ||
                         ((secondDistance - bestDistance) >=
                          CARD_MATCHER_MIN_MARGIN));
    }
    if (result->valid == FALSE)
    {
        result->type = CardMatchClass_none;
        result->rotated180 = FALSE;
    }
    return result->valid;
}
