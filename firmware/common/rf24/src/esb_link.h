#ifndef ESB_LINK_H
#define ESB_LINK_H

#include "rf24_hal.h"

#define ESB_PASS_BUDGET_MS 24UL

typedef struct {
    const rf24_hal_t *hal;
    const uint8_t *channels;
    uint8_t channel_count;
    uint8_t cur_ch_idx;
    uint8_t max_hops;
    uint8_t pid;
    bool fast_hop;
    bool channel_dirty;
    uint8_t last_ack[RF24_ESB_MAX_PAYLOAD];
    uint8_t last_ack_len;
    uint32_t tx_ok;
    uint32_t tx_fail;
    uint32_t hops;
    uint32_t ack_payloads;
} esb_link_t;

rf24_err_t esb_link_init(esb_link_t *link,
                         const rf24_hal_t *hal,
                         const uint8_t *channels,
                         uint8_t channel_count,
                         uint8_t initial_idx,
                         uint8_t max_hops);

rf24_err_t esb_link_set_channels(esb_link_t *link,
                                 const uint8_t *channels,
                                 uint8_t channel_count,
                                 uint8_t initial_idx,
                                 uint8_t max_hops);

rf24_err_t esb_link_configure(esb_link_t *link,
                              const rf24_radio_cfg_t *cfg,
                              const uint8_t addr[RF24_ADDR_LEN]);

rf24_err_t esb_link_set_addr(esb_link_t *link, const uint8_t addr[RF24_ADDR_LEN]);
rf24_err_t esb_link_hop_next(esb_link_t *link);
rf24_err_t esb_link_send(esb_link_t *link, const uint8_t *payload, uint8_t len);
rf24_err_t esb_link_resend(esb_link_t *link, const uint8_t *payload, uint8_t len);
uint8_t esb_link_current_channel(const esb_link_t *link);

#endif
