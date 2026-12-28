#ifndef BOARD_COMMON_H
#define BOARD_COMMON_H

#include <stdint.h>

#define PIN_PORT_A 0U
#define PIN_PORT_B 1U
#define PIN_PORT_C 2U
#define PIN_PORT_H 3U
#define PIN_PORT_D 4U

#define PIN_MAKE(port, num) ((uint8_t)(((uint8_t)(port) << 4U) | ((uint8_t)(num) & 0x0FU)))
#define PIN_PORT(pin)       ((uint8_t)(((uint8_t)(pin) >> 4U) & 0x0FU))
#define PIN_NUM(pin)        ((uint8_t)((uint8_t)(pin) & 0x0FU))

#define PA(n) PIN_MAKE(PIN_PORT_A, (n))
#define PB(n) PIN_MAKE(PIN_PORT_B, (n))
#define PC(n) PIN_MAKE(PIN_PORT_C, (n))
#define PD(n) PIN_MAKE(PIN_PORT_D, (n))
#define PH(n) PIN_MAKE(PIN_PORT_H, (n))

#define VREFINT_CAL_ADDR      0x1FFF7A2AUL
#define VREFINT_CAL_DEFAULT   1527U

#define FW_VERSION_U32   ((FW_VERSION_MAJOR << 16U) | (FW_VERSION_MINOR << 8U) | FW_VERSION_PATCH)
#define USB_BCD_DEVICE   (0x9000U | (FW_VERSION_MAJOR << 8U) | (FW_VERSION_MINOR << 4U) | FW_VERSION_PATCH)

_Static_assert(FW_VERSION_MAJOR <= 15U && FW_VERSION_MINOR <= 15U && FW_VERSION_PATCH <= 15U,
               "FW version fields must fit one bcdDevice nibble");

#define VIAL_PROTOCOL_VER     6UL
#define VIA_PROTO_VIAL_MODE   0x0009U
#define VIA_PROTO_VIA_MODE    0x000DU

#ifndef ENABLE_VIAL
#define ENABLE_VIAL 1
#endif
#ifndef ENABLE_VIA
#define ENABLE_VIA 0
#endif
#if ((ENABLE_VIAL != 0 && ENABLE_VIAL != 1) || (ENABLE_VIA != 0 && ENABLE_VIA != 1) || ((ENABLE_VIAL) + (ENABLE_VIA) != 1))
#error "Select exactly one of ENABLE_VIAL or ENABLE_VIA"
#endif

#endif
