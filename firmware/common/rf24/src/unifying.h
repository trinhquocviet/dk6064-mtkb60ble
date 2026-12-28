#ifndef UNIFYING_H
#define UNIFYING_H

#include "esb_link.h"

#ifndef RF24_UNIFYING_PROTOCOL_CONFIRMED
#define RF24_UNIFYING_PROTOCOL_CONFIRMED 0
#endif

#define UNIFYING_PAIR_CHANNEL_COUNT 11U
#define UNIFYING_DATA_CHANNEL_COUNT 24U
#define UNIFYING_MAX_FRAME_LEN 22U
#define UNIFYING_KEEPALIVE_LEN 5U
#define UNIFYING_POLL_LEN 5U
#define UNIFYING_SET_KEEPALIVE_LEN 10U
#define UNIFYING_FINAL_LEN 10U
#define UNIFYING_PAIR_RSP3_LEN 10U
#define UNIFYING_HIDPP_LEN 10U
#define UNIFYING_MEDIA_LEN 10U
#define UNIFYING_RECONNECT_STEP2_LEN 10U
#define UNIFYING_PAIR_LEN 22U
#define UNIFYING_ENC_KBD_LEN 22U
#define UNIFYING_PLAIN_KBD_LEN 10U
#define UNIFYING_RECONNECT_STEP1_LEN 22U
#define UNIFYING_RECONNECT_STEP3_LEN 22U
#define UNIFYING_MAX_NAME_LEN 16U
#define UNIFYING_MAX_POLLS_PER_STEP 16U
#define UNIFYING_PAIR_MAX_NO_ACK 10U
#define UNIFYING_PAIR_TIMEOUT_MS 30000UL
#define UNIFYING_STEP_TIMEOUT_MS 2000UL
#define UNIFYING_COUNTER_STRIDE 64UL
#define UNIFYING_KEEPALIVE_ACTIVE_MS 20U
#define UNIFYING_KEEPALIVE_CONNECT_MS 100U
#define UNIFYING_KEEPALIVE_IDLE30_MS 250U
#define UNIFYING_KEEPALIVE_IDLE60_MS 1100U
#define UNIFYING_CONSUMER_USAGE_MAX 0x03FFU

#define UNIFYING_FRAME_LED_ACK 0x0EU
#define UNIFYING_FRAME_PAIR_FINAL 0x0FU
#define UNIFYING_FRAME_HIDPP_REQ 0x10U
#define UNIFYING_FRAME_PAIR_RSP 0x1FU
#define UNIFYING_FRAME_KEEPALIVE 0x40U
#define UNIFYING_FRAME_SET_KEEPALIVE 0x4FU
#define UNIFYING_FRAME_HIDPP_RSP 0x50U
#define UNIFYING_FRAME_RECONNECT 0x51U
#define UNIFYING_FRAME_PAIR_REQ 0x5FU
#define UNIFYING_FRAME_PLAIN_KBD 0xC1U
#define UNIFYING_FRAME_MOUSE 0xC2U
#define UNIFYING_FRAME_MEDIA 0xC3U
#define UNIFYING_FRAME_ENC_KBD 0xD3U

typedef enum {
    UNIFY_PAIR_IDLE = 0,
    UNIFY_PAIR_STEP1_REQ = 1,
    UNIFY_PAIR_STEP1_POLL = 2,
    UNIFY_PAIR_STEP2_REQ = 3,
    UNIFY_PAIR_STEP2_POLL = 4,
    UNIFY_PAIR_STEP3_REQ = 5,
    UNIFY_PAIR_STEP3_POLL = 6,
    UNIFY_PAIR_FINAL = 7,
    UNIFY_PAIR_DONE = 8,
    UNIFY_PAIR_FAILED = 9
} unifying_pair_state_t;

