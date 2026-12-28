#ifndef PROTOCOL_USB_DESCRIPTORS_H
#define PROTOCOL_USB_DESCRIPTORS_H

#include <stdbool.h>
#include <stdint.h>

#define USB_ITF_SHARED_HID 0U
#define USB_ITF_RAW_HID    1U

#define USB_HID_REPORT_ID_6KRO 1U
#define USB_HID_REPORT_ID_NKRO 2U
#define USB_HID_REPORT_ID_SYS  3U
#define USB_HID_REPORT_ID_CONS 4U

#define USB_SHARED_FIFO_CAP    8U
#define USB_RAW_FIFO_CAP       4U

typedef void (*usb_raw_rx_cb_t)(const uint8_t buf[32]);
typedef void (*usb_suspend_cb_t)(bool suspended, bool remote_wakeup_en);
typedef void (*usb_report_done_cb_t)(uint8_t instance);

void usb_stack_start(void);
void usb_stack_stop(void);
bool usb_desc_is_mounted(void);
bool usb_desc_is_ready(void);
bool usb_desc_is_suspended(void);
bool usb_desc_remote_wakeup_en(void);
bool usb_desc_caps_led_on(void);
bool usb_desc_boot_protocol(void);
void usb_desc_set_raw_rx_cb(usb_raw_rx_cb_t cb);
void usb_desc_set_suspend_cb(usb_suspend_cb_t cb);
void usb_desc_set_report_complete_cb(usb_report_done_cb_t cb);
void usb_desc_clear_host_state(void);
uint16_t usb_desc_get_shared_report_desc(const uint8_t **out_ptr);
uint16_t usb_desc_get_raw_report_desc(const uint8_t **out_ptr);

void usb_hid_fifo_init(void);
void usb_hid_queue_keyboard(bool nkro, uint8_t mods, const uint8_t keys[6], const uint8_t nkro_bits[21]);
void usb_hid_queue_consumer(uint16_t usage);
void usb_hid_queue_system(uint16_t usage);
void usb_hid_queue_raw(const uint8_t pkt[32]);
void usb_hid_pump(void);
bool usb_hid_tx_busy(void);
void usb_hid_flush_empty(bool nkro);

#ifdef HOST_TEST
void usb_hid_test_set_mounted(bool mounted);
void usb_hid_test_bus_reset(void);
void usb_hid_test_set_ready(bool shared_ready, bool raw_ready);
void usb_hid_test_set_boot_protocol(bool boot);
bool usb_hid_test_take_shared(uint8_t *report_id_out, uint8_t *len_out, uint8_t data_out[22]);
bool usb_hid_test_take_raw(uint8_t pkt_out[32]);
uint32_t usb_hid_test_shared_drops(void);
#endif

#endif
