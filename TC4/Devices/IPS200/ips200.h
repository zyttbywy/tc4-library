#ifndef IPS200_H
#define IPS200_H

#include "Ifx_Types.h"

#define IPS200_PHYSICAL_WIDTH  (240U)
#define IPS200_PHYSICAL_HEIGHT (320U)
#define IPS200_WIDTH           (IPS200_PHYSICAL_WIDTH)
#define IPS200_HEIGHT          (IPS200_PHYSICAL_HEIGHT)

typedef enum
{
    IPS200_PORTAIT = 0,
    IPS200_PORTAIT_180,
    IPS200_CROSSWISE,
    IPS200_CROSSWISE_180
} ips200_dir_enum;

typedef enum
{
    IPS200_6X8_FONT = 0,
    IPS200_8X16_FONT
} ips200_font_size_enum;

enum
{
    RGB565_BLACK = 0x0000,
    RGB565_BLUE = 0x001F,
    RGB565_RED = 0xF800,
    RGB565_GREEN = 0x07E0,
    RGB565_CYAN = 0x07FF,
    RGB565_YELLOW = 0xFFE0,
    RGB565_WHITE = 0xFFFF,
    RGB565_GRAY = 0x8410,
    RGB565_PURPLE = 0xF81F
};

extern uint16 ips200_width_max;
extern uint16 ips200_height_max;

void ips200_init(void);
void ips200_set_dir(ips200_dir_enum dir);
void ips200_set_font(ips200_font_size_enum font);
void ips200_set_color(uint16 pen, uint16 bgcolor);
void ips200_clear(void);
void ips200_full(uint16 color);
void ips200_draw_point(uint16 x, uint16 y, uint16 color);
void ips200_draw_line(uint16 x0, uint16 y0, uint16 x1, uint16 y1, uint16 color);
void ips200_draw_rect(uint16 x, uint16 y, uint16 width, uint16 height, uint16 color);
void ips200_fill_rect(uint16 x, uint16 y, uint16 width, uint16 height, uint16 color);
void ips200_show_char(uint16 x, uint16 y, char dat);
void ips200_show_string(uint16 x, uint16 y, const char *text);
void ips200_show_int(uint16 x, uint16 y, sint32 value, uint8 digits);
void ips200_show_uint(uint16 x, uint16 y, uint32 value, uint8 digits);
void ips200_show_float(uint16 x, uint16 y, double value, uint8 digits, uint8 decimals);
void ips200_show_wave(uint16 x, uint16 y, const uint16 *samples,
                      uint16 sampleCount, uint16 maximum,
                      uint16 displayWidth, uint16 displayHeight);
void ips200_show_rgb565_image(uint16 x, uint16 y, const uint16 *image,
                              uint16 width, uint16 height,
                              uint16 display_width, uint16 display_height,
                              uint8 color_mode);
void ips200_show_binary_image(uint16 x, uint16 y, const uint8 *image,
                              uint16 width, uint16 height,
                              uint16 display_width, uint16 display_height);
void ips200_show_gray_image(uint16 x, uint16 y, const uint8 *image,
                            uint16 width, uint16 height,
                            uint16 display_width, uint16 display_height,
                            uint8 threshold);

#endif
