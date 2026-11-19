#include "wifi_image_stream.h"
#include "wifi_spi.h"

boolean wifi_image_stream_send_rgb565(const uint16 *image,
                                      uint16 width,
                                      uint16 height)
{
    uint8 header[12] =
    {
        0xAAU, 0x00U, 0x02U, 0x03U,
        0U, 0U, 0U, 0U,
        0x02U, 0x00U, 0x00U, 0x00U
    };
    uint8 checksum = 0U;
    uint8 index;
    uint32 imageBytes;

    if ((image == NULL_PTR) || (width == 0U) || (height == 0U))
    {
        return FALSE;
    }
    header[4] = (uint8)width;
    header[5] = (uint8)(width >> 8U);
    header[6] = (uint8)height;
    header[7] = (uint8)(height >> 8U);
    for (index = 0U; index < sizeof(header); ++index)
    {
        if (index != 1U) checksum = (uint8)(checksum + header[index]);
    }
    header[1] = checksum;
    imageBytes = (uint32)width * height * sizeof(uint16);

    return (wifi_spi_send_buffer(header, sizeof(header)) == 0U) &&
           (wifi_spi_send_buffer((const uint8 *)image, imageBytes) == 0U);
}
