#ifndef BLE_HID_H
#define BLE_HID_H

#include "uart_proto.h"

#include <stdbool.h>
#include <stdint.h>

void ble_hid_init(void);
void ble_hid_poll_events(void);
void ble_hid_handle_cmd(const uart_cmd_t *cmd);
uint32_t ble_hid_tick_led(void);
void ble_hid_prepare_sleep(void);
void ble_hid_resume_from_abort(void);
bool ble_hid_is_connected(void);
bool ble_hid_is_sd_enabled(void);
bool ble_hid_is_rf24_active(void);
void SWI2_IRQHandler(void);

#endif
