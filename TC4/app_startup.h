#ifndef APP_STARTUP_H
#define APP_STARTUP_H

/* 1: camera + LCD example; 0: original vision / motion-control application. */
#ifndef APP_STARTUP_CAMERA_SCREEN
#define APP_STARTUP_CAMERA_SCREEN (1U)
#endif

#if (APP_STARTUP_CAMERA_SCREEN != 0U) && (APP_STARTUP_CAMERA_SCREEN != 1U)
#error "APP_STARTUP_CAMERA_SCREEN must be 0 or 1"
#endif

#endif
