#include "lane_follower.h"

#define LANE_FOLLOWER_NEAR_START_PERCENT (60U)
#define LANE_FOLLOWER_NEAR_END_PERCENT   (98U)
#define LANE_FOLLOWER_FAR_START_PERCENT  (32U)
#define LANE_FOLLOWER_FAR_END_PERCENT    (58U)
#define LANE_FOLLOWER_CLOSEST_ROW_COUNT  (12U)

static const LaneFollowerConfig g_laneFollowerDefaultConfig =
{
    0.45F,
    0.12F,
    0.16F,
    0.004F,
    0.80F,
    0.02F,
    0.18F,
    0.55F,
    3.00F,
    0.75F,
    0.00F,
    0.28F,
    120U,
    60U,
    5U,
    18U
};

static float32 lane_follower_abs(float32 value)
{
    return (value < 0.0F) ? -value : value;
}

static float32 lane_follower_clamp(float32 value,
                                   float32 minimum,
                                   float32 maximum)
{
    if (value < minimum) return minimum;
    if (value > maximum) return maximum;
    return value;
}

static boolean lane_follower_row_center(const LaneFollower *follower,
                                        const ColorLaneCurve *redLane,
                                        const ColorLaneCurve *yellowLane,
                                        uint16 row,
                                        uint16 imageWidth,
                                        uint16 imageHeight,
                                        float32 *center,
                                        float32 *observedWidth,
                                        float32 *quality)
{
    boolean redValid = redLane->rowValid[row] != 0U;
    boolean yellowValid = yellowLane->rowValid[row] != 0U;
    float32 perspectiveScale = 0.25F + 0.75F *
        ((float32)row / (float32)(imageHeight - 1U));
    float32 width = follower->laneWidthPixels * perspectiveScale;

    *observedWidth = 0.0F;
    if ((redValid != FALSE) && (yellowValid != FALSE) &&
        (redLane->x[row] < yellowLane->x[row]))
    {
        float32 measuredWidth =
            (float32)(yellowLane->x[row] - redLane->x[row]);

        if ((measuredWidth >= (float32)imageWidth * 0.15F) &&
            (measuredWidth <= (float32)imageWidth * 0.95F))
        {
            *center = ((float32)redLane->x[row] +
                       (float32)yellowLane->x[row]) * 0.5F;
            *observedWidth = measuredWidth / perspectiveScale;
            *quality = 1.0F;
            return TRUE;
        }
    }
    if (redValid != FALSE)
    {
        *center = (float32)redLane->x[row] + width * 0.5F;
        *center = lane_follower_clamp(*center, 0.0F,
                                      (float32)(imageWidth - 1U));
        *quality = 0.62F;
        return TRUE;
    }
    if (yellowValid != FALSE)
    {
        *center = (float32)yellowLane->x[row] - width * 0.5F;
        *center = lane_follower_clamp(*center, 0.0F,
                                      (float32)(imageWidth - 1U));
        *quality = 0.62F;
        return TRUE;
    }
    *quality = 0.0F;
    return FALSE;
}

static uint16 lane_follower_band_center(const LaneFollower *follower,
                                        const ColorLaneCurve *redLane,
                                        const ColorLaneCurve *yellowLane,
                                        uint16 imageWidth,
                                        uint16 imageHeight,
                                        uint16 firstRow,
                                        uint16 lastRow,
                                        float32 bandWeight,
                                        float32 *center,
                                        float32 *qualitySum,
                                        float32 *widthSum,
                                        float32 *widthWeight)
{
    float32 weightedCenter = 0.0F;
    float32 weights = 0.0F;
    uint16 validRows = 0U;
    uint16 row;

    for (row = firstRow; row <= lastRow; ++row)
    {
        float32 rowCenter;
        float32 observedWidth;
        float32 quality;

        if (lane_follower_row_center(follower, redLane, yellowLane,
                                     row, imageWidth, imageHeight, &rowCenter,
                                     &observedWidth, &quality))
        {
            float32 proximityWeight = 1.0F +
                ((float32)(row - firstRow) /
                 (float32)(lastRow - firstRow + 1U));
            float32 weight = quality * proximityWeight;

            weightedCenter += rowCenter * weight;
            weights += weight;
            *qualitySum += quality * bandWeight;
            ++validRows;
            if (observedWidth > 0.0F)
            {
                *widthSum += observedWidth * bandWeight;
                *widthWeight += bandWeight;
            }
        }
    }

    if (weights > 0.0F)
    {
        *center = weightedCenter / weights;
    }
    return validRows;
}

