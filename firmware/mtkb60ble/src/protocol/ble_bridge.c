#include "protocol/ble_bridge.h"

#ifndef HOST_TEST
#include "hal/uart_ble.h"
#endif

static ble_tx_sink_fn s_custom_sink = NULL;
static uint32_t s_tx_frames = 0U;

static void emit_frame(const uint8_t *buf, size_t len) {
    s_tx_frames++;
    if (s_custom_sink != NULL) {
        s_custom_sink(buf, len);
        return;
    }
#ifndef HOST_TEST
    uart_ble_write(buf, len);
#endif
}

void ble_bridge_set_tx_sink(ble_tx_sink_fn sink) {
    s_custom_sink = sink;
}

void ble_bridge_send_keyboard(uint8_t mods, const uint8_t keys[6]) {
    uint8_t frame[11] = {
        0xFDU, 0x00U, mods, 0x00U,
        keys[0], keys[1], keys[2], keys[3], keys[4], keys[5],
        0xFFU
    };
    emit_frame(frame, sizeof(frame));
}

void ble_bridge_send_consumer(uint16_t usage) {
    uint8_t frame[5] = {
        0xFDU, 0x0BU,
        (uint8_t)(usage & 0xFFU),
        (uint8_t)((usage >> 8) & 0xFFU),
        0xFFU
    };
    emit_frame(frame, sizeof(frame));
}

void ble_bridge_send_system(uint16_t usage) {
    uint8_t frame[5] = {
        0xFDU, 0x0CU,
        (uint8_t)(usage & 0xFFU),
        (uint8_t)((usage >> 8) & 0xFFU),
        0xFFU
    };
    emit_frame(frame, sizeof(frame));
}

void ble_bridge_send_cmd(uint8_t cmd) {
    uint8_t frame[11] = {
        0xFDU, cmd,
        0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U,
        0xFFU
    };
    emit_frame(frame, sizeof(frame));
}

void ble_bridge_send_battery(uint8_t pct) {
    uint8_t frame[5] = {
        0xFDU, 0x0DU, pct, 0x00U, 0xFFU
    };
    emit_frame(frame, sizeof(frame));
}

bool ble_bridge_poll_rx(bool *out_caps_on) {
    bool updated = false;
#ifndef HOST_TEST
    static uint8_t state = 0U;
    static uint8_t flag = 0U;
    static uint8_t val = 0U;
    uint8_t b = 0U;

    while (uart_ble_read_byte(&b)) {
        if (b == 0xFDU) {
            state = 1U;
            continue;
        }
        if (state == 1U) {
            flag = b;
            state = 2U;
            continue;
        }
        if (state == 2U) {
            val = b;
            state = 3U;
            continue;
        }
        if (state == 3U) {
            if (b == 0xFFU && flag == 1U && out_caps_on != NULL) {
                *out_caps_on = (val != 0U);
                updated = true;
            }
            state = 0U;
            continue;
        }
        if (state == 0U && (b >= 1U && b <= 3U)) {
            flag = b;
            state = 10U;
        } else if (state == 10U) {
            if (flag == 1U && b <= 1U && out_caps_on != NULL) {
                *out_caps_on = (b != 0U);
                updated = true;
            }
            state = 0U;
        }
    }
#else
    (void)out_caps_on;
#endif
    return updated;
}

uint32_t ble_bridge_get_tx_count(void) {
    return s_tx_frames;
}
