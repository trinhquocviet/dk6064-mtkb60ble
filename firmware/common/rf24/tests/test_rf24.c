#include "nrf51_hal.h"
#include "rf24_core.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static const uint8_t s_sbox[256] = {
    0x63U, 0x7cU, 0x77U, 0x7bU, 0xf2U, 0x6bU, 0x6fU, 0xc5U,
    0x30U, 0x01U, 0x67U, 0x2bU, 0xfeU, 0xd7U, 0xabU, 0x76U,
    0xcaU, 0x82U, 0xc9U, 0x7dU, 0xfaU, 0x59U, 0x47U, 0xf0U,
    0xadU, 0xd4U, 0xa2U, 0xafU, 0x9cU, 0xa4U, 0x72U, 0xc0U,
    0xb7U, 0xfdU, 0x93U, 0x26U, 0x36U, 0x3fU, 0xf7U, 0xccU,
    0x34U, 0xa5U, 0xe5U, 0xf1U, 0x71U, 0xd8U, 0x31U, 0x15U,
    0x04U, 0xc7U, 0x23U, 0xc3U, 0x18U, 0x96U, 0x05U, 0x9aU,
    0x07U, 0x12U, 0x80U, 0xe2U, 0xebU, 0x27U, 0xb2U, 0x75U,
    0x09U, 0x83U, 0x2cU, 0x1aU, 0x1bU, 0x6eU, 0x5aU, 0xa0U,
    0x52U, 0x3bU, 0xd6U, 0xb3U, 0x29U, 0xe3U, 0x2fU, 0x84U,
    0x53U, 0xd1U, 0x00U, 0xedU, 0x20U, 0xfcU, 0xb1U, 0x5bU,
    0x6aU, 0xcbU, 0xbeU, 0x39U, 0x4aU, 0x4cU, 0x58U, 0xcfU,
    0xd0U, 0xefU, 0xaaU, 0xfbU, 0x43U, 0x4dU, 0x33U, 0x85U,
    0x45U, 0xf9U, 0x02U, 0x7fU, 0x50U, 0x3cU, 0x9fU, 0xa8U,
    0x51U, 0xa3U, 0x40U, 0x8fU, 0x92U, 0x9dU, 0x38U, 0xf5U,
    0xbcU, 0xb6U, 0xdaU, 0x21U, 0x10U, 0xffU, 0xf3U, 0xd2U,
    0xcdU, 0x0cU, 0x13U, 0xecU, 0x5fU, 0x97U, 0x44U, 0x17U,
    0xc4U, 0xa7U, 0x7eU, 0x3dU, 0x64U, 0x5dU, 0x19U, 0x73U,
    0x60U, 0x81U, 0x4fU, 0xdcU, 0x22U, 0x2aU, 0x90U, 0x88U,
    0x46U, 0xeeU, 0xb8U, 0x14U, 0xdeU, 0x5eU, 0x0bU, 0xdbU,
    0xe0U, 0x32U, 0x3aU, 0x0aU, 0x49U, 0x06U, 0x24U, 0x5cU,
    0xc2U, 0xd3U, 0xacU, 0x62U, 0x91U, 0x95U, 0xe4U, 0x79U,
    0xe7U, 0xc8U, 0x37U, 0x6dU, 0x8dU, 0xd5U, 0x4eU, 0xa9U,
    0x6cU, 0x56U, 0xf4U, 0xeaU, 0x65U, 0x7aU, 0xaeU, 0x08U,
    0xbaU, 0x78U, 0x25U, 0x2eU, 0x1cU, 0xa6U, 0xb4U, 0xc6U,
    0xe8U, 0xddU, 0x74U, 0x1fU, 0x4bU, 0xbdU, 0x8bU, 0x8aU,
    0x70U, 0x3eU, 0xb5U, 0x66U, 0x48U, 0x03U, 0xf6U, 0x0eU,
    0x61U, 0x35U, 0x57U, 0xb9U, 0x86U, 0xc1U, 0x1dU, 0x9eU,
    0xe1U, 0xf8U, 0x98U, 0x11U, 0x69U, 0xd9U, 0x8eU, 0x94U,
    0x9bU, 0x1eU, 0x87U, 0xe9U, 0xceU, 0x55U, 0x28U, 0xdfU,
    0x8cU, 0xa1U, 0x89U, 0x0dU, 0xbfU, 0xe6U, 0x42U, 0x68U,
    0x41U, 0x99U, 0x2dU, 0x0fU, 0xb0U, 0x54U, 0xbbU, 0x16U
};

static uint8_t gf_mul2(uint8_t x) {
    return (uint8_t)((x << 1U) ^ (((x >> 7U) & 1U) * 0x1BU));
}

static void aes128_ecb_ref(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]) {
    static const uint8_t rcon[10] = {
        0x01U, 0x02U, 0x04U, 0x08U, 0x10U, 0x20U, 0x40U, 0x80U, 0x1BU, 0x36U
    };
    uint8_t rk[176];
    uint8_t st[16];
    uint8_t round;
    uint8_t i;

    memcpy(rk, key, 16U);
    for (round = 0U; round < 10U; round++) {
        uint8_t *prev = &rk[round * 16U];
        uint8_t *cur = &rk[(round + 1U) * 16U];
        cur[0] = (uint8_t)(prev[0] ^ s_sbox[prev[13]] ^ rcon[round]);
        cur[1] = (uint8_t)(prev[1] ^ s_sbox[prev[14]]);
        cur[2] = (uint8_t)(prev[2] ^ s_sbox[prev[15]]);
        cur[3] = (uint8_t)(prev[3] ^ s_sbox[prev[12]]);
        for (i = 4U; i < 16U; i++) {
            cur[i] = (uint8_t)(prev[i] ^ cur[i - 4U]);
        }
    }

    for (i = 0U; i < 16U; i++) {
        st[i] = (uint8_t)(in[i] ^ rk[i]);
    }

    for (round = 1U; round <= 10U; round++) {
        uint8_t tmp[16];
        for (i = 0U; i < 16U; i++) {
            st[i] = s_sbox[st[i]];
        }
        tmp[0] = st[0];
        tmp[1] = st[5];
        tmp[2] = st[10];
        tmp[3] = st[15];
        tmp[4] = st[4];
        tmp[5] = st[9];
        tmp[6] = st[14];
        tmp[7] = st[3];
        tmp[8] = st[8];
        tmp[9] = st[13];
        tmp[10] = st[2];
        tmp[11] = st[7];
        tmp[12] = st[12];
        tmp[13] = st[1];
        tmp[14] = st[6];
        tmp[15] = st[11];

        if (round < 10U) {
            for (i = 0U; i < 16U; i += 4U) {
                uint8_t a = tmp[i];
                uint8_t b = tmp[i + 1U];
                uint8_t c = tmp[i + 2U];
                uint8_t d = tmp[i + 3U];
                uint8_t t = (uint8_t)(a ^ b ^ c ^ d);
                st[i] = (uint8_t)(a ^ t ^ gf_mul2((uint8_t)(a ^ b)));
                st[i + 1U] = (uint8_t)(b ^ t ^ gf_mul2((uint8_t)(b ^ c)));
                st[i + 2U] = (uint8_t)(c ^ t ^ gf_mul2((uint8_t)(c ^ d)));
                st[i + 3U] = (uint8_t)(d ^ t ^ gf_mul2((uint8_t)(d ^ a)));
            }
        } else {
            memcpy(st, tmp, 16U);
        }

        for (i = 0U; i < 16U; i++) {
            st[i] ^= rk[round * 16U + i];
        }
    }

    memcpy(out, st, 16U);
}

typedef struct {
    rf24_log_event_t ev;
    int32_t code;
} log_entry_t;

static rf24_kbd_report_t s_seen_rep[16384];
static bool s_seen_has[16384];

typedef struct {
    uint8_t channel;
    uint8_t tx_addr[RF24_ADDR_LEN];
    rf24_radio_cfg_t radio_cfg;
    size_t radio_cfg_calls;
    uint8_t ch_history[128];
    size_t ch_hist_len;
    uint8_t tx_packets[64][RF24_ESB_MAX_PAYLOAD];
    uint8_t tx_lens[64];
    uint8_t tx_channels[64];
    uint8_t tx_pids[64];
    uint8_t tx_addrs[64][RF24_ADDR_LEN];
    size_t tx_count;
    uint8_t attempt_pids[64];
    size_t attempt_count;
    size_t total_tx_attempts;
    size_t kbd_tx_attempts;
    uint32_t last_kbd_tx_ms;
    rf24_err_t next_tx_errs[32];
    size_t tx_err_idx;
    size_t tx_err_count;
    uint32_t tx_step_ms;
    bool force_no_ack;
    bool radio_io_fail;
    rf24_err_t sticky_err;
    int fail_set_addr_countdown;
    int fail_radio_cfg_countdown;
    bool aes_fail;
    size_t ka_count;
    rf24_core_t *trk_core;
    const rf24_hal_t *trk_hal;
    bool trk_have_prev;
    bool trk_prev_acked;
    uint32_t trk_prev_ctr;
    uint32_t trk_max_ctr;
    rf24_kbd_report_t trk_prev_rep;
    uint8_t trk_prev_frame[22];
    size_t trk_attempts;
    size_t trk_changes;
    size_t trk_conflicts;
    size_t rc_tx;
    uint32_t last_ka_ms;
    uint32_t max_ka_gap;
    uint8_t listen_ch;
    uint32_t attempt_us;
    uint32_t us_acc;
    uint32_t xtal_start_us;
    bool xtal_on;
    bool xtal_stop_each_tx;
    size_t xtal_starts;
    size_t idle_calls;
    uint8_t aes_mode;
    bool rng_fail;
    uint32_t rng_seq;
    bool force_fixed_rng;
    bool fixed_nonce_next;
    uint8_t fixed_nonce[4];
    bool store_fail_load;
    bool store_fail_save;
    bool store_fail_wipe;
    int fail_store_save_countdown;
    size_t save_count;
    size_t wipe_count;
    bool saved_before_final;
    bool saw_final_tx;
    bool has_nv;
    rf24_nv_state_t nv;
    uint32_t now;
    uint8_t scripted_acks[32][RF24_ESB_MAX_PAYLOAD];
    uint8_t scripted_ack_lens[32];
    size_t ack_idx;
    size_t ack_count;
    bool auto_pair_dongle;
    bool corrupt_next_pair_cksum;
    bool suppress_rsp3;
    uint8_t dongle_slot_suffix;
    log_entry_t logs[64];
    size_t log_count;
} mock_env_t;

static rf24_err_t mock_set_channel(void *ctx, uint8_t ch) {
    mock_env_t *env = (mock_env_t *)ctx;
    if (env->radio_io_fail) {
        return RF24_ERR_RADIO_IO;
    }
    env->channel = ch;
    if (env->ch_hist_len < 128U) {
        env->ch_history[env->ch_hist_len++] = ch;
    }
    return RF24_OK;
}

static rf24_err_t mock_set_tx_addr(void *ctx, const uint8_t addr[RF24_ADDR_LEN]) {
    mock_env_t *env = (mock_env_t *)ctx;
    if (env->fail_set_addr_countdown > 0) {
        env->fail_set_addr_countdown--;
        if (env->fail_set_addr_countdown == 0) {
            return RF24_ERR_RADIO_IO;
        }
    }
    if (env->radio_io_fail) {
        return RF24_ERR_RADIO_IO;
    }
    memcpy(env->tx_addr, addr, RF24_ADDR_LEN);
    return RF24_OK;
}

static rf24_err_t mock_set_radio_cfg(void *ctx, const rf24_radio_cfg_t *cfg) {
    mock_env_t *env = (mock_env_t *)ctx;
    if (env->fail_radio_cfg_countdown > 0) {
        env->fail_radio_cfg_countdown--;
        if (env->fail_radio_cfg_countdown == 0) {
            return RF24_ERR_RADIO_IO;
        }
    }
    if (env->radio_io_fail) {
        return RF24_ERR_RADIO_IO;
    }
    env->radio_cfg = *cfg;
    env->radio_cfg_calls++;
    return RF24_OK;
}

static void build_mock_pair_poll_ack(const mock_env_t *env,
                                     uint8_t marker,
                                     uint8_t step,
                                     bool corrupt_cksum,
                                     uint8_t *ack_rx,
                                     uint8_t *ack_len) {
    if (step == 1U) {
        memset(ack_rx, 0, UNIFYING_PAIR_LEN);
        ack_rx[0] = marker;
        ack_rx[1] = UNIFYING_FRAME_PAIR_RSP;
        ack_rx[2] = 1U;
        ack_rx[3] = 0xA1U;
        ack_rx[4] = 0xB2U;
        ack_rx[5] = 0xC3U;
        ack_rx[6] = 0xD4U;
        ack_rx[7] = env->dongle_slot_suffix == 0U ? 0x07U : env->dongle_slot_suffix;
        ack_rx[9] = 0x88U;
        ack_rx[10] = 0x08U;
        ack_rx[21] = unifying_checksum(ack_rx, UNIFYING_PAIR_LEN);
        if (corrupt_cksum) {
            ack_rx[21] ^= 0x01U;
        }
        *ack_len = UNIFYING_PAIR_LEN;
    } else if (step == 2U) {
        memset(ack_rx, 0, UNIFYING_PAIR_LEN);
        ack_rx[0] = marker;
        ack_rx[1] = UNIFYING_FRAME_PAIR_RSP;
        ack_rx[2] = 2U;
        ack_rx[3] = 0x55U;
        ack_rx[4] = 0x66U;
        ack_rx[5] = 0x77U;
        ack_rx[6] = 0x88U;
        ack_rx[7] = 0x58U;
        ack_rx[8] = 0x8AU;
        ack_rx[21] = unifying_checksum(ack_rx, UNIFYING_PAIR_LEN);
        if (corrupt_cksum) {
            ack_rx[21] ^= 0x01U;
        }
        *ack_len = UNIFYING_PAIR_LEN;
    } else {
        if (env->suppress_rsp3) {
            *ack_len = 0U;
            return;
        }
        memset(ack_rx, 0, UNIFYING_PAIR_RSP3_LEN);
        ack_rx[0] = marker;
        ack_rx[1] = UNIFYING_FRAME_PAIR_FINAL;
        ack_rx[2] = 0x06U;
        ack_rx[3] = 0x02U;
        ack_rx[4] = 0x03U;
        ack_rx[5] = 0x77U;
        ack_rx[6] = 0x88U;
        ack_rx[7] = 0x58U;
        ack_rx[8] = 0x8AU;
        ack_rx[9] = unifying_checksum(ack_rx, UNIFYING_PAIR_RSP3_LEN);
        if (corrupt_cksum) {
            ack_rx[9] ^= 0x01U;
        }
        *ack_len = UNIFYING_PAIR_RSP3_LEN;
    }
}

static void mock_tx_idle(void *ctx) {
    mock_env_t *env = (mock_env_t *)ctx;

    env->xtal_on = false;
    env->idle_calls++;
}

static rf24_err_t mock_tx_packet(void *ctx,
                                 const uint8_t *tx,
                                 uint8_t tx_len,
                                 uint8_t pid,
                                 uint8_t max_tries,
                                 uint8_t *ack_rx,
                                 uint8_t ack_max,
                                 uint8_t *ack_len) {
    mock_env_t *env = (mock_env_t *)ctx;

    if (env->tx_step_ms > 0UL) {
        env->now += env->tx_step_ms;
    }
    env->total_tx_attempts++;
    if (!env->xtal_on) {
        env->xtal_on = !env->xtal_stop_each_tx;
        env->xtal_starts++;
        env->us_acc += env->xtal_start_us;
    }
    if (tx_len == UNIFYING_ENC_KBD_LEN && tx[1] == UNIFYING_FRAME_ENC_KBD) {
        env->kbd_tx_attempts++;
        env->last_kbd_tx_ms = env->now;
    }
    if (env->attempt_count < 64U) {
        env->attempt_pids[env->attempt_count++] = pid;
    }

    if (tx_len == UNIFYING_FINAL_LEN &&
        (tx[1] == UNIFYING_FRAME_PAIR_FINAL || tx[1] == UNIFYING_FRAME_SET_KEEPALIVE) &&
        tx[2] == 0x06U && tx[3] == 0x01U) {
        env->saw_final_tx = true;
        env->saved_before_final = env->has_nv && env->nv.paired == 1U;
    }

    if (env->trk_core != NULL && tx_len == UNIFYING_ENC_KBD_LEN && tx[1] == UNIFYING_FRAME_ENC_KBD) {
        rf24_kbd_report_t trep;
        uint32_t tctr = 0UL;

        assert(unifying_decrypt_enc_kbd(env->trk_hal, env->trk_core->unifying.link_key, tx, &trep, &tctr) == RF24_OK);
        assert(tctr < 16384UL);
        env->trk_attempts++;
        if (s_seen_has[tctr] && memcmp(&s_seen_rep[tctr], &trep, sizeof(trep)) != 0) {
            env->trk_conflicts++;
        }
        if (env->trk_have_prev && tctr != env->trk_prev_ctr) {
            if (tctr < env->trk_max_ctr) {
                env->trk_conflicts++;
            }
            if (!env->trk_prev_acked && memcmp(&env->trk_prev_rep, &trep, sizeof(trep)) == 0) {
                env->trk_conflicts++;
            }
        }
        if (!env->trk_have_prev || memcmp(env->trk_prev_frame, tx, UNIFYING_ENC_KBD_LEN) != 0) {
            env->trk_changes++;
        }
        s_seen_rep[tctr] = trep;
        s_seen_has[tctr] = true;
        if (tctr > env->trk_max_ctr) {
            env->trk_max_ctr = tctr;
        }
        env->trk_have_prev = true;
        env->trk_prev_ctr = tctr;
        env->trk_prev_rep = trep;
        env->trk_prev_acked = false;
        memcpy(env->trk_prev_frame, tx, UNIFYING_ENC_KBD_LEN);
    }
    if (tx_len == 22U && tx[1] == UNIFYING_FRAME_RECONNECT) {
        env->rc_tx++;
    }
    if (env->radio_io_fail) {
        return RF24_ERR_RADIO_IO;
    }
    if (env->force_no_ack) {
        return RF24_ERR_TX_NO_ACK;
    }
    if (env->attempt_us > 0U) {
        uint32_t tries = (max_tries != 0U) ? max_tries : ((uint32_t)env->radio_cfg.arc + 1U);
        bool hit = env->listen_ch != 0U && env->channel == env->listen_ch;
        uint32_t n = hit ? 1U : tries;

        env->us_acc += n * env->attempt_us + (n - 1U) * env->radio_cfg.ard_us;
        env->now += env->us_acc / 1000UL;
        env->us_acc %= 1000UL;
        if (!hit) {
            return RF24_ERR_TX_NO_ACK;
        }
    }
    if (env->sticky_err != RF24_OK) {
        return env->sticky_err;
    }
    if (env->tx_err_idx < env->tx_err_count) {
        rf24_err_t err = env->next_tx_errs[env->tx_err_idx++];
        if (err != RF24_OK) {
            return err;
        }
    }
    if (tx_len == UNIFYING_PAIR_LEN && tx[1] == UNIFYING_FRAME_PAIR_REQ && tx[2] == 2U) {
    }
    if (env->trk_core != NULL && tx_len == UNIFYING_ENC_KBD_LEN && tx[1] == UNIFYING_FRAME_ENC_KBD) {
        env->trk_prev_acked = true;
    }
    if (tx_len == UNIFYING_POLL_LEN && tx[1] == UNIFYING_FRAME_KEEPALIVE) {
        if (env->ka_count > 0U && (uint32_t)(env->now - env->last_ka_ms) > env->max_ka_gap) {
            env->max_ka_gap = (uint32_t)(env->now - env->last_ka_ms);
        }
        env->last_ka_ms = env->now;
        env->ka_count++;
    }
    if (env->tx_count < 64U) {
        memcpy(env->tx_packets[env->tx_count], tx, tx_len);
        env->tx_lens[env->tx_count] = tx_len;
        env->tx_channels[env->tx_count] = env->channel;
        env->tx_pids[env->tx_count] = pid;
        memcpy(env->tx_addrs[env->tx_count], env->tx_addr, RF24_ADDR_LEN);
        env->tx_count++;
    }
    *ack_len = 0U;
    if (env->ack_idx < env->ack_count) {
        uint8_t len = env->scripted_ack_lens[env->ack_idx];
        if (len <= ack_max) {
            memcpy(ack_rx, env->scripted_acks[env->ack_idx], len);
        }
        *ack_len = len;
        env->ack_idx++;
    } else if (env->auto_pair_dongle && tx_len == UNIFYING_POLL_LEN &&
               tx[1] == UNIFYING_FRAME_KEEPALIVE && ack_max >= UNIFYING_PAIR_LEN) {
        build_mock_pair_poll_ack(env,
                                 tx[0],
                                 tx[2],
                                 env->corrupt_next_pair_cksum,
                                 ack_rx,
                                 ack_len);
        env->corrupt_next_pair_cksum = false;
    }
    return RF24_OK;
}

static rf24_err_t mock_aes(void *ctx,
                           const uint8_t key[RF24_KEY_LEN],
                           const uint8_t in[RF24_KEY_LEN],
                           uint8_t out[RF24_KEY_LEN]) {
    mock_env_t *env = (mock_env_t *)ctx;
    if (env->aes_fail) {
        return RF24_ERR_CRYPTO_FAIL;
    }
    aes128_ecb_ref(key, in, out);
    if (env->aes_mode == 1U) {
        memset(out, 0xA5U, RF24_KEY_LEN);
    } else if (env->aes_mode == 2U) {
        out[15] ^= 0x01U;
    } else if (env->aes_mode == 3U) {
        memset(out, 0, RF24_KEY_LEN);
    }
    return RF24_OK;
}

static rf24_err_t mock_rng(void *ctx, uint8_t *out, size_t len) {
    mock_env_t *env = (mock_env_t *)ctx;
    size_t i;

    if (env->rng_fail) {
        return RF24_ERR_RNG_FAIL;
    }
    if (env->fixed_nonce_next && len == 4U) {
        memcpy(out, env->fixed_nonce, 4U);
        env->fixed_nonce_next = false;
        return RF24_OK;
    }
    if (env->force_fixed_rng) {
        for (i = 0U; i < len; i++) {
            out[i] = (uint8_t)(0xA0U + i);
        }
        return RF24_OK;
    }
    env->rng_seq++;
    for (i = 0U; i < len; i++) {
        out[i] = (uint8_t)(((env->rng_seq * 37UL) + (uint32_t)(i * 19U) + 11UL) & 0xFFUL);
    }
    return RF24_OK;
}

static uint32_t mock_now_ms(void *ctx) {
    return ((mock_env_t *)ctx)->now;
}

static rf24_err_t mock_store_load(void *ctx, rf24_nv_state_t *out) {
    mock_env_t *env = (mock_env_t *)ctx;
    if (env->store_fail_load) {
        return RF24_ERR_STORAGE;
    }
    if (!env->has_nv) {
        memset(out, 0xFF, sizeof(*out));
        return RF24_OK;
    }
    *out = env->nv;
    return RF24_OK;
}

