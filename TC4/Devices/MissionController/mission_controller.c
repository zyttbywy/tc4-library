#include "mission_controller.h"

#define MISSION_CONTROLLER_PI_OVER_4_DEGREES    (45.0F)
#define MISSION_CONTROLLER_ATAN_CORRECTION_DEG  (15.641F)
#define MISSION_CONTROLLER_DEFAULT_DT           (0.020F)
#define MISSION_CONTROLLER_MAX_DT               (0.200F)
#define MISSION_CONTROLLER_VALUE_LIMIT          (1000000.0F)

static const MissionControllerConfig g_missionControllerDefaultConfig =
{
    20.0F,  /* nominalForwardSpeed */
    10.0F,  /* minimumForwardSpeed */
    0.08F,  /* lateralKp */
    3.0F,   /* maximumLateralSpeed */
    1.5F,   /* lateralDeadbandPixels */
    45.0F,  /* maximumHeadingErrorDegrees */
    35.0F,  /* headingForFullSlowdownDegrees */
    14.0F,  /* curvatureForFullSlowdown */
    0.30F,  /* minimumConfidence */
    0.08F,  /* filterTimeConstantSeconds */
    16.0F,  /* minimumObservationSpanPixels */
    3U,     /* minimumPathPoints */
    2U      /* minimumObservations */
};

static float32 mission_controller_abs(float32 value)
{
    return (value < 0.0F) ? -value : value;
}

static float32 mission_controller_clamp(float32 value,
                                        float32 minimum,
                                        float32 maximum)
{
    if (value < minimum) return minimum;
    if (value > maximum) return maximum;
    return value;
}

static boolean mission_controller_value_is_valid(float32 value)
{
    return (value == value) &&
           (value > -MISSION_CONTROLLER_VALUE_LIMIT) &&
           (value < MISSION_CONTROLLER_VALUE_LIMIT);
}

/* Maximum error is about 0.22 degree and no math library is required. */
static float32 mission_controller_atan_degrees(float32 value)
{
    float32 magnitude = mission_controller_abs(value);
    float32 angle;

    if (magnitude <= 1.0F)
    {
        angle = magnitude * (MISSION_CONTROLLER_PI_OVER_4_DEGREES +
            MISSION_CONTROLLER_ATAN_CORRECTION_DEG *
            (1.0F - magnitude));
    }
    else
    {
        float32 inverse = 1.0F / magnitude;
        float32 inverseAngle = inverse *
            (MISSION_CONTROLLER_PI_OVER_4_DEGREES +
             MISSION_CONTROLLER_ATAN_CORRECTION_DEG *
             (1.0F - inverse));

        angle = 90.0F - inverseAngle;
    }
    return (value < 0.0F) ? -angle : angle;
}

static void mission_controller_clear_output(MissionControllerOutput *output)
{
    output->vxRight = 0.0F;
    output->vyForward = 0.0F;
    output->headingErrorCcwDegrees = 0.0F;
    output->valid = FALSE;
}

