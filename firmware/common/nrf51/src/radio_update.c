#include "radio_update.h"
#include "ble_hid.h"
#include "bond_store.h"
#include "uart_proto.h"

#include "nrf.h"
#include "nrf_nvic.h"
#include "nrf_soc.h"

static uint8_t s_mark = 0U;

#ifndef HOST_TEST
#define RECORD ((const radio_image_record_t *)(uintptr_t)RADIO_RECORD_ADDR)
#else
radio_image_record_t radio_update_test_record;
#define RECORD (&radio_update_test_record)

void radio_update_test_reset(void) {
    s_mark = 0U;
}
#endif

uint8_t radio_update_image_state(void) {
    if (RECORD->header.magic != RADIO_IMAGE_MAGIC) {
        return RADIO_STATE_NONE;
    }
    return (RECORD->confirmed == RADIO_CONFIRM_MAGIC) ? RADIO_STATE_CONFIRMED : RADIO_STATE_TRIAL;
}

void radio_update_handle(uint8_t op) {
    if (op == RADIO_OP_INFO) {
        (void)uart_proto_send_radio_info(radio_update_image_state());
    } else if (op == RADIO_OP_ENTER) {
        s_mark = RADIO_GPREGRET_ENTER;
    } else if (op == RADIO_OP_CONFIRM && radio_update_image_state() == RADIO_STATE_TRIAL) {
        s_mark = RADIO_GPREGRET_CONFIRM;
    }
}

void radio_update_poll(void) {
    if (s_mark == 0U) {
        return;
    }
    if (ble_hid_is_sd_enabled()) {
        if (bond_store_is_busy()) {
            return;
        }
        (void)sd_power_gpregret_clr(0xFFUL);
        (void)sd_power_gpregret_set(s_mark);
        (void)sd_nvic_SystemReset();
        return;
    }
    bond_store_commit_offline();
    NRF_POWER->GPREGRET = s_mark;
    NVIC_SystemReset();
}
