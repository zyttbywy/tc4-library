#ifndef WIFI_SPI_CONFIG_H
#define WIFI_SPI_CONFIG_H

/* Optional local configuration is intentionally excluded from Git. */
#if defined(__has_include)
#if __has_include("wifi_spi_local.h")
#include "wifi_spi_local.h"
#endif
#endif

#ifndef WIFI_SPI_APP_ENABLE
#define WIFI_SPI_APP_ENABLE             (0U)
#endif
#ifndef WIFI_SPI_BAUDRATE_HZ
#define WIFI_SPI_BAUDRATE_HZ            (30000000U)
#endif
#ifndef WIFI_SPI_FRAME_DIVIDER
#define WIFI_SPI_FRAME_DIVIDER          (4U)
#endif

#ifndef WIFI_SPI_WIFI_SSID
#define WIFI_SPI_WIFI_SSID              "YOUR_WIFI_SSID"
#endif
#ifndef WIFI_SPI_WIFI_PASSWORD
#define WIFI_SPI_WIFI_PASSWORD          ""
#endif
#ifndef WIFI_SPI_TARGET_IP
#define WIFI_SPI_TARGET_IP              "192.168.137.1"
#endif
#ifndef WIFI_SPI_TARGET_PORT
#define WIFI_SPI_TARGET_PORT            "8086"
#endif
#ifndef WIFI_SPI_LOCAL_PORT
#define WIFI_SPI_LOCAL_PORT             "6666"
#endif

#endif