static rf24_err_t mock_store_save(void *ctx, const rf24_nv_state_t *in) {
    mock_env_t *env = (mock_env_t *)ctx;
    if (env->fail_store_save_countdown > 0) {
        env->fail_store_save_countdown--;
        if (env->fail_store_save_countdown == 0) {
            return RF24_ERR_STORAGE;
        }
    }
    if (env->store_fail_save) {
        return RF24_ERR_STORAGE;
    }
    env->nv = *in;
    env->has_nv = true;
    env->save_count++;
    return RF24_OK;
}

static rf24_err_t mock_store_wipe(void *ctx) {
    mock_env_t *env = (mock_env_t *)ctx;
    if (env->store_fail_wipe) {
        return RF24_ERR_STORAGE;
    }
    memset(&env->nv, 0xFF, sizeof(env->nv));
    env->has_nv = false;
    env->wipe_count++;
    return RF24_OK;
}

static void mock_log(void *ctx, rf24_log_event_t ev, int32_t code) {
    mock_env_t *env = (mock_env_t *)ctx;
    if (env->log_count < 64U) {
        env->logs[env->log_count].ev = ev;
        env->logs[env->log_count].code = code;
        env->log_count++;
    }
}

static void init_env(mock_env_t *env, rf24_hal_t *hal, unifying_pair_cfg_t *cfg) {
    memset(env, 0, sizeof(*env));
    hal->ctx = env;
    hal->set_channel = mock_set_channel;
    hal->set_tx_addr = mock_set_tx_addr;
    hal->set_radio_cfg = mock_set_radio_cfg;
    hal->tx_packet = mock_tx_packet;
    hal->tx_idle = mock_tx_idle;
    hal->aes128_ecb_encrypt = mock_aes;
    hal->random_bytes = mock_rng;
    hal->now_ms = mock_now_ms;
    hal->store_load = mock_store_load;
    hal->store_save = mock_store_save;
    hal->store_wipe = mock_store_wipe;
    hal->store_prepare = NULL;
    hal->log_event = mock_log;

    memset(cfg, 0, sizeof(*cfg));
    cfg->dev_wpid[0] = 0x40U;
    cfg->dev_wpid[1] = 0x2AU;
    cfg->dev_serial[0] = 0xAAU;
    cfg->dev_serial[1] = 0xBBU;
    cfg->dev_serial[2] = 0xCCU;
    cfg->dev_serial[3] = 0xDDU;
    memcpy(cfg->dev_name, "MTKB60BLE", 9U);
    cfg->dev_name_len = 9U;
    cfg->caps = 0x0DU;
    cfg->nonzero_tag = 0x1AU;
    cfg->report_types[0] = 0x1EU;
    cfg->report_types[1] = 0x40U;
    cfg->usability = 0x04U;
    cfg->step_markers[0] = 0xE1U;
    cfg->step_markers[1] = 0xE2U;
    cfg->step_markers[2] = 0xE3U;
    cfg->fw_ver[0] = 0x01U;
    cfg->fw_ver[1] = 0x02U;
    cfg->fw_ver[2] = 0x03U;
    cfg->battery_pct = 85U;
    cfg->protocol_confirmed = true;
}

static void test_protocol_gate_blocks_when_unconfirmed(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_kbd_report_t rep = { .mods = 0x02U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };

    init_env(&env, &hal, &cfg);
    cfg.protocol_confirmed = false;
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(rf24_core_start_pairing(&core) == RF24_ERR_UNCONFIRMED);
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_UNCONFIRMED);
    assert(rf24_core_send_keepalive(&core, 20U) == RF24_ERR_UNCONFIRMED);
    assert(rf24_core_send_media(&core, 0x00E9U) == RF24_ERR_UNCONFIRMED);
    assert(rf24_core_reconnect(&core, 110U) == RF24_ERR_UNCONFIRMED);
    assert(env.tx_count == 0U);
}

#if RF24_UNIFYING_PROTOCOL_CONFIRMED

static void run_pairing(rf24_core_t *core, mock_env_t *env) {
    int step;
    env->auto_pair_dongle = true;
    assert(rf24_core_start_pairing(core) == RF24_OK);
    for (step = 0; step < 12; step++) {
        env->now += 10U;
        assert(rf24_core_poll(core) == RF24_OK);
        if (core->unifying.pair_state == UNIFY_PAIR_DONE) {
            break;
        }
    }
    assert(core->unifying.pair_state == UNIFY_PAIR_DONE);
    assert(rf24_core_is_paired(core));
    env->auto_pair_dongle = false;
}

static void test_nist_fips197_aes128_vector(void) {
    static const uint8_t key[16] = {
        0x00U, 0x01U, 0x02U, 0x03U, 0x04U, 0x05U, 0x06U, 0x07U,
        0x08U, 0x09U, 0x0aU, 0x0bU, 0x0cU, 0x0dU, 0x0eU, 0x0fU
    };
    static const uint8_t pt[16] = {
        0x00U, 0x11U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U, 0x77U,
        0x88U, 0x99U, 0xaaU, 0xbbU, 0xccU, 0xddU, 0xeeU, 0xffU
    };
    static const uint8_t expected[16] = {
        0x69U, 0xc4U, 0xe0U, 0xd8U, 0x6aU, 0x7bU, 0x04U, 0x30U,
        0xd8U, 0xcdU, 0xb7U, 0x80U, 0x70U, 0xb4U, 0xc5U, 0x5aU
    };
    uint8_t out[16];
    aes128_ecb_ref(key, pt, out);
    assert(memcmp(out, expected, 16U) == 0);
}

static void test_literal_vectors_checksum_key_d3(void) {
    static const uint8_t lit_req1_addr[5] = { 0x12U, 0x34U, 0x56U, 0x78U, 0x01U };
    static const uint8_t lit_rsp1_addr[5] = { 0xA1U, 0xB2U, 0xC3U, 0xD4U, 0x07U };
    static const uint8_t lit_dev_wpid[2] = { 0x40U, 0x2AU };
    static const uint8_t lit_rx_wpid[2] = { 0x88U, 0x08U };
    static const uint8_t lit_dev_nonce[4] = { 0x11U, 0x22U, 0x33U, 0x44U };
    static const uint8_t lit_rx_nonce[4] = { 0x55U, 0x66U, 0x77U, 0x88U };
    static const uint8_t lit_key_rsp1[16] = {
        0x08U, 0x4DU, 0xA1U, 0xD4U, 0x33U, 0x3CU, 0x77U, 0x77U,
        0x11U, 0x88U, 0xAAU, 0x2AU, 0x66U, 0xDDU, 0x40U, 0x44U
    };
    static const uint8_t lit_key_req1[16] = {
        0x08U, 0xCBU, 0x12U, 0x78U, 0x33U, 0xA9U, 0x77U, 0x77U,
        0x11U, 0x88U, 0xAAU, 0x2AU, 0x66U, 0xDDU, 0x40U, 0x44U
    };
    static const uint8_t nist_key[16] = {
        0x00U, 0x01U, 0x02U, 0x03U, 0x04U, 0x05U, 0x06U, 0x07U,
        0x08U, 0x09U, 0x0aU, 0x0bU, 0x0cU, 0x0dU, 0x0eU, 0x0fU
    };
    static const uint8_t lit_d3_nist[22] = {
        0x00U, 0xD3U, 0xCBU, 0x79U, 0xBCU, 0x46U, 0xEAU, 0x9DU,
        0xA8U, 0x0AU, 0x00U, 0x00U, 0x00U, 0x01U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0xADU
    };
    static const uint8_t lit_final_0f[10] = {
        0x00U, 0x0FU, 0x06U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0xEAU
    };
    static const uint8_t lit_final_4f[10] = {
        0x00U, 0x4FU, 0x06U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0xAAU
    };
    uint8_t key_out[16];
    uint8_t d3_out[22];
    uint8_t fin_out[10];
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_kbd_report_t rep = { .mods = 0x02U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t dec_rep;
    uint32_t dec_ctr = 0UL;

    assert(unifying_verify_checksum(lit_d3_nist, sizeof(lit_d3_nist)));
    assert(unifying_verify_checksum(lit_final_0f, sizeof(lit_final_0f)));
    assert(unifying_verify_checksum(lit_final_4f, sizeof(lit_final_4f)));

    assert(unifying_derive_key(lit_req1_addr,
                               lit_rsp1_addr,
                               false,
                               lit_dev_wpid,
                               lit_rx_wpid,
                               lit_dev_nonce,
                               lit_rx_nonce,
                               key_out) == RF24_OK);
    assert(memcmp(key_out, lit_key_rsp1, 16U) == 0);

    assert(unifying_derive_key(lit_req1_addr,
                               lit_rsp1_addr,
                               true,
                               lit_dev_wpid,
                               lit_rx_wpid,
                               lit_dev_nonce,
                               lit_rx_nonce,
                               key_out) == RF24_OK);
    assert(memcmp(key_out, lit_key_req1, 16U) == 0);

    init_env(&env, &hal, &cfg);
    assert(unifying_build_enc_kbd(&hal, nist_key, 1UL, &rep, d3_out) == RF24_OK);
    assert(memcmp(d3_out, lit_d3_nist, sizeof(lit_d3_nist)) == 0);
    assert(unifying_decrypt_enc_kbd(&hal, nist_key, lit_d3_nist, &dec_rep, &dec_ctr) == RF24_OK);
    assert(dec_ctr == 1UL);
    assert(dec_rep.mods == 0x02U && dec_rep.keys[0] == 0x04U);

    assert(unifying_build_final(false, fin_out) == RF24_OK);
    assert(memcmp(fin_out, lit_final_0f, sizeof(lit_final_0f)) == 0);
    assert(unifying_build_final(true, fin_out) == RF24_OK);
    assert(memcmp(fin_out, lit_final_4f, sizeof(lit_final_4f)) == 0);
}

static void test_full_pairing_exchange_literal(void) {
    static const uint8_t lit_req1[22] = {
        0xE1U, 0x5FU, 0x01U, 0x12U, 0x34U, 0x56U, 0x78U, 0x01U,
        0x14U, 0x40U, 0x2AU, 0x04U, 0x00U, 0x01U, 0x0DU, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x1AU, 0x00U
    };
    static const uint8_t lit_poll1[5] = { 0xE1U, 0x40U, 0x01U, 0x12U, 0xCCU };
    static const uint8_t lit_req2[22] = {
        0xE2U, 0x5FU, 0x02U, 0x11U, 0x22U, 0x33U, 0x44U, 0xAAU,
        0xBBU, 0xCCU, 0xDDU, 0x1EU, 0x40U, 0x00U, 0x00U, 0x04U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0xA3U
    };
    static const uint8_t lit_poll2[5] = { 0xE2U, 0x40U, 0x02U, 0x11U, 0xCBU };
    static const uint8_t lit_req3[22] = {
        0xE3U, 0x5FU, 0x03U, 0x01U, 0x09U, 0x4DU, 0x54U, 0x4BU,
        0x42U, 0x36U, 0x30U, 0x42U, 0x4CU, 0x45U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x4AU
    };
    static const uint8_t lit_poll3[5] = { 0xE3U, 0x40U, 0x03U, 0x01U, 0xD9U };
    static const uint8_t lit_final[10] = {
        0x00U, 0x0FU, 0x06U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0xEAU
    };
    static const uint8_t lit_key[16] = {
        0x08U, 0x4DU, 0xA1U, 0xD4U, 0x33U, 0x3CU, 0x77U, 0x77U,
        0x11U, 0x88U, 0xAAU, 0x2AU, 0x66U, 0xDDU, 0x40U, 0x44U
    };
    static const uint8_t lit_d3[22] = {
        0x00U, 0xD3U, 0x82U, 0xEDU, 0x73U, 0x1BU, 0x2CU, 0xCCU,
        0x44U, 0xAAU, 0x00U, 0x00U, 0x00U, 0x01U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x49U
    };
    static const uint8_t lit_rsp1_addr[5] = { 0xA1U, 0xB2U, 0xC3U, 0xD4U, 0x07U };
    static const uint8_t lit_pair_addr[5] = { 0xBBU, 0x0AU, 0xDCU, 0xA5U, 0x75U };
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_kbd_report_t rep = { .mods = 0x02U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };

    init_env(&env, &hal, &cfg);
    cfg.req1_addr[0] = 0x12U;
    cfg.req1_addr[1] = 0x34U;
    cfg.req1_addr[2] = 0x56U;
    cfg.req1_addr[3] = 0x78U;
    cfg.req1_addr[4] = 0x01U;
    cfg.has_req1_addr = true;
    env.fixed_nonce[0] = 0x11U;
    env.fixed_nonce[1] = 0x22U;
    env.fixed_nonce[2] = 0x33U;
    env.fixed_nonce[3] = 0x44U;
    env.fixed_nonce_next = true;

    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(env.channel == 62U);
    run_pairing(&core, &env);

    assert(env.tx_count == 7U);
    assert(env.tx_lens[0] == 22U && memcmp(env.tx_packets[0], lit_req1, 22U) == 0);
    assert(memcmp(env.tx_addrs[0], lit_pair_addr, 5U) == 0);
    assert(env.tx_channels[0] == 62U);
    assert(env.tx_lens[1] == 5U && memcmp(env.tx_packets[1], lit_poll1, 5U) == 0);
    assert(env.tx_lens[2] == 22U && memcmp(env.tx_packets[2], lit_req2, 22U) == 0);
    assert(memcmp(env.tx_addrs[2], lit_rsp1_addr, 5U) == 0);
    assert(env.tx_lens[3] == 5U && memcmp(env.tx_packets[3], lit_poll2, 5U) == 0);
    assert(env.tx_lens[4] == 22U && memcmp(env.tx_packets[4], lit_req3, 22U) == 0);
    assert(env.tx_lens[5] == 5U && memcmp(env.tx_packets[5], lit_poll3, 5U) == 0);
    assert(env.tx_lens[6] == 10U && memcmp(env.tx_packets[6], lit_final, 10U) == 0);
    assert(memcmp(core.unifying.link_key, lit_key, 16U) == 0);
    assert(env.channel == 5U);

    env.tx_count = 0U;
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(env.tx_count == 1U);
    assert(env.tx_lens[0] == 22U && memcmp(env.tx_packets[0], lit_d3, 22U) == 0);
}

static void test_poll_retry_and_missing_rsp3(void) {
    static const uint8_t lit_rsp1[22] = {
        0xE1U, 0x1FU, 0x01U, 0xA1U, 0xB2U, 0xC3U, 0xD4U, 0x07U,
        0x00U, 0x88U, 0x08U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x7EU
    };
    static const uint8_t lit_rsp2[22] = {
        0xE2U, 0x1FU, 0x02U, 0x55U, 0x66U, 0x77U, 0x88U, 0x58U,
        0x8AU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x61U
    };
    static const uint8_t lit_rsp3[10] = {
        0xE3U, 0x0FU, 0x06U, 0x02U, 0x03U, 0x77U, 0x88U, 0x58U, 0x8AU, 0x22U
    };
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    uint8_t prev_addr[5];
    int i;

    init_env(&env, &hal, &cfg);
    env.fixed_nonce[0] = 0x11U;
    env.fixed_nonce[1] = 0x22U;
    env.fixed_nonce[2] = 0x33U;
    env.fixed_nonce[3] = 0x44U;
    env.fixed_nonce_next = true;
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);

    env.ack_count = 10U;
    env.ack_idx = 0U;
    env.scripted_ack_lens[0] = 0U;
    env.scripted_ack_lens[1] = 0U;
    env.scripted_ack_lens[2] = 5U;
    env.scripted_acks[2][0] = 0xAAU;
    env.scripted_ack_lens[3] = 22U;
    memcpy(env.scripted_acks[3], lit_rsp1, 22U);
    env.scripted_ack_lens[4] = 0U;
    env.scripted_ack_lens[5] = 5U;
    env.scripted_acks[5][0] = 0x00U;
    env.scripted_ack_lens[6] = 22U;
    memcpy(env.scripted_acks[6], lit_rsp2, 22U);
    env.scripted_ack_lens[7] = 0U;
    env.scripted_ack_lens[8] = 10U;
    memcpy(env.scripted_acks[8], lit_rsp3, 10U);
    env.scripted_ack_lens[9] = 0U;

    assert(rf24_core_start_pairing(&core) == RF24_OK);
    for (i = 0; i < 16; i++) {
        env.now += 10U;
        assert(rf24_core_poll(&core) == RF24_OK);
        if (core.unifying.pair_state == UNIFY_PAIR_DONE) {
            break;
        }
    }
    assert(core.unifying.pair_state == UNIFY_PAIR_DONE);
    assert(rf24_core_is_paired(&core));
    memcpy(prev_addr, core.unifying.rf_addr, 5U);

    env.ack_idx = 0U;
    env.ack_count = 0U;
    env.auto_pair_dongle = true;
    env.suppress_rsp3 = true;
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    for (i = 0; i < 32; i++) {
        rf24_err_t err = rf24_core_poll(&core);
        env.now += 10U;
        if (err != RF24_OK) {
            assert(err == RF24_ERR_TIMEOUT);
            break;
        }
    }
    assert(core.unifying.pair_state == UNIFY_PAIR_FAILED);
    assert(memcmp(env.tx_addr, prev_addr, 5U) == 0);
    assert(core.unifying.bonded_addr_active);
    assert(env.channel == 5U);
}

static void test_reconnect_keepalive_queries_led_and_media(void) {
    static const uint8_t lit_rc1[22] = {
        0x07U, 0x51U, 0x07U, 0x07U, 0x00U, 0x01U, 0x01U, 0x01U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x97U
    };
    static const uint8_t lit_rc2[10] = {
        0x07U, 0x4FU, 0x07U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0xA3U
    };
    static const uint8_t lit_rc3[22] = {
        0x00U, 0x51U, 0x07U, 0x04U, 0x00U, 0x46U, 0x14U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x4AU
    };
    static const uint8_t lit_rc4[10] = {
        0x00U, 0x4FU, 0x00U, 0x00U, 0x6EU, 0x00U, 0x00U, 0x00U, 0x00U, 0x43U
    };
    static const uint8_t lit_ka_100[5] = { 0x00U, 0x40U, 0x00U, 0x64U, 0x5CU };
    static const uint8_t lit_ka_250[5] = { 0x00U, 0x40U, 0x00U, 0xFAU, 0xC6U };
    static const uint8_t lit_ka_1100[5] = { 0x00U, 0x40U, 0x04U, 0x4CU, 0x70U };
    static const uint8_t lit_q_ver[10] = {
        0x07U, 0x10U, 0x01U, 0x00U, 0x15U, 0x00U, 0x00U, 0xAAU, 0x00U, 0x29U
    };
    static const uint8_t lit_r_ver[10] = {
        0x07U, 0x50U, 0x01U, 0x8FU, 0x00U, 0x15U, 0x01U, 0x00U, 0x00U, 0x03U
    };
    static const uint8_t lit_q_fw[10] = {
        0x07U, 0x10U, 0x01U, 0x81U, 0xF1U, 0x01U, 0x00U, 0x00U, 0x00U, 0x75U
    };
    static const uint8_t lit_q_batt[10] = {
        0x07U, 0x10U, 0x01U, 0x81U, 0x07U, 0x00U, 0x00U, 0x00U, 0x00U, 0x60U
    };
    static const uint8_t lit_q_0d[10] = {
        0x07U, 0x10U, 0x01U, 0x81U, 0x0DU, 0x00U, 0x00U, 0x00U, 0x00U, 0x5AU
    };
    static const uint8_t lit_q_other[10] = {
        0x07U, 0x10U, 0x01U, 0x81U, 0x02U, 0x00U, 0x00U, 0x00U, 0x00U, 0x65U
    };
    static const uint8_t lit_led_ack[10] = {
        0x07U, 0x0EU, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0xEAU
    };
    static const uint8_t lit_c3[10] = {
        0x00U, 0xC3U, 0xE9U, 0x00U, 0xCDU, 0x00U, 0x00U, 0x00U, 0x00U, 0x87U
    };
    static const uint8_t base0_addr[5] = { 0xA1U, 0xB2U, 0xC3U, 0xD4U, 0x00U };
    static const uint8_t dev_addr[5] = { 0xA1U, 0xB2U, 0xC3U, 0xD4U, 0x07U };
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    uint8_t reply[UNIFYING_HIDPP_LEN];
    uint8_t reply_len = 0U;
    uint8_t media_buf[UNIFYING_MEDIA_LEN];

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);

    env.tx_count = 0U;
    assert(rf24_core_reconnect(&core, 110U) == RF24_OK);
    assert(env.tx_count == 4U);
    assert(memcmp(env.tx_addrs[0], base0_addr, 5U) == 0 && memcmp(env.tx_packets[0], lit_rc1, 22U) == 0);
    assert(memcmp(env.tx_addrs[1], base0_addr, 5U) == 0 && memcmp(env.tx_packets[1], lit_rc2, 10U) == 0);
    assert(memcmp(env.tx_addrs[2], dev_addr, 5U) == 0 && memcmp(env.tx_packets[2], lit_rc3, 22U) == 0);
    assert(memcmp(env.tx_addrs[3], dev_addr, 5U) == 0 && memcmp(env.tx_packets[3], lit_rc4, 10U) == 0);

    env.tx_count = 0U;
    env.next_tx_errs[0] = RF24_ERR_TX_NO_ACK;
    env.next_tx_errs[1] = RF24_OK;
    env.tx_err_count = 2U;
    env.tx_err_idx = 0U;
    assert(rf24_core_send_keepalive(&core, UNIFYING_KEEPALIVE_CONNECT_MS) == RF24_OK);
    assert(env.tx_channels[0] == 8U);
    assert(memcmp(env.tx_packets[0], lit_ka_100, 5U) == 0);

    env.tx_count = 0U;
    assert(rf24_core_send_keepalive(&core, UNIFYING_KEEPALIVE_IDLE30_MS) == RF24_OK);
    assert(memcmp(env.tx_packets[0], lit_ka_250, 5U) == 0);
    assert(rf24_core_send_keepalive(&core, UNIFYING_KEEPALIVE_IDLE60_MS) == RF24_OK);
    assert(memcmp(env.tx_packets[1], lit_ka_1100, 5U) == 0);

    assert(unifying_process_ack(&core.unifying, lit_q_ver, 10U, reply, &reply_len) == RF24_OK);
    assert(reply_len == 10U && memcmp(reply, lit_r_ver, 10U) == 0);

    assert(unifying_process_ack(&core.unifying, lit_q_fw, 10U, reply, &reply_len) == RF24_OK);
    assert(reply_len == 10U && reply[1] == 0x50U && reply[3] == 0x81U && reply[4] == 0xF1U);
    assert(reply[6] == 0x01U && reply[7] == 0x02U && reply[8] == 0x03U);
    assert(unifying_verify_checksum(reply, 10U));

    assert(unifying_process_ack(&core.unifying, lit_q_batt, 10U, reply, &reply_len) == RF24_OK);
    assert(reply_len == 10U && reply[4] == 0x07U && reply[5] == 85U && unifying_verify_checksum(reply, 10U));

    assert(unifying_process_ack(&core.unifying, lit_q_0d, 10U, reply, &reply_len) == RF24_OK);
    assert(reply_len == 10U && reply[4] == 0x0DU && unifying_verify_checksum(reply, 10U));

    assert(unifying_process_ack(&core.unifying, lit_q_other, 10U, reply, &reply_len) == RF24_OK);
    assert(reply_len == 0U);

    assert(unifying_process_ack(&core.unifying, lit_led_ack, 10U, reply, &reply_len) == RF24_OK);
    assert(reply_len == 0U && core.unifying.last_led_ack_len == 10U);
    assert(memcmp(core.unifying.last_led_ack, lit_led_ack, 10U) == 0);

    assert(unifying_build_media(0x00E9U, 0x00CDU, media_buf) == RF24_OK);
    assert(memcmp(media_buf, lit_c3, 10U) == 0);
    assert(unifying_build_media(0x0400U, 0U, media_buf) == RF24_ERR_INVALID_ARG);
    env.tx_count = 0U;
    assert(rf24_core_send_media(&core, 0x00E9U) == RF24_OK);
    assert(env.tx_count == 1U && env.tx_lens[0] == 10U && env.tx_packets[0][1] == 0xC3U);
    assert(rf24_core_send_media(&core, 0x0400U) == RF24_ERR_INVALID_ARG);
}

