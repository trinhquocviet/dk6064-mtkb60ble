#include "esb_link.h"

#include <string.h>

rf24_err_t esb_link_init(esb_link_t *link,
                         const rf24_hal_t *hal,
                         const uint8_t *channels,
                         uint8_t channel_count,
                         uint8_t initial_idx,
                         uint8_t max_hops) {
    if (link == NULL || !rf24_hal_valid(hal) || channels == NULL || channel_count == 0U) {
        return RF24_ERR_INVALID_ARG;
    }
    if (initial_idx >= channel_count) {
        return RF24_ERR_INVALID_ARG;
    }
    memset(link, 0, sizeof(*link));
    link->hal = hal;
    link->channels = channels;
    link->channel_count = channel_count;
    link->cur_ch_idx = initial_idx;
    link->max_hops = max_hops;
    link->channel_dirty = true;
    return RF24_OK;
}

rf24_err_t esb_link_set_channels(esb_link_t *link,
                                 const uint8_t *channels,
                                 uint8_t channel_count,
                                 uint8_t initial_idx,
                                 uint8_t max_hops) {
    if (link == NULL || !rf24_hal_valid(link->hal) ||
        channels == NULL || channel_count == 0U || initial_idx >= channel_count) {
        return RF24_ERR_INVALID_ARG;
    }
    link->channels = channels;
    link->channel_count = channel_count;
    link->cur_ch_idx = initial_idx;
    link->max_hops = max_hops;
    link->channel_dirty = true;
    return link->hal->set_channel(link->hal->ctx, channels[initial_idx]);
}

