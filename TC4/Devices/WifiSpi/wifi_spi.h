#ifndef WIFI_SPI_H
#define WIFI_SPI_H

#include "Ifx_Types.h"

typedef enum
{
    WifiSpi_Status_ok = 0,
    WifiSpi_Status_timeout,
    WifiSpi_Status_transferError,
    WifiSpi_Status_replyError,
    WifiSpi_Status_parameterError
} WifiSpi_Status;

typedef enum
{
    WifiSpi_DebugStage_idle = 0,
    WifiSpi_DebugStage_versionReady,
    WifiSpi_DebugStage_versionReply,
    WifiSpi_DebugStage_macReady,
    WifiSpi_DebugStage_macReply,
    WifiSpi_DebugStage_wifiReady,
    WifiSpi_DebugStage_wifiReply,
    WifiSpi_DebugStage_socketReady,
    WifiSpi_DebugStage_socketReply
} WifiSpi_DebugStage;

extern char wifi_spi_version[12];
extern volatile WifiSpi_DebugStage wifi_spi_debug_stage;

WifiSpi_Status wifi_spi_init(const char *ssid, const char *password);
WifiSpi_Status wifi_spi_socket_connect(const char *transport,
                                       const char *targetIp,
                                       const char *targetPort,
                                       const char *localPort);
uint32 wifi_spi_send_buffer(const uint8 *buffer, uint32 length);
boolean wifi_spi_debug_ready_pin_high(void);

#endif