static void test_legacy_never_reached_from_unifying(void) {
    static const uint8_t legacy_addr[5] = { 0xC2U, 0xC2U, 0xC2U, 0xC2U, 0xC3U };
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_kbd_report_t rep = { .mods = 0x02U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    size_t i;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(rf24_core_get_rx_type(&core) == RF24_RX_LOGITECH_UNIFYING);
    assert(memcmp(env.tx_addr, legacy_addr, 5U) != 0);

    assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_NOT_PAIRED);
    assert(env.tx_count == 0U);

    run_pairing(&core, &env);
    env.tx_count = 0U;
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(env.tx_count == 1U);
    assert(env.tx_lens[0] == UNIFYING_ENC_KBD_LEN);
    assert(env.tx_packets[0][1] == UNIFYING_FRAME_ENC_KBD);
    for (i = 0U; i < env.tx_count; i++) {
        assert(memcmp(env.tx_addrs[i], legacy_addr, 5U) != 0);
    }
}

static void test_no_plaintext_fallback_in_unifying(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_kbd_report_t rep = { .mods = 0x01U, .reserved = 0U, .keys = { 0x05U, 0x06U, 0U, 0U, 0U, 0U } };
    uint8_t out[32];
    size_t out_len = 0U;
    uint8_t body[8] = { 0 };

    assert(unifying_build_frame(UNIFYING_FRAME_PLAIN_KBD, body, 8U, out, sizeof(out), &out_len) == RF24_ERR_FORBIDDEN);

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_NOT_PAIRED);
    assert(env.tx_count == 0U);

    run_pairing(&core, &env);
    env.tx_count = 0U;
    env.aes_fail = true;
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_CRYPTO_FAIL);
    assert(env.tx_count == 0U);

    env.aes_fail = false;
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(env.tx_count == 1U);
    assert(env.tx_packets[0][1] == UNIFYING_FRAME_ENC_KBD);
    assert(memcmp(&env.tx_packets[0][2], &rep, sizeof(rep)) != 0);

    rf24_kbd_report_t dec_rep;
    uint32_t dec_ctr = 0UL;
    assert(unifying_decrypt_enc_kbd(&hal, core.unifying.link_key, env.tx_packets[0], &dec_rep, &dec_ctr) == RF24_OK);
    assert(dec_ctr == 2UL);
    assert(dec_rep.mods == rep.mods);
    assert(memcmp(dec_rep.keys, rep.keys, 6U) == 0);
}

static void test_aud151_pair_state_and_address_restore(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_kbd_report_t rep = { .mods = 0x01U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    uint8_t first_addr[RF24_ADDR_LEN];
    uint8_t first_key[RF24_KEY_LEN];
    int step;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    memcpy(first_addr, core.unifying.rf_addr, RF24_ADDR_LEN);
    memcpy(first_key, core.unifying.link_key, RF24_KEY_LEN);

    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(rf24_core_counter(&core) == 2UL);

    env.dongle_slot_suffix = 0x02U;
    env.auto_pair_dongle = true;
    env.tx_count = 0U;
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    assert(core.unifying.pair_state == UNIFY_PAIR_STEP1_REQ);
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_INVALID_STATE);
    assert(rf24_core_send_keepalive(&core, 20U) == RF24_ERR_INVALID_STATE);
    assert(rf24_core_send_media(&core, 0x00E9U) == RF24_ERR_INVALID_STATE);
    assert(rf24_core_reconnect(&core, 110U) == RF24_ERR_INVALID_STATE);
    assert(env.tx_count == 0U);

    for (step = 2; step <= 7; step++) {
        size_t before = env.tx_count;
        assert(rf24_core_poll(&core) == RF24_OK);
        assert((int)core.unifying.pair_state == step);
        assert(env.tx_count == before + 1U);
        assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_INVALID_STATE);
        assert(rf24_core_send_keepalive(&core, 20U) == RF24_ERR_INVALID_STATE);
        assert(rf24_core_send_media(&core, 0x00E9U) == RF24_ERR_INVALID_STATE);
        assert(env.tx_count == before + 1U);
    }

    env.auto_pair_dongle = false;
    env.now += UNIFYING_STEP_TIMEOUT_MS;
    assert(rf24_core_poll(&core) == RF24_ERR_TIMEOUT);
    assert(core.unifying.pair_state == UNIFY_PAIR_FAILED);
    assert(memcmp(env.tx_addr, first_addr, RF24_ADDR_LEN) == 0);
    assert(core.unifying.bonded_addr_active);

    env.tx_count = 0U;
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(rf24_core_send_keepalive(&core, 20U) == RF24_OK);
    assert(env.tx_count == 2U);
    assert(memcmp(env.tx_addrs[0], first_addr, RF24_ADDR_LEN) == 0);

    assert(rf24_core_start_pairing(&core) == RF24_OK);
    env.fail_set_addr_countdown = 1;
    env.now += UNIFYING_PAIR_TIMEOUT_MS;
    assert(rf24_core_poll(&core) == RF24_ERR_TIMEOUT);
    assert(core.unifying.pair_state == UNIFY_PAIR_FAILED);
    assert(!core.unifying.bonded_addr_active);
    env.tx_count = 0U;
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_INVALID_STATE);
    assert(rf24_core_send_keepalive(&core, 20U) == RF24_ERR_INVALID_STATE);
    assert(env.tx_count == 0U);

    env.dongle_slot_suffix = 0x03U;
    run_pairing(&core, &env);
    assert(memcmp(core.unifying.link_key, first_key, RF24_KEY_LEN) != 0);
    assert(rf24_core_counter(&core) == 1UL);
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(rf24_core_counter(&core) == 2UL);

    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(rf24_core_counter(&core) == UNIFYING_COUNTER_STRIDE);

    env.force_fixed_rng = true;
    env.dongle_slot_suffix = 0x02U;
    run_pairing(&core, &env);
    assert(rf24_core_counter(&core) == 1UL);
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(rf24_core_counter(&core) == 3UL);
    run_pairing(&core, &env);
    assert(rf24_core_counter(&core) == 3UL);
}

static void test_aud152_fresh_nonce_and_rng_failure(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    uint8_t nonce1[4];
    uint8_t nonce2[4];
    uint8_t key1[16];
    rf24_kbd_report_t rep = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    assert(env.tx_packets[2][1] == UNIFYING_FRAME_PAIR_REQ);
    assert(env.tx_packets[2][2] == 2U);
    memcpy(nonce1, &env.tx_packets[2][3], 4U);
    memcpy(key1, core.unifying.link_key, 16U);

    env.tx_count = 0U;
    run_pairing(&core, &env);
    assert(env.tx_packets[2][1] == UNIFYING_FRAME_PAIR_REQ);
    assert(env.tx_packets[2][2] == 2U);
    memcpy(nonce2, &env.tx_packets[2][3], 4U);
    assert(memcmp(nonce1, nonce2, 4U) != 0);
    assert(memcmp(key1, core.unifying.link_key, 16U) != 0);

    env.tx_count = 0U;
    env.rng_fail = true;
    assert(rf24_core_start_pairing(&core) == RF24_ERR_RNG_FAIL);
    assert(env.tx_count == 0U);
    assert(core.unifying.bonded_addr_active);
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(env.tx_count == 1U);
}

static void test_build_time_receiver_and_nv_compat(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_nv_state_t v1_nv;
    rf24_kbd_report_t rep = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    size_t saves_before;

    init_env(&env, &hal, &cfg);
    memset(&v1_nv, 0, sizeof(v1_nv));
    v1_nv.magic = RF24_NV_MAGIC;
    v1_nv.version = 1U;
    v1_nv.rx_type = (uint8_t)RF24_RX_LEGACY;
    v1_nv.paired = 1U;
    v1_nv.rf_addr[0] = 0xA1U;
    v1_nv.rf_addr[1] = 0xB2U;
    v1_nv.rf_addr[2] = 0xC3U;
    v1_nv.rf_addr[3] = 0xD4U;
    v1_nv.rf_addr[4] = 0x07U;
    memset(v1_nv.link_key, 0x5AU, RF24_KEY_LEN);
    v1_nv.counter_checkpoint = 64UL;
    v1_nv.crc32 = rf24_crc32(&v1_nv, offsetof(rf24_nv_state_t, crc32));
    env.nv = v1_nv;
    env.has_nv = true;

    assert(!nrf51_hal_nv_record_is_rf24(&v1_nv));
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(rf24_core_get_rx_type(&core) == RF24_RX_LOGITECH_UNIFYING);
    assert(rf24_core_is_paired(&core));
    assert(!rf24_core_saved_mode(&core));
    assert(env.radio_cfg.bitrate == RF24_BITRATE_2MBPS);

    saves_before = env.save_count;
    assert(rf24_core_set_saved_mode(&core, true) == RF24_OK);
    assert(env.save_count == saves_before + 1U);
    assert(rf24_core_saved_mode(&core));
    assert(nrf51_hal_nv_record_is_rf24(&env.nv));
    assert(rf24_core_set_saved_mode(&core, true) == RF24_OK);
    assert(env.save_count == saves_before + 1U);

    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(rf24_core_saved_mode(&core));
    assert(rf24_core_is_paired(&core));

    env.store_fail_save = true;
    assert(rf24_core_set_saved_mode(&core, false) == RF24_ERR_STORAGE);
    assert(rf24_core_saved_mode(&core));
    env.store_fail_save = false;

    assert(rf24_core_set_saved_mode(&core, false) == RF24_OK);
    assert(!rf24_core_saved_mode(&core));
    assert(!nrf51_hal_nv_record_is_rf24(&env.nv));
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(!rf24_core_saved_mode(&core));
    assert(rf24_core_is_paired(&core));
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
}

static void test_aud154_save_before_final_and_failure_semantics(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_kbd_report_t rep = { .mods = 0x01U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    int step;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    assert(env.saw_final_tx);
    assert(env.saved_before_final);

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    env.auto_pair_dongle = true;
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    for (step = 0; step < 6; step++) {
        assert(rf24_core_poll(&core) == RF24_OK);
    }
    assert(core.unifying.pair_state == UNIFY_PAIR_FINAL);

    env.store_fail_save = true;
    env.saw_final_tx = false;
    assert(rf24_core_poll(&core) == RF24_ERR_STORAGE);
    assert(!env.saw_final_tx);
    assert(core.unifying.pair_state == UNIFY_PAIR_FAILED);
    assert(!rf24_core_is_paired(&core));
    env.store_fail_save = false;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    env.auto_pair_dongle = true;
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    for (step = 0; step < 6; step++) {
        assert(rf24_core_poll(&core) == RF24_OK);
    }
    assert(core.unifying.pair_state == UNIFY_PAIR_FINAL);
    env.auto_pair_dongle = false;

    memset(env.next_tx_errs, 0, sizeof(env.next_tx_errs));
    env.tx_err_count = 1U;
    env.tx_err_idx = 0U;
    env.next_tx_errs[0] = RF24_ERR_RADIO_IO;
    assert(rf24_core_poll(&core) == RF24_ERR_RADIO_IO);
    assert(env.saw_final_tx);
    assert(env.saved_before_final);
    assert(core.unifying.pair_state == UNIFY_PAIR_FAILED);
    assert(rf24_core_is_paired(&core));
    assert(core.unifying.bonded_addr_active);

    env.tx_err_count = 0U;
    env.tx_count = 0U;
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(env.tx_count == 1U);
    assert(rf24_core_counter(&core) == 2UL);
}

static void test_pairing_timeout_and_bad_checksum(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;

    init_env(&env, &hal, &cfg);
    env.now = 0xFFFFFFF0UL;
    env.force_no_ack = true;
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    env.now += UNIFYING_STEP_TIMEOUT_MS;
    assert(rf24_core_poll(&core) == RF24_ERR_TX_NO_ACK);
    assert(core.unifying.pair_state == UNIFY_PAIR_STEP1_REQ);
    env.now += (UNIFYING_PAIR_TIMEOUT_MS - UNIFYING_STEP_TIMEOUT_MS);
    assert(rf24_core_poll(&core) == RF24_ERR_TIMEOUT);
    assert(core.unifying.pair_state == UNIFY_PAIR_FAILED);
    assert(!rf24_core_is_paired(&core));

    init_env(&env, &hal, &cfg);
    env.now = 0xFFFFFFF0UL;
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    assert(rf24_core_poll(&core) == RF24_OK);
    assert(core.unifying.pair_state == UNIFY_PAIR_STEP1_POLL);
    env.now += UNIFYING_STEP_TIMEOUT_MS;
    assert(rf24_core_poll(&core) == RF24_ERR_TIMEOUT);
    assert(core.unifying.pair_state == UNIFY_PAIR_FAILED);
    assert(!rf24_core_is_paired(&core));

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    env.auto_pair_dongle = true;
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    assert(rf24_core_poll(&core) == RF24_OK);
    env.corrupt_next_pair_cksum = true;
    assert(rf24_core_poll(&core) == RF24_ERR_BAD_CHECKSUM);
    assert(core.unifying.pair_state == UNIFY_PAIR_FAILED);
    assert(!rf24_core_is_paired(&core));

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    env.now += UNIFYING_PAIR_TIMEOUT_MS;
    assert(rf24_core_poll(&core) == RF24_ERR_TIMEOUT);
    assert(core.unifying.pair_state == UNIFY_PAIR_FAILED);
}

static void test_counter_never_repeats_wrap_and_restart(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_kbd_report_t rep = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    unifying_parsed_frame_t p1;
    unifying_parsed_frame_t p2;
    unifying_parsed_frame_t p3;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    env.tx_count = 0U;

    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(unifying_parse_frame(env.tx_packets[0], env.tx_lens[0], &p1) == RF24_OK);
    assert(unifying_parse_frame(env.tx_packets[1], env.tx_lens[1], &p2) == RF24_OK);
    assert(p1.counter == 1UL);
    assert(p2.counter == 2UL);

    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(rf24_core_is_paired(&core));
    env.tx_count = 0U;

    env.store_fail_save = true;
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_STORAGE);
    assert(env.tx_count == 0U);
    env.store_fail_save = false;

    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(unifying_parse_frame(env.tx_packets[0], env.tx_lens[0], &p3) == RF24_OK);
    assert(p3.counter == UNIFYING_COUNTER_STRIDE);
    assert(p3.counter > p2.counter);

    core.unifying.next_counter = UINT32_MAX - 1UL;
    core.unifying.counter_checkpoint = UINT32_MAX - 1UL;
    env.tx_count = 0U;
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(unifying_parse_frame(env.tx_packets[0], env.tx_lens[0], &p3) == RF24_OK);
    assert(p3.counter == UINT32_MAX - 1UL);
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_COUNTER_EXHAUSTED);
    assert(env.tx_count == 1U);

    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_COUNTER_EXHAUSTED);
}

static void test_malformed_and_short_packets(void) {
    unifying_parsed_frame_t parsed;
    uint8_t buf[32];

    memset(buf, 0, sizeof(buf));
    assert(unifying_parse_frame(NULL, 5U, &parsed) == RF24_ERR_INVALID_ARG);
    assert(unifying_parse_frame(buf, 5U, NULL) == RF24_ERR_INVALID_ARG);
    assert(unifying_parse_frame(buf, 0U, &parsed) == RF24_ERR_MALFORMED);
    assert(unifying_parse_frame(buf, 4U, &parsed) == RF24_ERR_MALFORMED);

    buf[1] = UNIFYING_FRAME_KEEPALIVE;
    buf[4] = unifying_checksum(buf, 5U);
    assert(unifying_parse_frame(buf, 5U, &parsed) == RF24_OK);
    buf[4] ^= 0x10U;
    assert(unifying_parse_frame(buf, 5U, &parsed) == RF24_ERR_BAD_CHECKSUM);
    assert(unifying_parse_frame(buf, 6U, &parsed) == RF24_ERR_MALFORMED);

    memset(buf, 0, sizeof(buf));
    buf[1] = UNIFYING_FRAME_PAIR_RSP;
    buf[2] = 0U;
    buf[21] = unifying_checksum(buf, 22U);
    assert(unifying_parse_frame(buf, 22U, &parsed) == RF24_ERR_MALFORMED);

    buf[2] = 1U;
    buf[21] = unifying_checksum(buf, 22U);
    assert(unifying_parse_frame(buf, 21U, &parsed) == RF24_ERR_MALFORMED);
    assert(unifying_parse_frame(buf, 22U, &parsed) == RF24_OK);

    buf[1] = 0x77U;
    buf[21] = unifying_checksum(buf, 22U);
    assert(unifying_parse_frame(buf, 22U, &parsed) == RF24_ERR_MALFORMED);
}

static void test_no_key_material_in_logs_or_errors(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_kbd_report_t rep = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    int err_code;
    size_t i;
    uint8_t zero_key[16] = { 0 };

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);

    for (i = 0U; i < env.log_count; i++) {
        uint32_t word_a = ((uint32_t)core.unifying.link_key[0] << 24U) |
                          ((uint32_t)core.unifying.link_key[1] << 16U) |
                          ((uint32_t)core.unifying.link_key[2] << 8U) |
                          (uint32_t)core.unifying.link_key[3];
        assert((uint32_t)env.logs[i].code != word_a);
    }

    for (err_code = RF24_ERR_UNCONFIRMED; err_code <= RF24_OK; err_code++) {
        const char *s = rf24_err_str((rf24_err_t)err_code);
        assert(s != NULL);
        assert(strncmp(s, "RF24_", 5U) == 0);
    }

    assert(rf24_core_wipe_keys(&core) == RF24_OK);
    assert(memcmp(core.unifying.link_key, zero_key, 16U) == 0);
    assert(memcmp(env.nv.link_key, zero_key, 16U) == 0);
    assert(!rf24_core_is_paired(&core));
}

#else

static void test_compile_time_gate_blocks_even_when_cfg_confirmed(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_kbd_report_t rep = { .mods = 0x02U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };

    init_env(&env, &hal, &cfg);
    assert(cfg.protocol_confirmed);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(rf24_core_start_pairing(&core) == RF24_ERR_UNCONFIRMED);
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_UNCONFIRMED);
    assert(rf24_core_send_keepalive(&core, 20U) == RF24_ERR_UNCONFIRMED);
    assert(rf24_core_send_media(&core, 0x00E9U) == RF24_ERR_UNCONFIRMED);
    assert(rf24_core_reconnect(&core, 110U) == RF24_ERR_UNCONFIRMED);
    assert(env.tx_count == 0U);
}

#endif

static void test_aud160_hal_addr_flash_and_step3_parser(void) {
    const uint8_t unify_addr[RF24_ADDR_LEN] = { 0xBBU, 0x0AU, 0xDCU, 0xA5U, 0x75U };
    const uint8_t legacy_addr[RF24_ADDR_LEN] = { 0xC2U, 0xC2U, 0xC2U, 0xC2U, 0xC3U };
    static const uint8_t asym_addr[RF24_ADDR_LEN] = { 0xA1U, 0xB2U, 0xC3U, 0xD4U, 0x07U };
    uint32_t base0 = 0UL;
    uint32_t prefix0 = 0UL;
    uint8_t frame_5f[UNIFYING_PAIR_LEN];
    uint8_t frame_1f[UNIFYING_PAIR_LEN];
    unifying_parsed_frame_t parsed;

    assert(!nrf51_hal_encode_esb_addr(NULL, &base0, &prefix0));
    assert(!nrf51_hal_encode_esb_addr(unify_addr, NULL, &prefix0));
    assert(!nrf51_hal_encode_esb_addr(unify_addr, &base0, NULL));

    assert(nrf51_hal_encode_esb_addr(unify_addr, &base0, &prefix0));
    assert(base0 == 0xA53B50DDUL);
    assert(prefix0 == 0x000000AEUL);

    assert(nrf51_hal_encode_esb_addr(asym_addr, &base0, &prefix0));
    assert(base0 == 0x2BC34D85UL);
    assert(prefix0 == 0x000000E0UL);

    assert(nrf51_hal_encode_esb_addr(legacy_addr, &base0, &prefix0));
    assert(base0 == 0x43434343UL);
    assert(prefix0 == 0x000000C3UL);

    assert(!nrf51_hal_flash_range_allowed(0x3CFFFUL, 1UL));
    assert(!nrf51_hal_flash_range_allowed(0x3C000UL, 4096UL));
    assert(!nrf51_hal_flash_range_allowed(0x00000UL, 4UL));
    assert(!nrf51_hal_flash_range_allowed(0x10001000UL, 4UL));
    assert(nrf51_hal_flash_range_allowed(0x3D000UL, 1UL));
    assert(nrf51_hal_flash_range_allowed(0x3D000UL, 0x2000UL));
    assert(!nrf51_hal_flash_range_allowed(0x3D000UL, 0x2001UL));
    assert(nrf51_hal_flash_range_allowed(0x3EFFFUL, 1UL));
    assert(!nrf51_hal_flash_range_allowed(0x3EFFFUL, 2UL));
    assert(!nrf51_hal_flash_range_allowed(0x3F000UL, 1UL));
    assert(!nrf51_hal_flash_range_allowed(0x3D000UL, 0UL));
    assert(!nrf51_hal_flash_range_allowed(0x3D000UL, 0xFFFFFFFFUL));
    assert(!nrf51_hal_flash_range_allowed(0xFFFFFFFFUL, 1UL));

    memset(frame_5f, 0, sizeof(frame_5f));
    frame_5f[0] = 0x00U;
    frame_5f[1] = UNIFYING_FRAME_PAIR_REQ;
    frame_5f[2] = 0x03U;
    frame_5f[3] = 0x01U;
    frame_5f[4] = 0x01U;
    frame_5f[5] = 0x09U;
    memcpy(&frame_5f[6], "MTKB60BLE", 9U);
    frame_5f[21] = unifying_checksum(frame_5f, sizeof(frame_5f));
    assert(unifying_parse_frame(frame_5f, sizeof(frame_5f), &parsed) == RF24_OK);
    assert(parsed.frame_type == UNIFYING_FRAME_PAIR_REQ);
    assert(parsed.pair_step == 3U);

    memcpy(frame_1f, frame_5f, sizeof(frame_1f));
    frame_1f[1] = UNIFYING_FRAME_PAIR_RSP;
    frame_1f[21] = unifying_checksum(frame_1f, sizeof(frame_1f));
    assert(unifying_parse_frame(frame_1f, sizeof(frame_1f), &parsed) == RF24_ERR_MALFORMED);
}

