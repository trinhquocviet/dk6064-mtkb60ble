#ifndef RF24_CORE_H
#define RF24_CORE_H

#if RF24_RECEIVER_OLD
#include "legacy.h"
#else
#include "unifying.h"
#endif

typedef struct {
    rf24_hal_t hal;
    rf24_rx_type_t rx_type;
#if RF24_RECEIVER_OLD
    legacy_ctx_t legacy;
#else
    unifying_pair_cfg_t pair_cfg;
    unifying_ctx_t unifying;
#endif
    bool initialized;
    bool backend_ready;
    bool saved_mode_rf24;
} rf24_core_t;

#define RF24_RUNNER_QUEUE_CAP 16U
#define RF24_RUNNER_DROP_AFTER_MS 3000UL
#define RF24_RUNNER_RETRY_MS 15UL
#define RF24_RUNNER_KA_CONNECT_POLL_MS 100UL
#define RF24_RUNNER_KA_IDLE30_POLL_MS 250UL
#define RF24_RUNNER_KA_IDLE60_POLL_MS 1100UL
#define RF24_RUNNER_KA_CONNECT_RX_MS 110U
#define RF24_RUNNER_KA_IDLE30_RX_MS 278U
#define RF24_RUNNER_KA_IDLE60_RX_MS 1200U
#define RF24_RUNNER_IDLE30_AT_MS 30000UL
#define RF24_RUNNER_IDLE60_AT_MS 60000UL
#define RF24_RUNNER_RECONNECT_FAIL_THRESHOLD 3U
#define RF24_RUNNER_RECONNECT_BACKOFF_INIT_MS 200UL
#define RF24_RUNNER_RECONNECT_BACKOFF_MAX_MS 5000UL
#define RF24_RUNNER_RECONNECT_GIVEUP_MS 60000UL
#define RF24_RUNNER_RECONNECT_AFTER_LOSS_MS 2000UL
#define RF24_RUNNER_KA_AFTER_REPORT_MS 40UL
#define RF24_RUNNER_PREPARE_IDLE_MS 2000UL
#define RF24_GPREGRET_MAGIC_VAL 0xA4U
#define RF24_LED_PAIR_ON_MS 100UL
#define RF24_LED_PAIR_OFF_MS 200UL
#define RF24_LED_CONN_ON_MS 2000UL
#define RF24_LED_FAIL_ON_MS 400UL
#define RF24_LED_FAIL_OFF_MS 400UL
#define RF24_LED_UNPAIR_ON_MS 150UL
#define RF24_LED_UNPAIR_OFF_MS 250UL

typedef enum {
    RF24_LED_OFF = 0,
    RF24_LED_PAIRING,
    RF24_LED_CONNECTED,
    RF24_LED_PAIR_FAIL,
    RF24_LED_UNPAIRED
} rf24_led_pattern_t;

typedef struct {
    uint8_t kind;
    uint16_t media_usage;
    rf24_kbd_report_t kbd;
} rf24_queued_evt_t;

typedef struct {
    rf24_core_t *core;
    rf24_queued_evt_t queue[RF24_RUNNER_QUEUE_CAP];
    uint8_t q_head;
    uint8_t q_len;
    bool has_latest_kbd;
    bool kbd_pending_delivery;
    bool deferred_kbd;
    bool deferred_after_stop;
    bool stall_halted;
    bool link_halted;
    uint32_t latest_kbd_ms;
    rf24_kbd_report_t latest_kbd;
    bool has_latest_media;
    uint16_t latest_media;
    bool latest_is_media;
    bool media_down;
    bool media_lost;
    bool active;
    bool sleeping;
    bool stall_active;
    uint32_t stall_start_ms;
    uint32_t next_tx_ms;
    bool retry_armed;
    uint8_t consec_fail;
    uint32_t loss_start_ms;
    bool reconnect_pending;
    bool reconnect_paused;
    uint32_t reconnect_fail_start_ms;
    uint32_t reconnect_backoff_ms;
    uint32_t next_reconnect_ms;
    uint32_t last_activity_ms;
    uint32_t next_ka_ms;
    uint8_t ka_tier;
    bool was_pairing;
    bool show_connected;
    bool kbd_maybe_down;
    bool caps_sent;
    bool caps_last;
    rf24_led_pattern_t led_pattern;
    bool led_on;
    uint8_t led_phase;
    uint32_t led_deadline_ms;
    uint32_t tx_ok;
    uint32_t tx_retries;
    uint32_t queue_drops;
    uint32_t reconnect_attempts;
    uint32_t reconnect_ok;
    uint32_t ka_sent;
} rf24_runner_t;

