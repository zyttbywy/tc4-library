#ifndef ENCODER_H
#define ENCODER_H

#include "Ifx_Types.h"

typedef enum
{
    Encoder_Id_1 = 0,
    Encoder_Id_2,
    Encoder_Id_count
} Encoder_Id;

typedef enum
{
    Encoder_Mode_quadrature = 0,
    Encoder_Mode_pulseDirection
} Encoder_Mode;

typedef struct
{
    volatile sint32       position;
    volatile uint32       count;
    volatile uint32       invalidTransitions;
    volatile Encoder_Mode mode;
    volatile boolean      reversed;
} Encoder_State;

extern Encoder_State g_encoderState[Encoder_Id_count];

boolean      Encoder_init(Encoder_Mode encoder1Mode, Encoder_Mode encoder2Mode);
void         Encoder_setMode(Encoder_Id id, Encoder_Mode mode);
Encoder_Mode Encoder_getMode(Encoder_Id id);
void         Encoder_setReversed(Encoder_Id id, boolean reversed);
sint32       Encoder_getPosition(Encoder_Id id);
void         Encoder_setPosition(Encoder_Id id, sint32 position);
uint32       Encoder_getCount(Encoder_Id id);
uint32       Encoder_getInvalidTransitions(Encoder_Id id);

#endif
