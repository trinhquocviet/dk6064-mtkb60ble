#include "nrf51_hal.h"
#include "rf24_core.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t channel;
    uint8_t tx_addr[RF24_ADDR_LEN];
    rf24_radio_cfg_t radio_cfg;
    uint8_t ch_history[64];
    size_t ch_hist_len;
    uint8_t tx_packets[32][RF24_ESB_MAX_PAYLOAD];
    uint8_t tx_lens[32];
    size_t tx_count;
    rf24_err_t next_tx_errs[16];
    size_t tx_err_idx;
    size_t tx_err_count;
    uint8_t scripted_acks[8][RF24_ESB_MAX_PAYLOAD];
    uint8_t scripted_ack_lens[8];
    size_t ack_idx;
    size_t ack_count;
    bool has_nv;
    rf24_nv_state_t nv;
    size_t save_count;
    uint32_t now;
} old_env_t;

static rf24_err_t old_set_channel(void *ctx, uint8_t ch) {
    old_env_t *e = (old_env_t *)ctx;
    e->channel = ch;
    if (e->ch_hist_len < 64U) {
        e->ch_history[e->ch_hist_len++] = ch;
    }
    return RF24_OK;
}

static rf24_err_t old_set_addr(void *ctx, const uint8_t addr[RF24_ADDR_LEN]) {
    memcpy(((old_env_t *)ctx)->tx_addr, addr, RF24_ADDR_LEN);
    return RF24_OK;
}

static rf24_err_t old_set_cfg(void *ctx, const rf24_radio_cfg_t *cfg) {
    ((old_env_t *)ctx)->radio_cfg = *cfg;
    return RF24_OK;
}

static rf24_err_t old_tx(void *ctx,
                         const uint8_t *tx,
                         uint8_t tx_len,
                         uint8_t pid,
                         uint8_t max_tries,
                         uint8_t *ack_rx,
                         uint8_t ack_max,
                         uint8_t *ack_len) {
    (void)max_tries;
    old_env_t *e = (old_env_t *)ctx;
    (void)pid;
    e->now += 2UL;
    if (e->tx_err_idx < e->tx_err_count) {
        rf24_err_t err = e->next_tx_errs[e->tx_err_idx++];
        if (err != RF24_OK) {
            return err;
        }
    }
    if (e->tx_count < 32U) {
        memcpy(e->tx_packets[e->tx_count], tx, tx_len);
        e->tx_lens[e->tx_count] = tx_len;
        e->tx_count++;
    }
    *ack_len = 0U;
    if (e->ack_idx < e->ack_count) {
        uint8_t len = e->scripted_ack_lens[e->ack_idx++];
        if (len <= ack_max) {
            memcpy(ack_rx, e->scripted_acks[e->ack_idx - 1U], len);
        }
        *ack_len = len;
    }
    return RF24_OK;
}

static uint32_t old_now_ms(void *ctx) {
    return ((old_env_t *)ctx)->now;
}

static rf24_err_t old_load(void *ctx, rf24_nv_state_t *out) {
    old_env_t *e = (old_env_t *)ctx;
    if (!e->has_nv) {
        memset(out, 0xFF, sizeof(*out));
        return RF24_OK;
    }
    *out = e->nv;
    return RF24_OK;
}

static rf24_err_t old_save(void *ctx, const rf24_nv_state_t *in) {
    old_env_t *e = (old_env_t *)ctx;
    e->nv = *in;
    e->has_nv = true;
    e->save_count++;
    return RF24_OK;
}

static void init_old(old_env_t *e, rf24_hal_t *hal) {
    memset(e, 0, sizeof(*e));
    memset(hal, 0, sizeof(*hal));
    hal->ctx = e;
    hal->set_channel = old_set_channel;
    hal->set_tx_addr = old_set_addr;
    hal->set_radio_cfg = old_set_cfg;
    hal->tx_packet = old_tx;
    hal->now_ms = old_now_ms;
    hal->store_load = old_load;
    hal->store_save = old_save;
}

