#include "ips200.h"
#include "ips200_port.h"
#include "ips200_font.h"

#define IPS200_TRANSFER_BUFFER_BYTES (2048U)

uint16 ips200_width_max = IPS200_WIDTH;
uint16 ips200_height_max = IPS200_HEIGHT;

static uint16 ips200_pen_color = RGB565_RED;
static uint16 ips200_bg_color = RGB565_WHITE;
static ips200_dir_enum ips200_direction = IPS200_CROSSWISE;
static ips200_font_size_enum ips200_font = IPS200_8X16_FONT;
static boolean ips200_ready = FALSE;
IFX_ALIGN(64) static uint8 ips200_transfer_buffer[IPS200_TRANSFER_BUFFER_BYTES];

static void ips200_write_command(uint8 command)
{
    ips200_port_cs_low();
    ips200_port_command_mode();
    ips200_port_write8(command);
    ips200_port_data_mode();
    ips200_port_cs_high();
}

static void ips200_write_data8(uint8 data)
{
    ips200_port_cs_low();
    ips200_port_data_mode();
    ips200_port_write8(data);
    ips200_port_cs_high();
}

static void ips200_set_window_start(uint16 x0, uint16 y0, uint16 x1, uint16 y1)
{
    uint8 columnData[4];
    uint8 rowData[4];

    columnData[0] = (uint8)(x0 >> 8U);
    columnData[1] = (uint8)x0;
    columnData[2] = (uint8)(x1 >> 8U);
    columnData[3] = (uint8)x1;
    rowData[0] = (uint8)(y0 >> 8U);
    rowData[1] = (uint8)y0;
    rowData[2] = (uint8)(y1 >> 8U);
    rowData[3] = (uint8)y1;

    ips200_port_command_mode();
    ips200_port_write8(0x2AU);
    ips200_port_data_mode();
    (void)ips200_port_write(columnData, sizeof(columnData));
    ips200_port_command_mode();
    ips200_port_write8(0x2BU);
    ips200_port_data_mode();
    (void)ips200_port_write(rowData, sizeof(rowData));
    ips200_port_command_mode();
    ips200_port_write8(0x2CU);
    ips200_port_data_mode();
}

static boolean ips200_valid_rect(uint16 x, uint16 y, uint16 width, uint16 height)
{
    return (width != 0U) && (height != 0U) &&
           ((uint32)x + width <= ips200_width_max) &&
           ((uint32)y + height <= ips200_height_max);
}

static void ips200_stream_color(uint16 color, uint32 count)
{
    uint32 index;
    uint32 bufferPixels;

    if (count == 0U)
    {
        return;
    }
    bufferPixels = count > (IPS200_TRANSFER_BUFFER_BYTES / 2U) ?
        (IPS200_TRANSFER_BUFFER_BYTES / 2U) : count;

    for (index = 0U; index < bufferPixels; ++index)
    {
        ips200_transfer_buffer[index * 2U] = (uint8)(color >> 8);
        ips200_transfer_buffer[index * 2U + 1U] = (uint8)color;
    }

    while (count != 0U)
    {
        uint32 pixels = count > bufferPixels ? bufferPixels : count;

        (void)ips200_port_write(ips200_transfer_buffer, pixels * 2U);
        count -= pixels;
    }
}

static void ips200_fill_rect_fast(uint16 x, uint16 y, uint16 width, uint16 height, uint16 color)
{
    uint32 i;
    if (!ips200_valid_rect(x, y, width, height))
    {
        return;
    }
    ips200_port_cs_low();
    ips200_set_window_start(x, y, (uint16)(x + width - 1U), (uint16)(y + height - 1U));
    i = (uint32)width * height;
    ips200_stream_color(color, i);
    ips200_port_cs_high();
}

