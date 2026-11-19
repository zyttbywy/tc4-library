#include "ips200_demo.h"
#include "ips200.h"

void ips200_demo(void)
{
    ips200_set_dir(IPS200_CROSSWISE);
    ips200_set_color(RGB565_WHITE, RGB565_BLACK);
    ips200_init();

    /* Encoder test page. */
    ips200_fill_rect(0U, 0U, 320U, 3U, RGB565_WHITE);
    ips200_fill_rect(0U, 237U, 320U, 3U, RGB565_WHITE);
    ips200_fill_rect(0U, 0U, 3U, 240U, RGB565_WHITE);
    ips200_fill_rect(317U, 0U, 3U, 240U, RGB565_WHITE);

    ips200_set_font(IPS200_8X16_FONT);
    ips200_set_color(RGB565_YELLOW, RGB565_BLACK);
    ips200_show_string(108U, 12U, "ENCODER TEST");

    ips200_set_color(RGB565_CYAN, RGB565_BLACK);
    ips200_show_string(16U, 44U, "ENC1  A:P33.4 DIR:P33.2");
    ips200_set_color(RGB565_WHITE, RGB565_BLACK);
    ips200_show_string(16U, 68U, "POS:");
    ips200_show_string(16U, 92U, "PULSE:");

    ips200_set_color(RGB565_GREEN, RGB565_BLACK);
    ips200_show_string(16U, 132U, "ENC2  A:P33.0 DIR:P33.3");
    ips200_set_color(RGB565_WHITE, RGB565_BLACK);
    ips200_show_string(16U, 156U, "POS:");
    ips200_show_string(16U, 180U, "PULSE:");

    ips200_set_font(IPS200_6X8_FONT);
    ips200_set_color(RGB565_GRAY, RGB565_BLACK);
    ips200_show_string(66U, 220U, "MODE: A PULSE + DIR");

    ips200_demo_show_encoders(0, 0U, 0, 0U);
}

void ips200_demo_show_encoders(sint32 position1, uint32 count1,
                               sint32 position2, uint32 count2)
{
    ips200_set_font(IPS200_8X16_FONT);

    ips200_fill_rect(72U, 68U, 104U, 16U, RGB565_BLACK);
    ips200_set_color(RGB565_CYAN, RGB565_BLACK);
    ips200_show_int(72U, 68U, position1, 10U);

    ips200_fill_rect(72U, 92U, 88U, 16U, RGB565_BLACK);
    ips200_show_uint(72U, 92U, count1, 10U);

    ips200_fill_rect(72U, 156U, 104U, 16U, RGB565_BLACK);
    ips200_set_color(RGB565_GREEN, RGB565_BLACK);
    ips200_show_int(72U, 156U, position2, 10U);

    ips200_fill_rect(72U, 180U, 88U, 16U, RGB565_BLACK);
    ips200_show_uint(72U, 180U, count2, 10U);
}