static void test_old_receiver_protocol_and_nv_mode(void) {
    static const uint8_t legacy_addr[5] = { 0xC2U, 0xC2U, 0xC2U, 0xC2U, 0xC3U };
    old_env_t e;
    rf24_hal_t hal;
    rf24_core_t core;
    rf24_runner_t runner;
    rf24_kbd_report_t rep = { .mods = 0x04U, .reserved = 0x99U, .keys = { 0x1EU, 0U, 0U, 0U, 0U, 0U } };
    uint8_t ack_out[8];
    uint8_t ack_len;
    bool led_on = false;
    uint32_t wait_ms = 0UL;

    init_old(&e, &hal);
    memset(&e.nv, 0, sizeof(e.nv));
    e.nv.magic = RF24_NV_MAGIC;
    e.nv.version = 1U;
    e.nv.rx_type = (uint8_t)RF24_RX_LOGITECH_UNIFYING;
    e.nv.crc32 = rf24_crc32(&e.nv, offsetof(rf24_nv_state_t, crc32));
    e.has_nv = true;

    assert(rf24_core_init(&core, &hal, NULL) == RF24_OK);
    assert(rf24_core_get_rx_type(&core) == RF24_RX_LEGACY);
    assert(!rf24_core_saved_mode(&core));
    assert(memcmp(e.tx_addr, legacy_addr, 5U) == 0);
    assert(e.channel == 26U);
    assert(e.radio_cfg.bitrate == RF24_BITRATE_1MBPS);
    assert(e.radio_cfg.crc_mode == RF24_CRC_8BIT);
    assert(e.radio_cfg.proto_mode == RF24_PROTO_FIXED);
    assert(e.radio_cfg.ard_us == 500U);
    assert(e.radio_cfg.arc == 15U);

    assert(rf24_core_set_saved_mode(&core, true) == RF24_OK);
    assert(e.save_count == 1U);
    assert(rf24_core_set_saved_mode(&core, true) == RF24_OK);
    assert(e.save_count == 1U);
    assert(nrf51_hal_nv_record_is_rf24(&e.nv));

    assert(rf24_core_start_pairing(&core) == RF24_ERR_UNSUPPORTED);
    assert(rf24_core_send_media(&core, 0x00E9U) == RF24_ERR_UNSUPPORTED);
    assert(rf24_core_send_keepalive(&core, 100U) == RF24_ERR_UNSUPPORTED);
    assert(rf24_core_reconnect(&core, 100U) == RF24_ERR_UNSUPPORTED);
    assert(rf24_core_wipe_keys(&core) == RF24_ERR_UNSUPPORTED);
    assert(!rf24_core_is_paired(&core));
    assert(!rf24_core_is_pairing(&core));
    assert(rf24_core_counter(&core) == 0UL);

    e.ch_hist_len = 0U;
    e.next_tx_errs[0] = RF24_ERR_TX_NO_ACK;
    e.next_tx_errs[1] = RF24_ERR_TX_NO_ACK;
    e.next_tx_errs[2] = RF24_OK;
    e.tx_err_count = 3U;
    e.tx_err_idx = 0U;
    e.scripted_acks[0][0] = 0xAAU;
    e.scripted_acks[0][1] = 0x55U;
    e.scripted_ack_lens[0] = 2U;
    e.ack_count = 1U;
    e.ack_idx = 0U;

    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(e.ch_hist_len == 2U);
    assert(e.ch_history[0] == 20U && e.ch_history[1] == 21U);
    assert(e.tx_count == 1U && e.tx_lens[0] == 8U);
    assert(e.tx_packets[0][0] == 0x04U && e.tx_packets[0][1] == 0x00U && e.tx_packets[0][2] == 0x1EU);

    ack_len = legacy_last_ack(&core.legacy, ack_out, sizeof(ack_out));
    assert(ack_len == 2U && ack_out[0] == 0xAAU && ack_out[1] == 0x55U);

    e.next_tx_errs[0] = RF24_ERR_TX_NO_ACK;
    e.next_tx_errs[1] = RF24_ERR_TX_NO_ACK;
    e.next_tx_errs[2] = RF24_ERR_TX_NO_ACK;
    e.next_tx_errs[3] = RF24_ERR_TX_NO_ACK;
    e.next_tx_errs[4] = RF24_ERR_TX_NO_ACK;
    e.next_tx_errs[5] = RF24_ERR_TX_NO_ACK;
    e.tx_err_count = 6U;
    e.tx_err_idx = 0U;
    e.ch_hist_len = 0U;
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_TX_NO_ACK);
    assert(e.ch_hist_len == 5U);
    assert(e.ch_history[0] == 23U && e.ch_history[1] == 24U && e.ch_history[2] == 26U &&
           e.ch_history[3] == 20U && e.ch_history[4] == 21U);

    e.tx_err_count = 0U;
    e.tx_count = 0U;
    rf24_runner_init(&runner, &core, 100UL);
    assert(rf24_runner_on_enter(&runner, 100UL, true) == RF24_OK);
    assert(rf24_runner_led_step(&runner, 100UL, &led_on, &wait_ms) && led_on && wait_ms == RF24_LED_CONN_ON_MS);
    assert(!rf24_runner_led_step(&runner, 100UL + RF24_LED_CONN_ON_MS, &led_on, &wait_ms) && !led_on);
    assert(rf24_runner_enqueue_keyboard(&runner, &rep, 200UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 200UL) == RF24_OK);
    assert(e.tx_count == 1U && e.tx_packets[0][0] == 0x04U);
    rf24_runner_on_sleep(&runner);
    assert(e.tx_count == 2U && e.tx_packets[1][0] == 0x00U && e.tx_packets[1][2] == 0x00U);
}