void ips200_set_dir(ips200_dir_enum dir)
{
    uint8 madctl = 0x00U;
    ips200_direction = dir;
    if ((dir == IPS200_CROSSWISE) || (dir == IPS200_CROSSWISE_180))
    {
        ips200_width_max = IPS200_PHYSICAL_HEIGHT;
        ips200_height_max = IPS200_PHYSICAL_WIDTH;
    }
    else
    {
        ips200_width_max = IPS200_PHYSICAL_WIDTH;
        ips200_height_max = IPS200_PHYSICAL_HEIGHT;
    }
    switch (dir)
    {
        case IPS200_PORTAIT:       madctl = 0x00U; break;
        case IPS200_PORTAIT_180:   madctl = 0xC0U; break;
        case IPS200_CROSSWISE:     madctl = 0x70U; break;
        case IPS200_CROSSWISE_180: madctl = 0xA0U; break;
        default:                   madctl = 0x00U; break;
    }
    if (ips200_ready)
    {
        ips200_write_command(0x36U);
        ips200_write_data8(madctl);
    }
}

void ips200_set_font(ips200_font_size_enum font) { ips200_font = font; }
void ips200_set_color(uint16 pen, uint16 bgcolor) { ips200_pen_color = pen; ips200_bg_color = bgcolor; }

void ips200_init(void)
{
    uint8 madctl;
    ips200_port_init();
    ips200_ready = FALSE;
    ips200_port_delay_ms(1U);
    IfxPort_setPinLow(IPS200_RST_PORT, IPS200_RST_PIN);
    ips200_port_delay_ms(5U);
    IfxPort_setPinHigh(IPS200_RST_PORT, IPS200_RST_PIN);
    ips200_port_delay_ms(120U);

    ips200_write_command(0x11U);
    ips200_port_delay_ms(120U);
    ips200_set_dir(ips200_direction);
    madctl = (ips200_direction == IPS200_PORTAIT) ? 0x00U :
             (ips200_direction == IPS200_PORTAIT_180) ? 0xC0U :
             (ips200_direction == IPS200_CROSSWISE) ? 0x70U : 0xA0U;
    ips200_write_command(0x36U); ips200_write_data8(madctl);
    ips200_write_command(0x3AU); ips200_write_data8(0x05U);
    ips200_write_command(0xB2U); ips200_write_data8(0x0CU); ips200_write_data8(0x0CU);
    ips200_write_data8(0x00U); ips200_write_data8(0x33U); ips200_write_data8(0x33U);
    ips200_write_command(0xB7U); ips200_write_data8(0x35U);
    ips200_write_command(0xBBU); ips200_write_data8(0x29U);
    ips200_write_command(0xC2U); ips200_write_data8(0x01U);
    ips200_write_command(0xC3U); ips200_write_data8(0x19U);
    ips200_write_command(0xC4U); ips200_write_data8(0x20U);
    ips200_write_command(0xC5U); ips200_write_data8(0x1AU);
    ips200_write_command(0xC6U); ips200_write_data8(0x0FU);
    ips200_write_command(0xD0U); ips200_write_data8(0xA4U); ips200_write_data8(0xA1U);
    {
        static const uint8 gamma_pos[] = {0xD0U,0x08U,0x0EU,0x09U,0x09U,0x05U,0x31U,0x33U,0x48U,0x17U,0x14U,0x15U,0x31U,0x34U};
        static const uint8 gamma_neg[] = {0xD0U,0x08U,0x0EU,0x09U,0x09U,0x15U,0x31U,0x33U,0x48U,0x17U,0x14U,0x15U,0x31U,0x34U};
        uint8 i;
        ips200_write_command(0xE0U); for (i = 0U; i < sizeof(gamma_pos); ++i) ips200_write_data8(gamma_pos[i]);
        ips200_write_command(0xE1U); for (i = 0U; i < sizeof(gamma_neg); ++i) ips200_write_data8(gamma_neg[i]);
    }
    ips200_write_command(0x21U);
    ips200_write_command(0x29U);
    ips200_ready = TRUE;
    ips200_full(ips200_bg_color);
}