static void test_rf24_core_pairing_and_battery_helpers(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;

    memset(&core, 0, sizeof(core));
    assert(!rf24_core_is_pairing(NULL));
    assert(!rf24_core_is_pairing(&core));
    rf24_core_set_battery_pct(NULL, 50U);

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(!rf24_core_is_pairing(&core));

    rf24_core_set_battery_pct(&core, 42U);
    assert(core.pair_cfg.battery_pct == 42U);
    assert(core.unifying.pair_cfg.battery_pct == 42U);
    rf24_core_set_battery_pct(&core, 150U);
    assert(core.pair_cfg.battery_pct == 100U);
    assert(core.unifying.pair_cfg.battery_pct == 100U);

    core.unifying.pair_state = UNIFY_PAIR_STEP1_REQ;
    assert(rf24_core_is_pairing(&core));
    core.unifying.pair_state = UNIFY_PAIR_STEP2_POLL;
    assert(rf24_core_is_pairing(&core));
    core.unifying.pair_state = UNIFY_PAIR_FINAL;
    assert(rf24_core_is_pairing(&core));
    core.unifying.pair_state = UNIFY_PAIR_DONE;
    assert(!rf24_core_is_pairing(&core));
    core.unifying.pair_state = UNIFY_PAIR_FAILED;
    assert(!rf24_core_is_pairing(&core));

    core.unifying.pair_state = UNIFY_PAIR_STEP1_REQ;
    assert(rf24_core_cancel_pairing(&core) == RF24_OK);
    assert(!rf24_core_is_pairing(&core));
}

typedef struct {
    uint8_t mem[NRF51_RF24_BOND_PAGES * NRF51_RF24_PAGE_SIZE];
    uint32_t erases[NRF51_RF24_BOND_PAGES];
    uint32_t writes;
    bool fail_erase;
    bool fail_write;
    bool torn_partial_write;
} mock_flash_t;

static bool mf_read(void *ctx, uint32_t addr, void *out, size_t len) {
    mock_flash_t *f = (mock_flash_t *)ctx;

    if (!nrf51_hal_flash_range_allowed(addr, (uint32_t)len)) {
        return false;
    }
    if (addr + len > NRF51_RF24_BOND_BASE + sizeof(f->mem)) {
        return false;
    }
    memcpy(out, &f->mem[addr - NRF51_RF24_BOND_BASE], len);
    return true;
}

static rf24_err_t mf_erase(void *ctx, uint32_t page_addr) {
    mock_flash_t *f = (mock_flash_t *)ctx;
    uint32_t idx;

    if (f->fail_erase) {
        return RF24_ERR_STORAGE;
    }
    idx = (page_addr - NRF51_RF24_BOND_BASE) / NRF51_RF24_PAGE_SIZE;
    if (idx >= NRF51_RF24_BOND_PAGES) {
        return RF24_ERR_FORBIDDEN;
    }
    memset(&f->mem[idx * NRF51_RF24_PAGE_SIZE], 0xFF, NRF51_RF24_PAGE_SIZE);
    f->erases[idx]++;
    return RF24_OK;
}

static rf24_err_t mf_write(void *ctx, uint32_t dst_addr, const uint32_t *words, uint32_t count) {
    mock_flash_t *f = (mock_flash_t *)ctx;
    uint32_t off = dst_addr - NRF51_RF24_BOND_BASE;
    uint32_t bytes = count * 4UL;
    uint32_t i;
    const uint8_t *src = (const uint8_t *)words;

    if (f->fail_write) {
        return RF24_ERR_STORAGE;
    }
    if (f->torn_partial_write) {
        uint32_t half = bytes / 2UL;
        for (i = 0UL; i < half; i++) {
            f->mem[off + i] &= src[i];
        }
        f->writes++;
        f->torn_partial_write = false;
        return RF24_ERR_STORAGE;
    }
    for (i = 0UL; i < bytes; i++) {
        f->mem[off + i] &= src[i];
    }
    f->writes++;
    return RF24_OK;
}

static void test_aud169_lfclk_rc_helper(void) {
    assert(nrf51_hal_lfclk_is_rc(0x00010000UL));
    assert(!nrf51_hal_lfclk_is_rc(0x00000000UL));
    assert(!nrf51_hal_lfclk_is_rc(0x00010001UL));
    assert(!nrf51_hal_lfclk_is_rc(0x00010002UL));
}

static void test_aud163_kbd_pair_cfg(void) {
    static const uint8_t wpid[2] = { 0x40U, 0x2DU };
    static const uint8_t serial[4] = { 0xAAU, 0xBBU, 0xCCU, 0xDDU };
    static const uint8_t lit_req2[22] = {
        0xE2U, 0x5FU, 0x02U, 0x01U, 0x02U, 0x03U, 0x04U, 0xAAU,
        0xBBU, 0xCCU, 0xDDU, 0x1EU, 0x40U, 0x00U, 0x00U, 0x04U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x43U
    };
    static const uint8_t req1_addr[5] = { 0x12U, 0x34U, 0x56U, 0x78U, 0x01U };
    static const uint8_t dev_nonce[4] = { 0x01U, 0x02U, 0x03U, 0x04U };
    unifying_pair_cfg_t cfg;
    uint8_t pkt[UNIFYING_PAIR_LEN];

    rf24_init_kbd_pair_cfg(&cfg, wpid, serial, (const uint8_t *)"MTKB60BLE", 9U, 80U, false);
    assert(cfg.caps == 0x0DU);
    assert((cfg.caps & 0x01U) != 0U);
    assert(cfg.nonzero_tag == 0x1AU);
    assert(cfg.report_types[0] == 0x1EU && cfg.report_types[1] == 0x40U &&
           cfg.report_types[2] == 0x00U && cfg.report_types[3] == 0x00U);
    assert(cfg.usability == 0x04U);
    assert(!cfg.protocol_confirmed);
    assert(cfg.final_use_0x4f);

    assert(unifying_build_pair_req(1U, 0xE1U, &cfg, req1_addr, NULL, pkt) == RF24_OK);
    assert(pkt[13] == 0x01U && pkt[14] == 0x0DU && pkt[20] == 0x1AU);
    assert(unifying_build_pair_req(2U, 0xE2U, &cfg, NULL, dev_nonce, pkt) == RF24_OK);
    assert(memcmp(pkt, lit_req2, sizeof(lit_req2)) == 0);

    assert(rf24_boot_mode_encode(false) == 0x00U);
    assert(!rf24_boot_mode_decode(0x00U));
    assert(!rf24_boot_mode_decode(0xA5U));
    assert(rf24_boot_mode_decode(rf24_boot_mode_encode(true)));
}

static void test_aud167_nv_append_power_loss_and_ro_load(void) {
    mock_flash_t mf;
    nrf51_flash_if_t fl = {
        .ctx = &mf,
        .read_bytes = mf_read,
        .erase_page = mf_erase,
        .write_words = mf_write
    };
    nrf51_hal_ctx_t ctx;
    rf24_nv_state_t in;
    rf24_nv_state_t out;
    uint32_t i;

    memset(&mf, 0, sizeof(mf));
    memset(mf.mem, 0xFF, sizeof(mf.mem));
    memset(&ctx, 0, sizeof(ctx));

    assert(nrf51_hal_nv_load(&ctx, &fl, &out) == RF24_OK);
    assert(mf.erases[0] == 0UL && mf.erases[1] == 0UL && mf.writes == 0UL);
    assert(ctx.seq == 0UL);

    for (i = 0UL; i < NRF51_RF24_SLOTS_PER_PAGE; i++) {
        memset(&in, 0, sizeof(in));
        in.magic = RF24_NV_MAGIC;
        in.version = RF24_NV_VERSION;
        in.rx_type = (uint8_t)RF24_RX_LOGITECH_UNIFYING;
        in.paired = 1U;
        in.counter_checkpoint = 64UL * (i + 1UL);
        in.crc32 = rf24_crc32(&in, offsetof(rf24_nv_state_t, crc32));
        assert(nrf51_hal_nv_save(&ctx, &fl, &in) == RF24_OK);
    }
    assert(mf.erases[0] == 0UL && mf.erases[1] == 0UL);
    assert(mf.writes == NRF51_RF24_SLOTS_PER_PAGE);

    in.counter_checkpoint = 64UL * (NRF51_RF24_SLOTS_PER_PAGE + 1UL);
    in.crc32 = rf24_crc32(&in, offsetof(rf24_nv_state_t, crc32));
    assert(nrf51_hal_nv_save(&ctx, &fl, &in) == RF24_OK);
    assert(mf.erases[1] == 0UL);
    assert(ctx.cur_bond_page == 1U);

    mf.writes = 0UL;
    memset(&ctx, 0, sizeof(ctx));
    assert(nrf51_hal_nv_load(&ctx, &fl, &out) == RF24_OK);
    assert(mf.writes == 0UL && mf.erases[0] == 0UL && mf.erases[1] == 0UL);
    assert(out.counter_checkpoint == 64UL * (NRF51_RF24_SLOTS_PER_PAGE + 1UL));
    assert(ctx.seq == NRF51_RF24_SLOTS_PER_PAGE + 1UL);

    mf.torn_partial_write = true;
    in.counter_checkpoint = 9999UL;
    in.crc32 = rf24_crc32(&in, offsetof(rf24_nv_state_t, crc32));
    assert(nrf51_hal_nv_save(&ctx, &fl, &in) == RF24_ERR_STORAGE);

    memset(&ctx, 0, sizeof(ctx));
    assert(nrf51_hal_nv_load(&ctx, &fl, &out) == RF24_OK);
    assert(out.counter_checkpoint == 64UL * (NRF51_RF24_SLOTS_PER_PAGE + 1UL));
    assert(ctx.next_slot == 2U);

    in.counter_checkpoint = 12345UL;
    in.crc32 = rf24_crc32(&in, offsetof(rf24_nv_state_t, crc32));
    assert(nrf51_hal_nv_save(&ctx, &fl, &in) == RF24_OK);
    assert(mf.erases[1] == 0UL);
    memset(&ctx, 0, sizeof(ctx));
    assert(nrf51_hal_nv_load(&ctx, &fl, &out) == RF24_OK);
    assert(out.counter_checkpoint == 12345UL);

    for (i = 3UL; i < NRF51_RF24_SLOTS_PER_PAGE; i++) {
        in.counter_checkpoint = 20000UL + i;
        in.crc32 = rf24_crc32(&in, offsetof(rf24_nv_state_t, crc32));
        assert(nrf51_hal_nv_save(&ctx, &fl, &in) == RF24_OK);
    }
    mf.mem[(2UL * NRF51_RF24_PAGE_SIZE) + NRF51_RF24_PAGE_SIZE - 1UL] = 0xFEU;
    mf.fail_erase = true;
    in.counter_checkpoint = 30000UL;
    in.crc32 = rf24_crc32(&in, offsetof(rf24_nv_state_t, crc32));
    assert(nrf51_hal_nv_save(&ctx, &fl, &in) == RF24_ERR_STORAGE);
    mf.fail_erase = false;
    memset(&ctx, 0, sizeof(ctx));
    assert(nrf51_hal_nv_load(&ctx, &fl, &out) == RF24_OK);
    assert(out.counter_checkpoint == 20000UL + (NRF51_RF24_SLOTS_PER_PAGE - 1UL));
}

#if RF24_UNIFYING_PROTOCOL_CONFIRMED

static void test_aud162_response3_published_vector(void) {
    static const uint8_t pub_rsp2[22] = {
        0x00U, 0x1FU, 0x02U, 0xBEU, 0x7EU, 0x7FU, 0xD5U, 0x58U,
        0x8AU, 0x51U, 0xEAU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x32U
    };
    static const uint8_t pub_rsp3[10] = {
        0x00U, 0x0FU, 0x06U, 0x02U, 0x03U, 0x7FU, 0xD5U, 0x58U, 0x8AU, 0xB0U
    };
    static const uint8_t rsp2_aa[22] = {
        0xE2U, 0x1FU, 0x02U, 0x55U, 0x66U, 0x77U, 0x88U, 0x58U,
        0x8AU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x61U
    };
    static const uint8_t rsp3_aa[10] = {
        0xE3U, 0x0FU, 0x06U, 0x02U, 0x03U, 0x77U, 0x88U, 0x58U, 0x8AU, 0x22U
    };
    static const uint8_t lit_rsp1[22] = {
        0xE1U, 0x1FU, 0x01U, 0xA1U, 0xB2U, 0xC3U, 0xD4U, 0x07U,
        0x00U, 0x88U, 0x08U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x7EU
    };
    unifying_parsed_frame_t p;
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    uint8_t bad_rsp3[10];
    int i;

    assert(unifying_parse_frame(pub_rsp2, 22U, &p) == RF24_OK);
    assert(p.frame_type == 0x1FU && p.pair_step == 2U);
    assert(p.rx_nonce[0] == 0xBEU && p.rx_nonce[1] == 0x7EU &&
           p.rx_nonce[2] == 0x7FU && p.rx_nonce[3] == 0xD5U);
    assert(p.rsp2_check[0] == 0x7FU && p.rsp2_check[1] == 0xD5U &&
           p.rsp2_check[2] == 0x58U && p.rsp2_check[3] == 0x8AU);

    assert(unifying_parse_frame(pub_rsp3, 10U, &p) == RF24_OK);
    assert(p.frame_type == 0x0FU && p.sub_cmd == 0x06U);
    assert(p.rsp3_const[0] == 0x02U && p.rsp3_const[1] == 0x03U);
    assert(p.rsp2_check[0] == 0x7FU && p.rsp2_check[1] == 0xD5U &&
           p.rsp2_check[2] == 0x58U && p.rsp2_check[3] == 0x8AU);

    init_env(&env, &hal, &cfg);
    env.fixed_nonce[0] = 0x99U;
    env.fixed_nonce[1] = 0xAAU;
    env.fixed_nonce[2] = 0xBBU;
    env.fixed_nonce[3] = 0xCCU;
    env.fixed_nonce_next = true;
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    env.ack_count = 7U;
    env.ack_idx = 0U;
    env.scripted_ack_lens[0] = 0U;
    env.scripted_ack_lens[1] = 22U;
    memcpy(env.scripted_acks[1], lit_rsp1, 22U);
    env.scripted_ack_lens[2] = 0U;
    env.scripted_ack_lens[3] = 22U;
    memcpy(env.scripted_acks[3], rsp2_aa, 22U);
    env.scripted_ack_lens[4] = 0U;
    env.scripted_ack_lens[5] = 10U;
    memcpy(env.scripted_acks[5], rsp3_aa, 10U);
    env.scripted_ack_lens[6] = 0U;
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    for (i = 0; i < 10; i++) {
        assert(rf24_core_poll(&core) == RF24_OK);
        if (core.unifying.pair_state == UNIFY_PAIR_DONE) {
            break;
        }
    }
    assert(core.unifying.pair_state == UNIFY_PAIR_DONE);

    init_env(&env, &hal, &cfg);
    env.fixed_nonce[0] = 0x99U;
    env.fixed_nonce[1] = 0xAAU;
    env.fixed_nonce[2] = 0xBBU;
    env.fixed_nonce[3] = 0xCCU;
    env.fixed_nonce_next = true;
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    memcpy(bad_rsp3, rsp3_aa, 10U);
    bad_rsp3[8] ^= 0x01U;
    bad_rsp3[9] = unifying_checksum(bad_rsp3, 10U);
    env.ack_count = 6U;
    env.ack_idx = 0U;
    env.scripted_ack_lens[0] = 0U;
    env.scripted_ack_lens[1] = 22U;
    memcpy(env.scripted_acks[1], lit_rsp1, 22U);
    env.scripted_ack_lens[2] = 0U;
    env.scripted_ack_lens[3] = 22U;
    memcpy(env.scripted_acks[3], rsp2_aa, 22U);
    env.scripted_ack_lens[4] = 0U;
    env.scripted_ack_lens[5] = 10U;
    memcpy(env.scripted_acks[5], bad_rsp3, 10U);
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    for (i = 0; i < 5; i++) {
        assert(rf24_core_poll(&core) == RF24_OK);
    }
    assert(rf24_core_poll(&core) == RF24_ERR_MALFORMED);
    assert(core.unifying.pair_state == UNIFY_PAIR_FAILED);
}

static void test_aud180_rsp3_constants_and_final_4f(void) {
    static const uint8_t wpid[2] = { 0x40U, 0x2DU };
    static const uint8_t serial[4] = { 0xAAU, 0xBBU, 0xCCU, 0xDDU };
    static const uint8_t lit_rsp1[22] = {
        0xE1U, 0x1FU, 0x01U, 0xA1U, 0xB2U, 0xC3U, 0xD4U, 0x07U,
        0x00U, 0x88U, 0x08U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x7EU
    };
    static const uint8_t lit_rsp2[22] = {
        0xE2U, 0x1FU, 0x02U, 0x55U, 0x66U, 0x77U, 0x88U, 0x58U,
        0x8AU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x61U
    };
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    uint8_t rsp3[10] = { 0xE3U, 0x0FU, 0x06U, 0x22U, 0x33U, 0x77U, 0x88U, 0x58U, 0x8AU, 0x00U };
    size_t i;
    size_t n4f = 0U;
    int k;

    init_env(&env, &hal, &cfg);
    rf24_init_kbd_pair_cfg(&cfg, wpid, serial, (const uint8_t *)"MTKB60BLE", 9U, 85U, true);
    env.fixed_nonce[0] = 0x11U;
    env.fixed_nonce[1] = 0x22U;
    env.fixed_nonce[2] = 0x33U;
    env.fixed_nonce[3] = 0x44U;
    env.fixed_nonce_next = true;
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    assert(core.unifying.paired);
    for (i = 0U; i < env.tx_count; i++) {
        if (env.tx_lens[i] == UNIFYING_FINAL_LEN && env.tx_packets[i][1] == UNIFYING_FRAME_SET_KEEPALIVE &&
            env.tx_packets[i][2] == 0x06U) {
            n4f++;
        }
        assert(!(env.tx_lens[i] == UNIFYING_FINAL_LEN && env.tx_packets[i][1] == UNIFYING_FRAME_PAIR_FINAL));
    }
    assert(n4f == 1U);

    init_env(&env, &hal, &cfg);
    env.fixed_nonce[0] = 0x11U;
    env.fixed_nonce[1] = 0x22U;
    env.fixed_nonce[2] = 0x33U;
    env.fixed_nonce[3] = 0x44U;
    env.fixed_nonce_next = true;
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    rsp3[9] = unifying_checksum(rsp3, 10U);
    env.ack_count = 6U;
    env.ack_idx = 0U;
    env.scripted_ack_lens[0] = 0U;
    env.scripted_ack_lens[1] = 22U;
    memcpy(env.scripted_acks[1], lit_rsp1, 22U);
    env.scripted_ack_lens[2] = 0U;
    env.scripted_ack_lens[3] = 22U;
    memcpy(env.scripted_acks[3], lit_rsp2, 22U);
    env.scripted_ack_lens[4] = 0U;
    env.scripted_ack_lens[5] = 10U;
    memcpy(env.scripted_acks[5], rsp3, 10U);
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    for (k = 0; k < 5; k++) {
        assert(rf24_core_poll(&core) == RF24_OK);
    }
    assert(rf24_core_poll(&core) == RF24_ERR_MALFORMED);
    assert(core.unifying.pair_state == UNIFY_PAIR_FAILED);
}

static void test_aud181_aes_self_test_blocks_backend(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_kbd_report_t rep = { .mods = 0x02U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    uint8_t mode;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(core.initialized && core.backend_ready);

    init_env(&env, &hal, &cfg);
    env.aes_fail = true;
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_ERR_CRYPTO_FAIL);
    assert(!core.initialized && !core.backend_ready);
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_INVALID_STATE);
    assert(rf24_core_start_pairing(&core) == RF24_ERR_INVALID_STATE);
    assert(env.tx_count == 0U && env.total_tx_attempts == 0U);

    for (mode = 1U; mode <= 3U; mode++) {
        init_env(&env, &hal, &cfg);
        env.aes_mode = mode;
        assert(rf24_core_init(&core, &hal, &cfg) == RF24_ERR_CRYPTO_FAIL);
        assert(!core.initialized && !core.backend_ready);
        assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_INVALID_STATE);
        assert(rf24_core_reconnect(&core, 110U) == RF24_ERR_INVALID_STATE);
        assert(env.tx_count == 0U && env.total_tx_attempts == 0U);
    }
}

static void test_aud182_reconnect_hunts_all_channels(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_kbd_report_t rep = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    uint32_t t0;
    uint8_t seen[80];
    size_t i;
    unsigned distinct = 0U;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    assert(esb_link_current_channel(&core.unifying.link) == 5U);

    env.attempt_us = 665U;
    env.listen_ch = 62U;
    t0 = env.now;
    assert(rf24_core_reconnect(&core, 110U) == RF24_OK);
    assert(env.now - t0 == 21UL);
    assert(esb_link_current_channel(&core.unifying.link) == 62U);

    t0 = env.now;
    assert(rf24_core_reconnect(&core, 110U) == RF24_OK);
    assert(env.now - t0 == 2UL);
    assert(esb_link_current_channel(&core.unifying.link) == 62U);

    env.listen_ch = 14U;
    t0 = env.now;
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(env.now - t0 == 12UL);
    assert(esb_link_current_channel(&core.unifying.link) == 14U);

    env.listen_ch = 0U;
    env.ch_hist_len = 0U;
    t0 = env.now;
    assert(rf24_core_reconnect(&core, 110U) == RF24_ERR_TX_NO_ACK);
    assert(env.now - t0 == 23UL);
    assert(esb_link_current_channel(&core.unifying.link) == 14U);
    assert(memcmp(env.tx_addr, core.unifying.rf_addr, RF24_ADDR_LEN) == 0);
    assert(core.unifying.bonded_addr_active);
    t0 = env.now;
    assert(rf24_core_reconnect(&core, 110U) == RF24_ERR_TX_NO_ACK);
    assert(env.now - t0 == 22UL);
    memset(seen, 0, sizeof(seen));
    for (i = 0U; i < env.ch_hist_len; i++) {
        if (env.ch_history[i] < sizeof(seen) && seen[env.ch_history[i]] == 0U) {
            seen[env.ch_history[i]] = 1U;
            distinct++;
        }
    }
    assert(distinct == 24U);
}

