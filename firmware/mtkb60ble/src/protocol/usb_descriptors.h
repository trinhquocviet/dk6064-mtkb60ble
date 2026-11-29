#ifndef PROTOCOL_USB_DESCRIPTORS_H
#define PROTOCOL_USB_DESCRIPTORS_H

#include <stdint.h>

enum {
    ITF_NUM_HID_SHARED = 0,
    ITF_NUM_HID_RAW    = 1,
    ITF_NUM_HID_CONS   = 2,
    ITF_NUM_TOTAL      = 3
};

enum {
    REPORT_ID_KEYBOARD = 1,
    REPORT_ID_SYSTEM   = 3,
    REPORT_ID_CONSUMER = 4
};

#endif /* PROTOCOL_USB_DESCRIPTORS_H */
