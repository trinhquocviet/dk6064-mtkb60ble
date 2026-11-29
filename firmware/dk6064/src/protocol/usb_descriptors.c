#include "protocol/usb_descriptors.h"
#include "board_dk6064.h"
#include "version.h"
#include "tusb.h"
#include <string.h>

/* 1. Device Descriptor (matches DK6064 VID 0x45D4 / PID 0x0111) */
static const tusb_desc_device_t desc_device = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200U,
    .bDeviceClass       = 0x00U,
    .bDeviceSubClass    = 0x00U,
    .bDeviceProtocol    = 0x00U,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = DK6064_USB_VID,
    .idProduct          = DK6064_USB_PID,
    .bcdDevice          = DK6064_USB_BCD,
    .iManufacturer      = 0x01U,
    .iProduct           = 0x02U,
    .iSerialNumber      = 0x03U,
    .bNumConfigurations = 0x01U
};

const uint8_t *tud_descriptor_device_cb(void) {
    return (const uint8_t *)&desc_device;
}

/* 2. Exact 116-byte Shared HID Report Descriptor from stock DK6064 (ID 1 KB, ID 3 Sys, ID 4 Cons) */
static const uint8_t desc_hid_shared_report[] = {
    /* Report ID 1: 6KRO Boot-compatible Keyboard + 5-bit LEDs */
    0x05U, 0x01U,       /* Usage Page (Generic Desktop) */
    0x09U, 0x06U,       /* Usage (Keyboard) */
    0xA1U, 0x01U,       /* Collection (Application) */
    0x85U, 0x01U,       /*   Report ID (1) */
    0x05U, 0x07U,       /*   Usage Page (Keyboard/Keypad) */
    0x19U, 0xE0U,       /*   Usage Minimum (224) */
    0x29U, 0xE7U,       /*   Usage Maximum (231) */
    0x15U, 0x00U,       /*   Logical Minimum (0) */
    0x25U, 0x01U,       /*   Logical Maximum (1) */
    0x95U, 0x08U,       /*   Report Count (8) */
    0x75U, 0x01U,       /*   Report Size (1) */
    0x81U, 0x02U,       /*   Input (Data, Variable, Absolute) */
    0x95U, 0x01U,       /*   Report Count (1) */
    0x75U, 0x08U,       /*   Report Size (8) */
    0x81U, 0x01U,       /*   Input (Constant) */
    0x05U, 0x07U,       /*   Usage Page (Keyboard/Keypad) */
    0x19U, 0x00U,       /*   Usage Minimum (0) */
    0x29U, 0xFFU,       /*   Usage Maximum (255) */
    0x15U, 0x00U,       /*   Logical Minimum (0) */
    0x26U, 0xFFU, 0x00U,/*   Logical Maximum (255) */
    0x95U, 0x06U,       /*   Report Count (6) */
    0x75U, 0x08U,       /*   Report Size (8) */
    0x81U, 0x00U,       /*   Input (Data, Array) */
    0x05U, 0x08U,       /*   Usage Page (LEDs) */
    0x19U, 0x01U,       /*   Usage Minimum (1) */
    0x29U, 0x05U,       /*   Usage Maximum (5) */
    0x95U, 0x05U,       /*   Report Count (5) */
    0x75U, 0x01U,       /*   Report Size (1) */
    0x91U, 0x02U,       /*   Output (Data, Variable, Absolute) */
    0x95U, 0x01U,       /*   Report Count (1) */
    0x75U, 0x03U,       /*   Report Size (3) */
    0x91U, 0x01U,       /*   Output (Constant) */
    0xC0U,              /* End Collection */

    /* Report ID 3: System Control */
    0x05U, 0x01U,       /* Usage Page (Generic Desktop) */
    0x09U, 0x80U,       /* Usage (System Control) */
    0xA1U, 0x01U,       /* Collection (Application) */
    0x85U, 0x03U,       /*   Report ID (3) */
    0x19U, 0x01U,       /*   Usage Minimum (1) */
    0x2AU, 0xB7U, 0x00U,/*   Usage Maximum (183) */
    0x15U, 0x01U,       /*   Logical Minimum (1) */
    0x26U, 0xB7U, 0x00U,/*   Logical Maximum (183) */
    0x95U, 0x01U,       /*   Report Count (1) */
    0x75U, 0x10U,       /*   Report Size (16) */
    0x81U, 0x00U,       /*   Input (Data, Array) */
    0xC0U,              /* End Collection */

    /* Report ID 4: Consumer Control */
    0x05U, 0x0CU,       /* Usage Page (Consumer) */
    0x09U, 0x01U,       /* Usage (Consumer Control) */
    0xA1U, 0x01U,       /* Collection (Application) */
    0x85U, 0x04U,       /*   Report ID (4) */
    0x19U, 0x01U,       /*   Usage Minimum (1) */
    0x2AU, 0xFFU, 0x02U,/*   Usage Maximum (767) */
    0x15U, 0x01U,       /*   Logical Minimum (1) */
    0x26U, 0xFFU, 0x02U,/*   Logical Maximum (767) */
    0x95U, 0x01U,       /*   Report Count (1) */
    0x75U, 0x10U,       /*   Report Size (16) */
    0x81U, 0x00U,       /*   Input (Data, Array) */
    0xC0U               /* End Collection */
};