static void mission_controller_sanitize_config(MissionControllerConfig *config)
{
    if ((!mission_controller_value_is_valid(config->nominalForwardSpeed)) ||
        (config->nominalForwardSpeed <= 0.0F))
    {
        config->nominalForwardSpeed =
            g_missionControllerDefaultConfig.nominalForwardSpeed;
    }
    if ((!mission_controller_value_is_valid(config->minimumForwardSpeed)) ||
        (config->minimumForwardSpeed < 0.0F) ||
        (config->minimumForwardSpeed > config->nominalForwardSpeed))
    {
        config->minimumForwardSpeed =
            g_missionControllerDefaultConfig.minimumForwardSpeed;
        if (config->minimumForwardSpeed > config->nominalForwardSpeed)
        {
            config->minimumForwardSpeed = config->nominalForwardSpeed;
        }
    }
    if ((!mission_controller_value_is_valid(config->lateralKp)) ||
        (config->lateralKp < 0.0F))
    {
        config->lateralKp = g_missionControllerDefaultConfig.lateralKp;
    }
    if ((!mission_controller_value_is_valid(config->maximumLateralSpeed)) ||
        (config->maximumLateralSpeed < 0.0F))
    {
        config->maximumLateralSpeed =
            g_missionControllerDefaultConfig.maximumLateralSpeed;
    }
    if ((!mission_controller_value_is_valid(config->lateralDeadbandPixels)) ||
        (config->lateralDeadbandPixels < 0.0F))
    {
        config->lateralDeadbandPixels =
            g_missionControllerDefaultConfig.lateralDeadbandPixels;
    }
    if ((!mission_controller_value_is_valid(
             config->maximumHeadingErrorDegrees)) ||
        (config->maximumHeadingErrorDegrees <= 0.0F) ||
        (config->maximumHeadingErrorDegrees > 90.0F))
    {
        config->maximumHeadingErrorDegrees =
            g_missionControllerDefaultConfig.maximumHeadingErrorDegrees;
    }
    if ((!mission_controller_value_is_valid(
             config->headingForFullSlowdownDegrees)) ||
        (config->headingForFullSlowdownDegrees <= 0.0F))
    {
        config->headingForFullSlowdownDegrees =
            g_missionControllerDefaultConfig.headingForFullSlowdownDegrees;
    }
    if ((!mission_controller_value_is_valid(
             config->curvatureForFullSlowdown)) ||
        (config->curvatureForFullSlowdown <= 0.0F))
    {
        config->curvatureForFullSlowdown =
            g_missionControllerDefaultConfig.curvatureForFullSlowdown;
    }
    if ((!mission_controller_value_is_valid(config->minimumConfidence)) ||
        (config->minimumConfidence < 0.0F) ||
        (config->minimumConfidence >= 1.0F))
    {
        config->minimumConfidence =
            g_missionControllerDefaultConfig.minimumConfidence;
    }
    if ((!mission_controller_value_is_valid(
             config->filterTimeConstantSeconds)) ||
        (config->filterTimeConstantSeconds < 0.0F))
    {
        config->filterTimeConstantSeconds =
            g_missionControllerDefaultConfig.filterTimeConstantSeconds;
    }
    if ((!mission_controller_value_is_valid(
             config->minimumObservationSpanPixels)) ||
        (config->minimumObservationSpanPixels <= 0.0F))
    {
        config->minimumObservationSpanPixels =
            g_missionControllerDefaultConfig.minimumObservationSpanPixels;
    }
    if (config->minimumPathPoints == 0U)
    {
        config->minimumPathPoints =
            g_missionControllerDefaultConfig.minimumPathPoints;
    }
    if (config->minimumObservations == 0U)
    {
        config->minimumObservations =
            g_missionControllerDefaultConfig.minimumObservations;
    }
}

void mission_controller_get_default_config(MissionControllerConfig *config)
{
    if (config != NULL_PTR)
    {
        *config = g_missionControllerDefaultConfig;
    }
}

void mission_controller_init(MissionController *controller,
                             const MissionControllerConfig *config)
{
    if (controller == NULL_PTR)
    {
        return;
    }

    controller->config = (config != NULL_PTR) ?
        *config : g_missionControllerDefaultConfig;
    mission_controller_sanitize_config(&controller->config);
    mission_controller_reset(controller);
}

void mission_controller_reset(MissionController *controller)
{
    if (controller != NULL_PTR)
    {
        controller->filteredVxRight = 0.0F;
        controller->filteredVyForward = 0.0F;
        controller->filteredHeadingErrorCcwDegrees = 0.0F;
        controller->initialized = FALSE;
    }
}

