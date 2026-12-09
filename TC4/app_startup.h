#ifndef APP_STARTUP_H
#define APP_STARTUP_H

/* Camera + LCD + PPU example is the only application entry. */
#define APP_STARTUP_CAMERA_SCREEN (1U)

#define PPU_MODEL_CAMERA_DEMO (1U)

#if (APP_STARTUP_CAMERA_SCREEN != 0U) && (APP_STARTUP_CAMERA_SCREEN != 1U)
#error "APP_STARTUP_CAMERA_SCREEN must be 0 or 1"
#endif

#endif