#if RF24_RECEIVER_OLD
rf24_err_t rf24_core_init(rf24_core_t *core,
                          const rf24_hal_t *hal,
                          const void *unused_cfg);
#else
rf24_err_t rf24_core_init(rf24_core_t *core,
                          const rf24_hal_t *hal,
                          const unifying_pair_cfg_t *pair_cfg);
#endif

rf24_err_t rf24_core_set_saved_mode(rf24_core_t *core, bool mode_rf24);
bool rf24_core_saved_mode(const rf24_core_t *core);
rf24_rx_type_t rf24_core_get_rx_type(const rf24_core_t *core);

rf24_err_t rf24_core_start_pairing(rf24_core_t *core);
rf24_err_t rf24_core_cancel_pairing(rf24_core_t *core);
rf24_err_t rf24_core_poll(rf24_core_t *core);
rf24_err_t rf24_core_reconnect(rf24_core_t *core, uint16_t keepalive_ms);
rf24_err_t rf24_core_send_keyboard(rf24_core_t *core, const rf24_kbd_report_t *rep);
rf24_err_t rf24_core_resend_keyboard(rf24_core_t *core, const rf24_kbd_report_t *rep);
rf24_err_t rf24_core_send_keepalive(rf24_core_t *core, uint16_t timeout_ms);
rf24_err_t rf24_core_set_keepalive(rf24_core_t *core, uint16_t timeout_ms);
rf24_err_t rf24_core_send_media(rf24_core_t *core, uint16_t usage);
rf24_err_t rf24_core_wipe_keys(rf24_core_t *core);
void rf24_core_clear_pending_kbd(rf24_core_t *core);

bool rf24_core_is_paired(const rf24_core_t *core);
bool rf24_core_is_pairing(const rf24_core_t *core);
void rf24_core_set_battery_pct(rf24_core_t *core, uint8_t pct);
uint32_t rf24_core_counter(const rf24_core_t *core);

#if !RF24_RECEIVER_OLD
void rf24_init_kbd_pair_cfg(unifying_pair_cfg_t *cfg,
                            const uint8_t dev_wpid[2],
                            const uint8_t dev_serial[4],
                            const uint8_t *dev_name,
                            uint8_t dev_name_len,
                            uint8_t battery_pct,
                            bool protocol_confirmed);
#endif

uint8_t rf24_boot_mode_encode(bool rf24_active);
bool rf24_boot_mode_decode(uint8_t gpregret);
bool rf24_boot_should_enter(bool force_ble, uint8_t gpregret, bool nv_mode_rf24);

void rf24_runner_init(rf24_runner_t *r, rf24_core_t *core, uint32_t now_ms);
rf24_err_t rf24_runner_on_enter(rf24_runner_t *r, uint32_t now_ms, bool allow_auto_pair);
rf24_err_t rf24_runner_on_wake(rf24_runner_t *r, uint32_t now_ms);
void rf24_runner_on_sleep(rf24_runner_t *r);
void rf24_runner_on_exit(rf24_runner_t *r);
rf24_err_t rf24_runner_prepare_pair(rf24_runner_t *r);
rf24_err_t rf24_runner_unpair(rf24_runner_t *r);
rf24_err_t rf24_runner_enqueue_keyboard(rf24_runner_t *r,
                                        const rf24_kbd_report_t *rep,
                                        uint32_t now_ms);
rf24_err_t rf24_runner_enqueue_media(rf24_runner_t *r, uint16_t usage, uint32_t now_ms);
rf24_err_t rf24_runner_poll(rf24_runner_t *r, uint32_t now_ms);
bool rf24_runner_next_wake_ms(const rf24_runner_t *r, uint32_t now_ms, uint32_t *out_wait_ms);
bool rf24_runner_take_caps(rf24_runner_t *r, bool *on);
bool rf24_runner_led_step(rf24_runner_t *r,
                          uint32_t now_ms,
                          bool *out_led_on,
                          uint32_t *out_wait_ms);

#endif