typedef struct {
    uint8_t dev_wpid[2];
    uint8_t dev_serial[4];
    uint8_t dev_name[UNIFYING_MAX_NAME_LEN];
    uint8_t dev_name_len;
    uint8_t req1_addr[RF24_ADDR_LEN];
    bool has_req1_addr;
    uint8_t caps;
    uint8_t nonzero_tag;
    uint8_t report_types[4];
    uint8_t usability;
    uint8_t step_markers[3];
    uint8_t fw_ver[4];
    uint8_t battery_pct;
    bool key_addr_from_req1;
    bool final_use_0x4f;
    bool protocol_confirmed;
} unifying_pair_cfg_t;

typedef struct {
    uint8_t frame_type;
    uint8_t dev_idx;
    uint8_t len;
    uint8_t pair_step;
    uint8_t sub_cmd;
    uint8_t rf_addr[RF24_ADDR_LEN];
    uint8_t rx_wpid[2];
    uint8_t rx_nonce[4];
    uint8_t rsp3_const[2];
    uint8_t rsp2_check[4];
    uint32_t counter;
    uint8_t ciphertext[RF24_KBD_PAYLOAD_LEN];
    uint16_t keepalive_ms;
    uint16_t media_usage1;
    uint16_t media_usage2;
} unifying_parsed_frame_t;

typedef struct {
    esb_link_t link;
    const rf24_hal_t *hal;
    unifying_pair_cfg_t pair_cfg;
    unifying_pair_state_t pair_state;
    uint32_t pair_start_ms;
    uint32_t step_start_ms;
    uint8_t poll_count;
    uint8_t pair_no_ack_count;
    bool paired;
    bool has_key;
    bool bonded_addr_active;
    bool pending_bond_saved;
    bool mode_rf24;
    uint8_t rf_addr[RF24_ADDR_LEN];
    uint8_t link_key[RF24_KEY_LEN];
    uint8_t rx_wpid[2];
    uint8_t pending_req1_addr[RF24_ADDR_LEN];
    uint8_t pending_dev_nonce[4];
    uint8_t pending_addr[RF24_ADDR_LEN];
    uint8_t pending_rx_wpid[2];
    uint8_t pending_rx_nonce[4];
    uint8_t pending_rsp2_check[4];
    uint8_t pending_key[RF24_KEY_LEN];
    uint32_t next_counter;
    uint32_t counter_checkpoint;
    uint8_t last_led_ack[RF24_ESB_MAX_PAYLOAD];
    uint8_t last_led_ack_len;
    bool led_valid;
    bool led_caps;
    uint8_t pending_kbd_frame[UNIFYING_ENC_KBD_LEN];
    rf24_kbd_report_t pending_kbd_rep;
    bool pending_kbd_valid;
} unifying_ctx_t;

uint8_t unifying_checksum(const uint8_t *buf, size_t len);
bool unifying_verify_checksum(const uint8_t *buf, size_t len);

rf24_err_t unifying_build_keepalive_poll(uint8_t dev_idx,
                                         uint16_t timeout_ms,
                                         uint8_t out[UNIFYING_KEEPALIVE_LEN]);

rf24_err_t unifying_build_set_keepalive(uint8_t dev_idx,
                                        uint16_t timeout_ms,
                                        uint8_t out[UNIFYING_SET_KEEPALIVE_LEN]);

rf24_err_t unifying_build_pair_poll(uint8_t marker,
                                    uint8_t step,
                                    uint8_t param_x,
                                    uint8_t out[UNIFYING_POLL_LEN]);

rf24_err_t unifying_build_pair_req(uint8_t step,
                                   uint8_t marker,
                                   const unifying_pair_cfg_t *cfg,
                                   const uint8_t req1_addr[RF24_ADDR_LEN],
                                   const uint8_t dev_nonce[4],
                                   uint8_t out[UNIFYING_PAIR_LEN]);

rf24_err_t unifying_build_final(bool use_0x4f, uint8_t out[UNIFYING_FINAL_LEN]);

