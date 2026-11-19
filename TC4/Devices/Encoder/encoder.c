#include "encoder.h"

#include "Cpu/Std/IfxCpu.h"
#include "Egtm/Tim/In/IfxEgtm_Tim_In.h"
#include "Port/Std/IfxPort.h"
#include "Src/Std/IfxSrc.h"
#include "_PinMap/IfxEgtm_PinMap.h"

#define ENCODER1_A_ISR_PRIORITY (20U)
#define ENCODER1_B_ISR_PRIORITY (21U)
#define ENCODER2_A_ISR_PRIORITY (22U)
#define ENCODER2_B_ISR_PRIORITY (23U)

typedef struct
{
    IfxEgtm_Tim_In channelA;
    IfxEgtm_Tim_In channelB;
    Ifx_P          *aPort;
    uint8           aPin;
    Ifx_P          *bPort;
    uint8           bPin;
    Ifx_P          *dirPort;
    uint8           dirPin;
    uint8           lastAbState;
} Encoder_Hardware;

Encoder_State g_encoderState[Encoder_Id_count];

static Encoder_Hardware g_encoderHardware[Encoder_Id_count] =
{
    {
        .aPort = &MODULE_P33,
        .aPin = 4U,
        .bPort = &MODULE_P33,
        .bPin = 5U,
        .dirPort = &MODULE_P33,
        .dirPin = 2U
    },
    {
        .aPort = &MODULE_P33,
        .aPin = 0U,
        .bPort = &MODULE_P33,
        .bPin = 1U,
        .dirPort = &MODULE_P33,
        .dirPin = 3U
    }
};

/* Previous AB state in bits 3:2, current state in bits 1:0. */
static const sint8 g_quadratureDelta[16] =
{
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
};

static uint8 Encoder_readAbState(Encoder_Id id)
{
    Encoder_Hardware *hardware = &g_encoderHardware[id];
    uint8 a = IfxPort_getPinState(hardware->aPort, hardware->aPin) ? 1U : 0U;
    uint8 b = IfxPort_getPinState(hardware->bPort, hardware->bPin) ? 1U : 0U;
    return (uint8)((a << 1U) | b);
}

static volatile Ifx_SRC_SRCR *Encoder_getChannelSrc(IfxEgtm_Tim_In *channel)
{
    return IfxEgtm_Tim_Ch_getSrcPointer(
        &MODULE_EGTM,
        channel->clsIndex,
        channel->channelIndex);
}

static void Encoder_setChannelEdge(IfxEgtm_Tim_In *channel, boolean bothEdges)
{
    channel->channel->CTRL.B.DSL = bothEdges ? 0U : 1U;
    channel->channel->CTRL.B.ISL = bothEdges ? 1U : 0U;
    IfxEgtm_Tim_Ch_clearNewValueEvent(channel->channel);
}

static boolean Encoder_initChannel(
    IfxEgtm_Tim_In *channel,
    IfxEgtm_Tim_TinMap *pin,
    Ifx_Priority priority)
{
    IfxEgtm_Tim_In_Config config;

    IfxEgtm_Tim_In_initConfig(&config, &MODULE_EGTM);
    config.mode = IfxEgtm_Tim_Mode_inputEvent;
    config.capture.activeEdge = IfxEgtm_Tim_In_ActiveEdge_both;
    config.capture.irqOnNewVal = TRUE;
    config.irqMode = IfxEgtm_IrqMode_pulseNotify;
    config.isrProvider = IfxSrc_Tos_cpu0;
    config.isrPriority = priority;
    config.vmId = 0U;
    config.inputPin = pin;
    config.inputPinMode = IfxPort_InputMode_noPullDevice;

    return IfxEgtm_Tim_In_init(channel, &config);
}

