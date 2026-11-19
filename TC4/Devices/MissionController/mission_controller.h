#ifndef MISSION_CONTROLLER_H
#define MISSION_CONTROLLER_H

#include "Ifx_Types.h"

/*
 * Input coordinates:
 *   - nearLateralErrorPixels > 0: path center is to the vehicle's right.
 *   - headingSlopeRightPerForward > 0: the path tangent turns right as it
 *     extends forward. This is the same sign as AppConePath.headingError.
 *   - curvature is approximately 1000 / radiusPixels; speed control uses its
 *     magnitude only.
 */
typedef struct
{
    uint8 pathPointCount;
    uint8 observationCount;
    float32 observationSpanPixels;
    float32 nearLateralErrorPixels;
    float32 headingSlopeRightPerForward;
    float32 curvature;
    float32 confidence;
} MissionControllerPathInput;

typedef struct
{
    float32 nominalForwardSpeed;
    float32 minimumForwardSpeed;
    float32 lateralKp;
    float32 maximumLateralSpeed;
    float32 lateralDeadbandPixels;
    float32 maximumHeadingErrorDegrees;
    float32 headingForFullSlowdownDegrees;
    float32 curvatureForFullSlowdown;
    float32 minimumConfidence;
    float32 filterTimeConstantSeconds;
    float32 minimumObservationSpanPixels;
    uint8 minimumPathPoints;
    uint8 minimumObservations;
} MissionControllerConfig;

typedef struct
{
    MissionControllerConfig config;
    float32 filteredVxRight;
    float32 filteredVyForward;
    float32 filteredHeadingErrorCcwDegrees;
    boolean initialized;
} MissionController;

/* Output coordinates use the vehicle frame. Positive heading is CCW. */
typedef struct
{
    float32 vxRight;
    float32 vyForward;
    float32 headingErrorCcwDegrees;
    boolean valid;
} MissionControllerOutput;

void mission_controller_get_default_config(MissionControllerConfig *config);
void mission_controller_init(MissionController *controller,
                             const MissionControllerConfig *config);
void mission_controller_reset(MissionController *controller);
void mission_controller_update(MissionController *controller,
                               const MissionControllerPathInput *input,
                               float32 deltaSeconds,
                               MissionControllerOutput *output);

#endif