rf24_err_t esb_link_configure(esb_link_t *link,
                              const rf24_radio_cfg_t *cfg,
                              const uint8_t addr[RF24_ADDR_LEN]) {
    rf24_err_t err;

    if (link == NULL || !rf24_hal_valid(link->hal) || cfg == NULL || addr == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    err = link->hal->set_radio_cfg(link->hal->ctx, cfg);
    if (err != RF24_OK) {
        return err;
    }
    err = link->hal->set_tx_addr(link->hal->ctx, addr);
    if (err != RF24_OK) {
        return err;
    }
    err = link->hal->set_channel(link->hal->ctx, link->channels[link->cur_ch_idx]);
    if (err == RF24_OK) {
        link->channel_dirty = false;
    }
    return err;
}

rf24_err_t esb_link_set_addr(esb_link_t *link, const uint8_t addr[RF24_ADDR_LEN]) {
    if (link == NULL || !rf24_hal_valid(link->hal) || addr == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    return link->hal->set_tx_addr(link->hal->ctx, addr);
}

rf24_err_t esb_link_hop_next(esb_link_t *link) {
    rf24_err_t err;
    uint8_t next_idx;
    uint8_t ch;

    if (link == NULL || !rf24_hal_valid(link->hal) || link->channel_count == 0U) {
        return RF24_ERR_INVALID_ARG;
    }
    next_idx = (uint8_t)((link->cur_ch_idx + 1U) % link->channel_count);
    link->cur_ch_idx = next_idx;
    ch = link->channels[next_idx];
    err = link->hal->set_channel(link->hal->ctx, ch);
    if (err != RF24_OK) {
        link->channel_dirty = true;
        return err;
    }
    link->channel_dirty = false;
    link->hops++;
    rf24_hal_log(link->hal, RF24_LOG_CH_HOP, (int32_t)ch);
    return RF24_OK;
}

static rf24_err_t esb_link_run_pass(esb_link_t *link,
                                    const uint8_t *payload,
                                    uint8_t len,
                                    bool keep_pid) {
    uint8_t attempt;
    uint8_t total_attempts;
    uint32_t start_ms;
    rf24_err_t err;

    if (link == NULL || !rf24_hal_valid(link->hal) || payload == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    if (len == 0U || len > RF24_ESB_MAX_PAYLOAD || link->channel_count == 0U) {
        return RF24_ERR_INVALID_ARG;
    }

    if (!keep_pid) {
        link->pid = (uint8_t)((link->pid + 1U) & 0x03U);
    }

    link->last_ack_len = 0U;
    if (link->channel_dirty) {
        err = link->hal->set_channel(link->hal->ctx, link->channels[link->cur_ch_idx]);
        if (err != RF24_OK) {
            link->tx_fail++;
            rf24_hal_log(link->hal, RF24_LOG_TX_FAIL, (int32_t)err);
            return err;
        }
        link->channel_dirty = false;
    }

    total_attempts = (uint8_t)(link->max_hops + 1U);
    if (total_attempts == 0U) {
        total_attempts = 1U;
    }

    start_ms = link->hal->now_ms(link->hal->ctx);
    err = RF24_ERR_TX_NO_ACK;
    for (attempt = 0U; attempt < total_attempts; attempt++) {
        uint8_t ack_len = 0U;
        uint8_t ack_buf[RF24_ESB_MAX_PAYLOAD];

        memset(ack_buf, 0, sizeof(ack_buf));
        err = link->hal->tx_packet(link->hal->ctx,
                                   payload,
                                   len,
                                   link->pid,
                                   (link->fast_hop && attempt > 0U) ? 1U : 0U,
                                   ack_buf,
                                   RF24_ESB_MAX_PAYLOAD,
                                   &ack_len);
        if (err == RF24_ERR_MALFORMED) {
            err = RF24_OK;
            ack_len = 0U;
        }
        if (err == RF24_OK) {
            if (ack_len > RF24_ESB_MAX_PAYLOAD) {
                ack_len = 0U;
            }
            if (ack_len > 0U) {
                memcpy(link->last_ack, ack_buf, ack_len);
                link->last_ack_len = ack_len;
                link->ack_payloads++;
            }
            link->tx_ok++;
            rf24_hal_log(link->hal, RF24_LOG_TX_OK, (int32_t)ack_len);
            return RF24_OK;
        }
        if (err != RF24_ERR_TX_NO_ACK) {
            link->tx_fail++;
            rf24_hal_log(link->hal, RF24_LOG_TX_FAIL, (int32_t)err);
            return err;
        }
        if ((uint8_t)(attempt + 1U) < total_attempts) {
            rf24_err_t hop_err = esb_link_hop_next(link);
            if (hop_err != RF24_OK) {
                link->tx_fail++;
                rf24_hal_log(link->hal, RF24_LOG_TX_FAIL, (int32_t)hop_err);
                return hop_err;
            }
            if ((uint32_t)(link->hal->now_ms(link->hal->ctx) - start_ms) >= ESB_PASS_BUDGET_MS) {
                break;
            }
        }
    }

    link->tx_fail++;
    rf24_hal_log(link->hal, RF24_LOG_TX_FAIL, (int32_t)err);
    return err;
}

static rf24_err_t esb_link_send_ex(esb_link_t *link,
                                   const uint8_t *payload,
                                   uint8_t len,
                                   bool keep_pid) {
    rf24_err_t err = esb_link_run_pass(link, payload, len, keep_pid);

    if (link != NULL && link->hal != NULL && link->hal->tx_idle != NULL) {
        link->hal->tx_idle(link->hal->ctx);
    }
    return err;
}

rf24_err_t esb_link_send(esb_link_t *link, const uint8_t *payload, uint8_t len) {
    return esb_link_send_ex(link, payload, len, false);
}

rf24_err_t esb_link_resend(esb_link_t *link, const uint8_t *payload, uint8_t len) {
    return esb_link_send_ex(link, payload, len, true);
}

uint8_t esb_link_current_channel(const esb_link_t *link) {
    if (link == NULL || link->channels == NULL || link->channel_count == 0U) {
        return 0U;
    }
    return link->channels[link->cur_ch_idx];
}