/* VIA/Vial Raw HID (Usage Page 0xFF60, Usage 0x61, 32-byte IN/OUT) */
static const uint8_t desc_hid_raw_report[] = {
    0x06U, 0x60U, 0xFFU, /* Usage Page (0xFF60) */
    0x09U, 0x61U,        /* Usage (0x61) */
    0xA1U, 0x01U,        /* Collection (Application) */
    0x09U, 0x62U,        /*   Usage (0x62) */
    0x15U, 0x00U,        /*   Logical Minimum (0) */
    0x26U, 0xFFU, 0x00U, /*   Logical Maximum (255) */
    0x95U, 0x20U,        /*   Report Count (32) */
    0x75U, 0x08U,        /*   Report Size (8) */
    0x81U, 0x02U,        /*   Input (Data, Variable, Absolute) */
    0x09U, 0x63U,        /*   Usage (0x63) */
    0x15U, 0x00U,        /*   Logical Minimum (0) */
    0x26U, 0xFFU, 0x00U, /*   Logical Maximum (255) */
    0x95U, 0x20U,        /*   Report Count (32) */
    0x75U, 0x08U,        /*   Report Size (8) */
    0x91U, 0x02U,        /*   Output (Data, Variable, Absolute) */
    0xC0U                /* End Collection */
};

/* Console HID (Usage Page 0xFF31, Usage 0x74, 32-byte IN/OUT) */
static const uint8_t desc_hid_console_report[] = {
    0x06U, 0x31U, 0xFFU, /* Usage Page (0xFF31) */
    0x09U, 0x74U,        /* Usage (0x74) */
    0xA1U, 0x01U,        /* Collection (Application) */
    0x09U, 0x75U,        /*   Usage (0x75) */
    0x15U, 0x00U,        /*   Logical Minimum (0) */
    0x26U, 0xFFU, 0x00U, /*   Logical Maximum (255) */
    0x95U, 0x20U,        /*   Report Count (32) */
    0x75U, 0x08U,        /*   Report Size (8) */
    0x81U, 0x02U,        /*   Input (Data, Variable, Absolute) */
    0x09U, 0x76U,        /*   Usage (0x76) */
    0x15U, 0x00U,        /*   Logical Minimum (0) */
    0x26U, 0xFFU, 0x00U, /*   Logical Maximum (255) */
    0x95U, 0x20U,        /*   Report Count (32) */
    0x75U, 0x08U,        /*   Report Size (8) */
    0x91U, 0x02U,        /*   Output (Data, Variable, Absolute) */
    0xC0U                /* End Collection */
};

const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance) {
    switch (instance) {
        case ITF_NUM_HID_SHARED: return desc_hid_shared_report;
        case ITF_NUM_HID_RAW:    return desc_hid_raw_report;
        case ITF_NUM_HID_CONS:   return desc_hid_console_report;
        default:                 return NULL;
    }
}

/* 3. Configuration Descriptor (98 bytes total, matching stock endpoints) */
#define CONFIG_TOTAL_LEN  (TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN + TUD_HID_INOUT_DESC_LEN + TUD_HID_INOUT_DESC_LEN)

static const uint8_t desc_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN,
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 500),

    /* IF0: Shared Boot Keyboard + System + Consumer (EP2 IN = 0x82) */
    TUD_HID_DESCRIPTOR(ITF_NUM_HID_SHARED, 0, HID_ITF_PROTOCOL_KEYBOARD,
                       sizeof(desc_hid_shared_report), 0x82U, 32, 1),

    /* IF1: VIA / Vial Raw HID (EP1 IN = 0x81, EP1 OUT = 0x01) */
    TUD_HID_INOUT_DESCRIPTOR(ITF_NUM_HID_RAW, 0, HID_ITF_PROTOCOL_NONE,
                             sizeof(desc_hid_raw_report), 0x01U, 0x81U, 32, 1),

    /* IF2: Console HID (EP3 IN = 0x83, EP3 OUT = 0x03) */
    TUD_HID_INOUT_DESCRIPTOR(ITF_NUM_HID_CONS, 0, HID_ITF_PROTOCOL_NONE,
                             sizeof(desc_hid_console_report), 0x03U, 0x83U, 32, 1)
};

const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return desc_configuration;
}

/* 4. String Descriptors (exact match to DK6064 Vial serial) */
static const char *const string_desc_arr[] = {
    (const char[]){ 0x09, 0x04 },
    "Dh 747",
    "DK6064",
    "vial:f64c2b3c"
};

_Static_assert(sizeof("DK6064") - 1U <= 31U, "USB product string <= 31");

static uint16_t s_desc_str[32];

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)langid;
    uint8_t chr_count;

    if (index == 0U) {
        memcpy(&s_desc_str[1], string_desc_arr[0], 2U);
        chr_count = 1U;
    } else {
        if (index >= (uint8_t)(sizeof(string_desc_arr) / sizeof(string_desc_arr[0]))) {
            return NULL;
        }
        const char *str = string_desc_arr[index];
        size_t len = strlen(str);
        if (len > 31U) len = 31U;
        chr_count = (uint8_t)len;
        for (uint8_t i = 0; i < chr_count; i++) {
            s_desc_str[1U + i] = (uint16_t)(uint8_t)str[i];
        }
    }

    s_desc_str[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2U * chr_count + 2U));
    return s_desc_str;
}
