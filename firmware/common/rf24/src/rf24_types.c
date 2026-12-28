#include "rf24_hal.h"

const char *rf24_err_str(rf24_err_t err) {
    switch (err) {
    case RF24_OK:
        return "RF24_OK";
    case RF24_ERR_INVALID_ARG:
        return "RF24_ERR_INVALID_ARG";
    case RF24_ERR_INVALID_STATE:
        return "RF24_ERR_INVALID_STATE";
    case RF24_ERR_NOT_PAIRED:
        return "RF24_ERR_NOT_PAIRED";
    case RF24_ERR_FORBIDDEN:
        return "RF24_ERR_FORBIDDEN";
    case RF24_ERR_UNSUPPORTED:
        return "RF24_ERR_UNSUPPORTED";
    case RF24_ERR_TIMEOUT:
        return "RF24_ERR_TIMEOUT";
    case RF24_ERR_BAD_CHECKSUM:
        return "RF24_ERR_BAD_CHECKSUM";
    case RF24_ERR_MALFORMED:
        return "RF24_ERR_MALFORMED";
    case RF24_ERR_TX_NO_ACK:
        return "RF24_ERR_TX_NO_ACK";
    case RF24_ERR_RADIO_IO:
        return "RF24_ERR_RADIO_IO";
    case RF24_ERR_CRYPTO_FAIL:
        return "RF24_ERR_CRYPTO_FAIL";
    case RF24_ERR_STORAGE:
        return "RF24_ERR_STORAGE";
    case RF24_ERR_COUNTER_EXHAUSTED:
        return "RF24_ERR_COUNTER_EXHAUSTED";
    case RF24_ERR_RNG_FAIL:
        return "RF24_ERR_RNG_FAIL";
    case RF24_ERR_UNCONFIRMED:
        return "RF24_ERR_UNCONFIRMED";
    default:
        return "RF24_ERR_UNKNOWN";
    }
}

void rf24_secure_zero(void *ptr, size_t len) {
    volatile uint8_t *p = (volatile uint8_t *)ptr;
    size_t i;

    if (p == NULL) {
        return;
    }
    for (i = 0U; i < len; i++) {
        p[i] = 0U;
    }
}

uint32_t rf24_crc32(const void *data, size_t len) {
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFUL;
    size_t i;

    if (bytes == NULL) {
        return 0UL;
    }
    for (i = 0U; i < len; i++) {
        uint8_t bit;
        crc ^= (uint32_t)bytes[i];
        for (bit = 0U; bit < 8U; bit++) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1UL));
            crc = (crc >> 1U) ^ (0xEDB88320UL & mask);
        }
    }
    return ~crc;
}

bool rf24_hal_valid(const rf24_hal_t *hal) {
    if (hal == NULL) {
        return false;
    }
#if !RF24_RECEIVER_OLD
    if (hal->aes128_ecb_encrypt == NULL || hal->random_bytes == NULL) {
        return false;
    }
#endif
    return hal->set_channel != NULL &&
           hal->set_tx_addr != NULL &&
           hal->set_radio_cfg != NULL &&
           hal->tx_packet != NULL &&
           hal->now_ms != NULL &&
           hal->store_load != NULL &&
           hal->store_save != NULL;
}

void rf24_hal_log(const rf24_hal_t *hal, rf24_log_event_t ev, int32_t code) {
    if (hal != NULL && hal->log_event != NULL) {
        hal->log_event(hal->ctx, ev, code);
    }
}
