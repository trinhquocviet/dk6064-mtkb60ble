#ifndef RF24_HAL_H
#define RF24_HAL_H

#include "rf24_types.h"

typedef struct {
    void *ctx;
    rf24_err_t (*set_channel)(void *ctx, uint8_t ch);
    rf24_err_t (*set_tx_addr)(void *ctx, const uint8_t addr[RF24_ADDR_LEN]);
    rf24_err_t (*set_radio_cfg)(void *ctx, const rf24_radio_cfg_t *cfg);
    rf24_err_t (*tx_packet)(void *ctx,
                            const uint8_t *tx,
                            uint8_t tx_len,
                            uint8_t pid,
                            uint8_t max_tries,
                            uint8_t *ack_rx,
                            uint8_t ack_max,
                            uint8_t *ack_len);
    void (*tx_idle)(void *ctx);
    rf24_err_t (*aes128_ecb_encrypt)(void *ctx,
                                     const uint8_t key[RF24_KEY_LEN],
                                     const uint8_t in[RF24_KEY_LEN],
                                     uint8_t out[RF24_KEY_LEN]);
    rf24_err_t (*random_bytes)(void *ctx, uint8_t *out, size_t len);
    uint32_t (*now_ms)(void *ctx);
    rf24_err_t (*store_load)(void *ctx, rf24_nv_state_t *out);
    rf24_err_t (*store_save)(void *ctx, const rf24_nv_state_t *in);
    rf24_err_t (*store_wipe)(void *ctx);
    rf24_err_t (*store_prepare)(void *ctx);
    void (*log_event)(void *ctx, rf24_log_event_t ev, int32_t code);
} rf24_hal_t;

bool rf24_hal_valid(const rf24_hal_t *hal);
void rf24_hal_log(const rf24_hal_t *hal, rf24_log_event_t ev, int32_t code);

#endif