static uint8 lane_follower_nearest_geometry(const LaneFollower *follower,
                                            const ColorLaneCurve *redLane,
                                            const ColorLaneCurve *yellowLane,
                                            uint16 imageWidth,
                                            uint16 imageHeight,
                                            uint16 firstRow,
                                            uint16 lastRow,
                                            float32 *bottomCenter,
                                            float32 *heading)
{
    float32 sumWeight = 0.0F;
    float32 sumRow = 0.0F;
    float32 sumCenter = 0.0F;
    float32 sumRowSquared = 0.0F;
    float32 sumRowCenter = 0.0F;
    uint8 count = 0U;
    sint16 row;

    for (row = (sint16)lastRow;
         (row >= (sint16)firstRow) &&
         (count < LANE_FOLLOWER_CLOSEST_ROW_COUNT); --row)
    {
        float32 rowCenter;
        float32 observedWidth;
        float32 quality;

        if (lane_follower_row_center(follower, redLane, yellowLane,
                                     (uint16)row, imageWidth, imageHeight,
                                     &rowCenter,
                                     &observedWidth, &quality))
        {
            float32 proximity =
                (float32)(LANE_FOLLOWER_CLOSEST_ROW_COUNT - count);
            float32 weight = quality * proximity;
            float32 rowValue = (float32)row;

            (void)observedWidth;
            sumWeight += weight;
            sumRow += rowValue * weight;
            sumCenter += rowCenter * weight;
            sumRowSquared += rowValue * rowValue * weight;
            sumRowCenter += rowValue * rowCenter * weight;
            ++count;
        }
    }

    if (sumWeight > 0.0F)
    {
        float32 denominator = sumWeight * sumRowSquared -
                              sumRow * sumRow;
        float32 slope = 0.0F;
        float32 intercept;

        if ((denominator > 0.001F) || (denominator < -0.001F))
        {
            slope = (sumWeight * sumRowCenter -
                     sumRow * sumCenter) / denominator;
        }
        slope = lane_follower_clamp(slope, -1.0F, 1.0F);
        intercept = (sumCenter - slope * sumRow) / sumWeight;
        *bottomCenter = intercept + slope * (float32)lastRow;
        *bottomCenter = lane_follower_clamp(
            *bottomCenter, 0.0F, (float32)(imageWidth - 1U));
        *heading = -slope;
    }
    return count;
}

void lane_follower_init(LaneFollower *follower,
                        const LaneFollowerConfig *config)
{
    if (follower == NULL_PTR)
    {
        return;
    }
    follower->config = (config == NULL_PTR) ?
        g_laneFollowerDefaultConfig : *config;
    follower->laneWidthPixels =
        (float32)follower->config.defaultLaneWidthPixels;
    follower->filteredLateralError = 0.0F;
    follower->previousLateralError = 0.0F;
    follower->lastLateralRight = 0.0F;
    follower->lastYawClockwise = 0.0F;
    follower->lostFrames = 0U;
    follower->initialized = TRUE;
}

