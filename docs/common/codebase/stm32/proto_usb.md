# `firmware/common/stm32/src/protocol/usb_descriptors.c` & `usb_descriptors.h`

## Purpose
TinyUSB 1000 Hz USB FS Composite HID descriptors, callbacks, Caps Lock / Boot Protocol state tracking, suspend / remote-wakeup state hooks, and `OTG_FS` start/stop lifecycle (`NOVBUSSENS` asserted around `tusb_init()`, explicit `OTG_FS_IRQn` disable on stop, never disabling D+ pull-up on suspend).

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `USB_ITF_SHARED_HID`, `USB_ITF_RAW_HID` | `0U`, `1U` | Shared HID (`EP2 IN 0x82`) and VIA/Vial Raw HID (`0xFF60/0x61`, `EP1 IN/OUT`) interfaces |
| `USB_HID_REPORT_ID_6KRO`, `USB_HID_REPORT_ID_NKRO`, `USB_HID_REPORT_ID_SYS`, `USB_HID_REPORT_ID_CONS` | `1U..4U` | Shared HID report IDs (`1`=6KRO + 5-bit LED out, `2`=NKRO `1 B + 21 B` 168-bit bitmap, `3`=16-bit System Control `0x01..0xB7`, `4`=16-bit Consumer Control) |
| `USB_SHARED_FIFO_CAP`, `USB_RAW_FIFO_CAP` | `8U`, `4U` | Bounded ordered Shared HID FIFO capacity and Raw HID 32-byte response queue capacity |
| `usb_raw_rx_cb_t`, `usb_suspend_cb_t`, `usb_report_done_cb_t` | Typedefs | Decoupled hooks for Raw HID RX packets, suspend/resume, and report-complete pump |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `usb_stack_start` | `void -> void` | Clears host flags and FIFO counts, configures `PA11/PA12` AF10, resets `OTG_FS`, asserts `USB_OTG_GCCFG_NOVBUSSENS`, calls `tusb_init()`, and re-asserts `NOVBUSSENS`. |
| `usb_stack_stop` | `void -> void` | Resets host flags and FIFO counts, calls `vial_hid_force_lock()`, disables/clears `OTG_FS_IRQn`, calls `tud_deinit(0)`, calls `clock_enter_ble_16mhz()`, and sweeps `PA11/PA12` to `ANALOG`. |
| `usb_desc_is_mounted`, `usb_desc_is_ready`, `usb_desc_is_suspended`, `usb_desc_remote_wakeup_en`, `usb_desc_caps_led_on`, `usb_desc_boot_protocol` | `void -> bool` | Query host configuration mount (`tud_mounted()`), bus readiness (`tud_ready()`, false when unmounted or suspended), suspend (`s_usb_suspended && tud_suspended()`: TinyUSB `usbd_reset` clears `_usbd_dev.suspended` on bus reset without `tud_resume_cb`, so suspend reads false during re-enumeration and `power_save` stays `USB_ACTIVE` at `48 MHz` until mount (`AUD-105`), while a suspended addressed-but-unconfigured device still reads suspended and sleeps (`AUD-106`; host model `s_test_bus_suspended`, reset via `usb_hid_test_bus_reset`). Limitation: a port that never sends any request (dumb charger, powered-off host with standby power) never gets `tud_suspend_cb`, so the device stays `USB_ACTIVE`; pre-existing TinyUSB behaviour, HIL), remote-wakeup permission, host Caps LED, and Boot Protocol flags. |
| `usb_desc_set_raw_rx_cb`, `usb_desc_set_suspend_cb`, `usb_desc_set_report_complete_cb` | Callback setters | Registers `main.c` Raw HID RX, suspend/resume, and report-complete callbacks. |
| `usb_desc_clear_host_state` | `void -> void` | Clears cached suspend, remote-wakeup, Caps, and Boot flags on unmount or disconnect. |
| `usb_desc_get_shared_report_desc`, `usb_desc_get_raw_report_desc` | `(const uint8_t **out_ptr) -> uint16_t` | Exposes Shared and Raw HID report descriptor arrays and byte lengths (also compiled in `HOST_TEST` for descriptor checks). |
| `usb_hid_fifo_init` | `void -> void` | Clears Shared HID (`8`-slot) and Raw HID (`4`-slot) queues plus drop counter and test logs. |
| `usb_hid_queue_keyboard`, `usb_hid_queue_consumer`, `usb_hid_queue_system` | Queue setters | Enqueues ordered 6KRO/Boot/NKRO, Consumer, or System HID report into the 8-slot FIFO only when `usb_desc_is_mounted()` is true (preventing stale reports on charger-only VBUS); on overflow drops oldest completed press+release pair first, preserves incoming empty releases by removing oldest non-release, and overwrites newest matching-`report_id` (or tail) slot for non-release updates so partial releases (`A+B -> A`) never stay lost. |
| `usb_hid_queue_raw` | `(const uint8_t pkt[32]) -> void` | Enqueues a 32-byte Raw HID reply packet into the 4-slot queue when `usb_desc_is_mounted()` is true. |
| `usb_hid_pump` | `void -> void` | Drains head Shared HID and Raw HID queue entries only while `usb_desc_is_ready() && tud_hid_n_ready()` (preserving queued resume releases during suspend; also triggered in `tud_hid_report_complete_cb`). |
| `usb_hid_tx_busy` | `void -> bool` | Returns `false` immediately when `!usb_desc_is_ready()` (so unmounted charger VBUS and `USB_SUSPENDED` never block STOP or WFI); otherwise `true` while Shared HID or Raw HID FIFO still holds unsent reports. |
| `usb_hid_flush_empty` | `(bool nkro) -> void` | Enqueues all-zero keyboard (plus Consumer/System zero when not in Boot protocol) and invokes `usb_hid_pump()`. |
| `usb_hid_test_set_mounted`, `usb_hid_test_bus_reset`, `usb_hid_test_set_ready`, `usb_hid_test_set_boot_protocol`, `usb_hid_test_take_shared`, `usb_hid_test_take_raw`, `usb_hid_test_shared_drops` | `HOST_TEST` helpers | Simulate USB enumeration state, endpoint backpressure, and Boot Protocol, inspect popped Shared/Raw HID packets, and verify readiness gating and release preservation under overflow. |

## Hardware Registers & Notes
- Touches `RCC->AHB2ENR_OTGFSEN`, `RCC->AHB2RSTR_OTGFSRST`, `USB_OTG_FS->GCCFG` (`NOVBUSSENS` required because `PA9` is `USART1_TX`), and `NVIC` `OTG_FS_IRQn`.
- Implements TinyUSB callbacks (`tud_descriptor_device_cb`, `tud_descriptor_configuration_cb`, `tud_hid_descriptor_report_cb`, `tud_descriptor_string_cb`, `tud_hid_get_report_cb` returning Caps LED byte on Output or zero-filled Input report sizes and stalling Raw HID, `tud_hid_set_report_cb` gating Raw HID RX strictly on `HID_REPORT_TYPE_OUTPUT`, `tud_hid_set_protocol_cb`, `tud_hid_report_complete_cb`, `tud_suspend_cb`, `tud_resume_cb` clearing `s_usb_remote_wakeup_en`, `tud_mount_cb`, `tud_umount_cb`) and `OTG_FS_IRQHandler`; `tud_mount_cb`, `tud_suspend_cb`, `tud_umount_cb`, and `usb_stack_stop` force `vial_hid_force_lock()`.
- Never clears D+ pull-up (`DCTL.SDIS`) inside `tud_suspend_cb()` so bus suspend and remote wakeup stay valid.
