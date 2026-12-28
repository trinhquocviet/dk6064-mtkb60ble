#include "ble_hid.h"
#include "bond_store.h"
#include "power_off.h"
#include "radio_update.h"
#include "uart_proto.h"

#include "nrf.h"
#include "nrf_soc.h"

int main(void) {
    uart_cmd_t cmd;

    uart_proto_init();
    bond_store_init();
    ble_hid_init();
    power_off_init();

    for (;;) {
        uint32_t led_wake;

        ble_hid_poll_events();
        while (uart_proto_pop_cmd(&cmd)) {
#if BOARD_WK_PULSE
            if (power_off_pulse_on_cmd(&cmd)) {
                continue;
            }
#endif
            ble_hid_handle_cmd(&cmd);
        }
#if defined(ENABLE_RF24) && ENABLE_RF24
        if (ble_hid_is_sd_enabled()) {
            bond_store_poll();
        }
#else
        bond_store_poll();
#endif
        radio_update_poll();
        uart_proto_expire_stale(power_off_ticks());
        uart_proto_service_idle(power_off_ticks());

#if defined(ENABLE_RF24) && ENABLE_RF24
        if (power_off_should_sleep(uart_proto_is_idle(), ble_hid_is_sd_enabled() && bond_store_is_busy())) {
#else
        if (power_off_should_sleep(uart_proto_is_idle(), bond_store_is_busy())) {
#endif
            ble_hid_prepare_sleep();
            if (!power_off_commit_system_off()) {
                ble_hid_resume_from_abort();
                led_wake = ble_hid_tick_led();
                if (led_wake > 0UL && power_off_wk_is_high()) {
                    power_off_schedule_wake(led_wake);
                }
            }
        } else {
            led_wake = ble_hid_tick_led();
            if (led_wake > 0UL && power_off_wk_is_high()) {
                power_off_schedule_wake(led_wake);
            }
        }

#if defined(ENABLE_RF24) && ENABLE_RF24
        if (ble_hid_is_sd_enabled()) {
            (void)sd_app_evt_wait();
        } else {
            __WFE();
        }
#else
        (void)sd_app_evt_wait();
#endif
    }
}
