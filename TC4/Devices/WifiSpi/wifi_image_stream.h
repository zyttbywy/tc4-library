#ifndef WIFI_IMAGE_STREAM_H
#define WIFI_IMAGE_STREAM_H

#include "Ifx_Types.h"

boolean wifi_image_stream_send_rgb565(const uint16 *image,
                                      uint16 width,
                                      uint16 height);

#endif
