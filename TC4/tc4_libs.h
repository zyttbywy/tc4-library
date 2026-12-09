#ifndef TC4_LIBS_H
#define TC4_LIBS_H

/* Public library entry point. Hardware setup remains explicit in each module. */
#include "Devices/BMI270/bmi270.h"
#include "Devices/BMI270/siyuanshu.h"
#include "Devices/ColorBlob/color_blob.h"
#include "Devices/ColorBlob/card_matcher.h"
#include "Devices/ColorBlob/color_lane.h"
#include "Devices/Encoder/encoder.h"
#include "Devices/IPS200/ips200.h"
#include "Devices/LaneFollower/lane_follower.h"
#include "Devices/MissionController/mission_controller.h"
#include "Devices/Ppu/ppu_interface.h"
#include "Devices/SCC8660/scc8660.h"
#include "Devices/SCC8660/perspective.h"
#include "Devices/Uart4/uart4.h"
#include "Devices/Uart4/motion_command_link.h"
#include "Devices/WifiSpi/wifi_spi.h"
#include "Devices/WifiSpi/wifi_image_stream.h"

#endif

