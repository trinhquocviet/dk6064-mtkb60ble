#include "protocol/usb_descriptors.h"
#include "board_mtkb60ble.h"
#include "version.h"
#include "tusb.h"
#include <string.h>

/* 1. Device Descriptor (MTKB60BLE VID 0x1915 / PID 0x520B / bcdDevice 0x0100) */
static const tusb_desc_device_t desc_device = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200U,
    .bDeviceClass       = 0x00U,
    .bDeviceSubClass    = 0x00U,
    .bDeviceProtocol    = 0x00U,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = MTKB60BLE_USB_VID,
    .idProduct          = MTKB60BLE_USB_PID,
    .bcdDevice          = MTKB60BLE_USB_BCD,
    .iManufacturer      = 0x01U,
    .iProduct           = 0x02U,
    .iSerialNumber      = 0x03U,
    .bNumConfigurations = 0x01U
};

const uint8_t *tud_descriptor_device_cb(void) {
    return (const uint8_t *)&desc_device;
}

/* 2. Shared HID Report Descriptor (ID 1 KB, ID 3 Sys, ID 4 Cons) */
static const uint8_t desc_hid_shared_report[] = {
    0x05U, 0x01U,
    0x09U, 0x06U,
    0xA1U, 0x01U,
    0x85U, 0x01U,
    0x05U, 0x07U,
    0x19U, 0xE0U,
    0x29U, 0xE7U,
    0x15U, 0x00U,
    0x25U, 0x01U,
    0x95U, 0x08U,
    0x75U, 0x01U,
    0x81U, 0x02U,
    0x95U, 0x01U,
    0x75U, 0x08U,
    0x81U, 0x01U,
    0x05U, 0x07U,
    0x19U, 0x00U,
    0x29U, 0xFFU,
    0x15U, 0x00U,
    0x26U, 0xFFU, 0x00U,
    0x95U, 0x06U,
    0x75U, 0x08U,
    0x81U, 0x00U,
    0x05U, 0x08U,
    0x19U, 0x01U,
    0x29U, 0x05U,
    0x95U, 0x05U,
    0x75U, 0x01U,
    0x91U, 0x02U,
    0x95U, 0x01U,
    0x75U, 0x03U,
    0x91U, 0x01U,
    0xC0U,

    0x05U, 0x01U,
    0x09U, 0x80U,
    0xA1U, 0x01U,
    0x85U, 0x03U,
    0x19U, 0x01U,
    0x2AU, 0xB7U, 0x00U,
    0x15U, 0x01U,
    0x26U, 0xB7U, 0x00U,
    0x95U, 0x01U,
    0x75U, 0x10U,
    0x81U, 0x00U,
    0xC0U,

    0x05U, 0x0CU,
    0x09U, 0x01U,
    0xA1U, 0x01U,
    0x85U, 0x04U,
    0x19U, 0x01U,
    0x2AU, 0xFFU, 0x02U,
    0x15U, 0x01U,
    0x26U, 0xFFU, 0x02U,
    0x95U, 0x01U,
    0x75U, 0x10U,
    0x81U, 0x00U,
    0xC0U
};

static const uint8_t desc_hid_raw_report[] = {
    0x06U, 0x60U, 0xFFU,
    0x09U, 0x61U,
    0xA1U, 0x01U,
    0x09U, 0x62U,
    0x15U, 0x00U,
    0x26U, 0xFFU, 0x00U,
    0x95U, 0x20U,
    0x75U, 0x08U,
    0x81U, 0x02U,
    0x09U, 0x63U,
    0x15U, 0x00U,
    0x26U, 0xFFU, 0x00U,
    0x95U, 0x20U,
    0x75U, 0x08U,
    0x91U, 0x02U,
    0xC0U
};

static const uint8_t desc_hid_console_report[] = {
    0x06U, 0x31U, 0xFFU,
    0x09U, 0x74U,
    0xA1U, 0x01U,
    0x09U, 0x75U,
    0x15U, 0x00U,
    0x26U, 0xFFU, 0x00U,
    0x95U, 0x20U,
    0x75U, 0x08U,
    0x81U, 0x02U,
    0x09U, 0x76U,
    0x15U, 0x00U,
    0x26U, 0xFFU, 0x00U,
    0x95U, 0x20U,
    0x75U, 0x08U,
    0x91U, 0x02U,
    0xC0U
};

const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance) {
    switch (instance) {
        case ITF_NUM_HID_SHARED: return desc_hid_shared_report;
        case ITF_NUM_HID_RAW:    return desc_hid_raw_report;
        case ITF_NUM_HID_CONS:   return desc_hid_console_report;
        default:                 return NULL;
    }
}

#define CONFIG_TOTAL_LEN  (TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN + TUD_HID_INOUT_DESC_LEN + TUD_HID_INOUT_DESC_LEN)

static const uint8_t desc_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN,
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 500),
    TUD_HID_DESCRIPTOR(ITF_NUM_HID_SHARED, 0, HID_ITF_PROTOCOL_KEYBOARD,
                       sizeof(desc_hid_shared_report), 0x82U, 32, 1),
    TUD_HID_INOUT_DESCRIPTOR(ITF_NUM_HID_RAW, 0, HID_ITF_PROTOCOL_NONE,
                             sizeof(desc_hid_raw_report), 0x01U, 0x81U, 32, 1),
    TUD_HID_INOUT_DESCRIPTOR(ITF_NUM_HID_CONS, 0, HID_ITF_PROTOCOL_NONE,
                             sizeof(desc_hid_console_report), 0x03U, 0x83U, 32, 1)
};

const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return desc_configuration;
}

static const char *const string_desc_arr[] = {
    (const char[]){ 0x09, 0x04 },
    "MTKB",
    "MTKB60BLE",
    "vial:f64c2b3c"
};

_Static_assert(sizeof("MTKB60BLE") - 1U <= 31U, "USB product string <= 31");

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
