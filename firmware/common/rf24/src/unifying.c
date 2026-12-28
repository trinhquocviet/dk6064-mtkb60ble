#include "unifying.h"

#include <string.h>

static const uint8_t s_unifying_pair_addr[RF24_ADDR_LEN] = {
    0xBBU, 0x0AU, 0xDCU, 0xA5U, 0x75U
};

static const uint8_t s_unifying_pair_channels[UNIFYING_PAIR_CHANNEL_COUNT] = {
    62U, 8U, 35U, 65U, 14U, 41U, 71U, 17U, 44U, 74U, 5U
};

static const uint8_t s_unifying_data_channels[UNIFYING_DATA_CHANNEL_COUNT] = {
    5U, 8U, 11U, 14U, 17U, 20U, 23U, 26U,
    29U, 32U, 35U, 38U, 41U, 44U, 47U, 50U,
    53U, 56U, 59U, 62U, 65U, 68U, 71U, 74U
};

static const uint8_t s_aes_blk_prefix[7] = {
    0x04U, 0x14U, 0x1DU, 0x1FU, 0x27U, 0x28U, 0x0DU
};

static const uint8_t s_aes_blk_suffix[5] = {
    0x0AU, 0x0DU, 0x13U, 0x26U, 0x0EU
};

static const rf24_radio_cfg_t s_unifying_radio_cfg = {
    .bitrate = RF24_BITRATE_2MBPS,
    .crc_mode = RF24_CRC_16BIT,
    .proto_mode = RF24_PROTO_DYNAMIC,
    .payload_len = RF24_ESB_MAX_PAYLOAD,
    .ard_us = 500U,
    .arc = 5U
};

static bool is_all_zero(const uint8_t *buf, size_t len) {
    size_t i;
    uint8_t acc = 0U;

    for (i = 0U; i < len; i++) {
        acc |= buf[i];
    }
    return acc == 0U;
}

static bool protocol_gate_open(const unifying_ctx_t *ctx) {
#if RF24_UNIFYING_PROTOCOL_CONFIRMED
    return ctx != NULL && ctx->pair_cfg.protocol_confirmed;
#else
    (void)ctx;
    return false;
#endif
}

static bool pair_state_allows_tx(unifying_pair_state_t st) {
    return st == UNIFY_PAIR_IDLE ||
           st == UNIFY_PAIR_DONE ||
           st == UNIFY_PAIR_FAILED;
}

static bool timeout_elapsed(uint32_t now, uint32_t start, uint32_t limit) {
    return (uint32_t)(now - start) >= limit;
}

static uint8_t step_marker(const unifying_pair_cfg_t *cfg, uint8_t step) {
    uint8_t def = (uint8_t)(0xE0U + step);

    if (cfg == NULL || step < 1U || step > 3U) {
        return def;
    }
    return cfg->step_markers[step - 1U] != 0U ? cfg->step_markers[step - 1U] : def;
}

static void write_be32(uint8_t out[4], uint32_t v) {
    out[0] = (uint8_t)((v >> 24U) & 0xFFU);
    out[1] = (uint8_t)((v >> 16U) & 0xFFU);
    out[2] = (uint8_t)((v >> 8U) & 0xFFU);
    out[3] = (uint8_t)(v & 0xFFU);
}

static uint32_t read_be32(const uint8_t in[4]) {
    return ((uint32_t)in[0] << 24U) |
           ((uint32_t)in[1] << 16U) |
           ((uint32_t)in[2] << 8U) |
           (uint32_t)in[3];
}

static void make_counter_block(uint32_t counter, uint8_t out[RF24_KEY_LEN]) {
    memcpy(&out[0], s_aes_blk_prefix, 7U);
    write_be32(&out[7], counter);
    memcpy(&out[11], s_aes_blk_suffix, 5U);
}

static void fill_nv_values(const uint8_t rf_addr[RF24_ADDR_LEN],
                           const uint8_t link_key[RF24_KEY_LEN],
                           const uint8_t dev_wpid[2],
                           const uint8_t rx_wpid[2],
                           bool paired,
                           bool mode_rf24,
                           uint32_t checkpoint,
                           rf24_nv_state_t *out) {
    memset(out, 0, sizeof(*out));
    out->magic = RF24_NV_MAGIC;
    out->version = RF24_NV_VERSION;
    out->rx_type = (uint8_t)RF24_RX_LOGITECH_UNIFYING;
    out->paired = paired ? 1U : 0U;
    out->mode_rf24 = mode_rf24 ? 1U : 0U;
    if (paired) {
        memcpy(out->rf_addr, rf_addr, RF24_ADDR_LEN);
        memcpy(out->link_key, link_key, RF24_KEY_LEN);
        memcpy(out->dev_wpid, dev_wpid, 2U);
        memcpy(out->rx_wpid, rx_wpid, 2U);
        out->counter_checkpoint = checkpoint;
    }
    out->crc32 = rf24_crc32(out, offsetof(rf24_nv_state_t, crc32));
}

void unifying_clear_pending_kbd(unifying_ctx_t *ctx) {
    rf24_secure_zero(ctx->pending_kbd_frame, sizeof(ctx->pending_kbd_frame));
    rf24_secure_zero(&ctx->pending_kbd_rep, sizeof(ctx->pending_kbd_rep));
    ctx->pending_kbd_valid = false;
}

static void clear_transient_pairing(unifying_ctx_t *ctx) {
    unifying_clear_pending_kbd(ctx);
    rf24_secure_zero(ctx->pending_req1_addr, sizeof(ctx->pending_req1_addr));
    rf24_secure_zero(ctx->pending_dev_nonce, sizeof(ctx->pending_dev_nonce));
    rf24_secure_zero(ctx->pending_addr, sizeof(ctx->pending_addr));
    rf24_secure_zero(ctx->pending_rx_wpid, sizeof(ctx->pending_rx_wpid));
    rf24_secure_zero(ctx->pending_rx_nonce, sizeof(ctx->pending_rx_nonce));
    rf24_secure_zero(ctx->pending_rsp2_check, sizeof(ctx->pending_rsp2_check));
    rf24_secure_zero(ctx->pending_key, sizeof(ctx->pending_key));
    ctx->poll_count = 0U;
    ctx->pair_no_ack_count = 0U;
    ctx->pending_bond_saved = false;
}

static uint8_t data_start_idx(const unifying_ctx_t *ctx) {
    return (ctx->link.channels == s_unifying_data_channels) ? ctx->link.cur_ch_idx : 0U;
}

static rf24_err_t restore_bonded_link(unifying_ctx_t *ctx) {
    rf24_err_t ch_err;
    rf24_err_t addr_err;

    if (!ctx->paired) {
        ctx->bonded_addr_active = false;
        return RF24_OK;
    }
    ch_err = esb_link_set_channels(&ctx->link,
                                   s_unifying_data_channels,
                                   UNIFYING_DATA_CHANNEL_COUNT,
                                   data_start_idx(ctx),
                                   UNIFYING_DATA_CHANNEL_COUNT);
    ctx->link.fast_hop = true;
    addr_err = esb_link_set_addr(&ctx->link, ctx->rf_addr);
    if (ch_err == RF24_OK && addr_err == RF24_OK) {
        ctx->bonded_addr_active = true;
        return RF24_OK;
    }
    ctx->bonded_addr_active = false;
    return ch_err != RF24_OK ? ch_err : addr_err;
}

static rf24_err_t abort_pairing(unifying_ctx_t *ctx, rf24_err_t reason) {
    clear_transient_pairing(ctx);
    ctx->pair_state = UNIFY_PAIR_FAILED;
    (void)restore_bonded_link(ctx);
    rf24_hal_log(ctx->hal, RF24_LOG_PAIR_FAIL, (int32_t)reason);
    return reason;
}

static rf24_err_t reserve_next_counter(unifying_ctx_t *ctx, uint32_t *out_counter) {
    uint32_t c;

    if (!ctx->paired || !ctx->has_key) {
        return RF24_ERR_NOT_PAIRED;
    }
    if (ctx->next_counter == 0UL || ctx->next_counter >= UINT32_MAX) {
        return RF24_ERR_COUNTER_EXHAUSTED;
    }
    c = ctx->next_counter;
    if (c >= ctx->counter_checkpoint) {
        uint32_t rem = UINT32_MAX - c;
        uint32_t next_cp = (rem <= UNIFYING_COUNTER_STRIDE)
                               ? UINT32_MAX
                               : (uint32_t)(c + UNIFYING_COUNTER_STRIDE);
        rf24_nv_state_t nv;
        rf24_err_t err;

        fill_nv_values(ctx->rf_addr,
                       ctx->link_key,
                       ctx->pair_cfg.dev_wpid,
                       ctx->rx_wpid,
                       true,
                       ctx->mode_rf24,
                       next_cp,
                       &nv);
        err = ctx->hal->store_save(ctx->hal->ctx, &nv);
        rf24_secure_zero(&nv, sizeof(nv));
        if (err != RF24_OK) {
            return RF24_ERR_STORAGE;
        }
        ctx->counter_checkpoint = next_cp;
        rf24_hal_log(ctx->hal, RF24_LOG_CTR_SAVE, (int32_t)(next_cp & 0x7FFFFFFFUL));
    }
    ctx->next_counter = c + 1UL;
    *out_counter = c;
    return RF24_OK;
}

