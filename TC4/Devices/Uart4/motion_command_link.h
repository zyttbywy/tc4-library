#ifndef MOTION_COMMAND_LINK_H
#define MOTION_COMMAND_LINK_H

#include "Ifx_Types.h"

#define MOTION_COMMAND_LINK_MAX_VALUE (40.0F)
#define MOTION_COMMAND_LINK_MAX_HEADING_ERROR_DEG (90.0F)

typedef enum
{
    MotionCommandMode_direct = 0,
    MotionCommandMode_heading,
    MotionCommandMode_action
} MotionCommandMode;

typedef enum
{
    MotionCommandAction_none = 0,
    MotionCommandAction_straight,
    MotionCommandAction_left,
    MotionCommandAction_right,
    MotionCommandAction_keepLeft,
    MotionCommandAction_keepRight,
    MotionCommandAction_parking
} MotionCommandAction;

boolean motion_command_link_send(float32 vxRight,
                                 float32 vyForward,
                                 float32 omegaCounterClockwise,
                                 boolean perceptionValid);

boolean motion_command_link_send_heading(float32 vxRight,
                                         float32 vyForward,
                                         float32 headingErrorCounterClockwise,
                                         boolean commandValid);

boolean motion_command_link_send_action(MotionCommandAction action,
                                        boolean commandValid);

boolean motion_command_link_send_action_motion(
                                         MotionCommandAction action,
                                         float32 vxRight,
                                         float32 vyForward,
                                         float32 headingErrorCounterClockwise,
                                         boolean commandValid);

boolean motion_command_link_poll_action_complete(
                                         MotionCommandAction *action);

#endif
