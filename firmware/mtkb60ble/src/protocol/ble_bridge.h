#ifndef PROTOCOL_BLE_BRIDGE_H
#define PROTOCOL_BLE_BRIDGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BLE_CMD_UNPAIR     0x04U
#define BLE_CMD_CH1        0x07U
#define BLE_CMD_CH2        0x08U
#define BLE_CMD_CH3        0x09U
#define BLE_CMD_24G        0x0AU

typedef void (*ble_tx_sink_fn)(const uint8_t *buf, size_t len);

void ble_bridge_set_tx_sink(ble_tx_sink_fn sink);
void ble_bridge_send_keyboard(uint8_t mods, const uint8_t keys[6]);
void ble_bridge_send_consumer(uint16_t usage);
void ble_bridge_send_system(uint16_t usage);
void ble_bridge_send_cmd(uint8_t cmd);
void ble_bridge_send_battery(uint8_t pct);

bool ble_bridge_poll_rx(bool *out_caps_on);
uint32_t ble_bridge_get_tx_count(void);

#endif /* PROTOCOL_BLE_BRIDGE_H */