static rf24_err_t handle_last_ack(unifying_ctx_t *ctx) {
    uint8_t reply[UNIFYING_HIDPP_LEN];
    uint8_t reply_len = 0U;

    if (ctx->link.last_ack_len == 0U) {
        return RF24_OK;
    }
    if (unifying_process_ack(ctx,
                             ctx->link.last_ack,
                             ctx->link.last_ack_len,
                             reply,
                             &reply_len) == RF24_OK &&
        reply_len > 0U) {
        (void)esb_link_send(&ctx->link, reply, reply_len);
    }
    return RF24_OK;
}

static rf24_err_t pair_tx_with_retry(unifying_ctx_t *ctx,
                                      const uint8_t *pkt,
                                      uint8_t len,
                                      bool retry_until_timeout) {
    uint8_t prev_ch = esb_link_current_channel(&ctx->link);
    rf24_err_t err;

    if (ctx->pair_no_ack_count == 0U) {
        err = esb_link_send(&ctx->link, pkt, len);
    } else {
        err = esb_link_resend(&ctx->link, pkt, len);
    }
    if (err == RF24_OK) {
        ctx->pair_no_ack_count = 0U;
        return RF24_OK;
    }
    if (err == RF24_ERR_TX_NO_ACK) {
        if (!retry_until_timeout) {
            ctx->pair_no_ack_count++;
            if (ctx->pair_no_ack_count >= UNIFYING_PAIR_MAX_NO_ACK) {
                return abort_pairing(ctx, RF24_ERR_TX_NO_ACK);
            }
        } else if (ctx->pair_no_ack_count == 0U) {
            ctx->pair_no_ack_count = 1U;
        }
        if (esb_link_current_channel(&ctx->link) == prev_ch) {
            (void)esb_link_hop_next(&ctx->link);
        }
        return RF24_ERR_TX_NO_ACK;
    }
    return abort_pairing(ctx, err);
}

static rf24_err_t send_pair_poll_step(unifying_ctx_t *ctx,
                                      uint8_t step,
                                      uint8_t marker,
                                      uint8_t param_x,
                                      unifying_parsed_frame_t *out_rsp,
                                      bool *got_rsp) {
    uint8_t poll_pkt[UNIFYING_POLL_LEN];
    rf24_err_t err;

    *got_rsp = false;
    err = unifying_build_pair_poll(marker, step, param_x, poll_pkt);
    if (err != RF24_OK) {
        return abort_pairing(ctx, err);
    }
    err = pair_tx_with_retry(ctx, poll_pkt, UNIFYING_POLL_LEN, false);
    if (err != RF24_OK) {
        return err;
    }
    if (ctx->link.last_ack_len == 0U || ctx->link.last_ack[0] != marker) {
        ctx->poll_count++;
        if (ctx->poll_count >= UNIFYING_MAX_POLLS_PER_STEP) {
            return abort_pairing(ctx, RF24_ERR_TIMEOUT);
        }
        return RF24_OK;
    }
    err = unifying_parse_frame(ctx->link.last_ack, ctx->link.last_ack_len, out_rsp);
    if (err != RF24_OK) {
        return abort_pairing(ctx, err);
    }
    *got_rsp = true;
    return RF24_OK;
}

uint8_t unifying_checksum(const uint8_t *buf, size_t len) {
    size_t i;
    uint8_t sum = 0U;

    if (buf == NULL || len < 2U) {
        return 0U;
    }
    for (i = 0U; i + 1U < len; i++) {
        sum = (uint8_t)(sum + buf[i]);
    }
    return (uint8_t)(0U - sum);
}

bool unifying_verify_checksum(const uint8_t *buf, size_t len) {
    size_t i;
    uint8_t sum = 0U;

    if (buf == NULL || len < 2U) {
        return false;
    }
    for (i = 0U; i < len; i++) {
        sum = (uint8_t)(sum + buf[i]);
    }
    return sum == 0U;
}

