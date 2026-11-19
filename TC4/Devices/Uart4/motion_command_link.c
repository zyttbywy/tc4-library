#include "motion_command_link.h"

#include "uart4.h"

#define MOTION_LINK_HEADER_0    (0xA5U)
#define MOTION_LINK_HEADER_1    (0x5AU)
#define MOTION_LINK_VERSION     (0x01U)
#define MOTION_LINK_VALID_FLAG  (0x01U)
#define MOTION_LINK_MODE_SHIFT  (1U)
#define MOTION_LINK_MODE_MASK   (0x06U)
#define MOTION_LINK_ACTION_SHIFT (3U)
#define MOTION_LINK_ACTION_MASK (0x38U)
#define MOTION_LINK_TAIL        (0x0DU)
#define MOTION_LINK_FRAME_SIZE  (13U)
#define MOTION_LINK_VALUE_SCALE (100.0F)
#define MOTION_LINK_ACK_HEADER_0 (0xC3U)
#define MOTION_LINK_ACK_HEADER_1 (0x3CU)
#define MOTION_LINK_ACK_COMPLETE (0x01U)
#define MOTION_LINK_ACK_FRAME_SIZE (7U)

static uint8 g_motionLinkSequence = 0U;
static uint8 g_motionLinkAckFrame[MOTION_LINK_ACK_FRAME_SIZE];
static uint8 g_motionLinkAckIndex = 0U;

static float32 motion_link_clamp(float32 value, float32 maximum)
{
    if (value > maximum)
    {
        return maximum;
    }
    if (value < -maximum)
    {
        return -maximum;
    }
    return value;
}

static sint16 motion_link_encode(float32 value, float32 maximum)
{
    float32 scaled = motion_link_clamp(value, maximum) *
                     MOTION_LINK_VALUE_SCALE;
    return (sint16)(scaled + ((scaled >= 0.0F) ? 0.5F : -0.5F));
}

static uint8 motion_link_crc8(const uint8 *data, uint32 length)
{
    uint8 crc = 0U;
    uint32 i;

    for (i = 0U; i < length; ++i)
    {
        uint8 bit;

        crc ^= data[i];
        for (bit = 0U; bit < 8U; ++bit)
        {
            crc = (crc & 0x80U) != 0U ?
                (uint8)((crc << 1U) ^ 0x07U) : (uint8)(crc << 1U);
        }
    }
    return crc;
}

static void motion_link_store_sint16(uint8 *destination, sint16 value)
{
    uint16 raw = (uint16)value;
    destination[0] = (uint8)(raw & 0xFFU);
    destination[1] = (uint8)(raw >> 8U);
}

static boolean motion_command_link_send_mode(float32 vxRight,
                                             float32 vyForward,
                                             float32 thirdValue,
                                             MotionCommandMode mode,
                                             MotionCommandAction action,
                                             boolean commandValid)
{
    uint8 frame[MOTION_LINK_FRAME_SIZE];
    sint16 vx;
    sint16 vy;
    sint16 third;
    float32 thirdMaximum = MOTION_COMMAND_LINK_MAX_VALUE;

    if (commandValid == FALSE)
    {
        vxRight = 0.0F;
        vyForward = 0.0F;
        thirdValue = 0.0F;
        mode = MotionCommandMode_direct;
        action = MotionCommandAction_none;
    }
    if (mode == MotionCommandMode_heading)
    {
        thirdMaximum = MOTION_COMMAND_LINK_MAX_HEADING_ERROR_DEG;
    }
    if ((uint8)mode > (uint8)MotionCommandMode_action)
    {
        mode = MotionCommandMode_direct;
    }
    if ((uint8)action > (uint8)MotionCommandAction_parking)
    {
        action = MotionCommandAction_none;
    }

    vx = motion_link_encode(vxRight, MOTION_COMMAND_LINK_MAX_VALUE);
    vy = motion_link_encode(vyForward, MOTION_COMMAND_LINK_MAX_VALUE);
    third = motion_link_encode(thirdValue, thirdMaximum);

    frame[0] = MOTION_LINK_HEADER_0;
    frame[1] = MOTION_LINK_HEADER_1;
    frame[2] = MOTION_LINK_VERSION;
    frame[3] = g_motionLinkSequence++;
    frame[4] = commandValid != FALSE ?
        (uint8)(MOTION_LINK_VALID_FLAG |
                (((uint8)mode << MOTION_LINK_MODE_SHIFT) &
                 MOTION_LINK_MODE_MASK) |
                (((uint8)action << MOTION_LINK_ACTION_SHIFT) &
                 MOTION_LINK_ACTION_MASK)) : 0U;
    motion_link_store_sint16(&frame[5], vx);
    motion_link_store_sint16(&frame[7], vy);
    motion_link_store_sint16(&frame[9], third);
    frame[11] = motion_link_crc8(&frame[2], 9U);
    frame[12] = MOTION_LINK_TAIL;

    return uart4_write(&frame[0], MOTION_LINK_FRAME_SIZE);
}

