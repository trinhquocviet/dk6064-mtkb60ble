#ifndef LEGACY_H
#define LEGACY_H

#include "esb_link.h"

#define LEGACY_CHANNEL_COUNT 5U
#define LEGACY_INIT_CHANNEL_IDX 4U
#define LEGACY_ARD_US 500U
#define LEGACY_ARC 15U

typedef struct {
    esb_link_t link;
    bool configured;
    uint8_t last_ack[RF24_ESB_MAX_PAYLOAD];
    uint8_t last_ack_len;
} legacy_ctx_t;

rf24_err_t legacy_build_kbd_payload(const rf24_kbd_report_t *rep,
                                    uint8_t out[RF24_KBD_PAYLOAD_LEN]);

rf24_err_t legacy_init(legacy_ctx_t *ctx, const rf24_hal_t *hal);
rf24_err_t legacy_send_keyboard(legacy_ctx_t *ctx, const rf24_kbd_report_t *rep);
rf24_err_t legacy_resend_keyboard(legacy_ctx_t *ctx, const rf24_kbd_report_t *rep);
rf24_err_t legacy_send_media(legacy_ctx_t *ctx, uint16_t usage);
uint8_t legacy_last_ack(const legacy_ctx_t *ctx, uint8_t *out, uint8_t max_len);

#endif
