#include "protocol/usb_descriptors.h"
#include "protocol/vial_hid.h"
#include "board.h"
#include "hal/clock.h"
#include "hal/gpio.h"
#include "keyboard/keymap.h"

#include <string.h>

#ifndef HOST_TEST
#include "stm32f4xx.h"
#include "tusb.h"
#else
#include "class/hid/hid_device.h"
#endif

_Static_assert(KEYMAP_NKRO_BYTES == 21U, "KEYMAP_NKRO_BYTES must match 21-byte descriptor");

typedef struct {
    uint8_t report_id;
    uint8_t len;
    uint8_t data[22];
} usb_shared_fifo_entry_t;

typedef struct {
    uint8_t pkt[32];
} usb_raw_fifo_entry_t;

static volatile bool s_usb_suspended = false;
static volatile bool s_usb_remote_wakeup_en = false;
static volatile bool s_caps_led_on = false;
static volatile bool s_boot_protocol = false;
static usb_raw_rx_cb_t s_raw_rx_cb = 0;
static usb_suspend_cb_t s_suspend_cb = 0;
static usb_report_done_cb_t s_report_done_cb = 0;

static usb_shared_fifo_entry_t s_shared_q[USB_SHARED_FIFO_CAP];
static uint8_t s_shared_cnt = 0U;
static usb_raw_fifo_entry_t s_raw_q[USB_RAW_FIFO_CAP];
static uint8_t s_raw_cnt = 0U;
static uint32_t s_shared_drops = 0UL;

#ifdef HOST_TEST
static bool s_test_mounted = true;
static bool s_test_bus_suspended = false;
static bool s_test_shared_ready = true;
static bool s_test_raw_ready = true;
static usb_shared_fifo_entry_t s_test_shared_log[32];
static uint8_t s_test_shared_log_cnt = 0U;
static usb_raw_fifo_entry_t s_test_raw_log[16];
static uint8_t s_test_raw_log_cnt = 0U;
#endif

