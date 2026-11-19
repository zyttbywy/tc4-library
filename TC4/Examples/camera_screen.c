#include "camera_screen.h"
#include "DAVE.h"
#include "IfxCpu.h"
#include "IfxWtu.h"
#include "Stm/Std/IfxStm.h"
#include "Devices/IPS200/ips200.h"
#include "Devices/SCC8660/scc8660.h"

#define PREVIEW_X (32U)
#define PREVIEW_Y (24U)
#define PREVIEW_WIDTH (256U)
#define PREVIEW_HEIGHT (192U)
#define STATUS_INTERVAL_MS (500U)
#define FRAME_TIMEOUT_MS (2000U)

static void camera_screen_layout(void)
{
    static const uint16 colors[] = {
        RGB565_RED, RGB565_GREEN, RGB565_BLUE, RGB565_WHITE,
        RGB565_YELLOW, RGB565_CYAN, RGB565_PURPLE, RGB565_GRAY
    };
    uint16 index;

    ips200_full(RGB565_BLACK);
    ips200_set_font(IPS200_8X16_FONT);
    ips200_set_color(RGB565_WHITE, RGB565_BLACK);
    ips200_show_string(8U, 4U, "SCC8660 + IPS200");
    ips200_draw_rect(PREVIEW_X - 1U, PREVIEW_Y - 1U,
                     PREVIEW_WIDTH + 2U, PREVIEW_HEIGHT + 2U,
                     RGB565_WHITE);
    for (index = 0U; index < 8U; ++index)
    {
        uint16 y = (uint16)(PREVIEW_Y + index * 24U);
        ips200_fill_rect(4U, y, 20U, 24U, colors[index]);
        ips200_fill_rect(296U, y, 20U, 24U, colors[7U - index]);
    }
    ips200_set_font(IPS200_6X8_FONT);
    ips200_show_string(8U, 220U, "LCD FPS:      SHOWN:");
    ips200_show_string(8U, 230U, "CAP:           LOST:");
}

static void camera_screen_status(const char *text, uint16 color)
{
    ips200_fill_rect(200U, 0U, 120U, 22U, RGB565_BLACK);
    ips200_set_font(IPS200_8X16_FONT);
    ips200_set_color(color, RGB565_BLACK);
    ips200_show_string(200U, 4U, text);
}

void camera_screen_example_run(void)
{
    uint8 cameraStatus;
    uint32 shownFrames = 0U;
    uint32 intervalFrames = 0U;
    uint64 lastFrameTick;
    uint64 statusTick;
    uint64 statusInterval;
    uint64 frameTimeout;
    uint64 ticksPerSecond;
    DAVE_STATUS_t daveStatus;

    IfxWtu_disableCpuWatchdog(IfxWtu_getCpuWatchdogPassword());
    IfxWtu_disableSystemWatchdog(IfxWtu_getSystemWatchdogPassword());
    daveStatus = DAVE_Init();
    if (daveStatus != DAVE_STATUS_SUCCESS)
    {
        /* Peripheral clocks must be valid before initializing the LCD. */
        while (1U) {}
    }

    ips200_set_dir(IPS200_CROSSWISE);
    ips200_set_color(RGB565_WHITE, RGB565_BLACK);
    ips200_init();
    camera_screen_layout();
    camera_screen_status("CAM INIT", RGB565_YELLOW);

    cameraStatus = scc8660_init();
    if (cameraStatus != 0U)
    {
        camera_screen_status("CAM ERROR", RGB565_RED);
        ips200_set_font(IPS200_8X16_FONT);
        ips200_show_string(48U, 80U,
                           cameraStatus == 1U ? "SCCB CONFIG FAILED" :
                                                "VSYNC NOT DETECTED");
        ips200_show_string(48U, 104U, "CHECK CAMERA WIRING");
        while (1U) {}
    }

    /* Start ERU / DMA camera interrupts after both devices are ready. */
    IfxCpu_enableInterrupts();
    ticksPerSecond = (uint64)IfxStm_getFrequency();
    statusInterval = IfxStm_getTicksFromMilliseconds(STATUS_INTERVAL_MS);
    frameTimeout = IfxStm_getTicksFromMilliseconds(FRAME_TIMEOUT_MS);
    statusTick = IfxStm_get(&MODULE_CPU0);
    lastFrameTick = statusTick;
    camera_screen_status("WAIT FRAME", RGB565_YELLOW);

    while (1U)
    {
        uint64 nowTick;
        if (scc8660_is_frame_ready() != FALSE)
        {
            uint16 (*frame)[SCC8660_WIDTH] = scc8660_acquire_frame();
            if (frame != NULL_PTR)
            {
                /* Keep 4:3 aspect ratio, with the driver's RGB565 byte order. */
                ips200_show_rgb565_image(PREVIEW_X, PREVIEW_Y, &frame[0][0],
                                         SCC8660_WIDTH, SCC8660_HEIGHT,
                                         PREVIEW_WIDTH, PREVIEW_HEIGHT, 1U);
                scc8660_release_frame();
                ++shownFrames;
                ++intervalFrames;
                lastFrameTick = IfxStm_get(&MODULE_CPU0);
            }
        }

        nowTick = IfxStm_get(&MODULE_CPU0);
        if ((nowTick - statusTick) >= statusInterval)
        {
            uint32 fps = (uint32)(((uint64)intervalFrames * ticksPerSecond) /
                                  (nowTick - statusTick));
            if ((nowTick - lastFrameTick) >= frameTimeout)
            {
                camera_screen_status("NO FRAME", RGB565_RED);
            }
            else if (shownFrames != 0U)
            {
                camera_screen_status("CAM OK", RGB565_GREEN);
            }
            ips200_set_font(IPS200_6X8_FONT);
            ips200_set_color(RGB565_WHITE, RGB565_BLACK);
            ips200_show_uint(62U, 220U, fps, 4U);
            ips200_show_uint(128U, 220U, shownFrames % 100000000U, 8U);
            ips200_show_uint(32U, 230U, scc8660_capture_count % 100000000U, 8U);
            ips200_show_uint(128U, 230U,
                             scc8660_get_lost_frame_count() % 100000000U, 8U);
            intervalFrames = 0U;
            statusTick = nowTick;
        }
    }
}