rf24_err_t unifying_build_reconnect_step(uint8_t step,
                                         uint8_t idx,
                                         uint16_t keepalive_ms,
                                         uint8_t *out,
                                         size_t out_cap,
                                         size_t *out_len);

rf24_err_t unifying_build_media(uint16_t usage1,
                                uint16_t usage2,
                                uint8_t out[UNIFYING_MEDIA_LEN]);

rf24_err_t unifying_build_frame(uint8_t frame_type,
                                const uint8_t *body,
                                size_t body_len,
                                uint8_t *out,
                                size_t out_cap,
                                size_t *out_len);

rf24_err_t unifying_parse_frame(const uint8_t *buf,
                                size_t len,
                                unifying_parsed_frame_t *out);

rf24_err_t unifying_derive_key(const uint8_t req1_addr[RF24_ADDR_LEN],
                               const uint8_t rsp1_addr[RF24_ADDR_LEN],
                               bool addr_from_req1,
                               const uint8_t dev_wpid[2],
                               const uint8_t rx_wpid[2],
                               const uint8_t dev_nonce[4],
                               const uint8_t rx_nonce[4],
                               uint8_t out_key[RF24_KEY_LEN]);

rf24_err_t unifying_build_enc_kbd(const rf24_hal_t *hal,
                                  const uint8_t link_key[RF24_KEY_LEN],
                                  uint32_t counter,
                                  const rf24_kbd_report_t *rep,
                                  uint8_t out[UNIFYING_ENC_KBD_LEN]);

rf24_err_t unifying_decrypt_enc_kbd(const rf24_hal_t *hal,
                                    const uint8_t link_key[RF24_KEY_LEN],
                                    const uint8_t frame[UNIFYING_ENC_KBD_LEN],
                                    rf24_kbd_report_t *out_rep,
                                    uint32_t *out_counter);

rf24_err_t unifying_process_ack(unifying_ctx_t *ctx,
                                const uint8_t *ack,
                                uint8_t ack_len,
                                uint8_t reply_out[UNIFYING_HIDPP_LEN],
                                uint8_t *reply_len);

void unifying_restore_bond_state(unifying_ctx_t *ctx,
                                 const rf24_hal_t *hal,
                                 const unifying_pair_cfg_t *pair_cfg,
                                 const rf24_nv_state_t *nv);

rf24_err_t unifying_init(unifying_ctx_t *ctx,
                         const rf24_hal_t *hal,
                         const unifying_pair_cfg_t *pair_cfg,
                         const rf24_nv_state_t *nv);

rf24_err_t unifying_start_pairing(unifying_ctx_t *ctx);
rf24_err_t unifying_cancel_pairing(unifying_ctx_t *ctx);
rf24_err_t unifying_poll(unifying_ctx_t *ctx);
rf24_err_t unifying_reconnect(unifying_ctx_t *ctx, uint16_t keepalive_ms);
rf24_err_t unifying_send_keyboard(unifying_ctx_t *ctx, const rf24_kbd_report_t *rep);
rf24_err_t unifying_resend_keyboard(unifying_ctx_t *ctx, const rf24_kbd_report_t *rep);
void unifying_clear_pending_kbd(unifying_ctx_t *ctx);
rf24_err_t unifying_send_keepalive(unifying_ctx_t *ctx, uint16_t timeout_ms);
rf24_err_t unifying_set_keepalive(unifying_ctx_t *ctx, uint16_t timeout_ms);
rf24_err_t unifying_send_media(unifying_ctx_t *ctx, uint16_t usage1, uint16_t usage2);
rf24_err_t unifying_wipe_bond(unifying_ctx_t *ctx);
void unifying_get_pair_addr(uint8_t out[RF24_ADDR_LEN]);
const uint8_t *unifying_pair_channel_table(uint8_t *out_count);
const uint8_t *unifying_channel_table(uint8_t *out_count);

#endif
