#include "legacy.h"

#include <string.h>

static const uint8_t s_legacy_addr[RF24_ADDR_LEN] = {
    0xC2U, 0xC2U, 0xC2U, 0xC2U, 0xC3U
};

static const uint8_t s_legacy_channels[LEGACY_CHANNEL_COUNT] = {
    20U, 21U, 23U, 24U, 26U
};

static const rf24_radio_cfg_t s_legacy_radio_cfg = {
    .bitrate = RF24_BITRATE_1MBPS,
    .crc_mode = RF24_CRC_8BIT,
    .proto_mode = RF24_PROTO_FIXED,
    .payload_len = RF24_KBD_PAYLOAD_LEN,
    .ard_us = LEGACY_ARD_US,
    .arc = LEGACY_ARC
};

rf24_err_t legacy_build_kbd_payload(const rf24_kbd_report_t *rep,
                                    uint8_t out[RF24_KBD_PAYLOAD_LEN]) {
    if (rep == NULL || out == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    out[0] = rep->mods;
    out[1] = 0U;
    memcpy(&out[2], rep->keys, 6U);
    return RF24_OK;
}

rf24_err_t legacy_init(legacy_ctx_t *ctx, const rf24_hal_t *hal) {
    rf24_err_t err;

    if (ctx == NULL || !rf24_hal_valid(hal)) {
        return RF24_ERR_INVALID_ARG;
    }
    memset(ctx, 0, sizeof(*ctx));
    err = esb_link_init(&ctx->link,
                        hal,
                        s_legacy_channels,
                        LEGACY_CHANNEL_COUNT,
                        LEGACY_INIT_CHANNEL_IDX,
                        LEGACY_CHANNEL_COUNT);
    if (err != RF24_OK) {
        return err;
    }
    err = esb_link_configure(&ctx->link, &s_legacy_radio_cfg, s_legacy_addr);
    if (err != RF24_OK) {
        return err;
    }
    ctx->configured = true;
    return RF24_OK;
}

static rf24_err_t legacy_tx_keyboard(legacy_ctx_t *ctx,
                                     const rf24_kbd_report_t *rep,
                                     bool is_resend) {
    uint8_t payload[RF24_KBD_PAYLOAD_LEN];
    rf24_err_t err;

    if (ctx == NULL || rep == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    if (!ctx->configured) {
        return RF24_ERR_INVALID_STATE;
    }
    err = legacy_build_kbd_payload(rep, payload);
    if (err != RF24_OK) {
        return err;
    }
    err = is_resend ? esb_link_resend(&ctx->link, payload, RF24_KBD_PAYLOAD_LEN)
                    : esb_link_send(&ctx->link, payload, RF24_KBD_PAYLOAD_LEN);
    if (err == RF24_OK && ctx->link.last_ack_len > 0U) {
        ctx->last_ack_len = ctx->link.last_ack_len;
        memcpy(ctx->last_ack, ctx->link.last_ack, ctx->last_ack_len);
    } else {
        ctx->last_ack_len = 0U;
    }
    return err;
}

rf24_err_t legacy_send_keyboard(legacy_ctx_t *ctx, const rf24_kbd_report_t *rep) {
    return legacy_tx_keyboard(ctx, rep, false);
}

rf24_err_t legacy_resend_keyboard(legacy_ctx_t *ctx, const rf24_kbd_report_t *rep) {
    return legacy_tx_keyboard(ctx, rep, true);
}

rf24_err_t legacy_send_media(legacy_ctx_t *ctx, uint16_t usage) {
    (void)ctx;
    (void)usage;
    return RF24_ERR_UNSUPPORTED;
}

uint8_t legacy_last_ack(const legacy_ctx_t *ctx, uint8_t *out, uint8_t max_len) {
    uint8_t copy_len;

    if (ctx == NULL || ctx->last_ack_len == 0U) {
        return 0U;
    }
    if (out != NULL && max_len > 0U) {
        copy_len = ctx->last_ack_len < max_len ? ctx->last_ack_len : max_len;
        memcpy(out, ctx->last_ack, copy_len);
    }
    return ctx->last_ack_len;
}
