#include "camera_screen.h"
#include "app_startup.h"
#include "Devices/Ppu/ppu_vision.h"
#include "DAVE.h"
#include "IfxCpu.h"
#include "IfxWtu.h"
#include "Stm/Std/IfxStm.h"
#include "Devices/IPS200/ips200.h"
#include "Devices/SCC8660/scc8660.h"
#include "Devices/BMI270/bmi270.h"
#include "Devices/Encoder/encoder.h"

#define PREVIEW_X (32U)
#define PREVIEW_Y (24U)
#define PREVIEW_WIDTH (256U)
#define PREVIEW_HEIGHT (192U)
#define ROI_SIZE ((SCC8660_WIDTH < SCC8660_HEIGHT) ? SCC8660_WIDTH : SCC8660_HEIGHT)
#define ROI_X ((SCC8660_WIDTH - ROI_SIZE) / 2U)
#define ROI_Y ((SCC8660_HEIGHT - ROI_SIZE) / 2U)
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
#if defined(PPU_MODEL_CAMERA_DEMO) && (PPU_MODEL_TASK == PPU_TASK_CLASSIFICATION)
    ips200_show_string(8U, 4U, "CLASS: -");
#else
    ips200_show_string(8U, 4U, "SCC8660 + IPS200");
#endif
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
    ips200_show_string(8U, 220U, "GYRO RAW:");
    ips200_show_string(8U, 230U, "ENC POS:");
}

static void camera_screen_status(const char *text, uint16 color)
{
    ips200_fill_rect(200U, 0U, 120U, 22U, RGB565_BLACK);
    ips200_set_font(IPS200_8X16_FONT);
    ips200_set_color(color, RGB565_BLACK);
    ips200_show_string(200U, 4U, text);
}

#if defined(PPU_MODEL_CAMERA_DEMO)
static void camera_screen_draw_roi(void)
{
    const uint16 x = PREVIEW_X + ROI_X * PREVIEW_WIDTH / SCC8660_WIDTH;
    const uint16 y = PREVIEW_Y + ROI_Y * PREVIEW_HEIGHT / SCC8660_HEIGHT;
    const uint16 width = ROI_SIZE * PREVIEW_WIDTH / SCC8660_WIDTH;
    const uint16 height = ROI_SIZE * PREVIEW_HEIGHT / SCC8660_HEIGHT;

    ips200_fill_rect(x, y, width, 1U, RGB565_YELLOW);
    ips200_fill_rect(x, y + height - 1U, width, 1U, RGB565_YELLOW);
    ips200_fill_rect(x, y + 1U, 1U, height - 2U, RGB565_YELLOW);
    ips200_fill_rect(x + width - 1U, y + 1U, 1U, height - 2U, RGB565_YELLOW);
}
#endif

void camera_screen_example_run(void)
{
    uint8 cameraStatus;
#if defined(PPU_MODEL_CAMERA_DEMO)
    PpuVisionResult inference;
    boolean modelReady;
#endif
    uint32 shownFrames = 0U;
    uint64 lastFrameTick;
    uint64 statusTick;
    uint64 statusInterval;
    uint64 frameTimeout;
    DAVE_STATUS_t daveStatus;
    boolean imuReady;
    boolean encoderReady;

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

    imuReady = (bmi270_init() == Bmi270_Status_ok);
    /* The connected encoder exposes A + B/DIR. */
    encoderReady = Encoder_init(Encoder_Mode_pulseDirection,
                                Encoder_Mode_pulseDirection);
    ips200_set_font(IPS200_6X8_FONT);
    ips200_show_string(200U, 220U, imuReady ? "IMU OK" : "IMU ERR");
    ips200_show_string(200U, 230U, encoderReady ? "ENC OK" : "ENC ERR");

#if defined(PPU_MODEL_CAMERA_DEMO)
    modelReady = (ppu_vision_init() == PPU_VISION_OK);
    ips200_set_font(IPS200_6X8_FONT);
    ips200_show_string(220U, 220U, modelReady ? "PPU READY" : "PPU ERROR");
    if (modelReady && PPU_MODEL_TASK == PPU_TASK_BENCHMARK)
    {
        static const uint16 testImage[4] = {RGB565_BLACK, RGB565_RED, RGB565_GREEN, RGB565_BLUE};
        (void)ppu_vision_submit(testImage, 2U, 2U, 2U, FALSE);
    }
#endif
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
#if defined(PPU_MODEL_CAMERA_DEMO)
                if (modelReady)
                {
                    /* The vision API resizes the square and copies it before release. */
                    (void)ppu_vision_submit(&frame[ROI_Y][ROI_X], ROI_SIZE, ROI_SIZE,
                                            SCC8660_WIDTH, TRUE);
                }
#endif
                scc8660_release_frame();
#if defined(PPU_MODEL_CAMERA_DEMO)
                camera_screen_draw_roi();
#endif
                ++shownFrames;
                lastFrameTick = IfxStm_get(&MODULE_CPU0);
            }
        }

#if defined(PPU_MODEL_CAMERA_DEMO)
        if (modelReady && ppu_vision_poll(&inference) == PPU_VISION_OK)
        {
            ips200_set_font(IPS200_6X8_FONT);
            ips200_set_color(RGB565_GREEN, RGB565_BLACK);
            if (inference.task == PPU_TASK_CLASSIFICATION)
            {
                ips200_set_font(IPS200_8X16_FONT);
                ips200_show_uint(64U, 4U, inference.classification.classIndex, 1U);
            }
            else if (inference.task == PPU_TASK_BENCHMARK)
            {
                PpuBenchmarkStatus benchmark;
                ips200_show_string(220U, 220U, "PPU RUN:");
                if (ppu_interface_benchmark_read(&benchmark))
                {
                    ips200_show_uint(270U, 220U, benchmark.runCount % 100000U, 5U);
                    ips200_show_string(220U, 230U, "CYC:");
                    ips200_show_uint(248U, 230U, benchmark.lastCycles, 10U);
                }
            }
            else
            {
                ips200_show_string(220U, 220U, "BOX:");
                ips200_show_uint(245U, 220U, inference.detections.count, 3U);
                if (inference.detections.count != 0U)
                    ips200_show_uint(272U, 220U, inference.detections.boxes[0].classIndex, 3U);
            }
        }
#endif
        nowTick = IfxStm_get(&MODULE_CPU0);
        if ((nowTick - statusTick) >= statusInterval)
        {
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
            if (imuReady && bmi270_read_gyro())
            {
                ips200_show_int(68U, 220U, (sint32)bmi270_gyro_x, 5U);
                ips200_show_int(122U, 220U, (sint32)bmi270_gyro_y, 5U);
                ips200_show_int(176U, 220U, (sint32)bmi270_gyro_z, 5U);
            }
            else
            {
                ips200_show_string(68U, 220U, "----- ----- -----");
            }
            if (encoderReady)
            {
                ips200_show_int(68U, 230U,
                                Encoder_getPosition(Encoder_Id_1), 7U);
                ips200_show_int(176U, 230U,
                                Encoder_getPosition(Encoder_Id_2), 7U);
            }
            else
            {
                ips200_show_string(68U, 230U, "-------   -------");
            }
            statusTick = nowTick;
        }
    }
}
