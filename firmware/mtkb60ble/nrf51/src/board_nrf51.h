#ifndef BOARD_NRF51_H
#define BOARD_NRF51_H

#include "nrf51_common.h"

#define BOARD_ID 1U
#define BOARD_RADIO_VERSION_MAJOR 2U
#define BOARD_RADIO_VERSION_MINOR 2U
#define BOARD_RADIO_VERSION_PATCH 0U

#define PIN_WK 0U
#define PIN_LED 1U
#define PIN_UART_TX 9U
#define PIN_UART_RX 11U

#define BOARD_NRF_LED 1
#define BOARD_WK_PULSE 0

#define BOARD_NAME "MTKB60BLE"
#define BOARD_NAME_LEN (sizeof(BOARD_NAME) - 1U)
#define BOARD_MFG_NAME "MTKB60BLE"

#endif