void lane_follower_update(LaneFollower *follower,
                          const ColorLaneCurve *redLane,
                          const ColorLaneCurve *yellowLane,
                          uint16 imageWidth,
                          uint16 imageHeight,
                          float32 deltaSeconds,
                          LaneFollowerOutput *output)
{
    uint16 nearFirst;
    uint16 nearLast;
    uint16 farFirst;
    uint16 farLast;
    uint16 nearRows;
    uint16 farRows;
    uint8 nearestRows;
    float32 nearestHeading = 0.0F;
    float32 nearBandCenter;
    float32 farBandCenter;
    float32 widthWeight = 0.0F;
    float32 qualitySum = 0.0F;
    float32 widthSum = 0.0F;
    float32 imageCenter;
    float32 rawLateralError;
    float32 expectedHeading;
    float32 derivative;
    float32 speedScale;

    if ((follower == NULL_PTR) || (redLane == NULL_PTR) ||
        (yellowLane == NULL_PTR) || (output == NULL_PTR) ||
        (imageWidth < 2U) || (imageHeight < 10U))
    {
        return;
    }
    if (follower->initialized == FALSE)
    {
        lane_follower_init(follower, NULL_PTR);
    }

    nearFirst = (uint16)(((uint32)imageHeight *
                          LANE_FOLLOWER_NEAR_START_PERCENT) / 100U);
    nearLast = (uint16)(((uint32)imageHeight *
                         LANE_FOLLOWER_NEAR_END_PERCENT) / 100U);
    farFirst = (uint16)(((uint32)imageHeight *
                         LANE_FOLLOWER_FAR_START_PERCENT) / 100U);
    farLast = (uint16)(((uint32)imageHeight *
                        LANE_FOLLOWER_FAR_END_PERCENT) / 100U);
    if (nearLast >= imageHeight) nearLast = (uint16)(imageHeight - 1U);
    if (farLast >= imageHeight) farLast = (uint16)(imageHeight - 1U);

    output->nearCenterX = lane_follower_clamp(
        (float32)follower->config.targetCenterPixels,
        0.0F, (float32)(imageWidth - 1U));
    output->farCenterX = output->nearCenterX;
    nearBandCenter = output->nearCenterX;
    farBandCenter = output->farCenterX;
    nearRows = lane_follower_band_center(
        follower, redLane, yellowLane, imageWidth, imageHeight,
        nearFirst, nearLast, follower->config.nearBandWeight,
        &nearBandCenter, &qualitySum, &widthSum, &widthWeight);
    farRows = lane_follower_band_center(
        follower, redLane, yellowLane, imageWidth, imageHeight,
        farFirst, farLast, follower->config.farBandWeight,
        &farBandCenter, &qualitySum, &widthSum, &widthWeight);
    output->farCenterX = farBandCenter;
    nearestRows = lane_follower_nearest_geometry(
        follower, redLane, yellowLane, imageWidth, imageHeight,
        0U, (uint16)(imageHeight - 1U),
        &output->nearCenterX, &nearestHeading);

    if (widthWeight > 0.0F)
    {
        float32 measuredWidth = widthSum / widthWeight;
        follower->laneWidthPixels += follower->config.laneWidthFilter *
            (measuredWidth - follower->laneWidthPixels);
    }
    output->laneWidthPixels = follower->laneWidthPixels;
    output->confidence = qualitySum /
        ((float32)(nearLast - nearFirst + 1U) *
             follower->config.nearBandWeight +
         (float32)(farLast - farFirst + 1U) *
             follower->config.farBandWeight);
    output->confidence = lane_follower_clamp(output->confidence,
                                             0.0F, 1.0F);
    output->perceptionValid = nearestRows >= 3U;

    if (output->perceptionValid == FALSE)
    {
        if (follower->lostFrames < 255U) ++follower->lostFrames;
        output->lateralError = follower->filteredLateralError;
        output->headingError = 0.0F;
        if (follower->lostFrames <= follower->config.holdLostFrames)
        {
            output->forward = follower->config.minimumForward;
            output->lateralRight = follower->lastLateralRight * 0.75F;
            output->yawClockwise = follower->lastYawClockwise * 0.75F;
        }
        else if (follower->lostFrames < follower->config.stopLostFrames)
        {
            float32 remaining = (float32)(follower->config.stopLostFrames -
                                          follower->lostFrames);
            float32 span = (float32)(follower->config.stopLostFrames -
                                     follower->config.holdLostFrames);
            output->forward = follower->config.minimumForward *
                              (remaining / span);
            output->lateralRight = 0.0F;
            output->yawClockwise = follower->lastYawClockwise *
                                   (remaining / span);
        }
        else
        {
            output->forward = 0.0F;
            output->lateralRight = 0.0F;
            output->yawClockwise = 0.0F;
        }
        return;
    }

    follower->lostFrames = 0U;
    imageCenter = lane_follower_clamp(
        (float32)follower->config.targetCenterPixels,
        0.0F, (float32)(imageWidth - 1U));
    expectedHeading = (((float32)imageWidth * 0.5F) - imageCenter) /
                      (float32)(imageHeight - 1U);
    rawLateralError = (output->nearCenterX - imageCenter) /
        (follower->laneWidthPixels * 0.5F);
    rawLateralError = lane_follower_clamp(rawLateralError, -1.5F, 1.5F);
    follower->filteredLateralError += follower->config.errorFilter *
        (rawLateralError - follower->filteredLateralError);
    output->lateralError = follower->filteredLateralError;

    if ((nearRows >= 3U) && (farRows >= 3U))
    {
        float32 nearMiddle = ((float32)nearFirst + nearLast) * 0.5F;
        float32 farMiddle = ((float32)farFirst + farLast) * 0.5F;
        float32 rowDistance = nearMiddle - farMiddle;
        if (rowDistance < 1.0F) rowDistance = 1.0F;
        output->headingError = (farBandCenter - nearBandCenter) /
                               rowDistance - expectedHeading;
        output->headingError = lane_follower_clamp(output->headingError,
                                                   -1.0F, 1.0F);
    }
    else if (nearestRows >= 3U)
    {
        output->headingError = lane_follower_clamp(
                                                   nearestHeading -
                                                   expectedHeading,
                                                   -1.0F, 1.0F);
    }
    else
    {
        output->farCenterX = output->nearCenterX;
        output->headingError = 0.0F;
    }

    if ((deltaSeconds < 0.005F) || (deltaSeconds > 0.5F))
    {
        deltaSeconds = 1.0F / 30.0F;
    }
    derivative = (output->lateralError -
                  follower->previousLateralError) / deltaSeconds;
    derivative = lane_follower_clamp(derivative, -4.0F, 4.0F);
    follower->previousLateralError = output->lateralError;

    output->lateralRight = follower->config.lateralKp *
        output->lateralError + follower->config.lateralKd * derivative;
    output->lateralRight = lane_follower_clamp(
        output->lateralRight, -follower->config.maximumLateral,
        follower->config.maximumLateral);
    output->yawClockwise = follower->config.headingKp *
        output->headingError + follower->config.lateralToYaw *
        output->lateralError;
    output->yawClockwise = lane_follower_clamp(
        output->yawClockwise, -follower->config.maximumYaw,
        follower->config.maximumYaw);
    follower->lastLateralRight = output->lateralRight;
    follower->lastYawClockwise = output->yawClockwise;

    speedScale = 1.0F - 0.55F * lane_follower_abs(output->headingError) -
                 0.28F * lane_follower_abs(output->lateralError);
    speedScale *= 0.45F + 0.55F * output->confidence;
    output->forward = follower->config.nominalForward * speedScale;
    output->forward = lane_follower_clamp(
        output->forward, follower->config.minimumForward,
        follower->config.nominalForward);
}

