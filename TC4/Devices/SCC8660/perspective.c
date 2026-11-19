#include "perspective.h"

#define PERSPECTIVE_DENOMINATOR_EPSILON (0.000001F)
#define PERSPECTIVE_INVALID_SOURCE_INDEX (0xFFFFU)

static const float32 g_perspectiveMatrix[3][3] =
{
    {0.972667F, -0.519194F, 22.897099F},
    {0.000000F,  0.399527F, -0.921185F},
    {0.000000F, -0.006435F,  1.014837F}
};

static uint16 g_perspectiveMap[PERSPECTIVE_HEIGHT][PERSPECTIVE_WIDTH];
static const uint16 g_perspectiveBlack = 0x0000U;
static const uint16 *g_perspectiveSource = NULL_PTR;
static uint16 g_perspectiveSourceWidth = 0U;
static uint16 g_perspectiveSourceHeight = 0U;
static float32 g_perspectiveInverse[3][3];
static boolean g_perspectiveInverseValid = FALSE;

IFX_ALIGN(64) uint16 perspective_image[PERSPECTIVE_HEIGHT][PERSPECTIVE_WIDTH];

boolean perspective_init(const uint16 *source, uint16 sourceWidth, uint16 sourceHeight)
{
    uint32 y;
    uint32 x;

    if ((source == NULL_PTR) || (sourceWidth == 0U) || (sourceHeight == 0U))
    {
        return FALSE;
    }
    g_perspectiveSourceWidth = sourceWidth;
    g_perspectiveSourceHeight = sourceHeight;
    g_perspectiveSource = source;

    {
        float32 a = g_perspectiveMatrix[0][0];
        float32 b = g_perspectiveMatrix[0][1];
        float32 c = g_perspectiveMatrix[0][2];
        float32 d = g_perspectiveMatrix[1][0];
        float32 e = g_perspectiveMatrix[1][1];
        float32 f = g_perspectiveMatrix[1][2];
        float32 g = g_perspectiveMatrix[2][0];
        float32 h = g_perspectiveMatrix[2][1];
        float32 i = g_perspectiveMatrix[2][2];
        float32 determinant = a * (e * i - f * h) -
                              b * (d * i - f * g) +
                              c * (d * h - e * g);

        if ((determinant > -PERSPECTIVE_DENOMINATOR_EPSILON) &&
            (determinant < PERSPECTIVE_DENOMINATOR_EPSILON))
        {
            g_perspectiveInverseValid = FALSE;
            return FALSE;
        }

        g_perspectiveInverse[0][0] = (e * i - f * h) / determinant;
        g_perspectiveInverse[0][1] = (c * h - b * i) / determinant;
        g_perspectiveInverse[0][2] = (b * f - c * e) / determinant;
        g_perspectiveInverse[1][0] = (f * g - d * i) / determinant;
        g_perspectiveInverse[1][1] = (a * i - c * g) / determinant;
        g_perspectiveInverse[1][2] = (c * d - a * f) / determinant;
        g_perspectiveInverse[2][0] = (d * h - e * g) / determinant;
        g_perspectiveInverse[2][1] = (b * g - a * h) / determinant;
        g_perspectiveInverse[2][2] = (a * e - b * d) / determinant;
        g_perspectiveInverseValid = TRUE;
    }

    for (y = 0U; y < PERSPECTIVE_HEIGHT; ++y)
    {
        for (x = 0U; x < PERSPECTIVE_WIDTH; ++x)
        {
            float32 denominator = g_perspectiveMatrix[2][0] * (float32)x +
                                  g_perspectiveMatrix[2][1] * (float32)y +
                                  g_perspectiveMatrix[2][2];

            if ((denominator > -PERSPECTIVE_DENOMINATOR_EPSILON) &&
                (denominator < PERSPECTIVE_DENOMINATOR_EPSILON))
            {
                g_perspectiveMap[y][x] = PERSPECTIVE_INVALID_SOURCE_INDEX;
            }
            else
            {
                float32 sourceX = (g_perspectiveMatrix[0][0] * (float32)x +
                                   g_perspectiveMatrix[0][1] * (float32)y +
                                   g_perspectiveMatrix[0][2]) / denominator;
                float32 sourceY = (g_perspectiveMatrix[1][0] * (float32)x +
                                   g_perspectiveMatrix[1][1] * (float32)y +
                                   g_perspectiveMatrix[1][2]) / denominator;

                if ((sourceX >= 0.0F) && (sourceX < (float32)sourceWidth) &&
                    (sourceY >= 0.0F) && (sourceY < (float32)sourceHeight))
                {
                    uint32 sourceColumn = (uint32)sourceX;
                    uint32 sourceRow = (uint32)sourceY;
                    g_perspectiveMap[y][x] = (uint16)(
                        sourceRow * (uint32)sourceWidth + sourceColumn);
                }
                else
                {
                    g_perspectiveMap[y][x] = PERSPECTIVE_INVALID_SOURCE_INDEX;
                }
            }
        }
    }

    return TRUE;
}

