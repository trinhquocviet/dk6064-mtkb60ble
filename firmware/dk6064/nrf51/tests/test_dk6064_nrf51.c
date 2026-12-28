#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "ble_hid.h"
#include "board_nrf51.h"
#include "bond_store.h"
#include "policy.h"
#include "power_off.h"
#include "report_fifo.h"
#include "sd_mock.h"
#include "uart_proto.h"

static void test_dk6064_board_identity_and_led_off(void) {
    uart_cmd_t cmd;
    uint8_t tx[64];
    uint16_t tx_n;

    assert(PIN_WK == 0U && PIN_UART_TX == 11U && PIN_UART_RX == 9U);
    assert(BOARD_NRF_LED == 0 && BOARD_WK_PULSE == 1);
    assert(BOARD_NAME_LEN == 6U);

    sd_mock_reset();
#if defined(ENABLE_RF24) && ENABLE_RF24
    rf24_mock_reset();
#endif
    uart_proto_test_reset();
    bond_store_test_reset(true);
    power_off_test_reset();
    uart_proto_init();
    bond_store_init();
    power_off_init();
    ble_hid_init();

    assert(g_sd_mock.dev_name_len == 8U);
    assert(memcmp(g_sd_mock.dev_name, "DK6064-1", 8U) == 0);
    assert(g_sd_mock.adv_running && g_sd_mock.adv_fast);
    assert(!power_off_test_led_state());

    power_off_test_advance_ticks(200UL);
    (void)ble_hid_tick_led();
    assert(!power_off_test_led_state());

    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_QUERY_MODE;
    ble_hid_handle_cmd(&cmd);
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 4U && tx[0] == 0xFDU && tx[1] == 0x03U && tx[2] == 0x00U && tx[3] == 0xFFU);

#if defined(ENABLE_RF24) && ENABLE_RF24
    cmd.type = UART_MSG_RF_24G;
    ble_hid_handle_cmd(&cmd);
    assert(ble_hid_is_rf24_active());
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 8U && tx[0] == 0xFDU && tx[1] == 0x03U && tx[2] == UART_MODE_RF24 && tx[3] == 0xFFU);

    cmd.type = UART_MSG_SET_CH;
    cmd.channel = 1U;
    ble_hid_handle_cmd(&cmd);
    assert(!ble_hid_is_rf24_active());
    assert(bond_store_get_active_ch() == 1U);
    assert(g_sd_mock.dev_name_len == 8U && memcmp(g_sd_mock.dev_name, "DK6064-2", 8U) == 0);
#endif

    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_SET_CH;
    cmd.channel = 2U;
    ble_hid_handle_cmd(&cmd);
    assert(bond_store_get_active_ch() == 2U);
    assert(g_sd_mock.dev_name_len == 8U && memcmp(g_sd_mock.dev_name, "DK6064-3", 8U) == 0);
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n >= 4U && tx[tx_n - 4U] == 0xFDU && tx[tx_n - 3U] == 0x03U && tx[tx_n - 2U] == 0x02U && tx[tx_n - 1U] == 0xFFU);
}

int main(void) {
    test_dk6064_board_identity_and_led_off();
    printf("test_dk6064_nrf51 (rf24=%d): PASS\n", ENABLE_RF24);
    return 0;
}