static const uint8_t s_shared_hid_report_desc[] = {
    TUD_HID_REPORT_DESC_KEYBOARD(HID_REPORT_ID(USB_HID_REPORT_ID_6KRO)),
    HID_USAGE_PAGE(HID_USAGE_PAGE_DESKTOP),
    HID_USAGE(HID_USAGE_DESKTOP_KEYBOARD),
    HID_COLLECTION(HID_COLLECTION_APPLICATION),
    HID_REPORT_ID(USB_HID_REPORT_ID_NKRO)
    HID_USAGE_PAGE(HID_USAGE_PAGE_KEYBOARD),
    HID_USAGE_MIN(224),
    HID_USAGE_MAX(231),
    HID_LOGICAL_MIN(0),
    HID_LOGICAL_MAX(1),
    HID_REPORT_COUNT(8),
    HID_REPORT_SIZE(1),
    HID_INPUT(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
    HID_USAGE_PAGE(HID_USAGE_PAGE_KEYBOARD),
    HID_USAGE_MIN(0),
    HID_USAGE_MAX_N(167, 2),
    HID_LOGICAL_MIN(0),
    HID_LOGICAL_MAX(1),
    HID_REPORT_COUNT(168),
    HID_REPORT_SIZE(1),
    HID_INPUT(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
    HID_COLLECTION_END,
    HID_USAGE_PAGE(HID_USAGE_PAGE_DESKTOP),
    HID_USAGE(HID_USAGE_DESKTOP_SYSTEM_CONTROL),
    HID_COLLECTION(HID_COLLECTION_APPLICATION),
    HID_REPORT_ID(USB_HID_REPORT_ID_SYS)
    HID_LOGICAL_MIN(1),
    HID_LOGICAL_MAX_N(0x00B7U, 2),
    HID_USAGE_MIN(1),
    HID_USAGE_MAX_N(0x00B7U, 2),
    HID_REPORT_SIZE(16),
    HID_REPORT_COUNT(1),
    HID_INPUT(HID_DATA | HID_ARRAY | HID_ABSOLUTE),
    HID_COLLECTION_END,
    TUD_HID_REPORT_DESC_CONSUMER(HID_REPORT_ID(USB_HID_REPORT_ID_CONS))
};

static const uint8_t s_raw_hid_report_desc[] = {
    HID_USAGE_PAGE_N(0xFF60U, 2),
    HID_USAGE(0x61),
    HID_COLLECTION(HID_COLLECTION_APPLICATION),
    HID_USAGE(0x62),
    HID_LOGICAL_MIN(0),
    HID_LOGICAL_MAX_N(255, 2),
    HID_REPORT_SIZE(8),
    HID_REPORT_COUNT(32),
    HID_INPUT(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
    HID_USAGE(0x63),
    HID_LOGICAL_MIN(0),
    HID_LOGICAL_MAX_N(255, 2),
    HID_REPORT_SIZE(8),
    HID_REPORT_COUNT(32),
    HID_OUTPUT(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
    HID_COLLECTION_END
};

#ifndef HOST_TEST
static const tusb_desc_device_t s_desc_device = {
    sizeof(tusb_desc_device_t), TUSB_DESC_DEVICE, 0x0200U,
    0x00U, 0x00U, 0x00U, CFG_TUD_ENDPOINT0_SIZE,
    USB_VID, USB_PID, USB_BCD_DEVICE,
    1U, 2U, 3U, 1U
};

#define USB_CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN + TUD_HID_INOUT_DESC_LEN)

static const uint8_t s_desc_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, 2, 0, USB_CONFIG_TOTAL_LEN, TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 500),
    TUD_HID_DESCRIPTOR(USB_ITF_SHARED_HID, 4, HID_ITF_PROTOCOL_KEYBOARD, sizeof(s_shared_hid_report_desc), 0x82, 32, 1),
    TUD_HID_INOUT_DESCRIPTOR(USB_ITF_RAW_HID, 5, HID_ITF_PROTOCOL_NONE, sizeof(s_raw_hid_report_desc), 0x01, 0x81, 32, 1)
};

static const char *const s_string_desc_arr[] = {
    (const char[]){ 0x09, 0x04 },
    BOARD_USB_MANUFACTURER,
    BOARD_USB_PRODUCT,
    BOARD_USB_SERIAL,
    BOARD_USB_HID_NAME,
    BOARD_USB_RAW_HID_NAME
};

static uint16_t s_desc_str[32];

const uint8_t *tud_descriptor_device_cb(void) {
    return (const uint8_t *)&s_desc_device;
}

const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return s_desc_configuration;
}

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    uint8_t chr_count;
    uint8_t i;
    const char *str;

    (void)langid;
    if (index == 0U) {
        s_desc_str[1] = 0x0409U;
        chr_count = 1U;
    } else {
        if (index >= (uint8_t)(sizeof(s_string_desc_arr) / sizeof(s_string_desc_arr[0]))) {
            return 0;
        }
        str = s_string_desc_arr[index];
        chr_count = 0U;
        while ((str[chr_count] != '\0') && (chr_count < 31U)) {
            s_desc_str[1U + chr_count] = (uint16_t)(uint8_t)str[chr_count];
            chr_count++;
        }
    }
    s_desc_str[0] = (uint16_t)((TUSB_DESC_STRING << 8U) | ((2U * chr_count) + 2U));
    for (i = (uint8_t)(chr_count + 1U); i < 32U; ++i) {
        s_desc_str[i] = 0U;
    }
    return s_desc_str;
}
#endif

const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance) {
    if (instance == USB_ITF_SHARED_HID) {
        return s_shared_hid_report_desc;
    }
    return s_raw_hid_report_desc;
}

uint16_t tud_hid_get_report_cb(
    uint8_t instance,
    uint8_t report_id,
    hid_report_type_t report_type,
    uint8_t *buffer,
    uint16_t reqlen
) {
    uint16_t len = 0U;
    uint16_t i;

    if (instance != USB_ITF_SHARED_HID || buffer == 0 || reqlen == 0U) {
        return 0U;
    }
    if (report_type == HID_REPORT_TYPE_OUTPUT) {
        if (report_id == 0U || report_id == USB_HID_REPORT_ID_6KRO) {
            buffer[0] = s_caps_led_on ? 0x02U : 0x00U;
            return 1U;
        }
        return 0U;
    }
    if (report_type == HID_REPORT_TYPE_INPUT) {
        if (report_id == 0U || report_id == USB_HID_REPORT_ID_6KRO) {
            len = 8U;
        } else if (report_id == USB_HID_REPORT_ID_NKRO) {
            len = (uint16_t)(1U + KEYMAP_NKRO_BYTES);
        } else if (report_id == USB_HID_REPORT_ID_SYS || report_id == USB_HID_REPORT_ID_CONS) {
            len = 2U;
        }
        if (reqlen < len) {
            len = reqlen;
        }
        for (i = 0U; i < len; ++i) {
            buffer[i] = 0U;
        }
        return len;
    }
    return 0U;
}

