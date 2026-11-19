/*
 * Derived from SeekFree's zf_device_wifi_spi driver.
 * Copyright (c) 2026 Chengdu SeekFree Technology Co., Ltd.
 * Licensed under GNU GPL version 3 or any later version.
 */
#include "wifi_spi.h"
#include "wifi_spi_port.h"

#include <stdio.h>
#include <string.h>

#define WIFI_SPI_PACKET_DATA_SIZE       (4088U)
#define WIFI_SPI_TRANSFER_SIZE          (4088U)
#define WIFI_SPI_SHORT_TIMEOUT_MS       (1000U)
#define WIFI_SPI_CONNECT_TIMEOUT_MS     (30000U)
#define WIFI_SPI_SOCKET_TIMEOUT_MS      (50000U)

typedef enum
{
    WifiSpi_Command_data = 0x02,
    WifiSpi_Command_setWifi = 0x10,
    WifiSpi_Command_setSocket = 0x11,
    WifiSpi_Command_getVersion = 0x20,
    WifiSpi_Reply_ok = 0x80,
    WifiSpi_Reply_dataStart = 0x90,
    WifiSpi_Reply_dataEnd = 0x91,
    WifiSpi_Reply_version = 0xA0
} WifiSpi_Command;

typedef struct
{
    uint8 command;
    uint8 reserved;
    uint16 length;
} WifiSpi_Header;

typedef char WifiSpi_Header_must_be_four_bytes[
    (sizeof(WifiSpi_Header) == 4U) ? 1 : -1];

static uint8 g_wifiTxData[WIFI_SPI_PACKET_DATA_SIZE];
static uint8 g_wifiRxData[WIFI_SPI_PACKET_DATA_SIZE];
static boolean g_wifiBusy = FALSE;

char wifi_spi_version[12];
volatile WifiSpi_DebugStage wifi_spi_debug_stage = WifiSpi_DebugStage_idle;

static WifiSpi_DebugStage wifi_spi_ready_stage(WifiSpi_Command command)
{
    return command == WifiSpi_Command_setWifi ?
        WifiSpi_DebugStage_wifiReady : WifiSpi_DebugStage_socketReady;
}

static WifiSpi_DebugStage wifi_spi_reply_stage(WifiSpi_Command command)
{
    return command == WifiSpi_Command_setWifi ?
        WifiSpi_DebugStage_wifiReply : WifiSpi_DebugStage_socketReply;
}

static WifiSpi_Status wifi_spi_write_parts(const void *first,
                                           uint32 firstLength,
                                           const void *second,
                                           uint32 secondLength)
{
    boolean ok;

    wifi_spi_port_cs_low();
    ok = wifi_spi_port_write((const uint8 *)first, firstLength);
    if ((ok != FALSE) && (second != NULL_PTR) && (secondLength != 0U))
    {
        ok = wifi_spi_port_write((const uint8 *)second, secondLength);
    }
    wifi_spi_port_cs_high();
    return (ok != FALSE) ? WifiSpi_Status_ok : WifiSpi_Status_transferError;
}

static WifiSpi_Status wifi_spi_transfer_header(WifiSpi_Header *header)
{
    WifiSpi_Header request = *header;

    wifi_spi_port_cs_low();
    if (wifi_spi_port_transfer((const uint8 *)&request, (uint8 *)header,
                               sizeof(WifiSpi_Header)) == FALSE)
    {
        wifi_spi_port_cs_high();
        return WifiSpi_Status_transferError;
    }
    wifi_spi_port_cs_high();
    return WifiSpi_Status_ok;
}

static WifiSpi_Status wifi_spi_set_parameter(WifiSpi_Command command,
                                              const uint8 *data,
                                              uint16 length,
                                              uint32 timeoutMs)
{
    WifiSpi_Header header;
    WifiSpi_Status status;

    wifi_spi_debug_stage = wifi_spi_ready_stage(command);
    if (wifi_spi_port_wait_ready(timeoutMs) == FALSE)
    {
        return WifiSpi_Status_timeout;
    }
    header.command = (uint8)command;
    header.reserved = 0U;
    header.length = length;
    status = wifi_spi_write_parts(&header, sizeof(header), data, length);
    if (status != WifiSpi_Status_ok)
    {
        return status;
    }
    wifi_spi_debug_stage = wifi_spi_reply_stage(command);
    if (wifi_spi_port_wait_ready(timeoutMs) == FALSE)
    {
        return WifiSpi_Status_timeout;
    }
    header.command = (uint8)WifiSpi_Command_data;
    header.reserved = 0U;
    header.length = 0U;
    status = wifi_spi_transfer_header(&header);
    if (status != WifiSpi_Status_ok)
    {
        return status;
    }
    if (header.command != (uint8)WifiSpi_Reply_ok)
    {
        return WifiSpi_Status_replyError;
    }
    wifi_spi_debug_stage = WifiSpi_DebugStage_idle;
    return WifiSpi_Status_ok;
}