void mission_controller_update(MissionController *controller,
                               const MissionControllerPathInput *input,
                               float32 deltaSeconds,
                               MissionControllerOutput *output)
{
    float32 lateralError;
    float32 targetVxRight;
    float32 targetVyForward;
    float32 targetHeadingCcw;
    float32 headingSeverity;
    float32 curvatureSeverity;
    float32 turnSeverity;
    float32 reliability;
    float32 filterAlpha;

    if (output == NULL_PTR)
    {
        return;
    }
    mission_controller_clear_output(output);
    if ((controller == NULL_PTR) || (input == NULL_PTR) ||
        (input->pathPointCount < controller->config.minimumPathPoints) ||
        (!mission_controller_value_is_valid(input->nearLateralErrorPixels)) ||
        (!mission_controller_value_is_valid(
             input->headingSlopeRightPerForward)) ||
        (!mission_controller_value_is_valid(input->curvature)) ||
        (!mission_controller_value_is_valid(input->confidence)) ||
        (!mission_controller_value_is_valid(
             input->observationSpanPixels)) ||
        (input->observationCount < controller->config.minimumObservations) ||
        (input->observationSpanPixels <
             controller->config.minimumObservationSpanPixels) ||
        (input->confidence < controller->config.minimumConfidence))
    {
        if (controller != NULL_PTR)
        {
            mission_controller_reset(controller);
        }
        return;
    }

    lateralError = input->nearLateralErrorPixels;
    if (mission_controller_abs(lateralError) <=
        controller->config.lateralDeadbandPixels)
    {
        lateralError = 0.0F;
    }
    else if (lateralError > 0.0F)
    {
        lateralError -= controller->config.lateralDeadbandPixels;
    }
    else
    {
        lateralError += controller->config.lateralDeadbandPixels;
    }

    targetVxRight = mission_controller_clamp(
        lateralError * controller->config.lateralKp,
        -controller->config.maximumLateralSpeed,
        controller->config.maximumLateralSpeed);

    /* A right-going image tangent is clockwise, hence the minus sign. */
    targetHeadingCcw = -mission_controller_atan_degrees(
        input->headingSlopeRightPerForward);
    targetHeadingCcw = mission_controller_clamp(
        targetHeadingCcw,
        -controller->config.maximumHeadingErrorDegrees,
        controller->config.maximumHeadingErrorDegrees);

    headingSeverity = mission_controller_clamp(
        mission_controller_abs(targetHeadingCcw) /
            controller->config.headingForFullSlowdownDegrees,
        0.0F, 1.0F);
    curvatureSeverity = mission_controller_clamp(
        mission_controller_abs(input->curvature) /
            controller->config.curvatureForFullSlowdown,
        0.0F, 1.0F);
    turnSeverity = (headingSeverity > curvatureSeverity) ?
        headingSeverity : curvatureSeverity;
    targetVyForward = controller->config.nominalForwardSpeed -
        (controller->config.nominalForwardSpeed -
         controller->config.minimumForwardSpeed) * turnSeverity;

    reliability = mission_controller_clamp(
        (input->confidence - controller->config.minimumConfidence) /
        (1.0F - controller->config.minimumConfidence), 0.0F, 1.0F);
    targetVyForward = controller->config.minimumForwardSpeed +
        (targetVyForward - controller->config.minimumForwardSpeed) *
        reliability;
    targetVxRight *= 0.35F + 0.65F * reliability;

    if ((!mission_controller_value_is_valid(deltaSeconds)) ||
        (deltaSeconds <= 0.0F) ||
        (deltaSeconds > MISSION_CONTROLLER_MAX_DT))
    {
        deltaSeconds = MISSION_CONTROLLER_DEFAULT_DT;
    }
    filterAlpha = (controller->config.filterTimeConstantSeconds <= 0.0F) ?
        1.0F : deltaSeconds /
        (controller->config.filterTimeConstantSeconds + deltaSeconds);

    if (controller->initialized == FALSE)
    {
        controller->filteredVxRight = 0.0F;
        controller->filteredVyForward =
            controller->config.minimumForwardSpeed;
        controller->filteredHeadingErrorCcwDegrees = 0.0F;
        controller->initialized = TRUE;
    }
    controller->filteredVxRight += filterAlpha *
        (targetVxRight - controller->filteredVxRight);
    controller->filteredVyForward += filterAlpha *
        (targetVyForward - controller->filteredVyForward);
    controller->filteredHeadingErrorCcwDegrees += filterAlpha *
        (targetHeadingCcw - controller->filteredHeadingErrorCcwDegrees);

    output->vxRight = controller->filteredVxRight;
    output->vyForward = controller->filteredVyForward;
    output->headingErrorCcwDegrees =
        controller->filteredHeadingErrorCcwDegrees;
    output->valid = TRUE;
}
