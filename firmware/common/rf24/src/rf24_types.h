#ifndef RF24_TYPES_H
#define RF24_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RF24_ADDR_LEN 5U
#define RF24_KEY_LEN 16U
#define RF24_KBD_PAYLOAD_LEN 8U
#define RF24_ESB_MAX_PAYLOAD 32U
#define RF24_NV_MAGIC 0x52463234UL
#define RF24_NV_VERSION 2U

#ifndef RF24_RECEIVER_OLD
#define RF24_RECEIVER_OLD 0
#endif

typedef enum {
    RF24_RX_LOGITECH_UNIFYING = 0,
    RF24_RX_LEGACY = 1
} rf24_rx_type_t;

typedef enum {
    RF24_ERR_UNCONFIRMED = -15,
    RF24_ERR_RNG_FAIL,
    RF24_ERR_COUNTER_EXHAUSTED,
    RF24_ERR_STORAGE,
    RF24_ERR_CRYPTO_FAIL,
    RF24_ERR_RADIO_IO,
    RF24_ERR_TX_NO_ACK,
    RF24_ERR_MALFORMED,
    RF24_ERR_BAD_CHECKSUM,
    RF24_ERR_TIMEOUT,
    RF24_ERR_UNSUPPORTED,
    RF24_ERR_FORBIDDEN,
    RF24_ERR_NOT_PAIRED,
    RF24_ERR_INVALID_STATE,
    RF24_ERR_INVALID_ARG,
    RF24_OK = 0
} rf24_err_t;

typedef enum {
    RF24_LOG_INIT = 1,
    RF24_LOG_MODE_SET,
    RF24_LOG_PAIR_START,
    RF24_LOG_PAIR_STEP,
    RF24_LOG_PAIR_DONE,
    RF24_LOG_PAIR_FAIL,
    RF24_LOG_TX_OK,
    RF24_LOG_TX_FAIL,
    RF24_LOG_CH_HOP,
    RF24_LOG_CTR_SAVE,
    RF24_LOG_KEY_WIPED
} rf24_log_event_t;

typedef enum {
    RF24_BITRATE_1MBPS = 0,
    RF24_BITRATE_2MBPS = 1
} rf24_bitrate_t;

typedef enum {
    RF24_CRC_OFF = 0,
    RF24_CRC_8BIT = 1,
    RF24_CRC_16BIT = 2
} rf24_crc_mode_t;

typedef enum {
    RF24_PROTO_FIXED = 0,
    RF24_PROTO_DYNAMIC = 1
} rf24_proto_mode_t;

typedef struct {
    rf24_bitrate_t bitrate;
    rf24_crc_mode_t crc_mode;
    rf24_proto_mode_t proto_mode;
    uint8_t payload_len;
    uint16_t ard_us;
    uint8_t arc;
} rf24_radio_cfg_t;

typedef struct {
    uint8_t mods;
    uint8_t reserved;
    uint8_t keys[6];
} rf24_kbd_report_t;

_Static_assert(sizeof(rf24_kbd_report_t) == RF24_KBD_PAYLOAD_LEN, "kbd_report_size");

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint8_t rx_type;
    uint8_t paired;
    uint8_t rf_addr[RF24_ADDR_LEN];
    uint8_t link_key[RF24_KEY_LEN];
    uint8_t dev_wpid[2];
    uint8_t rx_wpid[2];
    uint8_t mode_rf24;
    uint8_t reserved[2];
    uint32_t counter_checkpoint;
    uint32_t crc32;
} rf24_nv_state_t;

_Static_assert(sizeof(rf24_nv_state_t) == 44U, "nv_state_44B");
_Static_assert(offsetof(rf24_nv_state_t, crc32) == 40U, "nv_state_crc32_off");

const char *rf24_err_str(rf24_err_t err);
void rf24_secure_zero(void *ptr, size_t len);
uint32_t rf24_crc32(const void *data, size_t len);

#endif
