#ifndef SCC8660_H
#define SCC8660_H

#include "Ifx_Types.h"

#define SCC8660_WIDTH       (160U)
#define SCC8660_HEIGHT      (120U)
#define SCC8660_IMAGE_BYTES (SCC8660_WIDTH * SCC8660_HEIGHT * 2U)

#define SCC8660_AUTO_EXPOSURE (0)
#define SCC8660_BRIGHTNESS    (300)
#define SCC8660_FPS           (60)
#define SCC8660_PCLK_DIV      (2)
#define SCC8660_PCLK_MODE     (0)
#define SCC8660_COLOR_MODE    (1)
#define SCC8660_DATA_FORMAT   (0)
#define SCC8660_MANUAL_WB     (0)
#define SCC8660_FRAME_BUFFER_COUNT (2U)

extern volatile uint8 scc8660_finish_flag;
extern volatile uint32 scc8660_poll_falling_count;
extern volatile uint32 scc8660_poll_rising_count;
extern volatile uint32 scc8660_capture_count;
extern volatile uint32 scc8660_dma_irq_count;
extern uint16 (*scc8660_image)[SCC8660_WIDTH];

uint8 scc8660_init(void);
void scc8660_poll(void);
boolean scc8660_is_frame_ready(void);
uint16 (*scc8660_acquire_frame(void))[SCC8660_WIDTH];
void scc8660_release_frame(void);
uint32 scc8660_get_lost_frame_count(void);
uint32 scc8660_get_dma_remaining(void);
uint8 scc8660_set_brightness(uint16 brightness);
uint8 scc8660_set_white_balance(uint16 whiteBalance);
uint8 scc8660_set_reg(uint8 address, uint16 data);

#endif
