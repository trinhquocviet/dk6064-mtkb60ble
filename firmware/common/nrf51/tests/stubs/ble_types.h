#ifndef TEST_STUB_BLE_TYPES_H
#define TEST_STUB_BLE_TYPES_H

#include <stdint.h>

#define BLE_CONN_HANDLE_INVALID 0xFFFFU
#define BLE_GATT_HANDLE_INVALID 0x0000U
#define BLE_UUID_TYPE_BLE 0x01U
#define BLE_APPEARANCE_HID_KEYBOARD 0x03C1U

typedef struct {
    uint16_t uuid;
    uint8_t type;
} ble_uuid_t;

#define BLE_UUID_BLE_ASSIGN(dst, val) \
    do {                              \
        (dst).type = BLE_UUID_TYPE_BLE; \
        (dst).uuid = (val);           \
    } while (0)

#endif
