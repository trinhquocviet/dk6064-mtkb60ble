#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

#ifndef CFG_TUSB_MCU
#define CFG_TUSB_MCU OPT_MCU_STM32F4
#endif

#ifndef CFG_TUSB_OS
#define CFG_TUSB_OS OPT_OS_NONE
#endif

#define CFG_TUSB_RHPORT0_MODE       OPT_MODE_DEVICE
#define BOARD_TUD_RHPORT            0
#define BOARD_TUD_MAX_SPEED         OPT_MODE_DEFAULT_SPEED

#define CFG_TUD_ENABLED             1
#define CFG_TUD_ENDPOINT0_SIZE      64

/* Disable VBUS sensing on DWC2 so PA9 stays dedicated to USART1_TX */
#define CFG_TUD_VBUS_SENSING        0

/* 3 HID interfaces: Shared KB/Sys/Cons, VIA/Vial Raw HID, Console HID */
#define CFG_TUD_HID                 3
#define CFG_TUD_HID_EP_BUFSIZE      32

#define CFG_TUD_CDC                 0
#define CFG_TUD_MSC                 0
#define CFG_TUD_MIDI                0
#define CFG_TUD_VENDOR              0

#ifdef __cplusplus
}
#endif

#endif /* TUSB_CONFIG_H */