void perspective_render(void)
{
    uint32 y;
    uint32 x;
    const uint16 *source = g_perspectiveSource;

    for (y = 0U; y < PERSPECTIVE_HEIGHT; ++y)
    {
        const uint16 *mapRow = &g_perspectiveMap[y][0];
        uint16 *destinationRow = &perspective_image[y][0];

        for (x = 0U; x < PERSPECTIVE_WIDTH; ++x)
        {
            uint16 sourceIndex = mapRow[x];
            destinationRow[x] = (sourceIndex ==
                                 PERSPECTIVE_INVALID_SOURCE_INDEX) ||
                                (source == NULL_PTR) ?
                g_perspectiveBlack : source[sourceIndex];
        }
    }
}

void perspective_set_source(const uint16 *source)
{
    g_perspectiveSource = source;
}

boolean perspective_map_source_point(uint16 sourceX, uint16 sourceY,
                                     uint16 *perspectiveX,
                                     uint16 *perspectiveY)
{
    float32 denominator;
    float32 x;
    float32 y;
    sint32 roundedX;
    sint32 roundedY;

    if ((sourceX >= g_perspectiveSourceWidth) ||
        (sourceY >= g_perspectiveSourceHeight) ||
        (perspectiveX == NULL_PTR) || (perspectiveY == NULL_PTR))
    {
        return FALSE;
    }
    if (g_perspectiveInverseValid == FALSE)
    {
        return FALSE;
    }

    denominator = g_perspectiveInverse[2][0] * (float32)sourceX +
                  g_perspectiveInverse[2][1] * (float32)sourceY +
                  g_perspectiveInverse[2][2];
    if ((denominator > -PERSPECTIVE_DENOMINATOR_EPSILON) &&
        (denominator < PERSPECTIVE_DENOMINATOR_EPSILON))
    {
        return FALSE;
    }
    x = (g_perspectiveInverse[0][0] * (float32)sourceX +
         g_perspectiveInverse[0][1] * (float32)sourceY +
         g_perspectiveInverse[0][2]) / denominator;
    y = (g_perspectiveInverse[1][0] * (float32)sourceX +
         g_perspectiveInverse[1][1] * (float32)sourceY +
         g_perspectiveInverse[1][2]) / denominator;
    roundedX = (sint32)(x + ((x >= 0.0F) ? 0.5F : -0.5F));
    roundedY = (sint32)(y + ((y >= 0.0F) ? 0.5F : -0.5F));
    if ((roundedX < 0) || (roundedX >= (sint32)PERSPECTIVE_WIDTH) ||
        (roundedY < 0) || (roundedY >= (sint32)PERSPECTIVE_HEIGHT))
    {
        return FALSE;
    }
    *perspectiveX = (uint16)roundedX;
    *perspectiveY = (uint16)roundedY;
    return TRUE;
}