static size_t aud197_channels_per_pass(bool stop_each_tx, size_t *starts, size_t *idles) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_kbd_report_t rep = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    size_t before;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    env.attempt_us = 665U;
    env.xtal_start_us = 800U;
    env.xtal_stop_each_tx = stop_each_tx;
    env.listen_ch = 0U;
    env.xtal_starts = 0U;
    env.idle_calls = 0U;
    before = env.total_tx_attempts;
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_TX_NO_ACK);
    *starts = env.xtal_starts;
    *idles = env.idle_calls;
    assert(!env.xtal_on);
    return env.total_tx_attempts - before;
}

static void test_aud197_crystal_stays_on_for_whole_pass(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_kbd_report_t rep = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    size_t starts = 0U;
    size_t idles = 0U;
    size_t old_channels;

    assert(aud197_channels_per_pass(false, &starts, &idles) == 25U);
    assert(starts == 1U && idles == 1U);
    old_channels = aud197_channels_per_pass(true, &starts, &idles);
    assert(old_channels < 14U && starts == old_channels);

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    env.idle_calls = 0U;
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_OK);
    assert(env.idle_calls == 1U && !env.xtal_on);
    env.radio_io_fail = true;
    rep.keys[0] = 0U;
    assert(rf24_core_send_keyboard(&core, &rep) != RF24_OK);
    assert(env.idle_calls == 2U && !env.xtal_on);
    printf("aud197: channel tries per pass %zu -> 25\n", old_channels);
}

static void test_aud183_caps_forwarded_from_led_report(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    uint8_t reply[UNIFYING_HIDPP_LEN];
    uint8_t reply_len = 0U;
    uint8_t on_frame[10] = { 0x07U, 0x0EU, 0x02U, 0U, 0U, 0U, 0U, 0U, 0U, 0U };
    uint8_t off_frame[10] = { 0x07U, 0x0EU, 0x00U, 0U, 0U, 0U, 0U, 0U, 0U, 0U };
    uint8_t other_bits[10] = { 0x07U, 0x0EU, 0x07U, 0U, 0U, 0U, 0U, 0U, 0U, 0U };
    uint8_t bad_ck[10] = { 0x07U, 0x0EU, 0x02U, 0U, 0U, 0U, 0U, 0U, 0U, 0x55U };
    bool on = false;

    on_frame[9] = unifying_checksum(on_frame, 10U);
    off_frame[9] = unifying_checksum(off_frame, 10U);
    other_bits[9] = unifying_checksum(other_bits, 10U);
    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    rf24_runner_init(&runner, &core, 1000UL);
    assert(rf24_runner_on_enter(&runner, 1000UL, false) == RF24_OK);
    assert(!rf24_runner_take_caps(&runner, &on));

    assert(unifying_process_ack(&core.unifying, bad_ck, 10U, reply, &reply_len) == RF24_OK);
    assert(unifying_process_ack(&core.unifying, on_frame, 9U, reply, &reply_len) == RF24_OK);
    assert(!rf24_runner_take_caps(&runner, &on));

    env.ack_count = 1U;
    env.ack_idx = 0U;
    env.scripted_ack_lens[0] = 10U;
    memcpy(env.scripted_acks[0], on_frame, 10U);
    assert(rf24_runner_poll(&runner, 1100UL) == RF24_OK);
    assert(runner.ka_sent == 1UL);
    assert(rf24_runner_take_caps(&runner, &on) && on);
    assert(!rf24_runner_take_caps(&runner, &on));
    assert(unifying_process_ack(&core.unifying, on_frame, 10U, reply, &reply_len) == RF24_OK);
    assert(!rf24_runner_take_caps(&runner, &on));
    assert(unifying_process_ack(&core.unifying, other_bits, 10U, reply, &reply_len) == RF24_OK);
    assert(!rf24_runner_take_caps(&runner, &on));
    assert(unifying_process_ack(&core.unifying, off_frame, 10U, reply, &reply_len) == RF24_OK);
    assert(rf24_runner_take_caps(&runner, &on) && !on);
    assert(!rf24_runner_take_caps(&runner, &on));

    assert(rf24_runner_on_enter(&runner, 2000UL, false) == RF24_OK);
    assert(!rf24_runner_take_caps(&runner, &on));
    assert(unifying_process_ack(&core.unifying, off_frame, 10U, reply, &reply_len) == RF24_OK);
    assert(rf24_runner_take_caps(&runner, &on) && !on);
    assert(!rf24_runner_take_caps(&runner, &on));
}

static void test_aud184_connected_led_only_after_user_entry_or_pairing(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    rf24_kbd_report_t rep = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    uint32_t t;
    uint32_t wait_ms = 0UL;
    bool led_on = false;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    rf24_runner_init(&runner, &core, 1000UL);

    assert(rf24_runner_on_enter(&runner, 1000UL, false) == RF24_OK);
    assert(runner.reconnect_ok == 1UL && runner.led_pattern == RF24_LED_OFF);

    assert(rf24_runner_on_enter(&runner, 2000UL, true) == RF24_OK);
    assert(runner.reconnect_ok == 2UL && runner.led_pattern == RF24_LED_CONNECTED);
    t = 2000UL + RF24_LED_CONN_ON_MS;
    assert(!rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && !led_on);
    assert(runner.led_pattern == RF24_LED_OFF);

    assert(rf24_runner_on_wake(&runner, 5000UL) == RF24_OK);
    assert(runner.reconnect_ok == 3UL && runner.led_pattern == RF24_LED_OFF);

    env.force_no_ack = true;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep, 6000UL) == RF24_OK);
    t = 6000UL;
    while (!runner.reconnect_pending && rf24_runner_next_wake_ms(&runner, t, &wait_ms)) {
        (void)rf24_runner_poll(&runner, t);
        t += wait_ms;
    }
    env.force_no_ack = false;
    t += 6000UL;
    (void)rf24_runner_poll(&runner, t);
    assert(runner.reconnect_ok == 4UL && runner.led_pattern == RF24_LED_OFF);

    env.force_no_ack = true;
    assert(rf24_runner_on_enter(&runner, 20000UL, true) != RF24_OK);
    assert(runner.reconnect_ok == 4UL && runner.led_pattern == RF24_LED_OFF);
    env.force_no_ack = false;
    t = 20000UL;
    while (runner.reconnect_ok == 4UL && rf24_runner_next_wake_ms(&runner, t, &wait_ms)) {
        t += wait_ms;
        (void)rf24_runner_poll(&runner, t);
    }
    assert(runner.reconnect_ok == 5UL && runner.led_pattern == RF24_LED_CONNECTED);
}

static void typing_until(mock_env_t *env, rf24_runner_t *runner, uint32_t *t, uint32_t end_ms, uint32_t *next_ev, unsigned *k, bool typing) {
    rf24_kbd_report_t rep_a = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t rep_up = { .mods = 0U, .reserved = 0U, .keys = { 0U, 0U, 0U, 0U, 0U, 0U } };

    while (*t < end_ms) {
        uint32_t w = 0UL;
        uint32_t nt = end_ms;

        if (typing && *next_ev < nt) {
            nt = *next_ev;
        }
        if (rf24_runner_next_wake_ms(runner, *t, &w) && *t + w < nt) {
            nt = *t + w;
        }
        *t = nt;
        env->now = *t;
        if (typing && *t == *next_ev) {
            assert(rf24_runner_enqueue_keyboard(runner, ((*k & 1U) == 0U) ? &rep_a : &rep_up, *t) == RF24_OK);
            *next_ev += 60UL;
            (*k)++;
        }
        (void)rf24_runner_poll(runner, *t);
    }
}

static void test_aud185_keepalive_never_starved_by_reports(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    rf24_kbd_report_t rep_a = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    uint32_t t = 1000UL;
    uint32_t next_ev = 1060UL;
    uint32_t t_key;
    size_t ka_before;
    unsigned k = 0U;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    rf24_runner_init(&runner, &core, 1000UL);
    env.now = 1000UL;
    assert(rf24_runner_on_enter(&runner, 1000UL, false) == RF24_OK);
    env.last_ka_ms = 1000UL;
    env.ka_count = 1U;
    env.max_ka_gap = 0UL;
    typing_until(&env, &runner, &t, 6000UL, &next_ev, &k, true);
    assert(k == 83U);
    assert(runner.tx_ok == 83UL && runner.q_len == 0U);
    assert(env.max_ka_gap <= 105UL);
    assert(6000UL - env.last_ka_ms <= 105UL);
    assert(env.ka_count > 60U);

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    rf24_runner_init(&runner, &core, 1000UL);
    env.now = 1000UL;
    assert(rf24_runner_on_enter(&runner, 1000UL, false) == RF24_OK);
    t = 1000UL;
    next_ev = 1UL << 30;
    typing_until(&env, &runner, &t, 70000UL, &next_ev, &k, false);
    assert(runner.ka_tier == 2U);
    t_key = t + 300UL;
    env.now = t_key;
    ka_before = env.ka_count;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, t_key) == RF24_OK);
    assert(rf24_runner_poll(&runner, t_key) == RF24_OK);
    t = t_key;
    while (env.ka_count == ka_before && t < t_key + 200UL) {
        uint32_t w = 0UL;

        assert(rf24_runner_next_wake_ms(&runner, t, &w));
        t += w;
        env.now = t;
        (void)rf24_runner_poll(&runner, t);
    }
    assert(env.ka_count == ka_before + 1U);
    assert(t - t_key == 40UL);
    assert(runner.ka_tier == 0U);
}

static void test_aud186_short_outage_no_full_reconnect(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    uint32_t t = 1000UL;
    uint32_t next_ev = 1060UL;
    size_t rc_before;
    unsigned k = 0U;
    int pass;

    for (pass = 0; pass < 2; pass++) {
        init_env(&env, &hal, &cfg);
        assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
        run_pairing(&core, &env);
        rf24_runner_init(&runner, &core, 1000UL);
        env.now = 1000UL;
        assert(rf24_runner_on_enter(&runner, 1000UL, false) == RF24_OK);
        t = 1000UL;
        next_ev = 1060UL;
        k = 0U;
        typing_until(&env, &runner, &t, 2000UL, &next_ev, &k, true);
        assert(runner.reconnect_attempts == 1UL && runner.q_len == 0U);
        rc_before = env.rc_tx;

        env.force_no_ack = true;
        typing_until(&env, &runner, &t, (pass == 0) ? 2500UL : 4500UL, &next_ev, &k, true);
        env.force_no_ack = false;
        typing_until(&env, &runner, &t, 7000UL, &next_ev, &k, true);
        if (pass == 0) {
            assert(env.rc_tx == rc_before);
            assert(runner.reconnect_attempts == 1UL && runner.reconnect_ok == 1UL);
            assert(runner.queue_drops == 0UL);
        } else {
            assert(env.rc_tx > rc_before);
            assert(runner.reconnect_attempts >= 2UL);
        }
        assert(runner.q_len == 0U && !runner.reconnect_pending && !runner.stall_halted);
        assert(runner.consec_fail == 0U);
    }

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    rf24_runner_init(&runner, &core, 1000UL);
    env.now = 1000UL;
    assert(rf24_runner_on_enter(&runner, 1000UL, false) == RF24_OK);
    env.force_no_ack = true;
    assert(rf24_runner_poll(&runner, 1100UL) == RF24_ERR_TX_NO_ACK);
    assert(runner.next_ka_ms == 1115UL);
    {
        uint32_t w = 0UL;

        assert(rf24_runner_next_wake_ms(&runner, 1100UL, &w) && w == 15UL);
    }
    for (t = 1115UL; t <= 3110UL; t += 15UL) {
        assert(!runner.reconnect_pending);
        assert(rf24_runner_poll(&runner, t) == RF24_ERR_TX_NO_ACK);
    }
    assert(runner.reconnect_pending && runner.reconnect_attempts == 1UL);
}

static void aud187_start(mock_env_t *env, rf24_hal_t *hal, unifying_pair_cfg_t *cfg, rf24_core_t *core, rf24_runner_t *runner) {
    init_env(env, hal, cfg);
    assert(rf24_core_init(core, hal, cfg) == RF24_OK);
    run_pairing(core, env);
    rf24_runner_init(runner, core, 1000UL);
    env->now = 1000UL;
    assert(rf24_runner_on_enter(runner, 1000UL, false) == RF24_OK);
    memset(s_seen_has, 0, sizeof(s_seen_has));
    env->trk_core = core;
    env->trk_hal = hal;
}

static void test_aud187_retry_reuses_frame_and_counter(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    rf24_kbd_report_t rep_a = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t rep_ab = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0x05U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t rep_up = { .mods = 0U, .reserved = 0U, .keys = { 0U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t dec;
    uint32_t ctr = 0UL;
    uint32_t n0;
    uint32_t t = 1000UL;
    uint32_t next_ev = 1UL << 30;
    unsigned k = 0U;
    size_t rc_before;

    aud187_start(&env, &hal, &cfg, &core, &runner);
    n0 = rf24_core_counter(&core);
    env.force_no_ack = true;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 1000UL) == RF24_OK);
    (void)rf24_runner_poll(&runner, 1000UL);
    typing_until(&env, &runner, &t, 3500UL, &next_ev, &k, false);
    assert(env.trk_attempts > 20U && env.trk_changes == 1U && env.trk_conflicts == 0U);
    assert(rf24_core_counter(&core) == n0 + 1UL);
    assert(env.rc_tx > 0U);
    assert(runner.reconnect_attempts >= 2UL);
    env.force_no_ack = false;
    env.tx_count = 0U;
    typing_until(&env, &runner, &t, 4500UL, &next_ev, &k, false);
    assert(runner.q_len == 0U && env.tx_count >= 1U);
    assert(unifying_decrypt_enc_kbd(&hal, core.unifying.link_key, env.tx_packets[0], &dec, &ctr) == RF24_OK);
    assert(ctr == n0 && dec.keys[0] == 0x04U);
    assert(rf24_core_counter(&core) == n0 + 1UL);
    env.tx_count = 0U;
    t = 4600UL;
    env.now = t;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_up, t) == RF24_OK);
    assert(rf24_runner_poll(&runner, t) == RF24_OK);
    assert(unifying_decrypt_enc_kbd(&hal, core.unifying.link_key, env.tx_packets[0], &dec, &ctr) == RF24_OK);
    assert(ctr == n0 + 1UL && dec.keys[0] == 0U);
    assert(env.trk_conflicts == 0U);

    aud187_start(&env, &hal, &cfg, &core, &runner);
    n0 = rf24_core_counter(&core);
    t = 1000UL;
    env.force_no_ack = true;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 1000UL) == RF24_OK);
    (void)rf24_runner_poll(&runner, 1000UL);
    typing_until(&env, &runner, &t, 2000UL, &next_ev, &k, false);
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_ab, 2000UL) == RF24_OK);
    typing_until(&env, &runner, &t, 2600UL, &next_ev, &k, false);
    assert(rf24_core_counter(&core) == n0 + 1UL);
    rc_before = env.rc_tx;
    assert(rc_before > 0U);
    env.force_no_ack = false;
    env.tx_count = 0U;
    typing_until(&env, &runner, &t, 4000UL, &next_ev, &k, false);
    assert(runner.q_len == 0U && env.tx_count >= 2U);
    assert(unifying_decrypt_enc_kbd(&hal, core.unifying.link_key, env.tx_packets[0], &dec, &ctr) == RF24_OK);
    assert(ctr == n0 && dec.keys[0] == 0x04U && dec.keys[1] == 0U);
    assert(unifying_decrypt_enc_kbd(&hal, core.unifying.link_key, env.tx_packets[1], &dec, &ctr) == RF24_OK);
    assert(ctr == n0 + 1UL && dec.keys[0] == 0x04U && dec.keys[1] == 0x05U);
    assert(rf24_core_counter(&core) == n0 + 2UL);
    assert(env.trk_conflicts == 0U);

    aud187_start(&env, &hal, &cfg, &core, &runner);
    n0 = rf24_core_counter(&core);
    t = 1000UL;
    env.force_no_ack = true;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 1000UL) == RF24_OK);
    (void)rf24_runner_poll(&runner, 1000UL);
    typing_until(&env, &runner, &t, 4500UL, &next_ev, &k, false);
    assert(rf24_core_counter(&core) == n0 + 1UL);
    env.force_no_ack = false;
    env.tx_count = 0U;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_up, 4500UL) == RF24_OK);
    typing_until(&env, &runner, &t, 14000UL, &next_ev, &k, false);
    assert(env.tx_count >= 1U);
    {
        size_t fi = 0U;

        while (fi < env.tx_count && !(env.tx_lens[fi] == UNIFYING_ENC_KBD_LEN && env.tx_packets[fi][1] == UNIFYING_FRAME_ENC_KBD)) {
            fi++;
        }
        assert(fi < env.tx_count);
        assert(unifying_decrypt_enc_kbd(&hal, core.unifying.link_key, env.tx_packets[fi], &dec, &ctr) == RF24_OK);
        assert(ctr == n0 + 1UL && dec.keys[0] == 0U && dec.mods == 0U);
    }
    assert(env.trk_conflicts == 0U);
}

static uint32_t aud187_rng(uint32_t *st) {
    *st ^= *st << 13U;
    *st ^= *st >> 17U;
    *st ^= *st << 5U;
    return *st;
}

static void test_aud187_random_loss_never_reuses_counter_for_other_plaintext(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    uint32_t rng = 0x1234567U;
    uint32_t t = 1000UL;
    uint32_t loss_until = 0UL;
    unsigned i;
    unsigned sent = 0U;

    aud187_start(&env, &hal, &cfg, &core, &runner);
    for (i = 0U; i < 10000U; i++) {
        rf24_kbd_report_t rep;
        uint32_t end = t + 60UL;

        memset(&rep, 0, sizeof(rep));
        if ((i & 1U) == 0U) {
            rep.keys[0] = (uint8_t)(0x04U + (aud187_rng(&rng) % 4U));
            if ((aud187_rng(&rng) % 5U) == 0U) {
                rep.keys[1] = (uint8_t)(0x08U + (aud187_rng(&rng) % 4U));
            }
        }
        if (t >= loss_until && (aud187_rng(&rng) % 40U) == 0U) {
            loss_until = t + 20UL + (aud187_rng(&rng) % 2800UL);
        }
        env.now = t;
        env.force_no_ack = t < loss_until;
        if (rf24_runner_enqueue_keyboard(&runner, &rep, t) == RF24_OK) {
            sent++;
        }
        (void)rf24_runner_poll(&runner, t);
        while (t < end) {
            uint32_t w = 0UL;
            uint32_t nt = end;

            if (rf24_runner_next_wake_ms(&runner, t, &w) && t + w < nt) {
                nt = t + w;
            }
            t = nt;
            env.now = t;
            env.force_no_ack = t < loss_until;
            (void)rf24_runner_poll(&runner, t);
        }
    }
    assert(sent == 10000U);
    assert(env.trk_conflicts == 0U);
    assert(env.trk_attempts > 10000U);
    assert(runner.tx_ok > 3000UL);
    assert(env.trk_max_ctr < 16384UL);
}

static void test_aud164_aud165_runner(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    rf24_kbd_report_t rep_a = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t rep_b = { .mods = 0U, .reserved = 0U, .keys = { 0x05U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t rep_up = { .mods = 0U, .reserved = 0U, .keys = { 0U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t dec_rep;
    uint32_t dec_ctr = 0UL;
    uint32_t wait_ms = 0UL;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);

    rf24_runner_init(&runner, &core, 1000UL);
    env.tx_count = 0U;
    assert(rf24_runner_on_enter(&runner, 1000UL, true) == RF24_OK);
    assert(runner.reconnect_attempts == 1UL && runner.reconnect_ok == 1UL);
    assert(env.tx_count == 4U && env.tx_packets[0][1] == UNIFYING_FRAME_RECONNECT);

    env.tx_count = 0U;
    env.force_no_ack = true;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 1010UL) == RF24_OK);
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_up, 1010UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 1010UL) == RF24_ERR_TX_NO_ACK);
    assert(runner.q_len == 2U);
    assert(rf24_core_counter(&core) == 2UL);

    assert(rf24_runner_poll(&runner, 1015UL) == RF24_OK);
    assert(runner.q_len == 2U);
    assert(rf24_runner_next_wake_ms(&runner, 1015UL, &wait_ms));
    assert(wait_ms == 10UL);

    env.force_no_ack = false;
    env.tx_count = 0U;
    assert(rf24_runner_poll(&runner, 1025UL) == RF24_OK);
    assert(runner.q_len == 0U && runner.tx_ok == 2UL);
    assert(env.tx_count == 2U);
    assert(unifying_decrypt_enc_kbd(&hal, core.unifying.link_key, env.tx_packets[0], &dec_rep, &dec_ctr) == RF24_OK);
    assert(dec_ctr == 1UL && dec_rep.keys[0] == 0x04U);
    assert(unifying_decrypt_enc_kbd(&hal, core.unifying.link_key, env.tx_packets[1], &dec_rep, &dec_ctr) == RF24_OK);
    assert(dec_ctr == 2UL && dec_rep.keys[0] == 0x00U);

    env.tx_count = 0U;
    env.force_no_ack = true;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 2000UL) == RF24_OK);
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_b, 2000UL) == RF24_OK);
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_up, 2000UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 2000UL) == RF24_ERR_TX_NO_ACK);
    assert(rf24_runner_poll(&runner, 2015UL) == RF24_ERR_TX_NO_ACK);
    assert(rf24_runner_poll(&runner, 2030UL) == RF24_ERR_TX_NO_ACK);
    assert(runner.consec_fail == 3U && !runner.reconnect_pending);
    assert(runner.reconnect_attempts == 1UL);

    assert(rf24_runner_poll(&runner, 4000UL) == RF24_ERR_TX_NO_ACK);
    assert(runner.reconnect_pending);
    assert(rf24_runner_poll(&runner, 4005UL) == RF24_ERR_TX_NO_ACK);
    assert(runner.reconnect_attempts == 2UL);
    assert(runner.reconnect_backoff_ms == 200UL);
    assert(rf24_runner_poll(&runner, 4205UL) == RF24_ERR_TX_NO_ACK);
    assert(runner.reconnect_attempts == 3UL);
    assert(runner.reconnect_backoff_ms == 400UL);

    env.force_no_ack = false;
    env.tx_count = 0U;
    assert(rf24_runner_poll(&runner, 5000UL) == RF24_OK);
    assert(runner.reconnect_ok == 2UL);
    assert(runner.queue_drops == 3UL);
    assert(runner.q_len == 0U);
    assert(unifying_decrypt_enc_kbd(&hal,
                                    core.unifying.link_key,
                                    env.tx_packets[env.tx_count - 1U],
                                    &dec_rep,
                                    &dec_ctr) == RF24_OK);
    assert(dec_rep.keys[0] == 0x00U && dec_rep.mods == 0x00U);

    env.tx_count = 0U;
    assert(rf24_runner_on_wake(&runner, 6000UL) == RF24_OK);
    assert(runner.reconnect_ok == 3UL);
    assert(env.tx_count == 4U);

    assert(rf24_runner_next_wake_ms(&runner, 6000UL, &wait_ms) && wait_ms == 100UL);
    env.tx_count = 0U;
    assert(rf24_runner_poll(&runner, 6100UL) == RF24_OK);
    assert(env.tx_count == 1U && env.tx_packets[0][1] == UNIFYING_FRAME_KEEPALIVE);
    assert(env.tx_packets[0][3] == 110U);

    assert(rf24_runner_poll(&runner, 36000UL) == RF24_OK);
    assert(runner.ka_tier == 1U);
    assert(rf24_runner_next_wake_ms(&runner, 36000UL, &wait_ms) && wait_ms == 250UL);

    assert(rf24_runner_poll(&runner, 66000UL) == RF24_OK);
    assert(runner.ka_tier == 2U);
    assert(rf24_runner_next_wake_ms(&runner, 66000UL, &wait_ms) && wait_ms == 1100UL);

    env.tx_count = 0U;
    rf24_runner_on_sleep(&runner);
    assert(env.tx_count == 0U);
    assert(!rf24_runner_next_wake_ms(&runner, 67100UL, &wait_ms));
    env.tx_count = 0U;
    assert(rf24_runner_poll(&runner, 67100UL) == RF24_OK);
    assert(env.tx_count == 0U);

    assert(rf24_runner_on_wake(&runner, 68000UL) == RF24_OK);
    env.tx_count = 0U;
    rf24_runner_on_exit(&runner);
    assert(env.tx_count == 0U);

    assert(rf24_runner_on_wake(&runner, 68050UL) == RF24_OK);
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 68060UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 68060UL) == RF24_OK);
    env.tx_count = 0U;
    rf24_runner_on_exit(&runner);
    assert(env.tx_count == 1U);
    assert(unifying_decrypt_enc_kbd(&hal, core.unifying.link_key, env.tx_packets[0], &dec_rep, &dec_ctr) == RF24_OK);
    assert(dec_rep.mods == 0U && dec_rep.keys[0] == 0U);
    assert(!rf24_runner_next_wake_ms(&runner, 68100UL, &wait_ms));
}

