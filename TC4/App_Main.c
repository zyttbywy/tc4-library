#include "app_startup.h"

#if APP_STARTUP_CAMERA_SCREEN
#include "Examples/camera_screen.h"
#else
void app_vision_main(void);
#endif

void core0_main(void)
{
#if APP_STARTUP_CAMERA_SCREEN
    camera_screen_example_run();
#else
    app_vision_main();
#endif
}
