#ifndef NRF51_HAL_H
#define NRF51_HAL_H

#include "rf24_hal.h"

#define NRF51_RF24_NV_BASE 0x3D000UL
#define NRF51_RF24_NV_END 0x3F000UL
#define NRF51_RF24_BOND_BASE 0x3D000UL
#define NRF51_RF24_CTR_BASE 0x3E000UL
#define NRF51_RF24_PAGE_SIZE 1024UL
#define NRF51_RF24_BOND_PAGES 4U
#define NRF51_HAL_NV_MAGIC 0x4E523234UL
#define NRF51_RF24_PREPARE_SLOTS 4U

typedef struct {
    uint32_t magic;
    uint32_t seq;
    rf24_nv_state_t state;
    uint32_t crc32;
} nrf51_nv_rec_t;

#define NRF51_RF24_SLOTS_PER_PAGE ((uint8_t)(NRF51_RF24_PAGE_SIZE / sizeof(nrf51_nv_rec_t)))

typedef struct {
    void *ctx;
    bool (*read_bytes)(void *ctx, uint32_t addr, void *out, size_t len);
    rf24_err_t (*erase_page)(void *ctx, uint32_t page_addr);
    rf24_err_t (*write_words)(void *ctx, uint32_t dst_addr, const uint32_t *words, uint32_t count);
} nrf51_flash_if_t;

typedef struct {
    rf24_radio_cfg_t radio_cfg;
    uint8_t channel;
    uint8_t tx_addr[RF24_ADDR_LEN];
    uint8_t cur_bond_page;
    uint8_t next_slot;
    uint32_t seq;
    uint32_t rtc_last;
    uint64_t tick_accum;
    uint8_t pdu_buf[36];
    bool radio_ready;
    bool clock_ready;
    bool spare_ready;
} nrf51_hal_ctx_t;

void nrf51_hal_bind(rf24_hal_t *hal, nrf51_hal_ctx_t *ctx);
void nrf51_hal_start_lfclk_rc(void);
void nrf51_hal_system_off(void);
bool nrf51_hal_lfclk_is_rc(uint32_t lfclkstat);
bool nrf51_hal_nv_record_is_rf24(const rf24_nv_state_t *nv);
bool nrf51_hal_nv_boot_rf24(void);
bool nrf51_hal_flash_range_allowed(uint32_t addr, uint32_t len);
bool nrf51_hal_encode_esb_addr(const uint8_t addr[RF24_ADDR_LEN],
                               uint32_t *out_base0,
                               uint32_t *out_prefix0);
rf24_err_t nrf51_hal_nv_load(nrf51_hal_ctx_t *c,
                             const nrf51_flash_if_t *fl,
                             rf24_nv_state_t *out);
rf24_err_t nrf51_hal_nv_save(nrf51_hal_ctx_t *c,
                             const nrf51_flash_if_t *fl,
                             const rf24_nv_state_t *in);
rf24_err_t nrf51_hal_nv_prepare(nrf51_hal_ctx_t *c,
                                const nrf51_flash_if_t *fl);
rf24_err_t nrf51_hal_nv_wipe(nrf51_hal_ctx_t *c,
                             const nrf51_flash_if_t *fl);

#endif