void tud_hid_set_report_cb(
    uint8_t instance,
    uint8_t report_id,
    hid_report_type_t report_type,
    const uint8_t *buffer,
    uint16_t bufsize
) {
    if (buffer == 0) {
        return;
    }
    if (instance == USB_ITF_SHARED_HID && report_type == HID_REPORT_TYPE_OUTPUT && bufsize >= 1U) {
        (void)report_id;
        s_caps_led_on = (buffer[0] & 0x02U) != 0U;
    } else if (instance == USB_ITF_RAW_HID && report_type == HID_REPORT_TYPE_OUTPUT && bufsize == 32U && s_raw_rx_cb != 0) {
        s_raw_rx_cb(buffer);
    }
}

void tud_hid_set_protocol_cb(uint8_t instance, uint8_t protocol) {
    if (instance == USB_ITF_SHARED_HID) {
        s_boot_protocol = (protocol == HID_PROTOCOL_BOOT);
    }
}

void tud_hid_report_complete_cb(uint8_t instance, const uint8_t *report, uint16_t len) {
    (void)report;
    (void)len;
    usb_hid_pump();
    if (s_report_done_cb != 0) {
        s_report_done_cb(instance);
    }
}

void tud_suspend_cb(bool remote_wakeup_en) {
    s_usb_suspended = true;
#ifdef HOST_TEST
    s_test_bus_suspended = true;
#endif
    s_usb_remote_wakeup_en = remote_wakeup_en;
    vial_hid_force_lock();
    if (s_suspend_cb != 0) {
        s_suspend_cb(true, remote_wakeup_en);
    }
}

void tud_resume_cb(void) {
    s_usb_suspended = false;
#ifdef HOST_TEST
    s_test_bus_suspended = false;
#endif
    s_usb_remote_wakeup_en = false;
    if (s_suspend_cb != 0) {
        s_suspend_cb(false, false);
    }
}

void tud_mount_cb(void) {
    s_usb_suspended = false;
    s_usb_remote_wakeup_en = false;
    s_boot_protocol = false;
    s_shared_cnt = 0U;
    s_raw_cnt = 0U;
#ifdef HOST_TEST
    s_test_mounted = true;
    s_test_bus_suspended = false;
#endif
    vial_hid_force_lock();
}

void tud_umount_cb(void) {
    usb_desc_clear_host_state();
    s_shared_cnt = 0U;
    s_raw_cnt = 0U;
#ifdef HOST_TEST
    s_test_mounted = false;
#endif
    vial_hid_force_lock();
}

#ifndef HOST_TEST
void OTG_FS_IRQHandler(void) {
    tud_int_handler(0U);
}

void usb_stack_start(void) {
    usb_desc_clear_host_state();
    s_shared_cnt = 0U;
    s_raw_cnt = 0U;
    gpio_cfg(PIN_USB_DM, GPIO_MODE_AF, GPIO_PULL_NONE, GPIO_SPEED_HIGH, 10U);
    gpio_cfg(PIN_USB_DP, GPIO_MODE_AF, GPIO_PULL_NONE, GPIO_SPEED_HIGH, 10U);
    RCC->AHB2ENR |= RCC_AHB2ENR_OTGFSEN;
    RCC->AHB2RSTR |= RCC_AHB2RSTR_OTGFSRST;
    RCC->AHB2RSTR &= ~RCC_AHB2RSTR_OTGFSRST;
    __DSB();
    USB_OTG_FS->GCCFG |= USB_OTG_GCCFG_NOVBUSSENS;
    tusb_init();
    USB_OTG_FS->GCCFG |= USB_OTG_GCCFG_NOVBUSSENS;
}