void lane_follower_mix_mecanum(const LaneFollowerOutput *input,
                               MecanumWheelCommand *wheels)
{
    float32 maximum;

    if ((input == NULL_PTR) || (wheels == NULL_PTR))
    {
        return;
    }

    /* Positive wheel value drives forward. Lateral is positive to the
     * camera's right and yaw is positive clockwise. */
    wheels->frontLeft = input->forward + input->lateralRight +
                        input->yawClockwise;
    wheels->frontRight = input->forward - input->lateralRight -
                         input->yawClockwise;
    wheels->rearLeft = input->forward - input->lateralRight +
                       input->yawClockwise;
    wheels->rearRight = input->forward + input->lateralRight -
                        input->yawClockwise;

    maximum = lane_follower_abs(wheels->frontLeft);
    if (lane_follower_abs(wheels->frontRight) > maximum)
        maximum = lane_follower_abs(wheels->frontRight);
    if (lane_follower_abs(wheels->rearLeft) > maximum)
        maximum = lane_follower_abs(wheels->rearLeft);
    if (lane_follower_abs(wheels->rearRight) > maximum)
        maximum = lane_follower_abs(wheels->rearRight);
    if (maximum > 1.0F)
    {
        wheels->frontLeft /= maximum;
        wheels->frontRight /= maximum;
        wheels->rearLeft /= maximum;
        wheels->rearRight /= maximum;
    }
}