rf24_err_t unifying_build_keepalive_poll(uint8_t dev_idx,
                                         uint16_t timeout_ms,
                                         uint8_t out[UNIFYING_KEEPALIVE_LEN]) {
    if (out == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    out[0] = dev_idx;
    out[1] = UNIFYING_FRAME_KEEPALIVE;
    out[2] = (uint8_t)((timeout_ms >> 8U) & 0xFFU);
    out[3] = (uint8_t)(timeout_ms & 0xFFU);
    out[4] = unifying_checksum(out, UNIFYING_KEEPALIVE_LEN);
    return RF24_OK;
}

rf24_err_t unifying_build_set_keepalive(uint8_t dev_idx,
                                        uint16_t timeout_ms,
                                        uint8_t out[UNIFYING_SET_KEEPALIVE_LEN]) {
    if (out == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    memset(out, 0, UNIFYING_SET_KEEPALIVE_LEN);
    out[0] = dev_idx;
    out[1] = UNIFYING_FRAME_SET_KEEPALIVE;
    out[2] = 0x00U;
    out[3] = (uint8_t)((timeout_ms >> 8U) & 0xFFU);
    out[4] = (uint8_t)(timeout_ms & 0xFFU);
    out[9] = unifying_checksum(out, UNIFYING_SET_KEEPALIVE_LEN);
    return RF24_OK;
}

rf24_err_t unifying_build_pair_poll(uint8_t marker,
                                    uint8_t step,
                                    uint8_t param_x,
                                    uint8_t out[UNIFYING_POLL_LEN]) {
    if (out == NULL || step < 1U || step > 3U) {
        return RF24_ERR_INVALID_ARG;
    }
    out[0] = marker;
    out[1] = UNIFYING_FRAME_KEEPALIVE;
    out[2] = step;
    out[3] = param_x;
    out[4] = unifying_checksum(out, UNIFYING_POLL_LEN);
    return RF24_OK;
}

rf24_err_t unifying_build_pair_req(uint8_t step,
                                   uint8_t marker,
                                   const unifying_pair_cfg_t *cfg,
                                   const uint8_t req1_addr[RF24_ADDR_LEN],
                                   const uint8_t dev_nonce[4],
                                   uint8_t out[UNIFYING_PAIR_LEN]) {
    if (cfg == NULL || out == NULL || step < 1U || step > 3U) {
        return RF24_ERR_INVALID_ARG;
    }
    memset(out, 0, UNIFYING_PAIR_LEN);
    out[0] = marker;
    out[1] = UNIFYING_FRAME_PAIR_REQ;
    out[2] = step;

    if (step == 1U) {
        uint8_t caps = cfg->caps != 0U ? cfg->caps : 0x0DU;
        uint8_t nz = cfg->nonzero_tag != 0U ? cfg->nonzero_tag : 0x1AU;

        if (req1_addr == NULL || (caps & 0x01U) == 0U) {
            return RF24_ERR_INVALID_ARG;
        }
        memcpy(&out[3], req1_addr, RF24_ADDR_LEN);
        out[8] = (uint8_t)UNIFYING_KEEPALIVE_ACTIVE_MS;
        out[9] = cfg->dev_wpid[0];
        out[10] = cfg->dev_wpid[1];
        out[11] = 0x04U;
        out[12] = 0x00U;
        out[13] = 0x01U;
        out[14] = caps;
        out[20] = nz;
    } else if (step == 2U) {
        static const uint8_t def_rpt[4] = { 0x1EU, 0x40U, 0x00U, 0x00U };
        const uint8_t *rpt = is_all_zero(cfg->report_types, 4U) ? def_rpt : cfg->report_types;

        if (dev_nonce == NULL) {
            return RF24_ERR_INVALID_ARG;
        }
        memcpy(&out[3], dev_nonce, 4U);
        memcpy(&out[7], cfg->dev_serial, 4U);
        memcpy(&out[11], rpt, 4U);
        out[15] = cfg->usability != 0U ? cfg->usability : 0x04U;
    } else {
        uint8_t name_len = cfg->dev_name_len;
        if (name_len > UNIFYING_MAX_NAME_LEN) {
            name_len = UNIFYING_MAX_NAME_LEN;
        }
        out[3] = 0x01U;
        out[4] = name_len;
        if (name_len > 0U) {
            memcpy(&out[5], cfg->dev_name, name_len);
        }
    }
    out[UNIFYING_PAIR_LEN - 1U] = unifying_checksum(out, UNIFYING_PAIR_LEN);
    return RF24_OK;
}

rf24_err_t unifying_build_final(bool use_0x4f, uint8_t out[UNIFYING_FINAL_LEN]) {
    if (out == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    memset(out, 0, UNIFYING_FINAL_LEN);
    out[0] = 0x00U;
    out[1] = use_0x4f ? UNIFYING_FRAME_SET_KEEPALIVE : UNIFYING_FRAME_PAIR_FINAL;
    out[2] = 0x06U;
    out[3] = 0x01U;
    out[9] = unifying_checksum(out, UNIFYING_FINAL_LEN);
    return RF24_OK;
}

rf24_err_t unifying_build_reconnect_step(uint8_t step,
                                         uint8_t idx,
                                         uint16_t keepalive_ms,
                                         uint8_t *out,
                                         size_t out_cap,
                                         size_t *out_len) {
    if (out == NULL || out_len == NULL || step < 1U || step > 4U) {
        return RF24_ERR_INVALID_ARG;
    }
    if (step == 1U) {
        if (out_cap < UNIFYING_RECONNECT_STEP1_LEN) {
            return RF24_ERR_INVALID_ARG;
        }
        memset(out, 0, UNIFYING_RECONNECT_STEP1_LEN);
        out[0] = idx;
        out[1] = UNIFYING_FRAME_RECONNECT;
        out[2] = idx;
        out[3] = 0x07U;
        out[4] = 0x00U;
        out[5] = 0x01U;
        out[6] = 0x01U;
        out[7] = 0x01U;
        out[21] = unifying_checksum(out, UNIFYING_RECONNECT_STEP1_LEN);
        *out_len = UNIFYING_RECONNECT_STEP1_LEN;
        return RF24_OK;
    }
    if (step == 2U) {
        if (out_cap < UNIFYING_RECONNECT_STEP2_LEN) {
            return RF24_ERR_INVALID_ARG;
        }
        memset(out, 0, UNIFYING_RECONNECT_STEP2_LEN);
        out[0] = idx;
        out[1] = UNIFYING_FRAME_SET_KEEPALIVE;
        out[2] = 0x07U;
        out[9] = unifying_checksum(out, UNIFYING_RECONNECT_STEP2_LEN);
        *out_len = UNIFYING_RECONNECT_STEP2_LEN;
        return RF24_OK;
    }
    if (step == 3U) {
        if (out_cap < UNIFYING_RECONNECT_STEP3_LEN) {
            return RF24_ERR_INVALID_ARG;
        }
        memset(out, 0, UNIFYING_RECONNECT_STEP3_LEN);
        out[0] = 0x00U;
        out[1] = UNIFYING_FRAME_RECONNECT;
        out[2] = idx;
        out[3] = 0x04U;
        out[4] = 0x00U;
        out[5] = 0x46U;
        out[6] = 0x14U;
        out[21] = unifying_checksum(out, UNIFYING_RECONNECT_STEP3_LEN);
        *out_len = UNIFYING_RECONNECT_STEP3_LEN;
        return RF24_OK;
    }
    if (out_cap < UNIFYING_SET_KEEPALIVE_LEN) {
        return RF24_ERR_INVALID_ARG;
    }
    *out_len = UNIFYING_SET_KEEPALIVE_LEN;
    return unifying_build_set_keepalive(0x00U, keepalive_ms, out);
}

rf24_err_t unifying_build_media(uint16_t usage1,
                                uint16_t usage2,
                                uint8_t out[UNIFYING_MEDIA_LEN]) {
    if (out == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    if (usage1 > UNIFYING_CONSUMER_USAGE_MAX || usage2 > UNIFYING_CONSUMER_USAGE_MAX) {
        return RF24_ERR_INVALID_ARG;
    }
    memset(out, 0, UNIFYING_MEDIA_LEN);
    out[0] = 0x00U;
    out[1] = UNIFYING_FRAME_MEDIA;
    out[2] = (uint8_t)(usage1 & 0xFFU);
    out[3] = (uint8_t)((usage1 >> 8U) & 0xFFU);
    out[4] = (uint8_t)(usage2 & 0xFFU);
    out[5] = (uint8_t)((usage2 >> 8U) & 0xFFU);
    out[9] = unifying_checksum(out, UNIFYING_MEDIA_LEN);
    return RF24_OK;
}

rf24_err_t unifying_build_frame(uint8_t frame_type,
                                const uint8_t *body,
                                size_t body_len,
                                uint8_t *out,
                                size_t out_cap,
                                size_t *out_len) {
    if (frame_type == UNIFYING_FRAME_PLAIN_KBD) {
        return RF24_ERR_FORBIDDEN;
    }
    if (out == NULL || out_len == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    if (frame_type == UNIFYING_FRAME_KEEPALIVE) {
        uint16_t ms;
        if (out_cap < UNIFYING_KEEPALIVE_LEN || body == NULL || body_len < 2U) {
            return RF24_ERR_INVALID_ARG;
        }
        ms = (uint16_t)(((uint16_t)body[0] << 8U) | (uint16_t)body[1]);
        *out_len = UNIFYING_KEEPALIVE_LEN;
        return unifying_build_keepalive_poll(0x00U, ms, out);
    }
    if (frame_type == UNIFYING_FRAME_SET_KEEPALIVE) {
        uint16_t ms;
        if (out_cap < UNIFYING_SET_KEEPALIVE_LEN || body == NULL || body_len < 2U) {
            return RF24_ERR_INVALID_ARG;
        }
        ms = (uint16_t)(((uint16_t)body[0] << 8U) | (uint16_t)body[1]);
        *out_len = UNIFYING_SET_KEEPALIVE_LEN;
        return unifying_build_set_keepalive(0x00U, ms, out);
    }
    if (frame_type == UNIFYING_FRAME_MEDIA) {
        uint16_t u1;
        uint16_t u2 = 0U;
        if (out_cap < UNIFYING_MEDIA_LEN || body == NULL || body_len < 2U) {
            return RF24_ERR_INVALID_ARG;
        }
        u1 = (uint16_t)((uint16_t)body[0] | ((uint16_t)body[1] << 8U));
        if (body_len >= 4U) {
            u2 = (uint16_t)((uint16_t)body[2] | ((uint16_t)body[3] << 8U));
        }
        *out_len = UNIFYING_MEDIA_LEN;
        return unifying_build_media(u1, u2, out);
    }
    return RF24_ERR_UNSUPPORTED;
}

rf24_err_t unifying_parse_frame(const uint8_t *buf,
                                size_t len,
                                unifying_parsed_frame_t *out) {
    uint8_t ftype;

    if (buf == NULL || out == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    if (len < UNIFYING_KEEPALIVE_LEN || len > UNIFYING_MAX_FRAME_LEN) {
        return RF24_ERR_MALFORMED;
    }
    memset(out, 0, sizeof(*out));
    ftype = buf[1];
    out->frame_type = ftype;
    out->dev_idx = buf[0];
    out->len = (uint8_t)len;

    switch (ftype) {
    case UNIFYING_FRAME_KEEPALIVE:
        if (len != UNIFYING_KEEPALIVE_LEN) {
            return RF24_ERR_MALFORMED;
        }
        if (!unifying_verify_checksum(buf, len)) {
            return RF24_ERR_BAD_CHECKSUM;
        }
        out->keepalive_ms = (uint16_t)(((uint16_t)buf[2] << 8U) | (uint16_t)buf[3]);
        return RF24_OK;

    case UNIFYING_FRAME_SET_KEEPALIVE:
        if (len != UNIFYING_SET_KEEPALIVE_LEN) {
            return RF24_ERR_MALFORMED;
        }
        if (!unifying_verify_checksum(buf, len)) {
            return RF24_ERR_BAD_CHECKSUM;
        }
        out->sub_cmd = buf[2];
        out->keepalive_ms = (uint16_t)(((uint16_t)buf[3] << 8U) | (uint16_t)buf[4]);
        return RF24_OK;

    case UNIFYING_FRAME_PAIR_FINAL:
        if (len != UNIFYING_PAIR_RSP3_LEN) {
            return RF24_ERR_MALFORMED;
        }
        if (!unifying_verify_checksum(buf, len)) {
            return RF24_ERR_BAD_CHECKSUM;
        }
        out->sub_cmd = buf[2];
        out->pair_step = buf[3];
        if (buf[2] == 0x06U) {
            out->rsp3_const[0] = buf[3];
            out->rsp3_const[1] = buf[4];
            memcpy(out->rsp2_check, &buf[5], 4U);
        }
        return RF24_OK;

    case UNIFYING_FRAME_PAIR_REQ:
    case UNIFYING_FRAME_PAIR_RSP: {
        uint8_t max_step = (ftype == UNIFYING_FRAME_PAIR_REQ) ? 3U : 2U;
        if (len != UNIFYING_PAIR_LEN || buf[2] < 1U || buf[2] > max_step) {
            return RF24_ERR_MALFORMED;
        }
        if (!unifying_verify_checksum(buf, len)) {
            return RF24_ERR_BAD_CHECKSUM;
        }
        out->pair_step = buf[2];
        if (ftype == UNIFYING_FRAME_PAIR_RSP && out->pair_step == 1U) {
            memcpy(out->rf_addr, &buf[3], RF24_ADDR_LEN);
            out->rx_wpid[0] = buf[9];
            out->rx_wpid[1] = buf[10];
        } else if (ftype == UNIFYING_FRAME_PAIR_RSP && out->pair_step == 2U) {
            memcpy(out->rx_nonce, &buf[3], 4U);
            memcpy(out->rsp2_check, &buf[5], 4U);
        }
        return RF24_OK;
    }

    case UNIFYING_FRAME_ENC_KBD:
        if (len != UNIFYING_ENC_KBD_LEN) {
            return RF24_ERR_MALFORMED;
        }
        if (!unifying_verify_checksum(buf, len)) {
            return RF24_ERR_BAD_CHECKSUM;
        }
        memcpy(out->ciphertext, &buf[2], RF24_KBD_PAYLOAD_LEN);
        out->counter = read_be32(&buf[10]);
        return RF24_OK;

    case UNIFYING_FRAME_PLAIN_KBD:
        if (len != UNIFYING_PLAIN_KBD_LEN) {
            return RF24_ERR_MALFORMED;
        }
        if (!unifying_verify_checksum(buf, len)) {
            return RF24_ERR_BAD_CHECKSUM;
        }
        return RF24_OK;

    case UNIFYING_FRAME_MEDIA:
        if (len != UNIFYING_MEDIA_LEN) {
            return RF24_ERR_MALFORMED;
        }
        if (!unifying_verify_checksum(buf, len)) {
            return RF24_ERR_BAD_CHECKSUM;
        }
        out->media_usage1 = (uint16_t)((uint16_t)buf[2] | ((uint16_t)buf[3] << 8U));
        out->media_usage2 = (uint16_t)((uint16_t)buf[4] | ((uint16_t)buf[5] << 8U));
        return RF24_OK;

    case UNIFYING_FRAME_HIDPP_REQ:
    case UNIFYING_FRAME_HIDPP_RSP:
    case UNIFYING_FRAME_RECONNECT:
        if ((ftype == UNIFYING_FRAME_RECONNECT && len != UNIFYING_RECONNECT_STEP1_LEN) ||
            (ftype != UNIFYING_FRAME_RECONNECT && len != UNIFYING_HIDPP_LEN)) {
            return RF24_ERR_MALFORMED;
        }
        if (!unifying_verify_checksum(buf, len)) {
            return RF24_ERR_BAD_CHECKSUM;
        }
        out->sub_cmd = buf[3];
        return RF24_OK;

    default:
        return RF24_ERR_MALFORMED;
    }
}

rf24_err_t unifying_derive_key(const uint8_t req1_addr[RF24_ADDR_LEN],
                               const uint8_t rsp1_addr[RF24_ADDR_LEN],
                               bool addr_from_req1,
                               const uint8_t dev_wpid[2],
                               const uint8_t rx_wpid[2],
                               const uint8_t dev_nonce[4],
                               const uint8_t rx_nonce[4],
                               uint8_t out_key[RF24_KEY_LEN]) {
    uint8_t raw[RF24_KEY_LEN];
    const uint8_t *addr_src;

    if (rsp1_addr == NULL || dev_wpid == NULL || rx_wpid == NULL ||
        dev_nonce == NULL || rx_nonce == NULL || out_key == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    if (addr_from_req1 && req1_addr == NULL) {
        return RF24_ERR_INVALID_ARG;
    }

    addr_src = addr_from_req1 ? req1_addr : rsp1_addr;
    memcpy(&raw[0], addr_src, 4U);
    raw[4] = dev_wpid[0];
    raw[5] = dev_wpid[1];
    raw[6] = rx_wpid[0];
    raw[7] = rx_wpid[1];
    memcpy(&raw[8], dev_nonce, 4U);
    memcpy(&raw[12], rx_nonce, 4U);

    out_key[0] = raw[7];
    out_key[1] = (uint8_t)(raw[1] ^ 0xFFU);
    out_key[2] = raw[0];
    out_key[3] = raw[3];
    out_key[4] = raw[10];
    out_key[5] = (uint8_t)(raw[2] ^ 0xFFU);
    out_key[6] = (uint8_t)(raw[9] ^ 0x55U);
    out_key[7] = raw[14];
    out_key[8] = raw[8];
    out_key[9] = raw[6];
    out_key[10] = (uint8_t)(raw[12] ^ 0xFFU);
    out_key[11] = raw[5];
    out_key[12] = raw[13];
    out_key[13] = (uint8_t)(raw[15] ^ 0x55U);
    out_key[14] = raw[4];
    out_key[15] = raw[11];

    rf24_secure_zero(raw, sizeof(raw));
    return RF24_OK;
}

rf24_err_t unifying_build_enc_kbd(const rf24_hal_t *hal,
                                  const uint8_t link_key[RF24_KEY_LEN],
                                  uint32_t counter,
                                  const rf24_kbd_report_t *rep,
                                  uint8_t out[UNIFYING_ENC_KBD_LEN]) {
    uint8_t ctr_blk[RF24_KEY_LEN];
    uint8_t keystream[RF24_KEY_LEN];
    uint8_t plain[RF24_KBD_PAYLOAD_LEN];
    rf24_err_t err;
    size_t i;

    if (!rf24_hal_valid(hal) || link_key == NULL || rep == NULL || out == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    if (counter == 0UL || counter == UINT32_MAX) {
        return RF24_ERR_COUNTER_EXHAUSTED;
    }
    if (is_all_zero(link_key, RF24_KEY_LEN)) {
        return RF24_ERR_NOT_PAIRED;
    }

    make_counter_block(counter, ctr_blk);
    err = hal->aes128_ecb_encrypt(hal->ctx, link_key, ctr_blk, keystream);
    rf24_secure_zero(ctr_blk, sizeof(ctr_blk));
    if (err != RF24_OK) {
        rf24_secure_zero(keystream, sizeof(keystream));
        return RF24_ERR_CRYPTO_FAIL;
    }

    plain[0] = rep->mods;
    memcpy(&plain[1], rep->keys, 6U);
    plain[7] = 0xC9U;

    memset(out, 0, UNIFYING_ENC_KBD_LEN);
    out[0] = 0x00U;
    out[1] = UNIFYING_FRAME_ENC_KBD;
    for (i = 0U; i < RF24_KBD_PAYLOAD_LEN; i++) {
        out[2U + i] = (uint8_t)(plain[i] ^ keystream[i]);
    }
    write_be32(&out[10], counter);
    out[UNIFYING_ENC_KBD_LEN - 1U] = unifying_checksum(out, UNIFYING_ENC_KBD_LEN);

    rf24_secure_zero(keystream, sizeof(keystream));
    rf24_secure_zero(plain, sizeof(plain));
    return RF24_OK;
}

rf24_err_t unifying_decrypt_enc_kbd(const rf24_hal_t *hal,
                                    const uint8_t link_key[RF24_KEY_LEN],
                                    const uint8_t frame[UNIFYING_ENC_KBD_LEN],
                                    rf24_kbd_report_t *out_rep,
                                    uint32_t *out_counter) {
    unifying_parsed_frame_t parsed;
    uint8_t ctr_blk[RF24_KEY_LEN];
    uint8_t keystream[RF24_KEY_LEN];
    uint8_t plain[RF24_KBD_PAYLOAD_LEN];
    rf24_err_t err;
    size_t i;

    if (!rf24_hal_valid(hal) || link_key == NULL || frame == NULL ||
        out_rep == NULL || out_counter == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    err = unifying_parse_frame(frame, UNIFYING_ENC_KBD_LEN, &parsed);
    if (err != RF24_OK) {
        return err;
    }
    if (parsed.frame_type != UNIFYING_FRAME_ENC_KBD) {
        return RF24_ERR_MALFORMED;
    }

    make_counter_block(parsed.counter, ctr_blk);
    err = hal->aes128_ecb_encrypt(hal->ctx, link_key, ctr_blk, keystream);
    rf24_secure_zero(ctr_blk, sizeof(ctr_blk));
    if (err != RF24_OK) {
        rf24_secure_zero(keystream, sizeof(keystream));
        return RF24_ERR_CRYPTO_FAIL;
    }
    for (i = 0U; i < RF24_KBD_PAYLOAD_LEN; i++) {
        plain[i] = (uint8_t)(parsed.ciphertext[i] ^ keystream[i]);
    }
    if (plain[7] != 0xC9U) {
        rf24_secure_zero(keystream, sizeof(keystream));
        rf24_secure_zero(plain, sizeof(plain));
        return RF24_ERR_MALFORMED;
    }
    out_rep->mods = plain[0];
    out_rep->reserved = 0U;
    memcpy(out_rep->keys, &plain[1], 6U);
    *out_counter = parsed.counter;

    rf24_secure_zero(keystream, sizeof(keystream));
    rf24_secure_zero(plain, sizeof(plain));
    return RF24_OK;
}

rf24_err_t unifying_process_ack(unifying_ctx_t *ctx,
                                const uint8_t *ack,
                                uint8_t ack_len,
                                uint8_t reply_out[UNIFYING_HIDPP_LEN],
                                uint8_t *reply_len) {
    uint8_t idx;
    uint8_t devidx;
    uint8_t sub;
    uint8_t addr;
    uint8_t p0;
    uint8_t p1;

    if (ctx == NULL || reply_out == NULL || reply_len == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    *reply_len = 0U;
    if (ack == NULL || ack_len == 0U) {
        return RF24_OK;
    }
    if (ack_len >= 2U && ack[1] == UNIFYING_FRAME_LED_ACK) {
        uint8_t copy_len = ack_len <= RF24_ESB_MAX_PAYLOAD ? ack_len : RF24_ESB_MAX_PAYLOAD;
        memcpy(ctx->last_led_ack, ack, copy_len);
        ctx->last_led_ack_len = copy_len;
        if (ack_len == UNIFYING_HIDPP_LEN && unifying_verify_checksum(ack, ack_len)) {
            ctx->led_valid = true;
            ctx->led_caps = (ack[2] & 0x02U) != 0U;
        }
        return RF24_OK;
    }
    if (ack_len != UNIFYING_HIDPP_LEN || ack[1] != UNIFYING_FRAME_HIDPP_REQ) {
        return RF24_OK;
    }
    if (!unifying_verify_checksum(ack, ack_len)) {
        return RF24_ERR_BAD_CHECKSUM;
    }

    idx = ack[0];
    devidx = ack[2];
    sub = ack[3];
    addr = ack[4];
    p0 = ack[5];
    p1 = ack[6];

    memset(reply_out, 0, UNIFYING_HIDPP_LEN);
    if (sub == 0x00U && (addr & 0xF0U) == 0x10U && p0 == 0x00U && p1 == 0x00U) {
        reply_out[0] = idx;
        reply_out[1] = UNIFYING_FRAME_HIDPP_RSP;
        reply_out[2] = devidx;
        reply_out[3] = 0x8FU;
        reply_out[4] = 0x00U;
        reply_out[5] = (uint8_t)(0x10U | (addr & 0x0FU));
        reply_out[6] = 0x01U;
        reply_out[9] = unifying_checksum(reply_out, UNIFYING_HIDPP_LEN);
        *reply_len = UNIFYING_HIDPP_LEN;
        return RF24_OK;
    }

    if (sub == 0x81U && addr == 0xF1U && p0 >= 0x01U && p0 <= 0x04U) {
        reply_out[0] = idx;
        reply_out[1] = UNIFYING_FRAME_HIDPP_RSP;
        reply_out[2] = devidx;
        reply_out[3] = 0x81U;
        reply_out[4] = 0xF1U;
        reply_out[5] = p0;
        reply_out[6] = ctx->pair_cfg.fw_ver[0];
        reply_out[7] = ctx->pair_cfg.fw_ver[1];
        reply_out[8] = ctx->pair_cfg.fw_ver[2];
        reply_out[9] = unifying_checksum(reply_out, UNIFYING_HIDPP_LEN);
        *reply_len = UNIFYING_HIDPP_LEN;
        return RF24_OK;
    }

    if (sub == 0x81U && addr == 0x07U) {
        reply_out[0] = idx;
        reply_out[1] = UNIFYING_FRAME_HIDPP_RSP;
        reply_out[2] = devidx;
        reply_out[3] = 0x81U;
        reply_out[4] = 0x07U;
        reply_out[5] = ctx->pair_cfg.battery_pct;
        reply_out[9] = unifying_checksum(reply_out, UNIFYING_HIDPP_LEN);
        *reply_len = UNIFYING_HIDPP_LEN;
        return RF24_OK;
    }

    if (sub == 0x81U && addr == 0x0DU) {
        reply_out[0] = idx;
        reply_out[1] = UNIFYING_FRAME_HIDPP_RSP;
        reply_out[2] = devidx;
        reply_out[3] = 0x81U;
        reply_out[4] = 0x0DU;
        reply_out[9] = unifying_checksum(reply_out, UNIFYING_HIDPP_LEN);
        *reply_len = UNIFYING_HIDPP_LEN;
        return RF24_OK;
    }

    return RF24_OK;
}

void unifying_restore_bond_state(unifying_ctx_t *ctx,
                                 const rf24_hal_t *hal,
                                 const unifying_pair_cfg_t *pair_cfg,
                                 const rf24_nv_state_t *nv) {
    if (ctx == NULL || hal == NULL || pair_cfg == NULL) {
        return;
    }
    memset(ctx, 0, sizeof(*ctx));
    ctx->hal = hal;
    ctx->pair_cfg = *pair_cfg;
    ctx->pair_state = UNIFY_PAIR_IDLE;
    ctx->bonded_addr_active = false;
    ctx->mode_rf24 = (nv != NULL && nv->version >= 2U && nv->mode_rf24 == 1U);

    if (nv != NULL && nv->paired == 1U && !is_all_zero(nv->link_key, RF24_KEY_LEN)) {
        uint32_t loaded_cp = nv->counter_checkpoint;
        if (loaded_cp == 0UL) {
            loaded_cp = 1UL;
        }
        ctx->paired = true;
        ctx->has_key = true;
        memcpy(ctx->rf_addr, nv->rf_addr, RF24_ADDR_LEN);
        memcpy(ctx->link_key, nv->link_key, RF24_KEY_LEN);
        memcpy(ctx->rx_wpid, nv->rx_wpid, 2U);
        ctx->next_counter = loaded_cp;
        ctx->counter_checkpoint = loaded_cp;
    }
}

static rf24_err_t aes_self_test(const rf24_hal_t *hal) {
    static const uint8_t pt[16] = {
        0x00U, 0x11U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U, 0x77U,
        0x88U, 0x99U, 0xAAU, 0xBBU, 0xCCU, 0xDDU, 0xEEU, 0xFFU
    };
    static const uint8_t ct[16] = {
        0x69U, 0xC4U, 0xE0U, 0xD8U, 0x6AU, 0x7BU, 0x04U, 0x30U,
        0xD8U, 0xCDU, 0xB7U, 0x80U, 0x70U, 0xB4U, 0xC5U, 0x5AU
    };
    uint8_t key[16];
    uint8_t out[16];
    rf24_err_t err;
    uint8_t i;

    for (i = 0U; i < 16U; i++) {
        key[i] = i;
        out[i] = 0U;
    }
    err = hal->aes128_ecb_encrypt(hal->ctx, key, pt, out);
    rf24_secure_zero(key, sizeof(key));
    if (err != RF24_OK || memcmp(out, ct, sizeof(out)) != 0) {
        return RF24_ERR_CRYPTO_FAIL;
    }
    return RF24_OK;
}

rf24_err_t unifying_init(unifying_ctx_t *ctx,
                         const rf24_hal_t *hal,
                         const unifying_pair_cfg_t *pair_cfg,
                         const rf24_nv_state_t *nv) {
    rf24_err_t err;
    const uint8_t *addr;
    const uint8_t *channels;
    uint8_t ch_cnt;

    if (ctx == NULL || !rf24_hal_valid(hal) || pair_cfg == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    err = aes_self_test(hal);
    if (err != RF24_OK) {
        return err;
    }
    unifying_restore_bond_state(ctx, hal, pair_cfg, nv);
    if (ctx->paired) {
        addr = ctx->rf_addr;
        channels = s_unifying_data_channels;
        ch_cnt = UNIFYING_DATA_CHANNEL_COUNT;
    } else {
        addr = s_unifying_pair_addr;
        channels = s_unifying_pair_channels;
        ch_cnt = UNIFYING_PAIR_CHANNEL_COUNT;
    }

    err = esb_link_init(&ctx->link, hal, channels, ch_cnt, 0U, ch_cnt);
    if (err != RF24_OK) {
        return err;
    }
    ctx->link.fast_hop = ctx->paired;
    err = esb_link_configure(&ctx->link, &s_unifying_radio_cfg, addr);
    if (err == RF24_OK && ctx->paired) {
        ctx->bonded_addr_active = true;
    }
    return err;
}

rf24_err_t unifying_start_pairing(unifying_ctx_t *ctx) {
    rf24_err_t err;
    uint32_t now;
    uint8_t fresh_nonce[4];
    uint8_t fresh_req1[RF24_ADDR_LEN];

    if (ctx == NULL || !rf24_hal_valid(ctx->hal)) {
        return RF24_ERR_INVALID_ARG;
    }
    if (!protocol_gate_open(ctx)) {
        return RF24_ERR_UNCONFIRMED;
    }
    if (ctx->pair_cfg.caps != 0U && (ctx->pair_cfg.caps & 0x01U) == 0U) {
        return RF24_ERR_INVALID_ARG;
    }

    err = ctx->hal->random_bytes(ctx->hal->ctx, fresh_nonce, sizeof(fresh_nonce));
    if (err != RF24_OK) {
        rf24_secure_zero(fresh_nonce, sizeof(fresh_nonce));
        rf24_hal_log(ctx->hal, RF24_LOG_PAIR_FAIL, (int32_t)RF24_ERR_RNG_FAIL);
        return RF24_ERR_RNG_FAIL;
    }

    if (ctx->pair_cfg.has_req1_addr) {
        memcpy(fresh_req1, ctx->pair_cfg.req1_addr, RF24_ADDR_LEN);
    } else if (ctx->paired) {
        memcpy(fresh_req1, ctx->rf_addr, RF24_ADDR_LEN);
    } else {
        err = ctx->hal->random_bytes(ctx->hal->ctx, fresh_req1, sizeof(fresh_req1));
        if (err != RF24_OK) {
            rf24_secure_zero(fresh_nonce, sizeof(fresh_nonce));
            rf24_secure_zero(fresh_req1, sizeof(fresh_req1));
            rf24_hal_log(ctx->hal, RF24_LOG_PAIR_FAIL, (int32_t)RF24_ERR_RNG_FAIL);
            return RF24_ERR_RNG_FAIL;
        }
    }

    clear_transient_pairing(ctx);
    memcpy(ctx->pending_dev_nonce, fresh_nonce, sizeof(fresh_nonce));
    memcpy(ctx->pending_req1_addr, fresh_req1, sizeof(fresh_req1));
    rf24_secure_zero(fresh_nonce, sizeof(fresh_nonce));
    rf24_secure_zero(fresh_req1, sizeof(fresh_req1));
    ctx->bonded_addr_active = false;

    err = esb_link_set_channels(&ctx->link,
                                s_unifying_pair_channels,
                                UNIFYING_PAIR_CHANNEL_COUNT,
                                0U,
                                UNIFYING_PAIR_CHANNEL_COUNT);
    ctx->link.fast_hop = false;
    if (err != RF24_OK) {
        return abort_pairing(ctx, err);
    }
    err = esb_link_configure(&ctx->link, &s_unifying_radio_cfg, s_unifying_pair_addr);
    if (err != RF24_OK) {
        return abort_pairing(ctx, err);
    }

    now = ctx->hal->now_ms(ctx->hal->ctx);
    ctx->pair_start_ms = now;
    ctx->step_start_ms = now;
    ctx->pair_state = UNIFY_PAIR_STEP1_REQ;
    rf24_hal_log(ctx->hal, RF24_LOG_PAIR_START, 1);
    return RF24_OK;
}

rf24_err_t unifying_cancel_pairing(unifying_ctx_t *ctx) {
    if (ctx == NULL || !rf24_hal_valid(ctx->hal)) {
        return RF24_ERR_INVALID_ARG;
    }
    if (pair_state_allows_tx(ctx->pair_state)) {
        return RF24_OK;
    }
    clear_transient_pairing(ctx);
    ctx->pair_state = UNIFY_PAIR_IDLE;
    return restore_bonded_link(ctx);
}

rf24_err_t unifying_poll(unifying_ctx_t *ctx) {
    uint32_t now;
    uint8_t pkt[UNIFYING_PAIR_LEN];
    unifying_parsed_frame_t rsp;
    bool got_rsp = false;
    rf24_err_t err;

    if (ctx == NULL || !rf24_hal_valid(ctx->hal)) {
        return RF24_ERR_INVALID_ARG;
    }
    if (!protocol_gate_open(ctx)) {
        return RF24_ERR_UNCONFIRMED;
    }
    if (pair_state_allows_tx(ctx->pair_state)) {
        return RF24_OK;
    }

    now = ctx->hal->now_ms(ctx->hal->ctx);
    if (timeout_elapsed(now, ctx->pair_start_ms, UNIFYING_PAIR_TIMEOUT_MS) ||
        (ctx->pair_state != UNIFY_PAIR_STEP1_REQ &&
         timeout_elapsed(now, ctx->step_start_ms, UNIFYING_STEP_TIMEOUT_MS))) {
        return abort_pairing(ctx, RF24_ERR_TIMEOUT);
    }

    switch (ctx->pair_state) {
    case UNIFY_PAIR_STEP1_REQ:
        err = unifying_build_pair_req(1U,
                                      step_marker(&ctx->pair_cfg, 1U),
                                      &ctx->pair_cfg,
                                      ctx->pending_req1_addr,
                                      NULL,
                                      pkt);
        if (err != RF24_OK) {
            return abort_pairing(ctx, err);
        }
        err = pair_tx_with_retry(ctx, pkt, UNIFYING_PAIR_LEN, true);
        if (err != RF24_OK) {
            return err;
        }
        ctx->poll_count = 0U;
        ctx->pair_no_ack_count = 0U;
        ctx->step_start_ms = ctx->hal->now_ms(ctx->hal->ctx);
        ctx->pair_state = UNIFY_PAIR_STEP1_POLL;
        return RF24_OK;

    case UNIFY_PAIR_STEP1_POLL:
        err = send_pair_poll_step(ctx,
                                  1U,
                                  step_marker(&ctx->pair_cfg, 1U),
                                  ctx->pending_req1_addr[0],
                                  &rsp,
                                  &got_rsp);
        if (err != RF24_OK) {
            return err;
        }
        if (!got_rsp) {
            return RF24_OK;
        }
        if (rsp.frame_type != UNIFYING_FRAME_PAIR_RSP || rsp.pair_step != 1U) {
            return abort_pairing(ctx, RF24_ERR_MALFORMED);
        }
        memcpy(ctx->pending_addr, rsp.rf_addr, RF24_ADDR_LEN);
        memcpy(ctx->pending_rx_wpid, rsp.rx_wpid, 2U);
        err = esb_link_set_addr(&ctx->link, ctx->pending_addr);
        if (err != RF24_OK) {
            return abort_pairing(ctx, err);
        }
        ctx->pair_no_ack_count = 0U;
        ctx->step_start_ms = ctx->hal->now_ms(ctx->hal->ctx);
        ctx->pair_state = UNIFY_PAIR_STEP2_REQ;
        rf24_hal_log(ctx->hal, RF24_LOG_PAIR_STEP, 2);
        return RF24_OK;

    case UNIFY_PAIR_STEP2_REQ:
        err = unifying_build_pair_req(2U,
                                      step_marker(&ctx->pair_cfg, 2U),
                                      &ctx->pair_cfg,
                                      NULL,
                                      ctx->pending_dev_nonce,
                                      pkt);
        if (err != RF24_OK) {
            return abort_pairing(ctx, err);
        }
        err = pair_tx_with_retry(ctx, pkt, UNIFYING_PAIR_LEN, false);
        if (err != RF24_OK) {
            return err;
        }
        ctx->poll_count = 0U;
        ctx->pair_no_ack_count = 0U;
        ctx->step_start_ms = ctx->hal->now_ms(ctx->hal->ctx);
        ctx->pair_state = UNIFY_PAIR_STEP2_POLL;
        return RF24_OK;

    case UNIFY_PAIR_STEP2_POLL:
        err = send_pair_poll_step(ctx,
                                  2U,
                                  step_marker(&ctx->pair_cfg, 2U),
                                  ctx->pending_dev_nonce[0],
                                  &rsp,
                                  &got_rsp);
        if (err != RF24_OK) {
            return err;
        }
        if (!got_rsp) {
            return RF24_OK;
        }
        if (rsp.frame_type != UNIFYING_FRAME_PAIR_RSP || rsp.pair_step != 2U) {
            return abort_pairing(ctx, RF24_ERR_MALFORMED);
        }
        memcpy(ctx->pending_rx_nonce, rsp.rx_nonce, 4U);
        memcpy(ctx->pending_rsp2_check, rsp.rsp2_check, 4U);
        ctx->pair_no_ack_count = 0U;
        ctx->step_start_ms = ctx->hal->now_ms(ctx->hal->ctx);
        ctx->pair_state = UNIFY_PAIR_STEP3_REQ;
        rf24_hal_log(ctx->hal, RF24_LOG_PAIR_STEP, 3);
        return RF24_OK;

    case UNIFY_PAIR_STEP3_REQ:
        err = unifying_build_pair_req(3U,
                                      step_marker(&ctx->pair_cfg, 3U),
                                      &ctx->pair_cfg,
                                      NULL,
                                      NULL,
                                      pkt);
        if (err != RF24_OK) {
            return abort_pairing(ctx, err);
        }
        err = pair_tx_with_retry(ctx, pkt, UNIFYING_PAIR_LEN, false);
        if (err != RF24_OK) {
            return err;
        }
        ctx->poll_count = 0U;
        ctx->pair_no_ack_count = 0U;
        ctx->step_start_ms = ctx->hal->now_ms(ctx->hal->ctx);
        ctx->pair_state = UNIFY_PAIR_STEP3_POLL;
        return RF24_OK;

    case UNIFY_PAIR_STEP3_POLL:
        err = send_pair_poll_step(ctx,
                                  3U,
                                  step_marker(&ctx->pair_cfg, 3U),
                                  0x01U,
                                  &rsp,
                                  &got_rsp);
        if (err != RF24_OK) {
            return err;
        }
        if (!got_rsp) {
            return RF24_OK;
        }
        if (rsp.frame_type != UNIFYING_FRAME_PAIR_FINAL || rsp.sub_cmd != 0x06U) {
            return abort_pairing(ctx, RF24_ERR_MALFORMED);
        }
        if (rsp.rsp3_const[0] != 0x02U || rsp.rsp3_const[1] != 0x03U ||
            memcmp(rsp.rsp2_check, ctx->pending_rsp2_check, 4U) != 0) {
            return abort_pairing(ctx, RF24_ERR_MALFORMED);
        }
        ctx->pair_no_ack_count = 0U;
        err = unifying_derive_key(ctx->pending_req1_addr,
                                  ctx->pending_addr,
                                  ctx->pair_cfg.key_addr_from_req1,
                                  ctx->pair_cfg.dev_wpid,
                                  ctx->pending_rx_wpid,
                                  ctx->pending_dev_nonce,
                                  ctx->pending_rx_nonce,
                                  ctx->pending_key);
        if (err != RF24_OK) {
            return abort_pairing(ctx, err);
        }
        ctx->step_start_ms = ctx->hal->now_ms(ctx->hal->ctx);
        ctx->pair_state = UNIFY_PAIR_FINAL;
        rf24_hal_log(ctx->hal, RF24_LOG_PAIR_STEP, 4);
        return RF24_OK;

    case UNIFY_PAIR_FINAL: {
        uint8_t final_pkt[UNIFYING_FINAL_LEN];

        if (!ctx->pending_bond_saved) {
            rf24_nv_state_t nv;
            bool same_key;
            uint32_t new_next_counter;
            uint32_t new_cp;

            same_key = ctx->paired &&
                       memcmp(ctx->pending_key, ctx->link_key, RF24_KEY_LEN) == 0;
            if (same_key) {
                if (ctx->next_counter == 0UL || ctx->next_counter >= UINT32_MAX) {
                    return abort_pairing(ctx, RF24_ERR_COUNTER_EXHAUSTED);
                }
                new_next_counter = ctx->next_counter;
                new_cp = ctx->counter_checkpoint;
                if (new_next_counter >= new_cp) {
                    uint32_t rem = UINT32_MAX - new_next_counter;
                    new_cp = (rem <= UNIFYING_COUNTER_STRIDE)
                                 ? UINT32_MAX
                                 : (uint32_t)(new_next_counter + UNIFYING_COUNTER_STRIDE);
                }
            } else {
                new_next_counter = 1UL;
                new_cp = UNIFYING_COUNTER_STRIDE;
            }

            fill_nv_values(ctx->pending_addr,
                           ctx->pending_key,
                           ctx->pair_cfg.dev_wpid,
                           ctx->pending_rx_wpid,
                           true,
                           ctx->mode_rf24,
                           new_cp,
                           &nv);
            err = ctx->hal->store_save(ctx->hal->ctx, &nv);
            rf24_secure_zero(&nv, sizeof(nv));
            if (err != RF24_OK) {
                return abort_pairing(ctx, RF24_ERR_STORAGE);
            }

            ctx->paired = true;
            ctx->has_key = true;
            ctx->bonded_addr_active = false;
            memcpy(ctx->rf_addr, ctx->pending_addr, RF24_ADDR_LEN);
            memcpy(ctx->link_key, ctx->pending_key, RF24_KEY_LEN);
            memcpy(ctx->rx_wpid, ctx->pending_rx_wpid, 2U);
            ctx->next_counter = new_next_counter;
            ctx->counter_checkpoint = new_cp;
            ctx->pending_bond_saved = true;
            rf24_secure_zero(ctx->pending_req1_addr, sizeof(ctx->pending_req1_addr));
            rf24_secure_zero(ctx->pending_dev_nonce, sizeof(ctx->pending_dev_nonce));
            rf24_secure_zero(ctx->pending_addr, sizeof(ctx->pending_addr));
            rf24_secure_zero(ctx->pending_rx_wpid, sizeof(ctx->pending_rx_wpid));
            rf24_secure_zero(ctx->pending_rx_nonce, sizeof(ctx->pending_rx_nonce));
            rf24_secure_zero(ctx->pending_rsp2_check, sizeof(ctx->pending_rsp2_check));
            rf24_secure_zero(ctx->pending_key, sizeof(ctx->pending_key));
        }

        err = unifying_build_final(ctx->pair_cfg.final_use_0x4f, final_pkt);
        if (err != RF24_OK) {
            return abort_pairing(ctx, err);
        }
        err = pair_tx_with_retry(ctx, final_pkt, UNIFYING_FINAL_LEN, false);
        if (err != RF24_OK) {
            return err;
        }

        clear_transient_pairing(ctx);
        err = restore_bonded_link(ctx);
        if (err != RF24_OK) {
            ctx->pair_state = UNIFY_PAIR_FAILED;
            rf24_hal_log(ctx->hal, RF24_LOG_PAIR_FAIL, (int32_t)err);
            return err;
        }

        ctx->pair_state = UNIFY_PAIR_DONE;
        rf24_hal_log(ctx->hal, RF24_LOG_PAIR_DONE, 1);
        return RF24_OK;
    }

    default:
        return RF24_ERR_INVALID_STATE;
    }
}

rf24_err_t unifying_reconnect(unifying_ctx_t *ctx, uint16_t keepalive_ms) {
    uint8_t base_addr[RF24_ADDR_LEN];
    uint8_t pkt[UNIFYING_MAX_FRAME_LEN];
    size_t len = 0U;
    uint8_t idx;
    rf24_err_t err;

    if (ctx == NULL || !rf24_hal_valid(ctx->hal)) {
        return RF24_ERR_INVALID_ARG;
    }
    if (!protocol_gate_open(ctx)) {
        return RF24_ERR_UNCONFIRMED;
    }
    if (!pair_state_allows_tx(ctx->pair_state)) {
        return RF24_ERR_INVALID_STATE;
    }
    if (!ctx->paired || !ctx->has_key) {
        return RF24_ERR_NOT_PAIRED;
    }

    idx = ctx->rf_addr[4];
    memcpy(base_addr, ctx->rf_addr, 4U);
    base_addr[4] = 0x00U;

    err = esb_link_set_channels(&ctx->link,
                                s_unifying_data_channels,
                                UNIFYING_DATA_CHANNEL_COUNT,
                                data_start_idx(ctx),
                                UNIFYING_DATA_CHANNEL_COUNT);
    ctx->link.fast_hop = true;
    if (err != RF24_OK) {
        ctx->bonded_addr_active = false;
        return err;
    }
    err = esb_link_set_addr(&ctx->link, base_addr);
    if (err != RF24_OK) {
        (void)restore_bonded_link(ctx);
        return err;
    }

    err = unifying_build_reconnect_step(1U, idx, keepalive_ms, pkt, sizeof(pkt), &len);
    if (err == RF24_OK) {
        err = esb_link_send(&ctx->link, pkt, (uint8_t)len);
    }
    if (err == RF24_OK) {
        err = unifying_build_reconnect_step(2U, idx, keepalive_ms, pkt, sizeof(pkt), &len);
        if (err == RF24_OK) {
            err = esb_link_send(&ctx->link, pkt, (uint8_t)len);
        }
    }
    if (err != RF24_OK) {
        (void)restore_bonded_link(ctx);
        return err;
    }

    err = esb_link_set_addr(&ctx->link, ctx->rf_addr);
    if (err != RF24_OK) {
        ctx->bonded_addr_active = false;
        return err;
    }
    ctx->bonded_addr_active = true;

    err = unifying_build_reconnect_step(3U, idx, keepalive_ms, pkt, sizeof(pkt), &len);
    if (err == RF24_OK) {
        err = esb_link_send(&ctx->link, pkt, (uint8_t)len);
    }
    if (err == RF24_OK) {
        err = unifying_build_reconnect_step(4U, idx, keepalive_ms, pkt, sizeof(pkt), &len);
        if (err == RF24_OK) {
            err = esb_link_send(&ctx->link, pkt, (uint8_t)len);
        }
    }
    return err;
}

static rf24_err_t unifying_kbd_tx(unifying_ctx_t *ctx, const rf24_kbd_report_t *rep, bool resend) {
    uint32_t counter = 0UL;
    rf24_err_t err;

    if (ctx == NULL || rep == NULL || !rf24_hal_valid(ctx->hal)) {
        return RF24_ERR_INVALID_ARG;
    }
    if (!protocol_gate_open(ctx)) {
        return RF24_ERR_UNCONFIRMED;
    }
    if (!pair_state_allows_tx(ctx->pair_state)) {
        return RF24_ERR_INVALID_STATE;
    }
    if (!ctx->paired || !ctx->has_key || is_all_zero(ctx->link_key, RF24_KEY_LEN)) {
        return RF24_ERR_NOT_PAIRED;
    }
    if (!ctx->bonded_addr_active) {
        return RF24_ERR_INVALID_STATE;
    }

    if (!ctx->pending_kbd_valid || memcmp(&ctx->pending_kbd_rep, rep, sizeof(*rep)) != 0) {
        unifying_clear_pending_kbd(ctx);
        err = reserve_next_counter(ctx, &counter);
        if (err != RF24_OK) {
            return err;
        }
        err = unifying_build_enc_kbd(ctx->hal, ctx->link_key, counter, rep, ctx->pending_kbd_frame);
        if (err != RF24_OK) {
            unifying_clear_pending_kbd(ctx);
            return err;
        }
        ctx->pending_kbd_rep = *rep;
        ctx->pending_kbd_valid = true;
    }

    err = resend ? esb_link_resend(&ctx->link, ctx->pending_kbd_frame, UNIFYING_ENC_KBD_LEN)
                 : esb_link_send(&ctx->link, ctx->pending_kbd_frame, UNIFYING_ENC_KBD_LEN);
    if (err != RF24_OK) {
        return err;
    }
    unifying_clear_pending_kbd(ctx);
    return handle_last_ack(ctx);
}

rf24_err_t unifying_send_keyboard(unifying_ctx_t *ctx, const rf24_kbd_report_t *rep) {
    return unifying_kbd_tx(ctx, rep, false);
}

rf24_err_t unifying_resend_keyboard(unifying_ctx_t *ctx, const rf24_kbd_report_t *rep) {
    return unifying_kbd_tx(ctx, rep, true);
}

static rf24_err_t unifying_tx_ready(const unifying_ctx_t *ctx) {
    if (ctx == NULL || !rf24_hal_valid(ctx->hal)) {
        return RF24_ERR_INVALID_ARG;
    }
    if (!protocol_gate_open(ctx)) {
        return RF24_ERR_UNCONFIRMED;
    }
    if (!pair_state_allows_tx(ctx->pair_state)) {
        return RF24_ERR_INVALID_STATE;
    }
    if (!ctx->paired || !ctx->has_key || is_all_zero(ctx->link_key, RF24_KEY_LEN)) {
        return RF24_ERR_NOT_PAIRED;
    }
    if (!ctx->bonded_addr_active) {
        return RF24_ERR_INVALID_STATE;
    }
    return RF24_OK;
}

rf24_err_t unifying_send_keepalive(unifying_ctx_t *ctx, uint16_t timeout_ms) {
    uint8_t frame[UNIFYING_KEEPALIVE_LEN];
    rf24_err_t err = unifying_tx_ready(ctx);

    if (err != RF24_OK) {
        return err;
    }
    err = unifying_build_keepalive_poll(0x00U, timeout_ms, frame);
    if (err != RF24_OK) {
        return err;
    }
    err = esb_link_send(&ctx->link, frame, UNIFYING_KEEPALIVE_LEN);
    if (err != RF24_OK) {
        return err;
    }
    return handle_last_ack(ctx);
}

rf24_err_t unifying_set_keepalive(unifying_ctx_t *ctx, uint16_t timeout_ms) {
    uint8_t frame[UNIFYING_SET_KEEPALIVE_LEN];
    rf24_err_t err = unifying_tx_ready(ctx);

    if (err != RF24_OK) {
        return err;
    }
    err = unifying_build_set_keepalive(0x00U, timeout_ms, frame);
    if (err != RF24_OK) {
        return err;
    }
    err = esb_link_send(&ctx->link, frame, UNIFYING_SET_KEEPALIVE_LEN);
    if (err != RF24_OK) {
        return err;
    }
    return handle_last_ack(ctx);
}

rf24_err_t unifying_send_media(unifying_ctx_t *ctx, uint16_t usage1, uint16_t usage2) {
    uint8_t frame[UNIFYING_MEDIA_LEN];
    rf24_err_t err;

    if (ctx == NULL || !rf24_hal_valid(ctx->hal)) {
        return RF24_ERR_INVALID_ARG;
    }
    if (!protocol_gate_open(ctx)) {
        return RF24_ERR_UNCONFIRMED;
    }
    if (!pair_state_allows_tx(ctx->pair_state)) {
        return RF24_ERR_INVALID_STATE;
    }
    if (!ctx->paired || !ctx->has_key || is_all_zero(ctx->link_key, RF24_KEY_LEN)) {
        return RF24_ERR_NOT_PAIRED;
    }
    if (!ctx->bonded_addr_active) {
        return RF24_ERR_INVALID_STATE;
    }
    err = unifying_build_media(usage1, usage2, frame);
    if (err != RF24_OK) {
        return err;
    }
    err = esb_link_send(&ctx->link, frame, UNIFYING_MEDIA_LEN);
    if (err != RF24_OK) {
        return err;
    }
    return handle_last_ack(ctx);
}

rf24_err_t unifying_wipe_bond(unifying_ctx_t *ctx) {
    rf24_nv_state_t nv;
    rf24_err_t err;
    rf24_err_t wipe_err = RF24_OK;

    if (ctx == NULL || !rf24_hal_valid(ctx->hal)) {
        return RF24_ERR_INVALID_ARG;
    }
    if (!pair_state_allows_tx(ctx->pair_state)) {
        clear_transient_pairing(ctx);
        ctx->pair_state = UNIFY_PAIR_IDLE;
    }
    ctx->paired = false;
    ctx->has_key = false;
    ctx->bonded_addr_active = false;
    ctx->pair_state = UNIFY_PAIR_IDLE;
    ctx->next_counter = 0UL;
    ctx->counter_checkpoint = 0UL;
    ctx->last_led_ack_len = 0U;
    rf24_secure_zero(ctx->last_led_ack, sizeof(ctx->last_led_ack));
    rf24_secure_zero(ctx->rf_addr, sizeof(ctx->rf_addr));
    rf24_secure_zero(ctx->link_key, sizeof(ctx->link_key));
    rf24_secure_zero(ctx->rx_wpid, sizeof(ctx->rx_wpid));
    clear_transient_pairing(ctx);

    if (ctx->hal->store_wipe != NULL) {
        wipe_err = ctx->hal->store_wipe(ctx->hal->ctx);
        if (wipe_err != RF24_OK) {
            rf24_hal_log(ctx->hal, RF24_LOG_KEY_WIPED, (int32_t)wipe_err);
            return RF24_ERR_STORAGE;
        }
    }

    fill_nv_values(ctx->rf_addr,
                   ctx->link_key,
                   ctx->pair_cfg.dev_wpid,
                   ctx->rx_wpid,
                   false,
                   ctx->mode_rf24,
                   0UL,
                   &nv);
    err = ctx->hal->store_save(ctx->hal->ctx, &nv);
    rf24_secure_zero(&nv, sizeof(nv));
    rf24_hal_log(ctx->hal, RF24_LOG_KEY_WIPED, (int32_t)err);
    return err == RF24_OK ? RF24_OK : RF24_ERR_STORAGE;
}

void unifying_get_pair_addr(uint8_t out[RF24_ADDR_LEN]) {
    if (out != NULL) {
        memcpy(out, s_unifying_pair_addr, RF24_ADDR_LEN);
    }
}

const uint8_t *unifying_pair_channel_table(uint8_t *out_count) {
    if (out_count != NULL) {
        *out_count = UNIFYING_PAIR_CHANNEL_COUNT;
    }
    return s_unifying_pair_channels;
}

const uint8_t *unifying_channel_table(uint8_t *out_count) {
    if (out_count != NULL) {
        *out_count = UNIFYING_DATA_CHANNEL_COUNT;
    }
    return s_unifying_data_channels;
}