void usb_stack_stop(void) {
    usb_desc_clear_host_state();
    s_shared_cnt = 0U;
    s_raw_cnt = 0U;
    vial_hid_force_lock();
    NVIC_DisableIRQ(OTG_FS_IRQn);
    NVIC_ClearPendingIRQ(OTG_FS_IRQn);
    tud_deinit(0U);
    clock_enter_ble_16mhz();
    gpio_cfg(PIN_USB_DM, GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    gpio_cfg(PIN_USB_DP, GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
}
#else
void usb_stack_start(void) {
    usb_desc_clear_host_state();
    s_shared_cnt = 0U;
    s_raw_cnt = 0U;
}

void usb_stack_stop(void) {
    usb_desc_clear_host_state();
    s_shared_cnt = 0U;
    s_raw_cnt = 0U;
    vial_hid_force_lock();
    clock_enter_ble_16mhz();
}
#endif

bool usb_desc_is_mounted(void) {
#ifndef HOST_TEST
    return tud_mounted();
#else
    return s_test_mounted;
#endif
}

bool usb_desc_is_ready(void) {
#ifndef HOST_TEST
    return tud_ready();
#else
    return s_test_mounted && !s_usb_suspended;
#endif
}

bool usb_desc_is_suspended(void) {
#ifndef HOST_TEST
    return s_usb_suspended && tud_suspended();
#else
    return s_usb_suspended && s_test_bus_suspended;
#endif
}

bool usb_desc_remote_wakeup_en(void) {
    return s_usb_remote_wakeup_en;
}

bool usb_desc_caps_led_on(void) {
    return s_caps_led_on;
}

bool usb_desc_boot_protocol(void) {
    return s_boot_protocol;
}

void usb_desc_set_raw_rx_cb(usb_raw_rx_cb_t cb) {
    s_raw_rx_cb = cb;
}

void usb_desc_set_suspend_cb(usb_suspend_cb_t cb) {
    s_suspend_cb = cb;
}

void usb_desc_set_report_complete_cb(usb_report_done_cb_t cb) {
    s_report_done_cb = cb;
}

void usb_desc_clear_host_state(void) {
    s_usb_suspended = false;
    s_usb_remote_wakeup_en = false;
    s_caps_led_on = false;
    s_boot_protocol = false;
}

uint16_t usb_desc_get_shared_report_desc(const uint8_t **out_ptr) {
    if (out_ptr != 0) {
        *out_ptr = s_shared_hid_report_desc;
    }
    return (uint16_t)sizeof(s_shared_hid_report_desc);
}

uint16_t usb_desc_get_raw_report_desc(const uint8_t **out_ptr) {
    if (out_ptr != 0) {
        *out_ptr = s_raw_hid_report_desc;
    }
    return (uint16_t)sizeof(s_raw_hid_report_desc);
}

static bool shared_entry_is_release(const usb_shared_fifo_entry_t *e) {
    uint8_t i;

    for (i = 0U; i < e->len; ++i) {
        if (e->data[i] != 0U) {
            return false;
        }
    }
    return true;
}

static void shared_q_remove(uint8_t idx) {
    uint8_t rem;

    if (idx >= s_shared_cnt) {
        return;
    }
    rem = (uint8_t)(s_shared_cnt - idx - 1U);
    if (rem > 0U) {
        memmove(&s_shared_q[idx], &s_shared_q[idx + 1U], (size_t)rem * sizeof(usb_shared_fifo_entry_t));
    }
    s_shared_cnt--;
}

static void shared_q_push(const usb_shared_fifo_entry_t *entry) {
    bool is_rel = shared_entry_is_release(entry);

    if (s_shared_cnt >= USB_SHARED_FIFO_CAP) {
        uint8_t i;
        bool freed = false;

        for (i = 0U; (uint8_t)(i + 1U) < s_shared_cnt; ++i) {
            if (!shared_entry_is_release(&s_shared_q[i])
             && shared_entry_is_release(&s_shared_q[i + 1U])
             && s_shared_q[i].report_id == s_shared_q[i + 1U].report_id) {
                shared_q_remove((uint8_t)(i + 1U));
                shared_q_remove(i);
                s_shared_drops++;
                freed = true;
                break;
            }
        }
        if (!freed) {
            if (is_rel) {
                bool removed = false;
                for (i = 0U; i < s_shared_cnt; ++i) {
                    if (!shared_entry_is_release(&s_shared_q[i])) {
                        shared_q_remove(i);
                        s_shared_drops++;
                        removed = true;
                        break;
                    }
                }
                if (!removed) {
                    shared_q_remove(0U);
                    s_shared_drops++;
                }
            } else {
                uint8_t idx = (uint8_t)(s_shared_cnt - 1U);
                for (i = s_shared_cnt; i > 0U; --i) {
                    if (s_shared_q[i - 1U].report_id == entry->report_id) {
                        idx = (uint8_t)(i - 1U);
                        break;
                    }
                }
                s_shared_q[idx] = *entry;
                s_shared_drops++;
                return;
            }
        }
    }
    s_shared_q[s_shared_cnt] = *entry;
    s_shared_cnt++;
}

void usb_hid_fifo_init(void) {
    s_shared_cnt = 0U;
    s_raw_cnt = 0U;
    s_shared_drops = 0UL;
#ifdef HOST_TEST
    s_test_mounted = true;
    s_test_bus_suspended = false;
    s_test_shared_ready = true;
    s_test_raw_ready = true;
    s_test_shared_log_cnt = 0U;
    s_test_raw_log_cnt = 0U;
#endif
}

void usb_hid_queue_keyboard(bool nkro, uint8_t mods, const uint8_t keys[6], const uint8_t nkro_bits[21]) {
    usb_shared_fifo_entry_t e;
    uint8_t i;

    if (!usb_desc_is_mounted()) {
        return;
    }
    memset(&e, 0, sizeof(e));
    if (s_boot_protocol || !nkro) {
        e.report_id = s_boot_protocol ? 0U : USB_HID_REPORT_ID_6KRO;
        e.len = 8U;
        e.data[0] = mods;
        e.data[1] = 0U;
        if (keys != 0) {
            for (i = 0U; i < 6U; ++i) {
                e.data[2U + i] = keys[i];
            }
        }
    } else {
        e.report_id = USB_HID_REPORT_ID_NKRO;
        e.len = 22U;
        e.data[0] = mods;
        if (nkro_bits != 0) {
            memcpy(&e.data[1], nkro_bits, 21U);
        }
    }
    shared_q_push(&e);
}

void usb_hid_queue_consumer(uint16_t usage) {
    usb_shared_fifo_entry_t e;

    if (!usb_desc_is_mounted()) {
        return;
    }
    memset(&e, 0, sizeof(e));
    e.report_id = USB_HID_REPORT_ID_CONS;
    e.len = 2U;
    e.data[0] = (uint8_t)(usage & 0xFFU);
    e.data[1] = (uint8_t)((usage >> 8U) & 0xFFU);
    shared_q_push(&e);
}

void usb_hid_queue_system(uint16_t usage) {
    usb_shared_fifo_entry_t e;

    if (!usb_desc_is_mounted()) {
        return;
    }
    memset(&e, 0, sizeof(e));
    e.report_id = USB_HID_REPORT_ID_SYS;
    e.len = 2U;
    e.data[0] = (uint8_t)(usage & 0xFFU);
    e.data[1] = (uint8_t)((usage >> 8U) & 0xFFU);
    shared_q_push(&e);
}

void usb_hid_queue_raw(const uint8_t pkt[32]) {
    if (pkt == 0 || !usb_desc_is_mounted()) {
        return;
    }
    if (s_raw_cnt >= USB_RAW_FIFO_CAP) {
        memmove(&s_raw_q[0], &s_raw_q[1], (size_t)(USB_RAW_FIFO_CAP - 1U) * sizeof(usb_raw_fifo_entry_t));
        s_raw_cnt = USB_RAW_FIFO_CAP - 1U;
    }
    memcpy(s_raw_q[s_raw_cnt].pkt, pkt, 32U);
    s_raw_cnt++;
}

void usb_hid_pump(void) {
    if (!usb_desc_is_ready()) {
        return;
    }
#ifndef HOST_TEST
    if (s_shared_cnt > 0U && tud_hid_n_ready(USB_ITF_SHARED_HID)) {
        if (tud_hid_n_report(USB_ITF_SHARED_HID, s_shared_q[0].report_id, s_shared_q[0].data, s_shared_q[0].len)) {
            shared_q_remove(0U);
        }
    }
    if (s_raw_cnt > 0U && tud_hid_n_ready(USB_ITF_RAW_HID)) {
        if (tud_hid_n_report(USB_ITF_RAW_HID, 0U, s_raw_q[0].pkt, 32U)) {
            uint8_t rem = (uint8_t)(s_raw_cnt - 1U);
            if (rem > 0U) {
                memmove(&s_raw_q[0], &s_raw_q[1], (size_t)rem * sizeof(usb_raw_fifo_entry_t));
            }
            s_raw_cnt--;
        }
    }
#else
    if (s_shared_cnt > 0U && s_test_shared_ready) {
        if (s_test_shared_log_cnt < 32U) {
            s_test_shared_log[s_test_shared_log_cnt] = s_shared_q[0];
            s_test_shared_log_cnt++;
        }
        shared_q_remove(0U);
    }
    if (s_raw_cnt > 0U && s_test_raw_ready) {
        if (s_test_raw_log_cnt < 16U) {
            s_test_raw_log[s_test_raw_log_cnt] = s_raw_q[0];
            s_test_raw_log_cnt++;
        }
        if (s_raw_cnt > 1U) {
            memmove(&s_raw_q[0], &s_raw_q[1], (size_t)(s_raw_cnt - 1U) * sizeof(usb_raw_fifo_entry_t));
        }
        s_raw_cnt--;
    }
#endif
}

bool usb_hid_tx_busy(void) {
    if (!usb_desc_is_ready()) {
        return false;
    }
    return (s_shared_cnt > 0U) || (s_raw_cnt > 0U);
}

void usb_hid_flush_empty(bool nkro) {
    static const uint8_t zkeys[6] = { 0 };
    static const uint8_t znkro[21] = { 0 };

    usb_hid_queue_keyboard(nkro, 0U, zkeys, znkro);
    if (!s_boot_protocol) {
        usb_hid_queue_consumer(0U);
        usb_hid_queue_system(0U);
    }
    usb_hid_pump();
}

#ifdef HOST_TEST
void usb_hid_test_set_mounted(bool mounted) {
    s_test_mounted = mounted;
}

void usb_hid_test_bus_reset(void) {
    s_test_mounted = false;
    s_test_bus_suspended = false;
}

void usb_hid_test_set_ready(bool shared_ready, bool raw_ready) {
    s_test_shared_ready = shared_ready;
    s_test_raw_ready = raw_ready;
}

void usb_hid_test_set_boot_protocol(bool boot) {
    s_boot_protocol = boot;
}

bool usb_hid_test_take_shared(uint8_t *report_id_out, uint8_t *len_out, uint8_t data_out[22]) {
    if (s_test_shared_log_cnt == 0U) {
        return false;
    }
    if (report_id_out != 0) {
        *report_id_out = s_test_shared_log[0].report_id;
    }
    if (len_out != 0) {
        *len_out = s_test_shared_log[0].len;
    }
    if (data_out != 0) {
        memcpy(data_out, s_test_shared_log[0].data, 22U);
    }
    if (s_test_shared_log_cnt > 1U) {
        memmove(
            &s_test_shared_log[0],
            &s_test_shared_log[1],
            (size_t)(s_test_shared_log_cnt - 1U) * sizeof(usb_shared_fifo_entry_t)
        );
    }
    s_test_shared_log_cnt--;
    return true;
}

bool usb_hid_test_take_raw(uint8_t pkt_out[32]) {
    if (s_test_raw_log_cnt == 0U) {
        return false;
    }
    if (pkt_out != 0) {
        memcpy(pkt_out, s_test_raw_log[0].pkt, 32U);
    }
    if (s_test_raw_log_cnt > 1U) {
        memmove(
            &s_test_raw_log[0],
            &s_test_raw_log[1],
            (size_t)(s_test_raw_log_cnt - 1U) * sizeof(usb_raw_fifo_entry_t)
        );
    }
    s_test_raw_log_cnt--;
    return true;
}

uint32_t usb_hid_test_shared_drops(void) {
    return s_shared_drops;
}
#endif
