#ifndef PERSPECTIVE_H
#define PERSPECTIVE_H

#include "Ifx_Types.h"

#define PERSPECTIVE_WIDTH  (120U)
#define PERSPECTIVE_HEIGHT (105U)

extern uint16 perspective_image[PERSPECTIVE_HEIGHT][PERSPECTIVE_WIDTH];

boolean perspective_init(const uint16 *source, uint16 sourceWidth, uint16 sourceHeight);
void perspective_render(void);
void perspective_set_source(const uint16 *source);
boolean perspective_map_source_point(uint16 sourceX, uint16 sourceY,
                                     uint16 *perspectiveX,
                                     uint16 *perspectiveY);

#endif