static WifiSpi_Status wifi_spi_get_version(void)
{
    WifiSpi_Header header;
    WifiSpi_Header request;
    uint16 copyLength;

    wifi_spi_debug_stage = WifiSpi_DebugStage_versionReady;
    if (wifi_spi_port_wait_ready(WIFI_SPI_SHORT_TIMEOUT_MS) == FALSE)
    {
        return WifiSpi_Status_timeout;
    }

    (void)memset(g_wifiTxData, 0, sizeof(g_wifiTxData));
    header.command = (uint8)WifiSpi_Command_getVersion;
    header.reserved = 0U;
    header.length = 0U;
    (void)memcpy(g_wifiTxData, &header, sizeof(header));
    wifi_spi_port_cs_low();
    if (wifi_spi_port_write(g_wifiTxData, WIFI_SPI_PACKET_DATA_SIZE) == FALSE)
    {
        wifi_spi_port_cs_high();
        return WifiSpi_Status_transferError;
    }
    wifi_spi_port_cs_high();

    wifi_spi_debug_stage = WifiSpi_DebugStage_versionReply;
    if (wifi_spi_port_wait_ready(WIFI_SPI_SHORT_TIMEOUT_MS) == FALSE)
    {
        return WifiSpi_Status_timeout;
    }
    request.command = (uint8)WifiSpi_Command_data;
    request.reserved = 0U;
    request.length = 0U;
    wifi_spi_port_cs_low();
    if (wifi_spi_port_transfer((const uint8 *)&request, (uint8 *)&header,
                               sizeof(header)) == FALSE)
    {
        wifi_spi_port_cs_high();
        return WifiSpi_Status_transferError;
    }
    (void)memset(g_wifiTxData, 0, sizeof(g_wifiTxData));
    if (wifi_spi_port_transfer(g_wifiTxData, g_wifiRxData,
                               WIFI_SPI_PACKET_DATA_SIZE) == FALSE)
    {
        wifi_spi_port_cs_high();
        return WifiSpi_Status_transferError;
    }
    wifi_spi_port_cs_high();

    if (header.command != (uint8)WifiSpi_Reply_version)
    {
        return WifiSpi_Status_replyError;
    }
    copyLength = header.length;
    if (copyLength >= sizeof(wifi_spi_version))
    {
        copyLength = (uint16)(sizeof(wifi_spi_version) - 1U);
    }
    (void)memcpy(wifi_spi_version, g_wifiRxData, copyLength);
    wifi_spi_version[copyLength] = '\0';
    wifi_spi_debug_stage = WifiSpi_DebugStage_idle;
    return WifiSpi_Status_ok;
}

/* The reference driver queries the MAC between version and WiFi setup. Keep
 * that transaction even though the application does not otherwise use it. */
static WifiSpi_Status wifi_spi_get_mac_address(void)
{
    WifiSpi_Header header;
    WifiSpi_Header request;

    wifi_spi_debug_stage = WifiSpi_DebugStage_macReady;
    if (wifi_spi_port_wait_ready(WIFI_SPI_SHORT_TIMEOUT_MS) == FALSE)
    {
        return WifiSpi_Status_timeout;
    }

    (void)memset(g_wifiTxData, 0, sizeof(g_wifiTxData));
    header.command = 0x21U;
    header.reserved = 0U;
    header.length = 0U;
    (void)memcpy(g_wifiTxData, &header, sizeof(header));
    wifi_spi_port_cs_low();
    if (wifi_spi_port_write(g_wifiTxData, WIFI_SPI_PACKET_DATA_SIZE) == FALSE)
    {
        wifi_spi_port_cs_high();
        return WifiSpi_Status_transferError;
    }
    wifi_spi_port_cs_high();

    wifi_spi_debug_stage = WifiSpi_DebugStage_macReply;
    if (wifi_spi_port_wait_ready(WIFI_SPI_SHORT_TIMEOUT_MS) == FALSE)
    {
        return WifiSpi_Status_timeout;
    }
    request.command = (uint8)WifiSpi_Command_data;
    request.reserved = 0U;
    request.length = 0U;
    wifi_spi_port_cs_low();
    if (wifi_spi_port_transfer((const uint8 *)&request, (uint8 *)&header,
                               sizeof(header)) == FALSE)
    {
        wifi_spi_port_cs_high();
        return WifiSpi_Status_transferError;
    }
    (void)memset(g_wifiTxData, 0, sizeof(g_wifiTxData));
    if (wifi_spi_port_transfer(g_wifiTxData, g_wifiRxData,
                               WIFI_SPI_PACKET_DATA_SIZE) == FALSE)
    {
        wifi_spi_port_cs_high();
        return WifiSpi_Status_transferError;
    }
    wifi_spi_port_cs_high();
    if (header.command != 0xA1U)
    {
        return WifiSpi_Status_replyError;
    }
    wifi_spi_debug_stage = WifiSpi_DebugStage_idle;
    return WifiSpi_Status_ok;
}