static void test_aud166_esb_pass_cap_and_pid(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    esb_link_t link;
    const uint8_t *chs;
    uint8_t ch_cnt = 0U;
    const uint8_t payload[5] = { 0x00U, 0x40U, 0x00U, 0x64U, 0x5CU };
    size_t i;
    uint8_t first_pid;
    uint8_t ch_after_p1;

    init_env(&env, &hal, &cfg);
    env.tx_step_ms = 8UL;
    for (i = 0U; i < 32U; i++) {
        env.next_tx_errs[i] = RF24_ERR_TX_NO_ACK;
    }
    env.tx_err_count = 32U;
    env.tx_err_idx = 0U;
    chs = unifying_channel_table(&ch_cnt);
    assert(esb_link_init(&link, &hal, chs, ch_cnt, 0U, ch_cnt) == RF24_OK);

    env.attempt_count = 0U;
    assert(esb_link_send(&link, payload, sizeof(payload)) == RF24_ERR_TX_NO_ACK);
    assert(env.now <= 32UL);
    assert(env.ch_hist_len == 4U);
    assert(env.attempt_count == 3U);
    first_pid = link.pid;
    for (i = 0U; i < env.attempt_count; i++) {
        assert(env.attempt_pids[i] == first_pid);
    }
    ch_after_p1 = esb_link_current_channel(&link);
    assert(ch_after_p1 == chs[3]);

    env.tx_err_idx = 0U;
    env.tx_err_count = 32U;
    env.ch_hist_len = 0U;
    env.attempt_count = 0U;
    assert(esb_link_resend(&link, payload, sizeof(payload)) == RF24_ERR_TX_NO_ACK);
    assert(link.pid == first_pid);
    assert(env.ch_hist_len == 3U);
    assert(env.ch_history[0] == chs[4]);
    assert(env.attempt_count == 3U);
    for (i = 0U; i < env.attempt_count; i++) {
        assert(env.attempt_pids[i] == first_pid);
    }

    env.tx_err_count = 0U;
    env.tx_count = 0U;
    assert(esb_link_resend(&link, payload, sizeof(payload)) == RF24_OK);
    assert(env.tx_count == 1U);
    assert(env.tx_pids[0] == first_pid);

    assert(esb_link_send(&link, payload, sizeof(payload)) == RF24_OK);
    assert(env.tx_pids[1] == (uint8_t)((first_pid + 1U) & 0x03U));
}

static void test_aud168_pairing_missed_ack_retries(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    uint8_t k;
    size_t i;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    env.auto_pair_dongle = true;
    env.tx_step_ms = 30UL;
    assert(rf24_core_start_pairing(&core) == RF24_OK);

    for (k = 0U; k < 9U; k++) {
        env.next_tx_errs[0] = RF24_ERR_TX_NO_ACK;
        env.tx_err_count = 1U;
        env.tx_err_idx = 0U;
        assert(rf24_core_poll(&core) == RF24_ERR_TX_NO_ACK);
        assert(core.unifying.pair_state == UNIFY_PAIR_STEP1_REQ);
    }
    env.tx_err_count = 0U;
    assert(rf24_core_poll(&core) == RF24_OK);
    assert(core.unifying.pair_state == UNIFY_PAIR_STEP1_POLL);

    for (k = 0U; k < 9U; k++) {
        env.next_tx_errs[0] = RF24_ERR_TX_NO_ACK;
        env.tx_err_count = 1U;
        env.tx_err_idx = 0U;
        assert(rf24_core_poll(&core) == RF24_ERR_TX_NO_ACK);
        assert(core.unifying.pair_state == UNIFY_PAIR_STEP1_POLL);
    }
    env.tx_err_count = 0U;
    for (i = 0U; i < 12U; i++) {
        assert(rf24_core_poll(&core) == RF24_OK);
        if (core.unifying.pair_state == UNIFY_PAIR_DONE) {
            break;
        }
    }
    assert(core.unifying.pair_state == UNIFY_PAIR_DONE);

    assert(rf24_core_start_pairing(&core) == RF24_OK);
    assert(rf24_core_poll(&core) == RF24_OK);
    for (k = 0U; k < 10U; k++) {
        env.next_tx_errs[0] = RF24_ERR_TX_NO_ACK;
        env.tx_err_count = 1U;
        env.tx_err_idx = 0U;
        assert(rf24_core_poll(&core) == RF24_ERR_TX_NO_ACK);
    }
    assert(core.unifying.pair_state == UNIFY_PAIR_FAILED);
    assert(core.unifying.bonded_addr_active);
}

static bool ch_in_table(uint8_t ch, const uint8_t *tbl, uint8_t cnt) {
    uint8_t i;

    for (i = 0U; i < cnt; i++) {
        if (tbl[i] == ch) {
            return true;
        }
    }
    return false;
}

static void test_aud170_final_channel_retry_and_no_double_save(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    const uint8_t *pair_chs;
    const uint8_t *data_chs;
    uint8_t pair_cnt = 0U;
    uint8_t data_cnt = 0U;
    size_t saves_before;
    uint8_t k;
    int step;

    pair_chs = unifying_pair_channel_table(&pair_cnt);
    data_chs = unifying_channel_table(&data_cnt);
    assert(pair_cnt > 0U && data_cnt > 0U);

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    env.auto_pair_dongle = true;
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    for (step = 0; step < 6; step++) {
        assert(rf24_core_poll(&core) == RF24_OK);
    }
    assert(core.unifying.pair_state == UNIFY_PAIR_FINAL);

    env.auto_pair_dongle = false;
    saves_before = env.save_count;
    env.tx_count = 0U;
    env.attempt_count = 0U;
    env.tx_step_ms = 30UL;
    for (k = 0U; k < 3U; k++) {
        env.next_tx_errs[0] = RF24_ERR_TX_NO_ACK;
        env.tx_err_count = 1U;
        env.tx_err_idx = 0U;
        assert(rf24_core_poll(&core) == RF24_ERR_TX_NO_ACK);
        assert(core.unifying.pair_state == UNIFY_PAIR_FINAL);
        assert(env.save_count == saves_before + 1U);
        assert(!core.unifying.bonded_addr_active);
        assert(ch_in_table(env.channel, pair_chs, pair_cnt));
        assert(core.unifying.next_counter == 1UL);
    }
    assert(env.attempt_pids[1] == env.attempt_pids[0]);
    assert(env.attempt_pids[2] == env.attempt_pids[0]);

    env.tx_err_count = 0U;
    env.tx_count = 0U;
    assert(rf24_core_poll(&core) == RF24_OK);
    assert(core.unifying.pair_state == UNIFY_PAIR_DONE);
    assert(env.save_count == saves_before + 1U);
    assert(env.tx_count == 1U);
    assert(ch_in_table(env.tx_channels[0], pair_chs, pair_cnt));
    assert(memcmp(env.tx_addrs[0], core.unifying.rf_addr, RF24_ADDR_LEN) == 0);
    assert(core.unifying.bonded_addr_active);
    assert(esb_link_current_channel(&core.unifying.link) == data_chs[0]);
    assert(core.unifying.next_counter == 1UL);

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    rf24_runner_init(&runner, &core, env.now);
    assert(rf24_runner_on_enter(&runner, env.now, true) == RF24_OK);
    env.auto_pair_dongle = true;
    assert(rf24_runner_prepare_pair(&runner) == RF24_OK);
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    for (step = 0; step < 6; step++) {
        env.now += 10UL;
        assert(rf24_runner_poll(&runner, env.now) == RF24_OK);
    }
    assert(core.unifying.pair_state == UNIFY_PAIR_FINAL);

    env.auto_pair_dongle = false;
    saves_before = env.save_count;
    env.tx_step_ms = 30UL;
    for (k = 0U; k < 10U; k++) {
        env.next_tx_errs[0] = RF24_ERR_TX_NO_ACK;
        env.tx_err_count = 1U;
        env.tx_err_idx = 0U;
        env.now += 10UL;
        assert(rf24_runner_poll(&runner, env.now) == RF24_ERR_TX_NO_ACK);
    }
    assert(env.save_count == saves_before + 1U);
    assert(core.unifying.pair_state == UNIFY_PAIR_FAILED);
    assert(rf24_core_is_paired(&core));
    assert(core.unifying.bonded_addr_active);
    assert(esb_link_current_channel(&core.unifying.link) == data_chs[0]);
    assert(core.unifying.next_counter == 1UL);
    assert(runner.reconnect_pending);

    env.tx_err_count = 0U;
    env.tx_count = 0U;
    env.now += 10UL;
    assert(rf24_runner_poll(&runner, env.now) == RF24_OK);
    assert(runner.reconnect_ok == 1UL);
    assert(!runner.reconnect_pending);
}

static void test_aud171_ack_payload_and_runner_key_release(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    rf24_kbd_report_t press = { .mods = 0x00U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t release = { .mods = 0x00U, .reserved = 0U, .keys = { 0U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t dec;
    uint32_t ctr = 0UL;
    uint32_t wait_ms = 0UL;
    uint8_t bad_ack[10] = { 0x07U, 0x10U, 0x01U, 0x00U, 0x10U, 0U, 0U, 0U, 0U, 0xFFU };
    uint8_t ver_q[10] = { 0x07U, 0x10U, 0x01U, 0x00U, 0x13U, 0U, 0U, 0U, 0U, 0x00U };

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);

    env.tx_count = 0U;
    env.ack_count = 1U;
    env.ack_idx = 0U;
    env.scripted_ack_lens[0] = 10U;
    memcpy(env.scripted_acks[0], bad_ack, 10U);
    assert(rf24_core_send_keyboard(&core, &press) == RF24_OK);
    assert(env.tx_count == 1U);

    ver_q[9] = unifying_checksum(ver_q, 10U);
    env.tx_count = 0U;
    env.ack_count = 2U;
    env.ack_idx = 0U;
    env.scripted_ack_lens[0] = 10U;
    memcpy(env.scripted_acks[0], ver_q, 10U);
    env.scripted_ack_lens[1] = 0U;
    env.next_tx_errs[0] = RF24_OK;
    env.next_tx_errs[1] = RF24_ERR_RADIO_IO;
    env.tx_err_count = 2U;
    env.tx_err_idx = 0U;
    assert(rf24_core_send_keyboard(&core, &release) == RF24_OK);
    assert(env.tx_count == 1U);

    env.tx_err_count = 0U;
    env.ack_count = 0U;
    rf24_runner_init(&runner, &core, 100UL);
    assert(rf24_runner_on_enter(&runner, 100UL, true) == RF24_OK);
    assert(rf24_runner_enqueue_keyboard(&runner, &press, 110UL) == RF24_OK);
    assert(rf24_runner_enqueue_keyboard(&runner, &release, 120UL) == RF24_OK);

    env.tx_count = 0U;
    env.next_tx_errs[0] = RF24_ERR_RADIO_IO;
    env.tx_err_count = 1U;
    env.tx_err_idx = 0U;
    assert(rf24_runner_poll(&runner, 120UL) == RF24_ERR_RADIO_IO);
    assert(runner.q_len == 1U);
    assert(runner.kbd_pending_delivery);
    assert(memcmp(&runner.queue[runner.q_head].kbd, &release, sizeof(release)) == 0);
    assert(rf24_runner_next_wake_ms(&runner, 120UL, &wait_ms));
    assert(wait_ms == RF24_RUNNER_RETRY_MS);

    env.tx_err_count = 0U;
    env.tx_count = 0U;
    assert(rf24_runner_poll(&runner, 120UL + RF24_RUNNER_RETRY_MS) == RF24_OK);
    assert(runner.q_len == 0U);
    assert(!runner.kbd_pending_delivery);
    assert(env.tx_count == 1U);
    assert(unifying_decrypt_enc_kbd(&hal, core.unifying.link_key, env.tx_packets[0], &dec, &ctr) == RF24_OK);
    assert(memcmp(&dec, &release, sizeof(release)) == 0);
}

static void test_aud172_step1_30s_retry_short_steps23_cancel(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    const uint8_t *pair_chs;
    uint8_t pair_cnt = 0U;
    uint8_t pid0 = 0U;
    uint8_t k;

    pair_chs = unifying_pair_channel_table(&pair_cnt);
    assert(pair_cnt > 0U);

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    env.force_no_ack = true;
    env.tx_step_ms = 30UL;
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    for (k = 0U; k < 25U; k++) {
        env.attempt_count = 0U;
        assert(rf24_core_poll(&core) == RF24_ERR_TX_NO_ACK);
        assert(core.unifying.pair_state == UNIFY_PAIR_STEP1_REQ);
        if (k == 0U) {
            pid0 = env.attempt_pids[0];
        } else {
            assert(env.attempt_pids[0] == pid0);
        }
        if (k == 12U) {
            env.now += 5000UL;
        }
    }
    assert(ch_in_table(env.channel, pair_chs, pair_cnt));

    env.force_no_ack = false;
    env.auto_pair_dongle = true;
    env.now += 10000UL;
    for (k = 0U; k < 10U; k++) {
        assert(rf24_core_poll(&core) == RF24_OK);
        if (core.unifying.pair_state == UNIFY_PAIR_DONE) {
            break;
        }
    }
    assert(core.unifying.pair_state == UNIFY_PAIR_DONE);
    assert(rf24_core_is_paired(&core));

    env.auto_pair_dongle = false;
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    assert(rf24_core_poll(&core) == RF24_OK);
    assert(core.unifying.pair_state == UNIFY_PAIR_STEP1_POLL);
    env.auto_pair_dongle = true;
    assert(rf24_core_poll(&core) == RF24_OK);
    assert(core.unifying.pair_state == UNIFY_PAIR_STEP2_REQ);
    env.auto_pair_dongle = false;
    for (k = 0U; k < 10U; k++) {
        env.next_tx_errs[0] = RF24_ERR_TX_NO_ACK;
        env.tx_err_count = 1U;
        env.tx_err_idx = 0U;
        assert(rf24_core_poll(&core) == RF24_ERR_TX_NO_ACK);
    }
    assert(core.unifying.pair_state == UNIFY_PAIR_FAILED);
    assert(rf24_core_is_paired(&core));
    assert(core.unifying.bonded_addr_active);

    env.tx_err_count = 0U;
    env.auto_pair_dongle = true;
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    for (k = 0U; k < 4U; k++) {
        assert(rf24_core_poll(&core) == RF24_OK);
    }
    assert(core.unifying.pair_state == UNIFY_PAIR_STEP3_REQ);
    env.now += UNIFYING_STEP_TIMEOUT_MS;
    assert(rf24_core_poll(&core) == RF24_ERR_TIMEOUT);
    assert(core.unifying.pair_state == UNIFY_PAIR_FAILED);
    assert(core.unifying.bonded_addr_active);

    rf24_runner_init(&runner, &core, env.now);
    assert(rf24_runner_on_enter(&runner, env.now, true) == RF24_OK);
    assert(rf24_runner_prepare_pair(&runner) == RF24_OK);
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    assert(rf24_core_is_pairing(&core));
    rf24_runner_on_exit(&runner);
    assert(!rf24_core_is_pairing(&core));
    assert(core.unifying.pair_state == UNIFY_PAIR_IDLE);
    assert(core.unifying.bonded_addr_active);

    assert(rf24_core_start_pairing(&core) == RF24_OK);
    assert(rf24_core_is_pairing(&core));
    assert(rf24_core_cancel_pairing(&core) == RF24_OK);
    assert(!rf24_core_is_pairing(&core));
    assert(core.unifying.pair_state == UNIFY_PAIR_IDLE);
    assert(core.unifying.bonded_addr_active);
}

typedef struct {
    mock_env_t base;
    mock_flash_t flash;
    nrf51_flash_if_t fl;
    nrf51_hal_ctx_t nv_ctx;
} flash_env_t;

static rf24_err_t fenv_store_load(void *ctx, rf24_nv_state_t *out) {
    flash_env_t *f = (flash_env_t *)ctx;
    return nrf51_hal_nv_load(&f->nv_ctx, &f->fl, out);
}

static rf24_err_t fenv_store_save(void *ctx, const rf24_nv_state_t *in) {
    flash_env_t *f = (flash_env_t *)ctx;
    f->base.save_count++;
    return nrf51_hal_nv_save(&f->nv_ctx, &f->fl, in);
}

static rf24_err_t fenv_store_wipe(void *ctx) {
    flash_env_t *f = (flash_env_t *)ctx;
    f->base.wipe_count++;
    return nrf51_hal_nv_wipe(&f->nv_ctx, &f->fl);
}

static rf24_err_t fenv_store_prepare(void *ctx) {
    flash_env_t *f = (flash_env_t *)ctx;
    return nrf51_hal_nv_prepare(&f->nv_ctx, &f->fl);
}

static void init_flash_env(flash_env_t *fe, rf24_hal_t *hal, unifying_pair_cfg_t *cfg) {
    memset(fe, 0, sizeof(*fe));
    init_env(&fe->base, hal, cfg);
    memset(fe->flash.mem, 0xFF, sizeof(fe->flash.mem));
    fe->fl.ctx = &fe->flash;
    fe->fl.read_bytes = mf_read;
    fe->fl.erase_page = mf_erase;
    fe->fl.write_words = mf_write;
    hal->ctx = fe;
    hal->store_load = fenv_store_load;
    hal->store_save = fenv_store_save;
    hal->store_wipe = fenv_store_wipe;
    hal->store_prepare = fenv_store_prepare;
}

static bool bytes_present_in_mem(const uint8_t *haystack,
                                 size_t hlen,
                                 const uint8_t *needle,
                                 size_t nlen) {
    size_t i;

    if (nlen == 0U || hlen < nlen) {
        return false;
    }
    for (i = 0U; i <= (hlen - nlen); i++) {
        if (memcmp(&haystack[i], needle, nlen) == 0) {
            return true;
        }
    }
    return false;
}

static void test_mouse_like_connect_and_missing_rx_backoff(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    rf24_kbd_report_t rep_a = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t dec;
    uint32_t ctr = 0UL;
    uint32_t wait_ms = 0UL;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    rf24_runner_init(&runner, &core, 0UL);
    assert(rf24_runner_on_enter(&runner, 0UL, true) == RF24_OK);
    assert(rf24_core_is_pairing(&core));

    env.now += UNIFYING_PAIR_TIMEOUT_MS;
    assert(rf24_runner_poll(&runner, env.now) == RF24_ERR_TIMEOUT);
    assert(!rf24_core_is_pairing(&core));
    assert(rf24_runner_poll(&runner, env.now + 1000UL) == RF24_OK);
    assert(!rf24_core_is_pairing(&core));

    env.auto_pair_dongle = true;
    assert(rf24_runner_prepare_pair(&runner) == RF24_OK);
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    while (rf24_core_is_pairing(&core)) {
        env.now += 10UL;
        assert(rf24_runner_poll(&runner, env.now) == RF24_OK);
    }
    assert(rf24_core_is_paired(&core));
    rf24_runner_on_exit(&runner);

    env.force_no_ack = true;
    env.now += 100UL;
    assert(rf24_runner_on_enter(&runner, env.now, false) == RF24_ERR_TX_NO_ACK);
    assert(runner.reconnect_pending);
    assert(runner.reconnect_backoff_ms == 200UL);
    assert(rf24_runner_next_wake_ms(&runner, env.now, &wait_ms) && wait_ms == 200UL);

    env.now += 200UL;
    assert(rf24_runner_poll(&runner, env.now) == RF24_ERR_TX_NO_ACK);
    assert(runner.reconnect_backoff_ms == 400UL);
    env.now += 400UL;
    assert(rf24_runner_poll(&runner, env.now) == RF24_ERR_TX_NO_ACK);
    assert(runner.reconnect_backoff_ms == 800UL);
    env.now += 800UL;
    assert(rf24_runner_poll(&runner, env.now) == RF24_ERR_TX_NO_ACK);
    assert(runner.reconnect_backoff_ms == 1600UL);
    env.now += 1600UL;
    assert(rf24_runner_poll(&runner, env.now) == RF24_ERR_TX_NO_ACK);
    assert(runner.reconnect_backoff_ms == 3200UL);
    env.now += 3200UL;
    assert(rf24_runner_poll(&runner, env.now) == RF24_ERR_TX_NO_ACK);
    assert(runner.reconnect_backoff_ms == 5000UL);
    assert(rf24_runner_next_wake_ms(&runner, env.now, &wait_ms) && wait_ms == 5000UL);

    env.now += RF24_RUNNER_RECONNECT_GIVEUP_MS;
    assert(rf24_runner_poll(&runner, env.now) == RF24_ERR_TX_NO_ACK);
    assert(!runner.reconnect_pending);
    assert(runner.reconnect_paused);
    assert(!rf24_runner_next_wake_ms(&runner, env.now, &wait_ms));

    env.force_no_ack = false;
    env.tx_count = 0U;
    env.now += 10000UL;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, env.now) == RF24_OK);
    assert(runner.reconnect_pending && !runner.reconnect_paused);
    assert(rf24_runner_poll(&runner, env.now) == RF24_OK);
    assert(!runner.reconnect_pending);
    assert(runner.q_len == 0U && runner.tx_ok >= 1UL);
    assert(unifying_decrypt_enc_kbd(&hal, core.unifying.link_key, env.tx_packets[env.tx_count - 1U], &dec, &ctr) == RF24_OK);
    assert(memcmp(&dec, &rep_a, sizeof(rep_a)) == 0);
}