boolean motion_command_link_send(float32 vxRight,
                                 float32 vyForward,
                                 float32 omegaCounterClockwise,
                                 boolean perceptionValid)
{
    return motion_command_link_send_mode(
        vxRight, vyForward, omegaCounterClockwise,
        MotionCommandMode_direct, MotionCommandAction_none,
        perceptionValid);
}

boolean motion_command_link_send_heading(float32 vxRight,
                                         float32 vyForward,
                                         float32 headingErrorCounterClockwise,
                                         boolean commandValid)
{
    return motion_command_link_send_mode(
        vxRight, vyForward, headingErrorCounterClockwise,
        MotionCommandMode_heading, MotionCommandAction_none,
        commandValid);
}

boolean motion_command_link_send_action(MotionCommandAction action,
                                        boolean commandValid)
{
    return motion_command_link_send_action_motion(
        action, 0.0F, 0.0F, 0.0F, commandValid);
}

boolean motion_command_link_send_action_motion(
                                         MotionCommandAction action,
                                         float32 vxRight,
                                         float32 vyForward,
                                         float32 headingErrorCounterClockwise,
                                         boolean commandValid)
{
    return motion_command_link_send_mode(
        vxRight, vyForward, headingErrorCounterClockwise,
        MotionCommandMode_action, action, commandValid);
}

boolean motion_command_link_poll_action_complete(
                                         MotionCommandAction *action)
{
    uint8 value;
    boolean found = FALSE;

    if (action == NULL_PTR)
    {
        return FALSE;
    }

    while (uart4_try_read_byte(&value) != FALSE)
    {
        if (g_motionLinkAckIndex == 0U)
        {
            if (value == MOTION_LINK_ACK_HEADER_0)
            {
                g_motionLinkAckFrame[g_motionLinkAckIndex++] = value;
            }
            continue;
        }
        if (g_motionLinkAckIndex == 1U)
        {
            if (value == MOTION_LINK_ACK_HEADER_1)
            {
                g_motionLinkAckFrame[g_motionLinkAckIndex++] = value;
            }
            else if (value == MOTION_LINK_ACK_HEADER_0)
            {
                g_motionLinkAckFrame[0] = value;
            }
            else
            {
                g_motionLinkAckIndex = 0U;
            }
            continue;
        }

        g_motionLinkAckFrame[g_motionLinkAckIndex++] = value;
        if (g_motionLinkAckIndex >= MOTION_LINK_ACK_FRAME_SIZE)
        {
            uint8 rawAction = g_motionLinkAckFrame[3];
            boolean valid =
                (g_motionLinkAckFrame[2] == MOTION_LINK_VERSION) &&
                (g_motionLinkAckFrame[4] == MOTION_LINK_ACK_COMPLETE) &&
                (g_motionLinkAckFrame[5] ==
                 motion_link_crc8(&g_motionLinkAckFrame[2], 3U)) &&
                (g_motionLinkAckFrame[6] == MOTION_LINK_TAIL) &&
                (rawAction <= (uint8)MotionCommandAction_parking);

            g_motionLinkAckIndex = 0U;
            if (valid != FALSE)
            {
                *action = (MotionCommandAction)rawAction;
                found = TRUE;
            }
        }
    }
    return found;
}