WifiSpi_Status wifi_spi_init(const char *ssid, const char *password)
{
    char parameters[64];
    sint32 length;
    WifiSpi_Status status;

    (void)memset(wifi_spi_version, 0, sizeof(wifi_spi_version));
    if (wifi_spi_port_init() == FALSE)
    {
        return WifiSpi_Status_transferError;
    }
    wifi_spi_port_reset();
    status = wifi_spi_get_version();
    if ((status != WifiSpi_Status_ok) || (ssid == NULL_PTR))
    {
        return status;
    }
    status = wifi_spi_get_mac_address();
    if (status != WifiSpi_Status_ok)
    {
        return status;
    }

    if (password != NULL_PTR)
    {
        length = snprintf(parameters, sizeof(parameters), "%s\r\n%s\r\n",
                          ssid, password);
    }
    else
    {
        length = snprintf(parameters, sizeof(parameters), "%s\r\n", ssid);
    }
    if ((length <= 0) || ((uint32)length >= sizeof(parameters)))
    {
        return WifiSpi_Status_parameterError;
    }
    return wifi_spi_set_parameter(WifiSpi_Command_setWifi,
                                  (const uint8 *)parameters,
                                  (uint16)length,
                                  WIFI_SPI_CONNECT_TIMEOUT_MS);
}

WifiSpi_Status wifi_spi_socket_connect(const char *transport,
                                       const char *targetIp,
                                       const char *targetPort,
                                       const char *localPort)
{
    char parameters[64];
    sint32 length;

    if ((transport == NULL_PTR) || (targetIp == NULL_PTR) ||
        (targetPort == NULL_PTR) || (localPort == NULL_PTR))
    {
        return WifiSpi_Status_parameterError;
    }
    length = snprintf(parameters, sizeof(parameters), "%s\r\n%s\r\n%s\r\n%s\r\n",
                      transport, targetIp, targetPort, localPort);
    if ((length <= 0) || ((uint32)length >= sizeof(parameters)))
    {
        return WifiSpi_Status_parameterError;
    }
    return wifi_spi_set_parameter(WifiSpi_Command_setSocket,
                                  (const uint8 *)parameters,
                                  (uint16)length,
                                  WIFI_SPI_SOCKET_TIMEOUT_MS);
}

uint32 wifi_spi_send_buffer(const uint8 *buffer, uint32 length)
{
    WifiSpi_Header request;
    WifiSpi_Header reply;

    if ((buffer == NULL_PTR) || (g_wifiBusy != FALSE))
    {
        return length;
    }
    g_wifiBusy = TRUE;
    while (length != 0U)
    {
        uint16 sendLength = (length > WIFI_SPI_TRANSFER_SIZE) ?
            WIFI_SPI_TRANSFER_SIZE : (uint16)length;

        if (wifi_spi_port_wait_ready(WIFI_SPI_SHORT_TIMEOUT_MS) == FALSE)
        {
            break;
        }
        request.command = (uint8)WifiSpi_Command_data;
        request.reserved = 0U;
        request.length = sendLength;
        (void)memset(g_wifiTxData, 0, sizeof(g_wifiTxData));
        (void)memcpy(g_wifiTxData, buffer, sendLength);

        wifi_spi_port_cs_low();
        if (wifi_spi_port_transfer((const uint8 *)&request, (uint8 *)&reply,
                                   sizeof(request)) == FALSE)
        {
            wifi_spi_port_cs_high();
            break;
        }
        if (wifi_spi_port_transfer(g_wifiTxData, g_wifiRxData,
                                   WIFI_SPI_PACKET_DATA_SIZE) == FALSE)
        {
            wifi_spi_port_cs_high();
            break;
        }
        wifi_spi_port_cs_high();
        buffer += sendLength;
        length -= sendLength;
    }
    g_wifiBusy = FALSE;
    return length;
}

boolean wifi_spi_debug_ready_pin_high(void)
{
    return wifi_spi_port_is_ready();
}