static void Encoder_handleEdge(Encoder_Id id, boolean channelA)
{
    Encoder_Hardware *hardware = &g_encoderHardware[id];
    Encoder_State *state = &g_encoderState[id];

    if (state->mode == Encoder_Mode_pulseDirection)
    {
        if (channelA && IfxPort_getPinState(hardware->aPort, hardware->aPin))
        {
            sint8 delta = IfxPort_getPinState(hardware->dirPort, hardware->dirPin) ? 1 : -1;
            state->position += state->reversed ? -delta : delta;
            ++state->count;
        }
    }
    else
    {
        uint8 current = Encoder_readAbState(id);
        uint8 transition = (uint8)((hardware->lastAbState << 2U) | current);
        sint8 delta = g_quadratureDelta[transition];

        if (delta != 0)
        {
            state->position += state->reversed ? -delta : delta;
            ++state->count;
        }
        else if (current != hardware->lastAbState)
        {
            ++state->invalidTransitions;
        }

        hardware->lastAbState = current;
    }
}

IFX_INTERRUPT(Encoder1_A_ISR, 0, ENCODER1_A_ISR_PRIORITY)
{
    IfxEgtm_Tim_Ch_clearNewValueEvent(g_encoderHardware[Encoder_Id_1].channelA.channel);
    Encoder_handleEdge(Encoder_Id_1, TRUE);
}

IFX_INTERRUPT(Encoder1_B_ISR, 0, ENCODER1_B_ISR_PRIORITY)
{
    IfxEgtm_Tim_Ch_clearNewValueEvent(g_encoderHardware[Encoder_Id_1].channelB.channel);
    Encoder_handleEdge(Encoder_Id_1, FALSE);
}

IFX_INTERRUPT(Encoder2_A_ISR, 0, ENCODER2_A_ISR_PRIORITY)
{
    IfxEgtm_Tim_Ch_clearNewValueEvent(g_encoderHardware[Encoder_Id_2].channelA.channel);
    Encoder_handleEdge(Encoder_Id_2, TRUE);
}

IFX_INTERRUPT(Encoder2_B_ISR, 0, ENCODER2_B_ISR_PRIORITY)
{
    IfxEgtm_Tim_Ch_clearNewValueEvent(g_encoderHardware[Encoder_Id_2].channelB.channel);
    Encoder_handleEdge(Encoder_Id_2, FALSE);
}

boolean Encoder_init(Encoder_Mode encoder1Mode, Encoder_Mode encoder2Mode)
{
    boolean result = TRUE;
    uint8 i;
    IfxEgtm_Tim_InputSourceSelect inputSource =
    {
        .mode = 1U,
        .value = 1U
    };

    IfxPort_setPinModeInput(&MODULE_P33, 2U, IfxPort_InputMode_noPullDevice);
    IfxPort_setPinModeInput(&MODULE_P33, 3U, IfxPort_InputMode_noPullDevice);

    result &= Encoder_initChannel(
        &g_encoderHardware[Encoder_Id_1].channelA,
        &IfxEgtm_TIM0_0_P33_4_IN,
        ENCODER1_A_ISR_PRIORITY);
    result &= Encoder_initChannel(
        &g_encoderHardware[Encoder_Id_1].channelB,
        &IfxEgtm_TIM0_1_P33_5_IN,
        ENCODER1_B_ISR_PRIORITY);
    result &= Encoder_initChannel(
        &g_encoderHardware[Encoder_Id_2].channelA,
        &IfxEgtm_TIM1_4_P33_0_IN,
        ENCODER2_A_ISR_PRIORITY);
    result &= Encoder_initChannel(
        &g_encoderHardware[Encoder_Id_2].channelB,
        &IfxEgtm_TIM1_5_P33_1_IN,
        ENCODER2_B_ISR_PRIORITY);

    /* Tim_In_init writes the complete IN_SRC register. Restore every channel
     * after all four initializations so channels sharing a TIM stay active. */
    IfxEgtm_Tim_Ch_setInputSourceSelection(
        &MODULE_EGTM.CLS[IfxEgtm_Tim_0].TIM,
        IfxEgtm_Tim_Ch_0,
        inputSource);
    IfxEgtm_Tim_Ch_setInputSourceSelection(
        &MODULE_EGTM.CLS[IfxEgtm_Tim_0].TIM,
        IfxEgtm_Tim_Ch_5,
        inputSource);
    IfxEgtm_Tim_Ch_setInputSourceSelection(
        &MODULE_EGTM.CLS[IfxEgtm_Tim_1].TIM,
        IfxEgtm_Tim_Ch_4,
        inputSource);
    IfxEgtm_Tim_Ch_setInputSourceSelection(
        &MODULE_EGTM.CLS[IfxEgtm_Tim_1].TIM,
        IfxEgtm_Tim_Ch_5,
        inputSource);

    for (i = 0U; i < (uint8)Encoder_Id_count; ++i)
    {
        g_encoderState[i].position = 0;
        g_encoderState[i].count = 0U;
        g_encoderState[i].invalidTransitions = 0U;
        g_encoderState[i].mode = Encoder_Mode_quadrature;
        g_encoderState[i].reversed = FALSE;
        g_encoderHardware[i].lastAbState = Encoder_readAbState((Encoder_Id)i);
    }

    Encoder_setMode(Encoder_Id_1, encoder1Mode);
    Encoder_setMode(Encoder_Id_2, encoder2Mode);
    return result;
}