static void test_legacy_direct_and_error_paths(void) {
    old_env_t e;
    rf24_hal_t hal;
    rf24_hal_t bad_hal;
    legacy_ctx_t lctx;
    rf24_core_t core;
    rf24_kbd_report_t rep = { .mods = 0x02U, .reserved = 0xFFU, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    uint8_t out[RF24_KBD_PAYLOAD_LEN];

    init_old(&e, &hal);
    assert(rf24_hal_valid(&hal));
    bad_hal = hal;
    bad_hal.store_save = NULL;
    assert(!rf24_hal_valid(&bad_hal));

    assert(legacy_build_kbd_payload(NULL, out) == RF24_ERR_INVALID_ARG);
    assert(legacy_build_kbd_payload(&rep, NULL) == RF24_ERR_INVALID_ARG);
    assert(legacy_build_kbd_payload(&rep, out) == RF24_OK);
    assert(out[0] == 0x02U && out[1] == 0x00U && out[2] == 0x04U);

    memset(&lctx, 0, sizeof(lctx));
    assert(legacy_send_keyboard(&lctx, &rep) == RF24_ERR_INVALID_STATE);
    assert(legacy_resend_keyboard(&lctx, &rep) == RF24_ERR_INVALID_STATE);
    assert(legacy_init(NULL, &hal) == RF24_ERR_INVALID_ARG);
    assert(legacy_init(&lctx, &hal) == RF24_OK);
    assert(legacy_send_keyboard(&lctx, &rep) == RF24_OK);
    assert(legacy_resend_keyboard(&lctx, &rep) == RF24_OK);
    assert(legacy_send_media(&lctx, 0x00E9U) == RF24_ERR_UNSUPPORTED);

    assert(rf24_core_init(&core, &hal, NULL) == RF24_OK);
    assert(rf24_core_resend_keyboard(&core, &rep) == RF24_OK);
    assert(rf24_core_set_keepalive(&core, 100U) == RF24_ERR_UNSUPPORTED);
    rf24_core_clear_pending_kbd(&core);
}

int main(void) {
    test_old_receiver_protocol_and_nv_mode();
    test_legacy_direct_and_error_paths();
    printf("test_rf24_old: PASS (2/2 suites; build-time RECEIVER=old verified without Unifying/key code)\n");
    return 0;
}
