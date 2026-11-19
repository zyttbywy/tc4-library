#ifndef LANE_FOLLOWER_H
#define LANE_FOLLOWER_H

#include "Ifx_Types.h"
#include "Devices/ColorBlob/color_lane.h"

typedef struct
{
    float32 nominalForward;
    float32 minimumForward;
    float32 lateralKp;
    float32 lateralKd;
    float32 headingKp;
    float32 lateralToYaw;
    float32 maximumLateral;
    float32 maximumYaw;
    float32 nearBandWeight;
    float32 farBandWeight;
    float32 laneWidthFilter;
    float32 errorFilter;
    uint16 defaultLaneWidthPixels;
    uint16 targetCenterPixels;
    uint8 holdLostFrames;
    uint8 stopLostFrames;
} LaneFollowerConfig;

typedef struct
{
    LaneFollowerConfig config;
    float32 laneWidthPixels;
    float32 filteredLateralError;
    float32 previousLateralError;
    float32 lastLateralRight;
    float32 lastYawClockwise;
    uint8 lostFrames;
    boolean initialized;
} LaneFollower;

typedef struct
{
    boolean perceptionValid;
    float32 confidence;
    float32 nearCenterX;
    float32 farCenterX;
    float32 laneWidthPixels;
    float32 lateralError;
    float32 headingError;
    float32 forward;
    float32 lateralRight;
    float32 yawClockwise;
} LaneFollowerOutput;

typedef struct
{
    float32 frontLeft;
    float32 frontRight;
    float32 rearLeft;
    float32 rearRight;
} MecanumWheelCommand;

void lane_follower_init(LaneFollower *follower,
                        const LaneFollowerConfig *config);
void lane_follower_update(LaneFollower *follower,
                          const ColorLaneCurve *redLane,
                          const ColorLaneCurve *yellowLane,
                          uint16 imageWidth,
                          uint16 imageHeight,
                          float32 deltaSeconds,
                          LaneFollowerOutput *output);
void lane_follower_mix_mecanum(const LaneFollowerOutput *input,
                               MecanumWheelCommand *wheels);

#endif