static void test_pair_unpair_and_reboot_flash_erasure(void) {
    flash_env_t fe;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    uint8_t saved_key[RF24_KEY_LEN];
    uint8_t saved_addr[RF24_ADDR_LEN];
    rf24_nv_state_t tmp_nv;
    uint32_t idx;

    init_flash_env(&fe, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(rf24_core_set_saved_mode(&core, true) == RF24_OK);

    fe.base.auto_pair_dongle = true;
    rf24_runner_init(&runner, &core, fe.base.now);
    assert(rf24_runner_on_enter(&runner, fe.base.now, true) == RF24_OK);
    while (rf24_core_is_pairing(&core)) {
        fe.base.now += 10UL;
        assert(rf24_runner_poll(&runner, fe.base.now) == RF24_OK);
    }
    assert(rf24_core_is_paired(&core));
    memcpy(saved_key, core.unifying.link_key, RF24_KEY_LEN);
    memcpy(saved_addr, core.unifying.rf_addr, RF24_ADDR_LEN);

    for (idx = 0U; idx < 22U; idx++) {
        rf24_nv_state_t extra;
        memset(&extra, 0, sizeof(extra));
        extra.magic = RF24_NV_MAGIC;
        extra.version = RF24_NV_VERSION;
        extra.paired = 1U;
        extra.mode_rf24 = 1U;
        memcpy(extra.rf_addr, saved_addr, RF24_ADDR_LEN);
        memcpy(extra.link_key, saved_key, RF24_KEY_LEN);
        extra.counter_checkpoint = 64UL + (idx * 64UL);
        extra.crc32 = rf24_crc32(&extra, offsetof(rf24_nv_state_t, crc32));
        assert(nrf51_hal_nv_save(&fe.nv_ctx, &fe.fl, &extra) == RF24_OK);
    }
    assert(bytes_present_in_mem(fe.flash.mem, sizeof(fe.flash.mem), saved_key, RF24_KEY_LEN));

    fe.base.auto_pair_dongle = false;
    fe.base.force_no_ack = true;
    assert(rf24_runner_prepare_pair(&runner) == RF24_OK);
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    fe.base.now += 5000UL;
    assert(rf24_runner_prepare_pair(&runner) == RF24_OK);
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    fe.base.now += (UNIFYING_PAIR_TIMEOUT_MS - 5000UL);
    assert(rf24_runner_poll(&runner, fe.base.now) == RF24_ERR_TX_NO_ACK);
    assert(rf24_core_is_pairing(&core));
    fe.base.now += 5000UL;
    assert(rf24_runner_poll(&runner, fe.base.now) == RF24_ERR_TIMEOUT);
    assert(rf24_core_is_paired(&core));
    assert(memcmp(core.unifying.link_key, saved_key, RF24_KEY_LEN) == 0);

    fe.base.force_no_ack = false;
    assert(rf24_runner_prepare_pair(&runner) == RF24_OK);
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    assert(rf24_runner_unpair(&runner) == RF24_OK);
    assert(!rf24_core_is_pairing(&core));
    assert(!rf24_core_is_paired(&core));
    assert(!bytes_present_in_mem(fe.flash.mem, sizeof(fe.flash.mem), saved_key, RF24_KEY_LEN));
    assert(!bytes_present_in_mem(fe.flash.mem, sizeof(fe.flash.mem), saved_addr, RF24_ADDR_LEN));

    assert(rf24_runner_poll(&runner, fe.base.now + 50UL) == RF24_OK);
    assert(!rf24_core_is_pairing(&core));

    memset(&fe.nv_ctx, 0, sizeof(fe.nv_ctx));
    assert(nrf51_hal_nv_load(&fe.nv_ctx, &fe.fl, &tmp_nv) == RF24_OK);
    assert(nrf51_hal_nv_record_is_rf24(&tmp_nv));
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    assert(!rf24_core_is_paired(&core));
    assert(rf24_core_saved_mode(&core));

    rf24_runner_init(&runner, &core, fe.base.now);
    assert(rf24_runner_on_enter(&runner, fe.base.now, false) == RF24_OK);
    assert(!rf24_core_is_pairing(&core));
    assert(rf24_runner_on_enter(&runner, fe.base.now, true) == RF24_OK);
    assert(rf24_core_is_pairing(&core));
}

static void test_rf24_led_patterns(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    bool led_on = false;
    uint32_t wait_ms = 0UL;
    uint32_t t = 1000UL;

    init_env(&env, &hal, &cfg);
    env.now = t;
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    rf24_runner_init(&runner, &core, t);
    assert(rf24_runner_on_enter(&runner, t, true) == RF24_OK);
    assert(rf24_core_is_pairing(&core));
    assert(rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && led_on && wait_ms == RF24_LED_PAIR_ON_MS);
    t += RF24_LED_PAIR_ON_MS;
    assert(rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && !led_on && wait_ms == RF24_LED_PAIR_OFF_MS);
    t += RF24_LED_PAIR_OFF_MS;
    assert(rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && led_on);

    assert(rf24_core_cancel_pairing(&core) == RF24_OK);
    assert(!rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && !led_on && wait_ms == 0UL);

    env.now = t;
    env.force_no_ack = true;
    assert(rf24_runner_prepare_pair(&runner) == RF24_OK);
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    t += UNIFYING_PAIR_TIMEOUT_MS;
    env.now = t;
    assert(rf24_runner_poll(&runner, t) == RF24_ERR_TIMEOUT);
    assert(rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && led_on && wait_ms == RF24_LED_FAIL_ON_MS);
    t += RF24_LED_FAIL_ON_MS;
    assert(rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && !led_on);
    t += RF24_LED_FAIL_OFF_MS;
    assert(rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && led_on);
    t += RF24_LED_FAIL_ON_MS;
    assert(rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && !led_on);
    t += RF24_LED_FAIL_OFF_MS;
    assert(rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && led_on);
    t += RF24_LED_FAIL_ON_MS;
    assert(!rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && !led_on && wait_ms == 0UL);

    env.force_no_ack = false;
    env.auto_pair_dongle = true;
    assert(rf24_runner_prepare_pair(&runner) == RF24_OK);
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    while (rf24_core_is_pairing(&core)) {
        t += 10UL;
        env.now = t;
        assert(rf24_runner_poll(&runner, t) == RF24_OK);
    }
    assert(rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && led_on && wait_ms == RF24_LED_CONN_ON_MS);
    t += RF24_LED_CONN_ON_MS;
    env.now = t;
    assert(!rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && !led_on && wait_ms == 0UL);

    assert(rf24_runner_unpair(&runner) == RF24_OK);
    assert(rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && led_on && wait_ms == RF24_LED_UNPAIR_ON_MS);
    t += RF24_LED_UNPAIR_ON_MS;
    assert(rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && !led_on);
    t += RF24_LED_UNPAIR_OFF_MS;
    assert(rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && led_on);
    t += RF24_LED_UNPAIR_ON_MS;
    assert(!rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && !led_on && wait_ms == 0UL);

    env.now = t;
    assert(rf24_runner_prepare_pair(&runner) == RF24_OK);
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    assert(rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && led_on);
    rf24_runner_on_sleep(&runner);
    assert(!rf24_runner_led_step(&runner, t, &led_on, &wait_ms) && !led_on && wait_ms == 0UL);
}

static void test_aud173_120s_missing_rx_key_held_and_released(void) {
    flash_env_t fe;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    rf24_kbd_report_t rep_a = { .mods = 0x00U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t rep_b = { .mods = 0x02U, .reserved = 0U, .keys = { 0x05U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t rep_up = { .mods = 0x00U, .reserved = 0U, .keys = { 0U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t dec;
    uint32_t ctr = 0UL;
    uint32_t wait_ms = 0UL;
    uint32_t t;
    bool got_b = false;

    init_flash_env(&fe, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &fe.base);
    rf24_runner_init(&runner, &core, 0UL);
    assert(rf24_runner_on_enter(&runner, 0UL, false) == RF24_OK);

    fe.base.force_no_ack = true;
    fe.base.tx_count = 0U;
    fe.base.total_tx_attempts = 0U;
    fe.base.kbd_tx_attempts = 0U;
    fe.base.last_kbd_tx_ms = 0UL;
    fe.base.save_count = 0U;
    t = 1000UL;
    fe.base.now = t;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, t) == RF24_OK);
    assert(rf24_runner_poll(&runner, t) == RF24_ERR_TX_NO_ACK);
    while (rf24_runner_next_wake_ms(&runner, t, &wait_ms)) {
        if (t + wait_ms > 121000UL) {
            break;
        }
        t += wait_ms;
        fe.base.now = t;
        (void)rf24_runner_poll(&runner, t);
    }
    assert(t < 65000UL);
    assert(runner.q_len == 0U);
    assert(runner.reconnect_paused);
    assert(!rf24_runner_next_wake_ms(&runner, 121000UL, &wait_ms));
    assert(fe.base.last_kbd_tx_ms < 4000UL);
    assert(runner.tx_retries == 200UL);
    assert(fe.base.kbd_tx_attempts == 5000U);
    assert(runner.reconnect_attempts == 18UL);
    assert(fe.base.total_tx_attempts == 5425U);
    assert(fe.base.save_count == 0U);

    fe.base.force_no_ack = false;
    fe.base.tx_count = 0U;
    fe.base.now = 122000UL;
    assert(rf24_runner_on_wake(&runner, 122000UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 122000UL) == RF24_OK);
    assert(fe.base.tx_count == 5U);
    assert(unifying_decrypt_enc_kbd(&hal,
                                    core.unifying.link_key,
                                    fe.base.tx_packets[fe.base.tx_count - 1U],
                                    &dec,
                                    &ctr) == RF24_OK);
    assert(dec.mods == 0U && dec.keys[0] == 0U);

    init_flash_env(&fe, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &fe.base);
    rf24_runner_init(&runner, &core, 0UL);
    assert(rf24_runner_on_enter(&runner, 0UL, false) == RF24_OK);
    fe.base.force_no_ack = true;
    fe.base.tx_count = 0U;
    fe.base.total_tx_attempts = 0U;
    fe.base.kbd_tx_attempts = 0U;
    fe.base.last_kbd_tx_ms = 0UL;
    fe.base.save_count = 0U;
    t = 1000UL;
    fe.base.now = t;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, t) == RF24_OK);
    assert(rf24_runner_poll(&runner, t) == RF24_ERR_TX_NO_ACK);
    while (rf24_runner_next_wake_ms(&runner, t, &wait_ms)) {
        uint32_t next_t = t + wait_ms;
        if (next_t > 121000UL) {
            break;
        }
        if (t < 2000UL && next_t >= 2000UL && !got_b) {
            got_b = true;
            assert(rf24_runner_enqueue_keyboard(&runner, &rep_b, 2000UL) == RF24_OK);
        }
        t = next_t;
        fe.base.now = t;
        (void)rf24_runner_poll(&runner, t);
    }
    assert(fe.base.last_kbd_tx_ms < 4000UL);
    assert(runner.tx_retries == 200UL);
    assert(fe.base.kbd_tx_attempts == 5000U);
    assert(runner.reconnect_paused);
    assert(!rf24_runner_next_wake_ms(&runner, 121000UL, &wait_ms));

    fe.base.force_no_ack = false;
    fe.base.tx_count = 0U;
    fe.base.now = 122000UL;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_b, 122000UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 122000UL) == RF24_OK);
    assert(fe.base.tx_count == 5U);
    assert(unifying_decrypt_enc_kbd(&hal,
                                    core.unifying.link_key,
                                    fe.base.tx_packets[fe.base.tx_count - 1U],
                                    &dec,
                                    &ctr) == RF24_OK);
    assert(memcmp(&dec, &rep_b, sizeof(rep_b)) == 0);

    init_flash_env(&fe, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &fe.base);
    rf24_runner_init(&runner, &core, 0UL);
    assert(rf24_runner_on_enter(&runner, 0UL, false) == RF24_OK);
    fe.base.force_no_ack = true;
    fe.base.tx_count = 0U;
    fe.base.total_tx_attempts = 0U;
    fe.base.kbd_tx_attempts = 0U;
    fe.base.last_kbd_tx_ms = 0UL;
    t = 1000UL;
    fe.base.now = t;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, t) == RF24_OK);
    assert(rf24_runner_poll(&runner, t) == RF24_ERR_TX_NO_ACK);
    got_b = false;
    while (rf24_runner_next_wake_ms(&runner, t, &wait_ms)) {
        uint32_t next_t = t + wait_ms;
        if (next_t > 121000UL) {
            break;
        }
        if (t < 5000UL && next_t >= 5000UL && !got_b) {
            got_b = true;
            assert(rf24_runner_enqueue_keyboard(&runner, &rep_up, 5000UL) == RF24_OK);
        }
        t = next_t;
        fe.base.now = t;
        (void)rf24_runner_poll(&runner, t);
    }
    assert(fe.base.last_kbd_tx_ms < 4000UL);
    assert(runner.tx_retries == 200UL);
    assert(fe.base.kbd_tx_attempts == 5000U);
    assert(runner.reconnect_paused);
    assert(fe.base.total_tx_attempts == 5425U);

    init_flash_env(&fe, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &fe.base);
    rf24_runner_init(&runner, &core, 0UL);
    assert(rf24_runner_on_enter(&runner, 0UL, false) == RF24_OK);
    fe.base.force_no_ack = true;
    fe.base.now = 1000UL;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 1000UL) == RF24_OK);
    t = 1000UL;
    assert(rf24_runner_poll(&runner, t) == RF24_ERR_TX_NO_ACK);
    while (t < 8000UL && rf24_runner_next_wake_ms(&runner, t, &wait_ms)) {
        t += wait_ms;
        fe.base.now = t;
        (void)rf24_runner_poll(&runner, t);
    }
    fe.base.force_no_ack = false;
    fe.base.tx_count = 0U;
    while (rf24_runner_next_wake_ms(&runner, t, &wait_ms)) {
        t += wait_ms;
        fe.base.now = t;
        if (rf24_runner_poll(&runner, t) == RF24_OK && runner.reconnect_ok >= 2UL) {
            break;
        }
    }
    assert(runner.reconnect_ok >= 2UL);
    assert(fe.base.tx_count == 5U);
    assert(unifying_decrypt_enc_kbd(&hal,
                                    core.unifying.link_key,
                                    fe.base.tx_packets[fe.base.tx_count - 1U],
                                    &dec,
                                    &ctr) == RF24_OK);
    assert(dec.mods == 0U && dec.keys[0] == 0U);
}

static void test_aud174_lasting_errors_drop_no_retry_120s(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    rf24_kbd_report_t rep_a = { .mods = 0x00U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t rep_up = { .mods = 0x00U, .reserved = 0U, .keys = { 0U, 0U, 0U, 0U, 0U, 0U } };
    uint32_t wait_ms = 0UL;
    uint32_t t;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    rf24_runner_init(&runner, &core, 0UL);
    assert(rf24_runner_on_enter(&runner, 0UL, false) == RF24_OK);
    env.total_tx_attempts = 0U;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 100UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 100UL) == RF24_ERR_NOT_PAIRED);
    assert(runner.q_len == 0U);
    assert(runner.queue_drops == 1UL);
    assert(!rf24_runner_next_wake_ms(&runner, 100UL, &wait_ms));
    assert(env.total_tx_attempts == 0U);

    run_pairing(&core, &env);
    rf24_runner_init(&runner, &core, 0UL);
    assert(rf24_runner_on_enter(&runner, 0UL, false) == RF24_OK);
    assert(rf24_runner_unpair(&runner) == RF24_OK);
    env.total_tx_attempts = 0U;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 200UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 200UL) == RF24_ERR_NOT_PAIRED);
    assert(runner.q_len == 0U);
    assert(!rf24_runner_next_wake_ms(&runner, 120200UL, &wait_ms));
    assert(env.total_tx_attempts == 0U);

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    core.unifying.pair_cfg.protocol_confirmed = false;
    rf24_runner_init(&runner, &core, 0UL);
    runner.active = true;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 300UL) == RF24_OK);
    env.total_tx_attempts = 0U;
    assert(rf24_runner_poll(&runner, 300UL) == RF24_ERR_UNCONFIRMED);
    assert(runner.q_len == 0U);
    assert(!rf24_runner_next_wake_ms(&runner, 300UL, &wait_ms));
    assert(env.total_tx_attempts == 0U);

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    core.unifying.next_counter = UINT32_MAX - 1UL;
    core.unifying.counter_checkpoint = UINT32_MAX - 1UL;
    rf24_runner_init(&runner, &core, 0UL);
    assert(rf24_runner_on_enter(&runner, 0UL, false) == RF24_OK);
    env.total_tx_attempts = 0U;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 400UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 400UL) == RF24_OK);
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_up, 410UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 410UL) == RF24_ERR_COUNTER_EXHAUSTED);
    assert(runner.q_len == 0U);
    assert(!rf24_runner_next_wake_ms(&runner, 410UL, &wait_ms));
    assert(!rf24_runner_next_wake_ms(&runner, 120410UL, &wait_ms));
    assert(env.total_tx_attempts == 2U);

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    rf24_runner_init(&runner, &core, 0UL);
    assert(rf24_runner_on_enter(&runner, 0UL, false) == RF24_OK);
    env.radio_io_fail = true;
    env.kbd_tx_attempts = 0U;
    env.last_kbd_tx_ms = 0UL;
    t = 1000UL;
    env.now = t;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, t) == RF24_OK);
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_up, t) == RF24_OK);
    assert(rf24_runner_poll(&runner, t) == RF24_ERR_RADIO_IO);
    assert(runner.q_len == 1U);
    while (t < 121000UL && rf24_runner_next_wake_ms(&runner, t, &wait_ms)) {
        t += wait_ms;
        env.now = t;
        (void)rf24_runner_poll(&runner, t);
        if (t >= 4000UL) {
            assert(runner.q_len == 0U);
        }
    }
    assert(env.last_kbd_tx_ms < 4000UL);
    assert(env.kbd_tx_attempts == 200U);
}

static void test_aud175_auto_pair_only_from_24g_key(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    rf24_kbd_report_t rep_a = { .mods = 0x00U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    rf24_runner_init(&runner, &core, 0UL);

    assert(rf24_runner_on_enter(&runner, 0UL, false) == RF24_OK);
    assert(!rf24_core_is_pairing(&core));
    assert(runner.led_pattern == RF24_LED_OFF);

    assert(rf24_runner_on_wake(&runner, 100UL) == RF24_OK);
    assert(!rf24_core_is_pairing(&core));

    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 150UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 150UL) == RF24_ERR_NOT_PAIRED);
    assert(!rf24_core_is_pairing(&core));

    assert(rf24_runner_on_enter(&runner, 200UL, true) == RF24_OK);
    assert(rf24_core_is_pairing(&core));
    assert(runner.led_pattern == RF24_LED_PAIRING);

    env.now = 200UL + UNIFYING_PAIR_TIMEOUT_MS;
    assert(rf24_runner_poll(&runner, env.now) == RF24_ERR_TIMEOUT);
    assert(!rf24_core_is_pairing(&core));

    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, env.now + 10UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, env.now + 10UL) == RF24_ERR_NOT_PAIRED);
    assert(!rf24_core_is_pairing(&core));

    assert(rf24_runner_prepare_pair(&runner) == RF24_OK);
    assert(rf24_core_start_pairing(&core) == RF24_OK);
    assert(rf24_core_is_pairing(&core));

    assert(rf24_core_cancel_pairing(&core) == RF24_OK);
    run_pairing(&core, &env);
    rf24_runner_on_exit(&runner);
    assert(rf24_runner_on_enter(&runner, env.now + 100UL, false) == RF24_OK);
    assert(!rf24_core_is_pairing(&core));
    assert(runner.reconnect_ok >= 1UL);
}

static void test_aud178_reconnect_other_error_backoff_and_stop(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    rf24_kbd_report_t rep_a = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t dec;
    uint32_t ctr = 0UL;
    uint32_t wait_ms = 0UL;
    uint32_t t;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    rf24_runner_init(&runner, &core, 1000UL);
    assert(rf24_runner_on_enter(&runner, 1000UL, false) == RF24_OK);

    env.force_no_ack = true;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 1010UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 1010UL) == RF24_ERR_TX_NO_ACK);
    assert(rf24_runner_poll(&runner, 1025UL) == RF24_ERR_TX_NO_ACK);
    assert(rf24_runner_poll(&runner, 1040UL) == RF24_ERR_TX_NO_ACK);
    assert(rf24_runner_poll(&runner, 3010UL) == RF24_ERR_TX_NO_ACK);
    assert(runner.reconnect_pending && runner.reconnect_attempts == 1UL);
    assert(rf24_runner_poll(&runner, 3025UL) == RF24_ERR_TX_NO_ACK);
    assert(runner.reconnect_attempts == 2UL && runner.reconnect_backoff_ms == 200UL);
    assert(rf24_runner_poll(&runner, 4010UL) == RF24_ERR_TX_NO_ACK);
    assert(runner.stall_halted && runner.deferred_kbd && runner.q_len == 0U);
    assert(runner.reconnect_attempts == 3UL && runner.reconnect_backoff_ms == 400UL);
    assert(runner.next_reconnect_ms == 4410UL);

    env.force_no_ack = false;
    env.sticky_err = RF24_ERR_RADIO_IO;
    assert(rf24_runner_poll(&runner, 4410UL) == RF24_ERR_RADIO_IO);
    assert(runner.reconnect_attempts == 4UL);
    assert(runner.reconnect_pending && !runner.reconnect_paused);
    assert(runner.reconnect_backoff_ms == 800UL && runner.next_reconnect_ms == 5210UL);
    assert(runner.stall_halted && !runner.link_halted);
    assert(rf24_runner_next_wake_ms(&runner, 4410UL, &wait_ms) && wait_ms == 800UL);

    env.sticky_err = RF24_OK;
    env.tx_count = 0U;
    assert(rf24_runner_poll(&runner, 5210UL) == RF24_OK);
    assert(runner.reconnect_ok == 2UL && !runner.stall_halted && !runner.reconnect_pending);
    assert(runner.tx_ok == 1UL && runner.q_len == 0U);
    assert(unifying_decrypt_enc_kbd(&hal,
                                    core.unifying.link_key,
                                    env.tx_packets[env.tx_count - 1U],
                                    &dec,
                                    &ctr) == RF24_OK);
    assert(dec.mods == 0U && dec.keys[0] == 0U);

    env.force_no_ack = true;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 6000UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 6000UL) == RF24_ERR_TX_NO_ACK);
    t = 6000UL;
    while (!runner.stall_halted && rf24_runner_next_wake_ms(&runner, t, &wait_ms)) {
        t += wait_ms;
        (void)rf24_runner_poll(&runner, t);
    }
    assert(runner.stall_halted && t == 9000UL);
    env.force_no_ack = false;
    env.sticky_err = RF24_ERR_RADIO_IO;
    while (rf24_runner_next_wake_ms(&runner, t, &wait_ms) && t < 100000UL) {
        t += wait_ms;
        (void)rf24_runner_poll(&runner, t);
    }
    assert(t < 100000UL);
    assert(runner.reconnect_paused && !runner.reconnect_pending && runner.stall_halted);
    assert(!rf24_runner_next_wake_ms(&runner, t, &wait_ms));

    env.sticky_err = RF24_OK;
    env.tx_count = 0U;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, t + 500UL) == RF24_OK);
    assert(!runner.stall_halted && runner.reconnect_pending);
    assert(rf24_runner_poll(&runner, t + 500UL) == RF24_OK);
    assert(runner.q_len == 0U && !runner.reconnect_pending);
    assert(unifying_decrypt_enc_kbd(&hal,
                                    core.unifying.link_key,
                                    env.tx_packets[env.tx_count - 1U],
                                    &dec,
                                    &ctr) == RF24_OK);
    assert(dec.keys[0] == 0x04U);
}

