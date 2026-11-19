#ifndef COLOR_BLOB_H
#define COLOR_BLOB_H

#include "Ifx_Types.h"

#define COLOR_BLOB_MAX_RESULTS (8U)

typedef struct
{
    uint8 hueMin;
    uint8 hueMax;
    uint8 saturationMin;
    uint8 saturationMax;
    uint8 luminanceMin;
    uint8 luminanceMax;
    uint16 minArea;
    uint16 maxArea;
} ColorBlobThreshold;

typedef struct
{
    boolean valid;
    uint16 xMin;
    uint16 yMin;
    uint16 xMax;
    uint16 yMax;
    uint16 centerX;
    uint16 centerY;
    uint32 area;
} ColorBlobResult;

typedef struct
{
    boolean valid;
    uint16 xMin;
    uint16 yMin;
    uint16 xMax;
    uint16 yMax;
    uint16 centerX;
    uint16 centerY;
    uint32 whitePixels;
    uint32 blackPixels;
    uint32 boundingArea;
    boolean cornersValid;
    uint16 cornerX[4]; /* top-left, top-right, bottom-right, bottom-left */
    uint16 cornerY[4];
} ColorBlobCard;

boolean color_blob_pixel_matches(uint16 rawPixel,
                                 const ColorBlobThreshold *threshold);

/* Build the RGB565 classification cache before the capture loop. Calling
 * this during startup avoids a one-frame stall when a threshold is first
 * used. */
void color_blob_prepare(const ColorBlobThreshold *threshold);

/* Find the largest near-neutral bright region that contains a meaningful
 * amount of dark content. This is a geometry-only card detector; it does not
 * classify the symbol printed on the card. */
boolean color_blob_find_largest_bw_card(const uint16 *image,
                                        uint16 width,
                                        uint16 height,
                                        ColorBlobCard *card);

/* Build the same fused black/white threshold used by the card detector.
 * The output is packed MSB-first, one bit per source pixel. */
boolean color_blob_build_bw_mask(const uint16 *image,
                                 uint16 width,
                                 uint16 height,
                                 uint8 *mask,
                                 uint16 maskStrideBytes);

boolean color_blob_card_pixel_is_bw(uint16 rawPixel);

uint8 color_blob_pixel_luminance(uint16 rawPixel);

uint8 color_blob_detect(const uint16 *image,
                        uint16 width,
                        uint16 height,
                        const ColorBlobThreshold *threshold,
                        ColorBlobResult *results,
                        uint8 maxResults);

#endif