void Encoder_setMode(Encoder_Id id, Encoder_Mode mode)
{
    Encoder_Hardware *hardware;
    volatile Ifx_SRC_SRCR *bSrc;
    boolean interruptsEnabled;

    if (id >= Encoder_Id_count)
    {
        return;
    }

    interruptsEnabled = IfxCpu_disableInterrupts();
    hardware = &g_encoderHardware[id];
    bSrc = Encoder_getChannelSrc(&hardware->channelB);

    IfxSrc_disable(bSrc);
    IfxSrc_clearRequest(bSrc);
    IfxEgtm_Tim_Ch_clearNewValueEvent(hardware->channelA.channel);
    IfxEgtm_Tim_Ch_clearNewValueEvent(hardware->channelB.channel);

    if (mode == Encoder_Mode_pulseDirection)
    {
        Encoder_setChannelEdge(&hardware->channelA, FALSE);
        g_encoderState[id].mode = Encoder_Mode_pulseDirection;
    }
    else
    {
        Encoder_setChannelEdge(&hardware->channelA, TRUE);
        Encoder_setChannelEdge(&hardware->channelB, TRUE);
        hardware->lastAbState = Encoder_readAbState(id);
        g_encoderState[id].mode = Encoder_Mode_quadrature;
        IfxSrc_enable(bSrc);
    }

    IfxCpu_restoreInterrupts(interruptsEnabled);
}

Encoder_Mode Encoder_getMode(Encoder_Id id)
{
    return (id < Encoder_Id_count) ? g_encoderState[id].mode : Encoder_Mode_quadrature;
}

void Encoder_setReversed(Encoder_Id id, boolean reversed)
{
    if (id < Encoder_Id_count)
    {
        g_encoderState[id].reversed = reversed;
    }
}

sint32 Encoder_getPosition(Encoder_Id id)
{
    return (id < Encoder_Id_count) ? g_encoderState[id].position : 0;
}

void Encoder_setPosition(Encoder_Id id, sint32 position)
{
    if (id < Encoder_Id_count)
    {
        g_encoderState[id].position = position;
    }
}

uint32 Encoder_getCount(Encoder_Id id)
{
    return (id < Encoder_Id_count) ? g_encoderState[id].count : 0U;
}

uint32 Encoder_getInvalidTransitions(Encoder_Id id)
{
    return (id < Encoder_Id_count) ? g_encoderState[id].invalidTransitions : 0U;
}