static void media_frame_check(const mock_env_t *env, size_t idx, uint16_t usage) {
    assert(env->tx_lens[idx] == UNIFYING_MEDIA_LEN);
    assert(env->tx_packets[idx][1] == UNIFYING_FRAME_MEDIA);
    assert(env->tx_packets[idx][2] == (uint8_t)(usage & 0xFFU));
    assert(env->tx_packets[idx][3] == (uint8_t)(usage >> 8U));
}

static void media_setup(mock_env_t *env,
                        rf24_hal_t *hal,
                        unifying_pair_cfg_t *cfg,
                        rf24_core_t *core,
                        rf24_runner_t *runner) {
    init_env(env, hal, cfg);
    assert(rf24_core_init(core, hal, cfg) == RF24_OK);
    run_pairing(core, env);
    rf24_runner_init(runner, core, 1000UL);
    assert(rf24_runner_on_enter(runner, 1000UL, false) == RF24_OK);
    assert(rf24_runner_enqueue_media(runner, 0x00E9U, 1010UL) == RF24_OK);
    assert(rf24_runner_poll(runner, 1010UL) == RF24_OK);
    assert(runner->media_down && !runner->media_lost);
}

static void test_aud179a_media_release_after_dropped(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    rf24_kbd_report_t rep_a = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    uint32_t t;

    media_setup(&env, &hal, &cfg, &core, &runner);
    env.force_no_ack = true;
    assert(rf24_runner_enqueue_media(&runner, 0U, 1100UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 1100UL) == RF24_ERR_TX_NO_ACK);
    assert(rf24_runner_poll(&runner, 1115UL) == RF24_ERR_TX_NO_ACK);
    assert(rf24_runner_poll(&runner, 1130UL) == RF24_ERR_TX_NO_ACK);
    assert(rf24_runner_poll(&runner, 4100UL) == RF24_ERR_TX_NO_ACK);
    assert(runner.q_len == 0U && runner.media_down && runner.media_lost);
    env.force_no_ack = false;
    env.tx_count = 0U;
    t = 4100UL + runner.reconnect_backoff_ms;
    assert(rf24_runner_poll(&runner, t) == RF24_OK);
    assert(runner.reconnect_ok == 2UL && env.tx_count == 4U);
    assert(rf24_runner_poll(&runner, t + 99UL) == RF24_OK);
    assert(env.tx_count == 4U);
    assert(rf24_runner_poll(&runner, t + 100UL) == RF24_OK);
    assert(env.tx_count == 5U);
    media_frame_check(&env, 4U, 0U);
    assert(!runner.media_down && !runner.media_lost);
    assert(rf24_runner_poll(&runner, t + 200UL) == RF24_OK);
    assert(env.tx_count == 6U && env.tx_packets[5][1] == UNIFYING_FRAME_KEEPALIVE);

    media_setup(&env, &hal, &cfg, &core, &runner);
    env.force_no_ack = true;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 1100UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 1100UL) == RF24_ERR_TX_NO_ACK);
    assert(rf24_runner_poll(&runner, 1115UL) == RF24_ERR_TX_NO_ACK);
    assert(rf24_runner_poll(&runner, 1130UL) == RF24_ERR_TX_NO_ACK);
    assert(rf24_runner_poll(&runner, 4100UL) == RF24_ERR_TX_NO_ACK);
    assert(runner.stall_halted && runner.media_down && !runner.media_lost);
    assert(rf24_runner_enqueue_media(&runner, 0U, 4200UL) == RF24_OK);
    assert(runner.q_len == 0U && runner.media_lost);
    env.force_no_ack = false;
    env.tx_count = 0U;
    t = 4100UL + runner.reconnect_backoff_ms;
    assert(rf24_runner_poll(&runner, t) == RF24_OK);
    assert(env.tx_count == 5U);
    assert(rf24_runner_poll(&runner, t + 100UL) == RF24_OK);
    media_frame_check(&env, env.tx_count - 1U, 0U);
    assert(!runner.media_down && !runner.media_lost);

    media_setup(&env, &hal, &cfg, &core, &runner);
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 1100UL) == RF24_OK);
    assert(rf24_runner_enqueue_media(&runner, 0U, 1105UL) == RF24_OK);
    env.next_tx_errs[0] = RF24_ERR_RADIO_IO;
    env.tx_err_count = 1U;
    env.tx_err_idx = 0U;
    assert(rf24_runner_poll(&runner, 1110UL) == RF24_ERR_RADIO_IO);
    assert(runner.q_len == 1U && runner.media_down && runner.media_lost);
    env.tx_count = 0U;
    assert(rf24_runner_poll(&runner, 1125UL) == RF24_OK);
    assert(env.tx_count == 2U && runner.q_len == 0U);
    media_frame_check(&env, 1U, 0U);
    assert(!runner.media_down && !runner.media_lost);
    assert(rf24_runner_poll(&runner, 1225UL) == RF24_OK);
    assert(env.tx_count == 3U && env.tx_packets[2][1] == UNIFYING_FRAME_KEEPALIVE);

    media_setup(&env, &hal, &cfg, &core, &runner);
    assert(rf24_runner_enqueue_media(&runner, 0U, 1100UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 1100UL) == RF24_OK);
    assert(!runner.media_down && !runner.media_lost);
    env.tx_count = 0U;
    assert(rf24_runner_on_wake(&runner, 2000UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 2100UL) == RF24_OK);
    assert(env.tx_count == 5U && env.tx_packets[4][1] == UNIFYING_FRAME_KEEPALIVE);

    media_setup(&env, &hal, &cfg, &core, &runner);
    assert(rf24_runner_enqueue_media(&runner, 0x00EAU, 1100UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 1100UL) == RF24_OK);
    assert(runner.media_down);
    assert(rf24_runner_enqueue_media(&runner, 0U, 1200UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 1200UL) == RF24_OK);
    assert(!runner.media_down && !runner.media_lost);
}

static void test_aud179b_malformed_ack_counts_as_delivered(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    rf24_kbd_report_t rep_a = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    rf24_kbd_report_t rep_up = { .mods = 0U, .reserved = 0U, .keys = { 0U, 0U, 0U, 0U, 0U, 0U } };

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &env);
    rf24_runner_init(&runner, &core, 1000UL);
    assert(rf24_runner_on_enter(&runner, 1000UL, false) == RF24_OK);

    assert(rf24_runner_enqueue_keyboard(&runner, &rep_a, 1010UL) == RF24_OK);
    assert(rf24_runner_enqueue_keyboard(&runner, &rep_up, 1020UL) == RF24_OK);
    env.next_tx_errs[0] = RF24_ERR_MALFORMED;
    env.tx_err_count = 1U;
    env.tx_err_idx = 0U;
    env.tx_count = 0U;
    assert(rf24_core_counter(&core) == 1UL);
    assert(rf24_runner_poll(&runner, 1020UL) == RF24_OK);
    assert(runner.q_len == 0U && runner.tx_ok == 2UL && runner.queue_drops == 0UL);
    assert(runner.consec_fail == 0U && !runner.link_halted);
    assert(env.tx_count == 1U);
    assert(rf24_core_counter(&core) == 3UL);
}

static uint32_t aud198_total_erases(const flash_env_t *fe) {
    uint32_t n = 0UL;
    uint32_t i;

    for (i = 0UL; i < NRF51_RF24_BOND_PAGES; i++) {
        n += fe->flash.erases[i];
    }
    return n;
}

static void test_aud198_page_erase_moves_to_idle(void) {
    static flash_env_t fe;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    rf24_kbd_report_t rep = { .mods = 0U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    rf24_nv_state_t nv;
    nrf51_hal_ctx_t fresh;
    uint32_t now = 1000UL;
    uint32_t typing_erases = 0UL;
    uint32_t idle_erases = 0UL;
    uint32_t turns = 0UL;
    uint32_t i;
    uint8_t page;

    init_flash_env(&fe, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &fe.base);
    rf24_runner_init(&runner, &core, now);
    assert(rf24_runner_on_enter(&runner, now, false) == RF24_OK);
    page = fe.nv_ctx.cur_bond_page;

    for (i = 1UL; i <= 6000UL; i++) {
        uint32_t before = aud198_total_erases(&fe);

        now += 60UL;
        rep.keys[0] = ((i & 1UL) != 0UL) ? 0x04U : 0U;
        assert(rf24_runner_enqueue_keyboard(&runner, &rep, now) == RF24_OK);
        assert(rf24_runner_poll(&runner, now) == RF24_OK);
        typing_erases += aud198_total_erases(&fe) - before;
        if (fe.nv_ctx.cur_bond_page != page) {
            page = fe.nv_ctx.cur_bond_page;
            turns++;
        }
        if ((i % 100UL) == 0UL) {
            uint32_t k;

            before = aud198_total_erases(&fe);
            for (k = 0UL; k < 19UL; k++) {
                now += 100UL;
                assert(rf24_runner_poll(&runner, now) == RF24_OK);
            }
            assert(aud198_total_erases(&fe) == before);
            for (k = 0UL; k < 5UL; k++) {
                now += 100UL;
                assert(rf24_runner_poll(&runner, now) == RF24_OK);
            }
            idle_erases += aud198_total_erases(&fe) - before;
        }
    }
    assert(turns >= 5UL);
    assert(typing_erases == 0UL);
    assert(idle_erases > 0UL && idle_erases <= turns + 1UL);

    while (!fe.nv_ctx.spare_ready) {
        assert(fenv_store_load(&fe, &nv) == RF24_OK);
        assert(fenv_store_save(&fe, &nv) == RF24_OK);
        assert(fenv_store_prepare(&fe) == RF24_OK);
    }
    assert(fenv_store_load(&fe, &nv) == RF24_OK);
    assert(!fe.nv_ctx.spare_ready);
    memset(&fresh, 0, sizeof(fresh));
    assert(nrf51_hal_nv_load(&fresh, &fe.fl, &nv) == RF24_OK);
    assert(nv.paired == 1U && nv.counter_checkpoint >= rf24_core_counter(&core));

    assert(fenv_store_prepare(&fe) == RF24_OK && fe.nv_ctx.spare_ready);
    assert(fenv_store_wipe(&fe) == RF24_OK && !fe.nv_ctx.spare_ready);

    now += 60UL;
    fe.nv_ctx.next_slot = NRF51_RF24_SLOTS_PER_PAGE;
    rep.keys[0] = 0x05U;
    assert(rf24_runner_enqueue_keyboard(&runner, &rep, now) == RF24_OK);
    assert(rf24_runner_poll(&runner, now) == RF24_OK);
    idle_erases = aud198_total_erases(&fe);
    for (i = 0UL; i < 30UL; i++) {
        now += 100UL;
        assert(rf24_runner_poll(&runner, now) == RF24_OK);
    }
    assert(aud198_total_erases(&fe) == idle_erases);
}

static void test_aud198_erase_count_stays_bounded_over_sleep_cycles(void) {
    static flash_env_t fe;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_runner_t runner;
    rf24_kbd_report_t rep = { .mods = 0U, .reserved = 0U, .keys = { 0U, 0U, 0U, 0U, 0U, 0U } };
    uint32_t now = 1000UL;
    uint32_t start;
    uint32_t last_counter = 0UL;
    uint32_t typing = 0UL;
    uint32_t erases;
    uint32_t cycle;
    uint32_t k;

    init_flash_env(&fe, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    run_pairing(&core, &fe.base);
    start = aud198_total_erases(&fe);

    for (cycle = 0UL; cycle < 1800UL; cycle++) {
        memset(&fe.nv_ctx, 0, sizeof(fe.nv_ctx));
        assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
        assert(rf24_core_is_paired(&core));
        assert(rf24_core_counter(&core) > last_counter);
        rf24_runner_init(&runner, &core, now);
        assert(rf24_runner_on_enter(&runner, now, false) == RF24_OK);
        for (k = 0UL; k < 2UL; k++) {
            now += 60UL;
            rep.keys[0] = (k == 0UL) ? 0x04U : 0U;
            erases = aud198_total_erases(&fe);
            assert(rf24_runner_enqueue_keyboard(&runner, &rep, now) == RF24_OK);
            assert(rf24_runner_poll(&runner, now) == RF24_OK);
            typing += aud198_total_erases(&fe) - erases;
        }
        for (k = 0UL; k < 30UL; k++) {
            now += 100UL;
            assert(rf24_runner_poll(&runner, now) == RF24_OK);
        }
        last_counter = rf24_core_counter(&core) - 1UL;
        rf24_runner_on_sleep(&runner);
    }
    erases = aud198_total_erases(&fe) - start;
    printf("aud198: %u erases in 1800 sleep cycles\n", (unsigned)erases);
    assert(erases <= 1800UL / NRF51_RF24_SLOTS_PER_PAGE + 1UL);
    assert(typing == 0UL);
}

#endif

static void test_rf24_hal_esb_and_boot_helpers(void) {
    static const uint8_t chs[3] = { 5U, 17U, 32U };
    static const uint8_t addr[RF24_ADDR_LEN] = { 0x11U, 0x22U, 0x33U, 0x44U, 0x55U };
    static const rf24_radio_cfg_t cfg_radio = {
        .bitrate = RF24_BITRATE_2MBPS,
        .crc_mode = RF24_CRC_16BIT,
        .proto_mode = RF24_PROTO_DYNAMIC,
        .payload_len = 32U,
        .ard_us = 250U,
        .arc = 1U
    };
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t pair_cfg;
    rf24_hal_t bad_hal;
    esb_link_t link;
    uint8_t secret[16];
    size_t i;

    memset(secret, 0xA5, sizeof(secret));
    rf24_secure_zero(NULL, 16U);
    rf24_secure_zero(secret, sizeof(secret));
    for (i = 0U; i < sizeof(secret); i++) {
        assert(secret[i] == 0U);
    }

    init_env(&env, &hal, &pair_cfg);
    assert(rf24_hal_valid(&hal));
    assert(!rf24_hal_valid(NULL));
    bad_hal = hal;
    bad_hal.tx_packet = NULL;
    assert(!rf24_hal_valid(&bad_hal));
    bad_hal = hal;
    bad_hal.aes128_ecb_encrypt = NULL;
    assert(!rf24_hal_valid(&bad_hal));

    rf24_hal_log(NULL, RF24_LOG_INIT, 0);
    rf24_hal_log(&hal, RF24_LOG_INIT, 7);
    assert(env.log_count == 1U && env.logs[0].ev == RF24_LOG_INIT && env.logs[0].code == 7);

    assert(!rf24_boot_should_enter(true, rf24_boot_mode_encode(true), true));
    assert(rf24_boot_should_enter(false, rf24_boot_mode_encode(true), false));
    assert(!rf24_boot_should_enter(false, rf24_boot_mode_encode(false), false));
    assert(rf24_boot_should_enter(false, 0x00U, true));
    assert(!rf24_boot_should_enter(false, 0x00U, false));

    assert(esb_link_init(&link, &hal, NULL, 3U, 0U, 3U) == RF24_ERR_INVALID_ARG);
    assert(esb_link_init(&link, &hal, chs, 0U, 0U, 3U) == RF24_ERR_INVALID_ARG);
    assert(esb_link_init(&link, &hal, chs, 3U, 3U, 3U) == RF24_ERR_INVALID_ARG);
    assert(esb_link_init(&link, &hal, chs, 3U, 1U, 3U) == RF24_OK);
    assert(esb_link_configure(&link, &cfg_radio, addr) == RF24_OK);
    assert(env.channel == 17U);
    assert(esb_link_hop_next(&link) == RF24_OK && env.channel == 32U);
    assert(esb_link_hop_next(&link) == RF24_OK && env.channel == 5U);
    assert(esb_link_set_addr(&link, addr) == RF24_OK);
    assert(esb_link_set_channels(&link, chs, 3U, 2U, 3U) == RF24_OK && env.channel == 32U);
    assert(esb_link_set_channels(&link, chs, 0U, 0U, 3U) == RF24_ERR_INVALID_ARG);
}

#if RF24_UNIFYING_PROTOCOL_CONFIRMED
static void test_rf24_core_and_unifying_direct_helpers(void) {
    mock_env_t env;
    rf24_hal_t hal;
    unifying_pair_cfg_t cfg;
    rf24_core_t core;
    rf24_kbd_report_t rep = { .mods = 0x01U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    uint8_t pair_addr[RF24_ADDR_LEN];
    uint32_t ctr_after_send;
    uint8_t pid_after_send;

    init_env(&env, &hal, &cfg);
    assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
    unifying_get_pair_addr(pair_addr);
    assert(pair_addr[0] == 0xBBU && pair_addr[1] == 0x0AU && pair_addr[4] == 0x75U);

    run_pairing(&core, &env);
    assert(rf24_core_set_keepalive(&core, 110U) == RF24_OK);

    env.force_no_ack = true;
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_TX_NO_ACK);
    assert(core.unifying.pending_kbd_valid);
    ctr_after_send = rf24_core_counter(&core);
    pid_after_send = env.attempt_pids[env.attempt_count - 1U];

    env.force_no_ack = false;
    assert(rf24_core_resend_keyboard(&core, &rep) == RF24_OK);
    assert(rf24_core_counter(&core) == ctr_after_send);
    assert(env.attempt_pids[env.attempt_count - 1U] == pid_after_send);
    assert(!core.unifying.pending_kbd_valid);

    env.force_no_ack = true;
    assert(rf24_core_send_keyboard(&core, &rep) == RF24_ERR_TX_NO_ACK);
    assert(core.unifying.pending_kbd_valid);
    rf24_core_clear_pending_kbd(&core);
    assert(!core.unifying.pending_kbd_valid);
    env.force_no_ack = false;

    assert(unifying_cancel_pairing(&core.unifying) == RF24_OK);
    assert(unifying_wipe_bond(&core.unifying) == RF24_OK);
    assert(!rf24_core_is_paired(&core));
}
#endif

int main(void) {
    test_protocol_gate_blocks_when_unconfirmed();
    test_aud160_hal_addr_flash_and_step3_parser();
    test_aud169_lfclk_rc_helper();
    test_rf24_core_pairing_and_battery_helpers();
    test_aud163_kbd_pair_cfg();
    test_aud167_nv_append_power_loss_and_ro_load();
    test_rf24_hal_esb_and_boot_helpers();
#if RF24_UNIFYING_PROTOCOL_CONFIRMED
    test_nist_fips197_aes128_vector();
    test_literal_vectors_checksum_key_d3();
    test_full_pairing_exchange_literal();
    test_poll_retry_and_missing_rsp3();
    test_reconnect_keepalive_queries_led_and_media();
    test_legacy_never_reached_from_unifying();
    test_no_plaintext_fallback_in_unifying();
    test_aud151_pair_state_and_address_restore();
    test_aud152_fresh_nonce_and_rng_failure();
    test_build_time_receiver_and_nv_compat();
    test_aud154_save_before_final_and_failure_semantics();
    test_pairing_timeout_and_bad_checksum();
    test_counter_never_repeats_wrap_and_restart();
    test_malformed_and_short_packets();
    test_no_key_material_in_logs_or_errors();
    test_aud162_response3_published_vector();
    test_aud164_aud165_runner();
    test_aud166_esb_pass_cap_and_pid();
    test_aud168_pairing_missed_ack_retries();
    test_aud170_final_channel_retry_and_no_double_save();
    test_aud171_ack_payload_and_runner_key_release();
    test_aud172_step1_30s_retry_short_steps23_cancel();
    test_mouse_like_connect_and_missing_rx_backoff();
    test_pair_unpair_and_reboot_flash_erasure();
    test_rf24_led_patterns();
    test_aud173_120s_missing_rx_key_held_and_released();
    test_aud174_lasting_errors_drop_no_retry_120s();
    test_aud175_auto_pair_only_from_24g_key();
    test_aud180_rsp3_constants_and_final_4f();
    test_aud181_aes_self_test_blocks_backend();
    test_aud182_reconnect_hunts_all_channels();
    test_aud197_crystal_stays_on_for_whole_pass();
    test_aud183_caps_forwarded_from_led_report();
    test_aud184_connected_led_only_after_user_entry_or_pairing();
    test_aud185_keepalive_never_starved_by_reports();
    test_aud186_short_outage_no_full_reconnect();
    test_aud187_retry_reuses_frame_and_counter();
    test_aud187_random_loss_never_reuses_counter_for_other_plaintext();
    test_aud178_reconnect_other_error_backoff_and_stop();
    test_aud179a_media_release_after_dropped();
    test_aud179b_malformed_ack_counts_as_delivered();
    test_aud198_page_erase_moves_to_idle();
    test_aud198_erase_count_stays_bounded_over_sleep_cycles();
    test_rf24_core_and_unifying_direct_helpers();
    printf("test_rf24: PASS (51/51 suites; NIST FIPS-197 + literal Unifying + AUD-160..198 + mouse-like/LED verified)\n");
#else
    test_compile_time_gate_blocks_even_when_cfg_confirmed();
    printf("test_rf24_locked: PASS (8/8 suites; compile-time RF24_UNIFYING_PROTOCOL_CONFIRMED=0 blocks all Unifying TX)\n");
#endif
    return 0;
}
