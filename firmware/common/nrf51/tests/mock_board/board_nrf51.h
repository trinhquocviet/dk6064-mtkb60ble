#ifndef BOARD_NRF51_H
#define BOARD_NRF51_H

#include "nrf51_common.h"

#define BOARD_ID 9U
#define BOARD_RADIO_VERSION_MAJOR 2U
#define BOARD_RADIO_VERSION_MINOR 3U
#define BOARD_RADIO_VERSION_PATCH 4U

#define PIN_WK 0U
#define PIN_LED 1U
#define PIN_UART_TX 9U
#define PIN_UART_RX 11U

#ifndef TEST_NRF_LED
#define TEST_NRF_LED 1
#endif
#ifndef TEST_WK_PULSE
#define TEST_WK_PULSE 0
#endif

#define BOARD_NRF_LED TEST_NRF_LED
#define BOARD_WK_PULSE TEST_WK_PULSE

#define BOARD_NAME "CMN51"
#define BOARD_NAME_LEN (sizeof(BOARD_NAME) - 1U)
#define BOARD_MFG_NAME "CMN51"

#endif
