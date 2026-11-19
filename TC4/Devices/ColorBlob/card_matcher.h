#ifndef CARD_MATCHER_H
#define CARD_MATCHER_H

#include "Ifx_Types.h"

#define CARD_MATCHER_SIZE (32U)

typedef enum
{
    CardMatchClass_none = 0,
    CardMatchClass_goStraight,
    CardMatchClass_turnLeft,
    CardMatchClass_turnRight,
    CardMatchClass_keepLeft,
    CardMatchClass_keepRight,
    CardMatchClass_parking
} CardMatchClass;

typedef struct
{
    boolean valid;
    CardMatchClass type;
    uint16 distance;
    uint16 secondDistance;
    uint8 confidence;
    boolean rotated180;
} CardMatchResult;

/* Match a packed MSB-first binary card image. A set bit represents white. */
boolean card_matcher_match(const uint8 *mask,
                           uint16 width,
                           uint16 height,
                           CardMatchResult *result);

const char *card_matcher_class_name(CardMatchClass type);

#endif