void ips200_clear(void) { ips200_full(ips200_bg_color); }
void ips200_full(uint16 color) { ips200_fill_rect_fast(0U, 0U, ips200_width_max, ips200_height_max, color); }

void ips200_draw_point(uint16 x, uint16 y, uint16 color)
{
    ips200_fill_rect_fast(x, y, 1U, 1U, color);
}

void ips200_fill_rect(uint16 x, uint16 y, uint16 width, uint16 height, uint16 color)
{
    ips200_fill_rect_fast(x, y, width, height, color);
}

void ips200_draw_rect(uint16 x, uint16 y, uint16 width, uint16 height, uint16 color)
{
    if (!ips200_valid_rect(x, y, width, height)) return;
    ips200_draw_line(x, y, (uint16)(x + width - 1U), y, color);
    ips200_draw_line(x, (uint16)(y + height - 1U), (uint16)(x + width - 1U), (uint16)(y + height - 1U), color);
    ips200_draw_line(x, y, x, (uint16)(y + height - 1U), color);
    ips200_draw_line((uint16)(x + width - 1U), y, (uint16)(x + width - 1U), (uint16)(y + height - 1U), color);
}

void ips200_draw_line(uint16 x0, uint16 y0, uint16 x1, uint16 y1, uint16 color)
{
    sint32 dx = (x1 >= x0) ? (sint32)x1 - x0 : (sint32)x0 - x1;
    sint32 sx = (x0 < x1) ? 1 : -1;
    sint32 dy = (y1 >= y0) ? (sint32)y0 - y1 : (sint32)y1 - y0;
    sint32 sy = (y0 < y1) ? 1 : -1;
    sint32 err = dx + dy;

    if (y0 == y1)
    {
        uint16 startX = x0 < x1 ? x0 : x1;
        ips200_fill_rect_fast(startX, y0,
                              (uint16)(dx + 1), 1U, color);
        return;
    }
    if (x0 == x1)
    {
        uint16 startY = y0 < y1 ? y0 : y1;
        ips200_fill_rect_fast(x0, startY, 1U,
                              (uint16)((y0 < y1 ? y1 - y0 : y0 - y1) + 1U),
                              color);
        return;
    }

    for (;;)
    {
        sint32 doubledError;

        ips200_draw_point(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        doubledError = err << 1;
        if (doubledError >= dy) { err += dy; x0 = (uint16)((sint32)x0 + sx); }
        if (doubledError <= dx) { err += dx; y0 = (uint16)((sint32)y0 + sy); }
    }
}

void ips200_show_char(uint16 x, uint16 y, char dat)
{
    const uint8 *glyph;
    uint8 width;
    uint8 height;
    uint8 row;
    uint8 col;
    uint8 index = ((uint8)dat < 32U || (uint8)dat > 126U) ? 0U : (uint8)dat - 32U;
    if (ips200_font == IPS200_6X8_FONT) { glyph = ascii_font_6x8[index]; width = 6U; height = 8U; }
    else { glyph = ascii_font_8x16[index]; width = 8U; height = 16U; }
    if (!ips200_valid_rect(x, y, width, height)) return;
    ips200_port_cs_low();
    ips200_set_window_start(x, y, (uint16)(x + width - 1U), (uint16)(y + height - 1U));
    for (row = 0U; row < height; ++row)
    {
        for (col = 0U; col < width; ++col)
        {
            uint8 glyph_byte = (height == 16U) ?
                               glyph[col + ((row >= 8U) ? 8U : 0U)] : glyph[col];
            uint8 on = (glyph_byte >> (row & 7U)) & 1U;
            uint16 color = on ? ips200_pen_color : ips200_bg_color;
            uint16 offset = (uint16)(((uint16)row * width + col) * 2U);

            ips200_transfer_buffer[offset] = (uint8)(color >> 8);
            ips200_transfer_buffer[offset + 1U] = (uint8)color;
        }
    }
    (void)ips200_port_write(ips200_transfer_buffer,
                            (uint32)width * height * 2U);
    ips200_port_cs_high();
}

void ips200_show_string(uint16 x, uint16 y, const char *text)
{
    uint8 step = (ips200_font == IPS200_6X8_FONT) ? 6U : 8U;
    while (*text != '\0') { ips200_show_char(x, y, *text++); x = (uint16)(x + step); if (x + step > ips200_width_max) { x = 0U; y = (uint16)(y + ((ips200_font == IPS200_6X8_FONT) ? 8U : 16U)); } }
}

void ips200_show_uint(uint16 x, uint16 y, uint32 value, uint8 digits)
{
    char buffer[11]; uint8 i = 0U;
    do { buffer[i++] = (char)('0' + (value % 10U)); value /= 10U; } while (value != 0U && i < 10U);
    while (i < digits && i < 10U) buffer[i++] = '0';
    while (i != 0U) ips200_show_char(x, y, buffer[--i]), x = (uint16)(x + ((ips200_font == IPS200_6X8_FONT) ? 6U : 8U));
}

void ips200_show_int(uint16 x, uint16 y, sint32 value, uint8 digits)
{
    if (value < 0) { ips200_show_char(x, y, '-'); x = (uint16)(x + ((ips200_font == IPS200_6X8_FONT) ? 6U : 8U)); ips200_show_uint(x, y, (uint32)(-value), digits); }
    else ips200_show_uint(x, y, (uint32)value, digits);
}

void ips200_show_float(uint16 x, uint16 y, double value, uint8 digits, uint8 decimals)
{
    char buffer[32];
    (void)digits;
    (void)decimals;
    /* Avoid pulling formatted-I/O into small embedded builds: display the
     * integer part and a fixed three-digit fractional part. */
    if (value < 0.0) { ips200_show_char(x, y, '-'); x = (uint16)(x + 8U); value = -value; }
    ips200_show_uint(x, y, (uint32)value, digits);
    x = (uint16)(x + (uint16)(digits * ((ips200_font == IPS200_6X8_FONT) ? 6U : 8U)));
    ips200_show_char(x, y, '.');
    (void)buffer;
    ips200_show_uint((uint16)(x + 8U), y, (uint32)(value * 1000.0) % 1000U, 3U);
}

void ips200_show_wave(uint16 x, uint16 y, const uint16 *samples,
                      uint16 sampleCount, uint16 maximum,
                      uint16 displayWidth, uint16 displayHeight)
{
    uint16 column;
    uint16 previousY;

    if ((samples == NULL_PTR) || (sampleCount == 0U) || (maximum == 0U) ||
        (displayWidth < 2U) || (displayHeight < 2U) ||
        !ips200_valid_rect(x, y, displayWidth, displayHeight))
    {
        return;
    }

    {
        uint32 firstScaled = ((uint32)samples[0] *
                              (displayHeight - 1U)) / maximum;
        if (firstScaled >= displayHeight) firstScaled = displayHeight - 1U;
        previousY = (uint16)(y + displayHeight - 1U - firstScaled);
    }

    for (column = 1U; column < displayWidth; ++column)
    {
        uint16 sampleIndex = (uint16)(((uint32)column *
                                      (sampleCount - 1U)) /
                                     (displayWidth - 1U));
        uint32 scaled = ((uint32)samples[sampleIndex] *
                         (displayHeight - 1U)) / maximum;
        uint16 currentY;

        if (scaled >= displayHeight) scaled = displayHeight - 1U;
        currentY = (uint16)(y + displayHeight - 1U - scaled);
        ips200_draw_line((uint16)(x + column - 1U), previousY,
                         (uint16)(x + column), currentY,
                         ips200_pen_color);
        previousY = currentY;
    }
}

void ips200_show_rgb565_image(uint16 x, uint16 y, const uint16 *image, uint16 width, uint16 height, uint16 display_width, uint16 display_height, uint8 color_mode)
{
    uint16 row, col;
    if (image == 0 || !ips200_valid_rect(x, y, display_width, display_height)) return;
    ips200_port_cs_low(); ips200_set_window_start(x, y, (uint16)(x + display_width - 1U), (uint16)(y + display_height - 1U));
    if ((color_mode != 0U) && (display_width == width) &&
        (display_height == height))
    {
        /* Camera buffers already store the byte order expected by color_mode 1. */
        (void)ips200_port_write((const uint8 *)image,
                                (uint32)width * height * 2U);
    }
    else
    {
        for (row = 0U; row < display_height; ++row)
        {
            for (col = 0U; col < display_width; ++col)
            {
                uint16 pixel = image[
                    (uint32)(row * height / display_height) * width +
                    (uint32)(col * width / display_width)];
                uint16 offset = (uint16)(col * 2U);

                if (color_mode != 0U)
                {
                    ips200_transfer_buffer[offset] = (uint8)pixel;
                    ips200_transfer_buffer[offset + 1U] =
                        (uint8)(pixel >> 8);
                }
                else
                {
                    ips200_transfer_buffer[offset] = (uint8)(pixel >> 8);
                    ips200_transfer_buffer[offset + 1U] = (uint8)pixel;
                }
            }
            (void)ips200_port_write(ips200_transfer_buffer,
                                    (uint32)display_width * 2U);
        }
    }
    ips200_port_cs_high();
}

void ips200_show_binary_image(uint16 x, uint16 y, const uint8 *image, uint16 width, uint16 height, uint16 display_width, uint16 display_height)
{
    uint16 row, col;
    if (image == 0 || width == 0U || !ips200_valid_rect(x, y, display_width, display_height)) return;
    ips200_port_cs_low(); ips200_set_window_start(x, y, (uint16)(x + display_width - 1U), (uint16)(y + display_height - 1U));
    for (row = 0U; row < display_height; ++row)
    {
        for (col = 0U; col < display_width; ++col)
        {
            uint16 sx = (uint16)(col * width / display_width);
            uint16 sy = (uint16)(row * height / display_height);
            uint8 bit = (image[(uint32)sy * ((width + 7U) / 8U) +
                               sx / 8U] >> (7U - sx % 8U)) & 1U;
            uint16 color = bit ? ips200_pen_color : ips200_bg_color;
            uint16 offset = (uint16)(col * 2U);

            ips200_transfer_buffer[offset] = (uint8)(color >> 8);
            ips200_transfer_buffer[offset + 1U] = (uint8)color;
        }
        (void)ips200_port_write(ips200_transfer_buffer,
                                (uint32)display_width * 2U);
    }
    ips200_port_cs_high();
}

void ips200_show_gray_image(uint16 x, uint16 y, const uint8 *image, uint16 width, uint16 height, uint16 display_width, uint16 display_height, uint8 threshold)
{
    uint16 row, col;
    if (image == 0 || !ips200_valid_rect(x, y, display_width, display_height)) return;
    ips200_port_cs_low(); ips200_set_window_start(x, y, (uint16)(x + display_width - 1U), (uint16)(y + display_height - 1U));
    for (row = 0U; row < display_height; ++row)
    {
        for (col = 0U; col < display_width; ++col)
        {
            uint8 gray = image[
                (uint32)(row * height / display_height) * width +
                (uint32)(col * width / display_width)];
            uint16 pixel = threshold != 0U ?
                ((gray < threshold) ? RGB565_BLACK : RGB565_WHITE) :
                (uint16)(((gray >> 3) << 11) |
                         ((gray >> 2) << 5) | (gray >> 3));
            uint16 offset = (uint16)(col * 2U);

            ips200_transfer_buffer[offset] = (uint8)(pixel >> 8);
            ips200_transfer_buffer[offset + 1U] = (uint8)pixel;
        }
        (void)ips200_port_write(ips200_transfer_buffer,
                                (uint32)display_width * 2U);
    }
    ips200_port_cs_high();
}
