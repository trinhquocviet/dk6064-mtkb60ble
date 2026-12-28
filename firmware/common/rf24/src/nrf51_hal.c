#include "nrf51_hal.h"

#include <string.h>

_Static_assert((sizeof(nrf51_nv_rec_t) % 4U) == 0U, "nv_rec_word_aligned");
_Static_assert(sizeof(nrf51_nv_rec_t) <= NRF51_RF24_PAGE_SIZE, "nv_rec_fits_page");

static uint8_t bitrev8(uint8_t b) {
    b = (uint8_t)(((b & 0xF0U) >> 4U) | ((b & 0x0FU) << 4U));
    b = (uint8_t)(((b & 0xCCU) >> 2U) | ((b & 0x33U) << 2U));
    b = (uint8_t)(((b & 0xAAU) >> 1U) | ((b & 0x55U) << 1U));
    return b;
}

bool nrf51_hal_encode_esb_addr(const uint8_t addr[RF24_ADDR_LEN],
                               uint32_t *out_base0,
                               uint32_t *out_prefix0) {
    if (addr == NULL || out_base0 == NULL || out_prefix0 == NULL) {
        return false;
    }
    *out_base0 = ((uint32_t)bitrev8(addr[3]) << 24U) |
                 ((uint32_t)bitrev8(addr[2]) << 16U) |
                 ((uint32_t)bitrev8(addr[1]) << 8U) |
                 (uint32_t)bitrev8(addr[0]);
    *out_prefix0 = (uint32_t)bitrev8(addr[4]);
    return true;
}

bool nrf51_hal_lfclk_is_rc(uint32_t lfclkstat) {
    return (lfclkstat & (1UL << 16U)) != 0UL && (lfclkstat & 3UL) == 0UL;
}

bool nrf51_hal_nv_record_is_rf24(const rf24_nv_state_t *nv) {
    uint32_t expected_crc;

    if (nv == NULL) {
        return false;
    }
    if (nv->magic != RF24_NV_MAGIC || (nv->version != 1U && nv->version != RF24_NV_VERSION)) {
        return false;
    }
    expected_crc = rf24_crc32(nv, offsetof(rf24_nv_state_t, crc32));
    if (nv->crc32 != expected_crc) {
        return false;
    }
    return nv->version >= 2U && nv->mode_rf24 == 1U;
}

bool nrf51_hal_flash_range_allowed(uint32_t addr, uint32_t len) {
    if (addr < NRF51_RF24_NV_BASE || len == 0UL) {
        return false;
    }
    if (addr >= NRF51_RF24_NV_END) {
        return false;
    }
    return len <= (NRF51_RF24_NV_END - addr);
}

static bool nv_rec_valid(const nrf51_nv_rec_t *rec) {
    uint32_t crc;

    if (rec->magic != NRF51_HAL_NV_MAGIC || rec->seq == 0UL || rec->seq == 0xFFFFFFFFUL) {
        return false;
    }
    crc = rf24_crc32(rec, offsetof(nrf51_nv_rec_t, crc32));
    return rec->crc32 == crc;
}

static bool flash_if_valid(const nrf51_flash_if_t *fl) {
    return fl != NULL && fl->read_bytes != NULL && fl->erase_page != NULL && fl->write_words != NULL;
}

static bool slot_is_erased(const nrf51_flash_if_t *fl, uint32_t addr) {
    uint8_t buf[sizeof(nrf51_nv_rec_t)];
    size_t i;
    uint8_t acc = 0xFFU;

    if (!nrf51_hal_flash_range_allowed(addr, sizeof(buf))) {
        return false;
    }
    if (!fl->read_bytes(fl->ctx, addr, buf, sizeof(buf))) {
        return false;
    }
    for (i = 0U; i < sizeof(buf); i++) {
        acc &= buf[i];
    }
    rf24_secure_zero(buf, sizeof(buf));
    return acc == 0xFFU;
}

static bool page_is_blank(const nrf51_flash_if_t *fl, uint32_t page_addr) {
    uint32_t words[16];
    uint32_t off;
    size_t i;

    for (off = 0UL; off < NRF51_RF24_PAGE_SIZE; off += (uint32_t)sizeof(words)) {
        if (!fl->read_bytes(fl->ctx, page_addr + off, words, sizeof(words))) {
            return false;
        }
        for (i = 0U; i < (sizeof(words) / sizeof(words[0])); i++) {
            if (words[i] != 0xFFFFFFFFUL) {
                rf24_secure_zero(words, sizeof(words));
                return false;
            }
        }
    }
    return true;
}

static uint8_t find_erased_slot(const nrf51_flash_if_t *fl, uint8_t page, uint8_t start_slot) {
    uint8_t slot;
    uint32_t page_addr = NRF51_RF24_BOND_BASE + ((uint32_t)page * NRF51_RF24_PAGE_SIZE);

    for (slot = start_slot; slot < NRF51_RF24_SLOTS_PER_PAGE; slot++) {
        uint32_t addr = page_addr + ((uint32_t)slot * (uint32_t)sizeof(nrf51_nv_rec_t));
        if (slot_is_erased(fl, addr)) {
            return slot;
        }
    }
    return NRF51_RF24_SLOTS_PER_PAGE;
}

rf24_err_t nrf51_hal_nv_load(nrf51_hal_ctx_t *c,
                             const nrf51_flash_if_t *fl,
                             rf24_nv_state_t *out) {
    uint8_t page;
    uint8_t slot;
    uint32_t best_seq = 0UL;
    uint8_t best_page = 0U;
    uint8_t best_slot = 0U;
    bool found = false;

    if (c == NULL || !flash_if_valid(fl) || out == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    memset(out, 0xFF, sizeof(*out));
    c->spare_ready = false;

    for (page = 0U; page < NRF51_RF24_BOND_PAGES; page++) {
        uint32_t page_addr = NRF51_RF24_BOND_BASE + ((uint32_t)page * NRF51_RF24_PAGE_SIZE);

        for (slot = 0U; slot < NRF51_RF24_SLOTS_PER_PAGE; slot++) {
            uint32_t addr = page_addr + ((uint32_t)slot * (uint32_t)sizeof(nrf51_nv_rec_t));
            nrf51_nv_rec_t rec;

            if (!nrf51_hal_flash_range_allowed(addr, sizeof(rec))) {
                return RF24_ERR_FORBIDDEN;
            }
            if (!fl->read_bytes(fl->ctx, addr, &rec, sizeof(rec))) {
                rf24_secure_zero(&rec, sizeof(rec));
                return RF24_ERR_STORAGE;
            }
            if (nv_rec_valid(&rec) && (!found || rec.seq > best_seq)) {
                best_seq = rec.seq;
                best_page = page;
                best_slot = slot;
                *out = rec.state;
                found = true;
            }
            rf24_secure_zero(&rec, sizeof(rec));
        }
    }

    if (found) {
        c->cur_bond_page = best_page;
        c->seq = best_seq;
        c->next_slot = find_erased_slot(fl, best_page, (uint8_t)(best_slot + 1U));
    } else {
        c->cur_bond_page = 0U;
        c->seq = 0UL;
        c->next_slot = find_erased_slot(fl, 0U, 0U);
    }
    return RF24_OK;
}

rf24_err_t nrf51_hal_nv_save(nrf51_hal_ctx_t *c,
                             const nrf51_flash_if_t *fl,
                             const rf24_nv_state_t *in) {
    nrf51_nv_rec_t rec;
    uint8_t wr_page;
    uint8_t wr_slot;
    uint32_t page_addr;
    uint32_t dst_addr;
    rf24_err_t err;

    if (c == NULL || !flash_if_valid(fl) || in == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    if (c->seq >= 0xFFFFFFFEUL) {
        return RF24_ERR_STORAGE;
    }

    rec.magic = NRF51_HAL_NV_MAGIC;
    rec.seq = c->seq + 1UL;
    rec.state = *in;
    rec.crc32 = rf24_crc32(&rec, offsetof(nrf51_nv_rec_t, crc32));

    wr_page = (c->cur_bond_page < NRF51_RF24_BOND_PAGES) ? c->cur_bond_page : 0U;
    wr_slot = find_erased_slot(fl, wr_page, c->next_slot);
    if (wr_slot < NRF51_RF24_SLOTS_PER_PAGE) {
        dst_addr = NRF51_RF24_BOND_BASE +
                   ((uint32_t)wr_page * NRF51_RF24_PAGE_SIZE) +
                   ((uint32_t)wr_slot * (uint32_t)sizeof(rec));
        if (!nrf51_hal_flash_range_allowed(dst_addr, sizeof(rec))) {
            rf24_secure_zero(&rec, sizeof(rec));
            return RF24_ERR_FORBIDDEN;
        }
        err = fl->write_words(fl->ctx,
                              dst_addr,
                              (const uint32_t *)(const void *)&rec,
                              (uint32_t)(sizeof(rec) / 4U));
        c->next_slot = (uint8_t)(wr_slot + 1U);
        if (err == RF24_OK) {
            c->cur_bond_page = wr_page;
            c->seq = rec.seq;
        }
        rf24_secure_zero(&rec, sizeof(rec));
        return err;
    }

    wr_page = (uint8_t)((wr_page + 1U) % NRF51_RF24_BOND_PAGES);
    page_addr = NRF51_RF24_BOND_BASE + ((uint32_t)wr_page * NRF51_RF24_PAGE_SIZE);
    if (!nrf51_hal_flash_range_allowed(page_addr, NRF51_RF24_PAGE_SIZE)) {
        rf24_secure_zero(&rec, sizeof(rec));
        return RF24_ERR_FORBIDDEN;
    }
    err = (c->spare_ready || page_is_blank(fl, page_addr)) ? RF24_OK : fl->erase_page(fl->ctx, page_addr);
    c->spare_ready = false;
    if (err == RF24_OK) {
        err = fl->write_words(fl->ctx,
                              page_addr,
                              (const uint32_t *)(const void *)&rec,
                              (uint32_t)(sizeof(rec) / 4U));
    }
    if (err == RF24_OK) {
        c->cur_bond_page = wr_page;
        c->next_slot = 1U;
        c->seq = rec.seq;
    }
    rf24_secure_zero(&rec, sizeof(rec));
    return err;
}

rf24_err_t nrf51_hal_nv_prepare(nrf51_hal_ctx_t *c,
                                const nrf51_flash_if_t *fl) {
    uint32_t page_addr;
    rf24_err_t err;

    if (c == NULL || !flash_if_valid(fl)) {
        return RF24_ERR_INVALID_ARG;
    }
    if (c->spare_ready || c->cur_bond_page >= NRF51_RF24_BOND_PAGES ||
        c->next_slot + NRF51_RF24_PREPARE_SLOTS < NRF51_RF24_SLOTS_PER_PAGE) {
        return RF24_OK;
    }
    page_addr = NRF51_RF24_BOND_BASE +
                ((uint32_t)((c->cur_bond_page + 1U) % NRF51_RF24_BOND_PAGES) * NRF51_RF24_PAGE_SIZE);
    if (!nrf51_hal_flash_range_allowed(page_addr, NRF51_RF24_PAGE_SIZE)) {
        return RF24_ERR_FORBIDDEN;
    }
    err = page_is_blank(fl, page_addr) ? RF24_OK : fl->erase_page(fl->ctx, page_addr);
    c->spare_ready = err == RF24_OK;
    return err;
}

rf24_err_t nrf51_hal_nv_wipe(nrf51_hal_ctx_t *c,
                             const nrf51_flash_if_t *fl) {
    uint8_t page;
    rf24_err_t err;

    if (c == NULL || !flash_if_valid(fl)) {
        return RF24_ERR_INVALID_ARG;
    }
    c->spare_ready = false;
    for (page = 0U; page < NRF51_RF24_BOND_PAGES; page++) {
        uint32_t page_addr = NRF51_RF24_BOND_BASE + ((uint32_t)page * NRF51_RF24_PAGE_SIZE);

        if (!nrf51_hal_flash_range_allowed(page_addr, NRF51_RF24_PAGE_SIZE)) {
            return RF24_ERR_FORBIDDEN;
        }
        err = fl->erase_page(fl->ctx, page_addr);
        if (err != RF24_OK) {
            return err;
        }
    }
    c->cur_bond_page = 0U;
    c->next_slot = 0U;
    c->seq = 0UL;
    return RF24_OK;
}

#ifdef NRF51

#include "nrf.h"

#define HAL_SPIN_LIMIT 500000UL
#define HAL_ACK_TIMEOUT_US 400UL

#if !RF24_RECEIVER_OLD
typedef struct {
    uint8_t key[RF24_KEY_LEN];
    uint8_t cleartext[RF24_KEY_LEN];
    uint8_t ciphertext[RF24_KEY_LEN];
} nrf51_ecb_buf_t;

_Static_assert(sizeof(nrf51_ecb_buf_t) == 48U, "ecb_buf_48B");
#endif

static bool wait_flag_nz(const volatile uint32_t *reg, uint32_t limit) {
    uint32_t n = 0UL;

    while (*reg == 0UL) {
        n++;
        if (n >= limit) {
            return false;
        }
    }
    return true;
}

static void timer2_prepare(void) {
    NRF_TIMER2->POWER = TIMER_POWER_POWER_Enabled << TIMER_POWER_POWER_Pos;
    NRF_TIMER2->TASKS_STOP = 1UL;
    NRF_TIMER2->INTENCLR = 0xFFFFFFFFUL;
    NRF_TIMER2->SHORTS = 0UL;
    NRF_TIMER2->MODE = TIMER_MODE_MODE_Timer << TIMER_MODE_MODE_Pos;
    NRF_TIMER2->BITMODE = TIMER_BITMODE_BITMODE_16Bit << TIMER_BITMODE_BITMODE_Pos;
    NRF_TIMER2->PRESCALER = 4UL;
}

static void timer2_arm_us(uint32_t us) {
    NRF_TIMER2->TASKS_STOP = 1UL;
    NRF_TIMER2->TASKS_CLEAR = 1UL;
    NRF_TIMER2->EVENTS_COMPARE[0] = 0UL;
    NRF_TIMER2->CC[0] = us & 0xFFFFUL;
    NRF_TIMER2->TASKS_START = 1UL;
}

static void timer2_delay_us(uint16_t us) {
    if (us == 0U) {
        return;
    }
    timer2_arm_us((uint32_t)us);
    (void)wait_flag_nz(&NRF_TIMER2->EVENTS_COMPARE[0], HAL_SPIN_LIMIT);
    NRF_TIMER2->TASKS_STOP = 1UL;
}

static bool ensure_hfclk(void) {
    uint32_t stat = NRF_CLOCK->HFCLKSTAT;
    uint32_t need = CLOCK_HFCLKSTAT_STATE_Msk |
                    (CLOCK_HFCLKSTAT_SRC_Xtal << CLOCK_HFCLKSTAT_SRC_Pos);

    if ((stat & need) == need) {
        return true;
    }
    NRF_CLOCK->EVENTS_HFCLKSTARTED = 0UL;
    NRF_CLOCK->TASKS_HFCLKSTART = 1UL;
    return wait_flag_nz(&NRF_CLOCK->EVENTS_HFCLKSTARTED, HAL_SPIN_LIMIT);
}

static void stop_hfclk(void) {
    NRF_CLOCK->TASKS_HFCLKSTOP = 1UL;
}

static void ensure_rtc1(nrf51_hal_ctx_t *c) {
    if (c->clock_ready) {
        return;
    }
    nrf51_hal_start_lfclk_rc();
    NRF_RTC1->TASKS_STOP = 1UL;
    NRF_RTC1->PRESCALER = 31UL;
    NRF_RTC1->TASKS_CLEAR = 1UL;
    NRF_RTC1->TASKS_START = 1UL;
    c->rtc_last = NRF_RTC1->COUNTER & 0x00FFFFFFUL;
    c->tick_accum = 0ULL;
    c->clock_ready = true;
}

void nrf51_hal_start_lfclk_rc(void) {
    if (nrf51_hal_lfclk_is_rc(NRF_CLOCK->LFCLKSTAT)) {
        return;
    }
    if ((NRF_CLOCK->LFCLKSTAT & CLOCK_LFCLKSTAT_STATE_Msk) != 0UL) {
        NRF_CLOCK->TASKS_LFCLKSTOP = 1UL;
    }
    NRF_CLOCK->LFCLKSRC = CLOCK_LFCLKSRC_SRC_RC << CLOCK_LFCLKSRC_SRC_Pos;
    NRF_CLOCK->EVENTS_LFCLKSTARTED = 0UL;
    NRF_CLOCK->TASKS_LFCLKSTART = 1UL;
    (void)wait_flag_nz(&NRF_CLOCK->EVENTS_LFCLKSTARTED, HAL_SPIN_LIMIT);
    if (ensure_hfclk()) {
        NRF_CLOCK->EVENTS_DONE = 0UL;
        NRF_CLOCK->TASKS_CAL = 1UL;
        (void)wait_flag_nz(&NRF_CLOCK->EVENTS_DONE, HAL_SPIN_LIMIT);
        stop_hfclk();
    }
}

static void radio_disable(void) {
    if ((NRF_RADIO->STATE & 0x0FUL) == 0UL) {
        return;
    }
    NRF_RADIO->SHORTS = 0UL;
    NRF_RADIO->EVENTS_DISABLED = 0UL;
    NRF_RADIO->TASKS_DISABLE = 1UL;
    (void)wait_flag_nz(&NRF_RADIO->EVENTS_DISABLED, HAL_SPIN_LIMIT);
}

static rf24_err_t hal_set_channel(void *ctx, uint8_t ch) {
    nrf51_hal_ctx_t *c = (nrf51_hal_ctx_t *)ctx;

    if (c == NULL || ch > 100U) {
        return RF24_ERR_INVALID_ARG;
    }
    c->channel = ch;
    NRF_RADIO->FREQUENCY = (uint32_t)ch;
    return RF24_OK;
}

static rf24_err_t hal_set_tx_addr(void *ctx, const uint8_t addr[RF24_ADDR_LEN]) {
    nrf51_hal_ctx_t *c = (nrf51_hal_ctx_t *)ctx;
    uint32_t base0;
    uint32_t prefix0;

    if (c == NULL || !nrf51_hal_encode_esb_addr(addr, &base0, &prefix0)) {
        return RF24_ERR_INVALID_ARG;
    }
    memcpy(c->tx_addr, addr, RF24_ADDR_LEN);
    NRF_RADIO->BASE0 = base0;
    NRF_RADIO->PREFIX0 = prefix0;
    NRF_RADIO->TXADDRESS = 0UL;
    NRF_RADIO->RXADDRESSES = RADIO_RXADDRESSES_ADDR0_Msk;
    return RF24_OK;
}

static rf24_err_t hal_set_radio_cfg(void *ctx, const rf24_radio_cfg_t *cfg) {
    nrf51_hal_ctx_t *c = (nrf51_hal_ctx_t *)ctx;
    uint32_t mode;
    uint32_t pcnf0;
    uint32_t pcnf1;
    uint32_t crccnf;

    if (c == NULL || cfg == NULL || cfg->payload_len == 0U || cfg->payload_len > RF24_ESB_MAX_PAYLOAD) {
        return RF24_ERR_INVALID_ARG;
    }
    if (!ensure_hfclk()) {
        return RF24_ERR_RADIO_IO;
    }

    NRF_RADIO->POWER = 1UL;
    radio_disable();
    c->radio_cfg = *cfg;

    if (cfg->bitrate == RF24_BITRATE_2MBPS) {
        mode = RADIO_MODE_MODE_Nrf_2Mbit << RADIO_MODE_MODE_Pos;
    } else if (cfg->bitrate == RF24_BITRATE_1MBPS) {
        mode = RADIO_MODE_MODE_Nrf_1Mbit << RADIO_MODE_MODE_Pos;
    } else {
        stop_hfclk();
        return RF24_ERR_INVALID_ARG;
    }

    if (cfg->proto_mode == RF24_PROTO_DYNAMIC) {
        pcnf0 = (6UL << RADIO_PCNF0_LFLEN_Pos) |
                (0UL << RADIO_PCNF0_S0LEN_Pos) |
                (3UL << RADIO_PCNF0_S1LEN_Pos);
        pcnf1 = (RADIO_PCNF1_WHITEEN_Disabled << RADIO_PCNF1_WHITEEN_Pos) |
                (RADIO_PCNF1_ENDIAN_Big << RADIO_PCNF1_ENDIAN_Pos) |
                (4UL << RADIO_PCNF1_BALEN_Pos) |
                (0UL << RADIO_PCNF1_STATLEN_Pos) |
                ((uint32_t)cfg->payload_len << RADIO_PCNF1_MAXLEN_Pos);
    } else {
        pcnf0 = 0UL;
        pcnf1 = (RADIO_PCNF1_WHITEEN_Disabled << RADIO_PCNF1_WHITEEN_Pos) |
                (RADIO_PCNF1_ENDIAN_Big << RADIO_PCNF1_ENDIAN_Pos) |
                (4UL << RADIO_PCNF1_BALEN_Pos) |
                ((uint32_t)cfg->payload_len << RADIO_PCNF1_STATLEN_Pos) |
                ((uint32_t)cfg->payload_len << RADIO_PCNF1_MAXLEN_Pos);
    }

    if (cfg->crc_mode == RF24_CRC_16BIT) {
        crccnf = (RADIO_CRCCNF_LEN_Two << RADIO_CRCCNF_LEN_Pos) |
                 (RADIO_CRCCNF_SKIPADDR_Include << RADIO_CRCCNF_SKIPADDR_Pos);
        NRF_RADIO->CRCPOLY = 0x00011021UL;
        NRF_RADIO->CRCINIT = 0x0000FFFFUL;
    } else if (cfg->crc_mode == RF24_CRC_8BIT) {
        crccnf = (RADIO_CRCCNF_LEN_One << RADIO_CRCCNF_LEN_Pos) |
                 (RADIO_CRCCNF_SKIPADDR_Include << RADIO_CRCCNF_SKIPADDR_Pos);
        NRF_RADIO->CRCPOLY = 0x00000107UL;
        NRF_RADIO->CRCINIT = 0x000000FFUL;
    } else {
        crccnf = RADIO_CRCCNF_LEN_Disabled << RADIO_CRCCNF_LEN_Pos;
    }

    NRF_RADIO->TXPOWER = RADIO_TXPOWER_TXPOWER_Pos4dBm << RADIO_TXPOWER_TXPOWER_Pos;
    NRF_RADIO->MODE = mode;
    NRF_RADIO->PCNF0 = pcnf0;
    NRF_RADIO->PCNF1 = pcnf1;
    NRF_RADIO->CRCCNF = crccnf;
    NRF_RADIO->TIFS = 0UL;
    NRF_RADIO->FREQUENCY = (uint32_t)c->channel;
    c->radio_ready = true;
    stop_hfclk();
    return RF24_OK;
}

static rf24_err_t tx_single_attempt(nrf51_hal_ctx_t *c,
                                    const uint8_t *tx,
                                    uint8_t tx_len,
                                    uint8_t pid,
                                    uint8_t *ack_rx,
                                    uint8_t ack_max,
                                    uint8_t *ack_len) {
    uint8_t rx_pkt[36];

    radio_disable();
    memset(c->pdu_buf, 0, sizeof(c->pdu_buf));
    memset(rx_pkt, 0, sizeof(rx_pkt));

    if (c->radio_cfg.proto_mode == RF24_PROTO_DYNAMIC) {
        c->pdu_buf[0] = tx_len;
        c->pdu_buf[1] = (uint8_t)((pid & 0x03U) << 1U);
        memcpy(&c->pdu_buf[2], tx, tx_len);
    } else {
        memcpy(c->pdu_buf, tx, tx_len);
    }

    NRF_RADIO->PACKETPTR = (uint32_t)(uintptr_t)c->pdu_buf;
    NRF_RADIO->EVENTS_READY = 0UL;
    NRF_RADIO->EVENTS_ADDRESS = 0UL;
    NRF_RADIO->EVENTS_END = 0UL;
    NRF_RADIO->EVENTS_DISABLED = 0UL;
    NRF_RADIO->SHORTS = RADIO_SHORTS_READY_START_Msk |
                        RADIO_SHORTS_END_DISABLE_Msk |
                        RADIO_SHORTS_DISABLED_RXEN_Msk;
    __DMB();
    NRF_RADIO->TASKS_TXEN = 1UL;

    if (!wait_flag_nz(&NRF_RADIO->EVENTS_END, HAL_SPIN_LIMIT)) {
        radio_disable();
        return RF24_ERR_RADIO_IO;
    }
    timer2_arm_us(HAL_ACK_TIMEOUT_US);
    if (!wait_flag_nz(&NRF_RADIO->EVENTS_DISABLED, HAL_SPIN_LIMIT)) {
        NRF_TIMER2->TASKS_STOP = 1UL;
        radio_disable();
        return RF24_ERR_RADIO_IO;
    }

    NRF_RADIO->SHORTS = RADIO_SHORTS_READY_START_Msk | RADIO_SHORTS_END_DISABLE_Msk;
    NRF_RADIO->PACKETPTR = (uint32_t)(uintptr_t)rx_pkt;
    NRF_RADIO->EVENTS_ADDRESS = 0UL;
    NRF_RADIO->EVENTS_END = 0UL;
    NRF_RADIO->EVENTS_DISABLED = 0UL;

    while (NRF_RADIO->EVENTS_ADDRESS == 0UL) {
        if (NRF_TIMER2->EVENTS_COMPARE[0] != 0UL) {
            NRF_TIMER2->TASKS_STOP = 1UL;
            radio_disable();
            return RF24_ERR_TX_NO_ACK;
        }
    }
    NRF_TIMER2->TASKS_STOP = 1UL;

    if (!wait_flag_nz(&NRF_RADIO->EVENTS_DISABLED, HAL_SPIN_LIMIT)) {
        radio_disable();
        return RF24_ERR_TX_NO_ACK;
    }
    __DMB();
    if ((NRF_RADIO->CRCSTATUS & 1UL) == 0UL) {
        return RF24_ERR_TX_NO_ACK;
    }

    *ack_len = 0U;
    if (c->radio_cfg.proto_mode == RF24_PROTO_DYNAMIC) {
        uint8_t plen = rx_pkt[0] & 0x3FU;
        if (plen > RF24_ESB_MAX_PAYLOAD) {
            return RF24_ERR_MALFORMED;
        }
        if (plen > 0U && ack_rx != NULL && ack_max > 0U) {
            uint8_t copy_len = plen <= ack_max ? plen : ack_max;
            memcpy(ack_rx, &rx_pkt[2], copy_len);
            *ack_len = plen;
        } else {
            *ack_len = plen;
        }
    }
    return RF24_OK;
}

static rf24_err_t hal_tx_packet(void *ctx,
                                const uint8_t *tx,
                                uint8_t tx_len,
                                uint8_t pid,
                                uint8_t max_tries,
                                uint8_t *ack_rx,
                                uint8_t ack_max,
                                uint8_t *ack_len) {
    nrf51_hal_ctx_t *c = (nrf51_hal_ctx_t *)ctx;
    uint8_t attempts;
    uint8_t i;
    rf24_err_t err = RF24_ERR_TX_NO_ACK;

    if (c == NULL || tx == NULL || ack_len == NULL || tx_len == 0U || tx_len > RF24_ESB_MAX_PAYLOAD) {
        return RF24_ERR_INVALID_ARG;
    }
    if (!c->radio_ready || !ensure_hfclk()) {
        return RF24_ERR_RADIO_IO;
    }

    timer2_prepare();
    attempts = (max_tries != 0U) ? max_tries : (uint8_t)(c->radio_cfg.arc + 1U);
    if (attempts == 0U) {
        attempts = 1U;
    }

    for (i = 0U; i < attempts; i++) {
        err = tx_single_attempt(c, tx, tx_len, pid & 0x03U, ack_rx, ack_max, ack_len);
        if (err != RF24_ERR_TX_NO_ACK) {
            NRF_TIMER2->TASKS_SHUTDOWN = 1UL;
            return err;
        }
        if ((uint8_t)(i + 1U) < attempts && c->radio_cfg.ard_us > 0U) {
            timer2_delay_us(c->radio_cfg.ard_us);
        }
    }
    NRF_TIMER2->TASKS_SHUTDOWN = 1UL;
    return RF24_ERR_TX_NO_ACK;
}

static void hal_tx_idle(void *ctx) {
    (void)ctx;
    stop_hfclk();
}

#if !RF24_RECEIVER_OLD
static rf24_err_t hal_aes128_ecb(void *ctx,
                                 const uint8_t key[RF24_KEY_LEN],
                                 const uint8_t in[RF24_KEY_LEN],
                                 uint8_t out[RF24_KEY_LEN]) {
    nrf51_ecb_buf_t buf;
    uint32_t spin = 0UL;

    (void)ctx;
    if (key == NULL || in == NULL || out == NULL) {
        return RF24_ERR_INVALID_ARG;
    }

    memcpy(buf.key, key, RF24_KEY_LEN);
    memcpy(buf.cleartext, in, RF24_KEY_LEN);
    memset(buf.ciphertext, 0, RF24_KEY_LEN);

    NRF_ECB->TASKS_STOPECB = 1UL;
    NRF_ECB->EVENTS_ENDECB = 0UL;
    NRF_ECB->EVENTS_ERRORECB = 0UL;
    NRF_ECB->ECBDATAPTR = (uint32_t)(uintptr_t)&buf;
    __DMB();
    NRF_ECB->TASKS_STARTECB = 1UL;

    while (NRF_ECB->EVENTS_ENDECB == 0UL && NRF_ECB->EVENTS_ERRORECB == 0UL) {
        spin++;
        if (spin >= HAL_SPIN_LIMIT) {
            NRF_ECB->TASKS_STOPECB = 1UL;
            rf24_secure_zero(&buf, sizeof(buf));
            return RF24_ERR_CRYPTO_FAIL;
        }
    }

    if (NRF_ECB->EVENTS_ERRORECB != 0UL) {
        rf24_secure_zero(&buf, sizeof(buf));
        return RF24_ERR_CRYPTO_FAIL;
    }

    __DMB();
    memcpy(out, buf.ciphertext, RF24_KEY_LEN);
    rf24_secure_zero(&buf, sizeof(buf));
    return RF24_OK;
}

static rf24_err_t hal_random_bytes(void *ctx, uint8_t *out, size_t len) {
    size_t i;

    (void)ctx;
    if (out == NULL || len == 0U) {
        return RF24_ERR_INVALID_ARG;
    }

    NRF_RNG->CONFIG = RNG_CONFIG_DERCEN_Enabled << RNG_CONFIG_DERCEN_Pos;
    NRF_RNG->EVENTS_VALRDY = 0UL;
    NRF_RNG->TASKS_START = 1UL;

    for (i = 0U; i < len; i++) {
        if (!wait_flag_nz(&NRF_RNG->EVENTS_VALRDY, HAL_SPIN_LIMIT)) {
            NRF_RNG->TASKS_STOP = 1UL;
            return RF24_ERR_RNG_FAIL;
        }
        out[i] = (uint8_t)(NRF_RNG->VALUE & 0xFFUL);
        NRF_RNG->EVENTS_VALRDY = 0UL;
    }

    NRF_RNG->TASKS_STOP = 1UL;
    return RF24_OK;
}
#endif

static uint32_t hal_now_ms(void *ctx) {
    nrf51_hal_ctx_t *c = (nrf51_hal_ctx_t *)ctx;
    uint32_t cur;
    uint32_t delta;

    if (c == NULL) {
        return 0UL;
    }
    ensure_rtc1(c);
    cur = NRF_RTC1->COUNTER & 0x00FFFFFFUL;
    delta = (cur - c->rtc_last) & 0x00FFFFFFUL;
    c->rtc_last = cur;
    c->tick_accum += (uint64_t)delta;
    return (uint32_t)((c->tick_accum * 1000ULL) >> 10U);
}

static rf24_err_t nvmc_wait_ready(void) {
    return wait_flag_nz(&NRF_NVMC->READY, HAL_SPIN_LIMIT) ? RF24_OK : RF24_ERR_STORAGE;
}

static bool nvmc_read_bytes(void *ctx, uint32_t addr, void *out, size_t len) {
    (void)ctx;
    if (out == NULL || !nrf51_hal_flash_range_allowed(addr, (uint32_t)len)) {
        return false;
    }
    memcpy(out, (const void *)(uintptr_t)addr, len);
    return true;
}

static rf24_err_t nvmc_erase_page(void *ctx, uint32_t page_addr) {
    rf24_err_t err;

    (void)ctx;
    if ((page_addr % NRF51_RF24_PAGE_SIZE) != 0UL ||
        !nrf51_hal_flash_range_allowed(page_addr, NRF51_RF24_PAGE_SIZE)) {
        return RF24_ERR_FORBIDDEN;
    }
    err = nvmc_wait_ready();
    if (err != RF24_OK) {
        return err;
    }
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Een << NVMC_CONFIG_WEN_Pos;
    err = nvmc_wait_ready();
    if (err == RF24_OK) {
        NRF_NVMC->ERASEPAGE = page_addr;
        err = nvmc_wait_ready();
    }
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Ren << NVMC_CONFIG_WEN_Pos;
    (void)nvmc_wait_ready();
    return err;
}

static rf24_err_t nvmc_write_words(void *ctx, uint32_t dst_addr, const uint32_t *words, uint32_t count) {
    uint32_t byte_len = count * 4UL;
    uint32_t i;
    rf24_err_t err;

    (void)ctx;
    if ((dst_addr & 3UL) != 0UL || words == NULL ||
        !nrf51_hal_flash_range_allowed(dst_addr, byte_len)) {
        return RF24_ERR_FORBIDDEN;
    }
    err = nvmc_wait_ready();
    if (err != RF24_OK) {
        return err;
    }
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Wen << NVMC_CONFIG_WEN_Pos;
    err = nvmc_wait_ready();
    if (err == RF24_OK) {
        volatile uint32_t *dst = (volatile uint32_t *)(uintptr_t)dst_addr;
        for (i = 0UL; i < count; i++) {
            dst[i] = words[i];
            err = nvmc_wait_ready();
            if (err != RF24_OK) {
                break;
            }
        }
    }
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Ren << NVMC_CONFIG_WEN_Pos;
    (void)nvmc_wait_ready();
    return err;
}

static const nrf51_flash_if_t s_nvmc_flash_if = {
    .ctx = NULL,
    .read_bytes = nvmc_read_bytes,
    .erase_page = nvmc_erase_page,
    .write_words = nvmc_write_words
};

static rf24_err_t hal_store_load(void *ctx, rf24_nv_state_t *out) {
    return nrf51_hal_nv_load((nrf51_hal_ctx_t *)ctx, &s_nvmc_flash_if, out);
}

static rf24_err_t hal_store_save(void *ctx, const rf24_nv_state_t *in) {
    return nrf51_hal_nv_save((nrf51_hal_ctx_t *)ctx, &s_nvmc_flash_if, in);
}

#if !RF24_RECEIVER_OLD
static rf24_err_t hal_store_prepare(void *ctx) {
    return nrf51_hal_nv_prepare((nrf51_hal_ctx_t *)ctx, &s_nvmc_flash_if);
}

static rf24_err_t hal_store_wipe(void *ctx) {
    return nrf51_hal_nv_wipe((nrf51_hal_ctx_t *)ctx, &s_nvmc_flash_if);
}
#endif

bool nrf51_hal_nv_boot_rf24(void) {
    nrf51_hal_ctx_t tmp;
    rf24_nv_state_t nv;
    bool active = false;

    memset(&tmp, 0, sizeof(tmp));
    memset(&nv, 0, sizeof(nv));
    if (nrf51_hal_nv_load(&tmp, &s_nvmc_flash_if, &nv) == RF24_OK) {
        active = nrf51_hal_nv_record_is_rf24(&nv);
    }
    rf24_secure_zero(&nv, sizeof(nv));
    return active;
}

void nrf51_hal_bind(rf24_hal_t *hal, nrf51_hal_ctx_t *ctx) {
    if (hal == NULL || ctx == NULL) {
        return;
    }
    memset(hal, 0, sizeof(*hal));
    memset(ctx, 0, sizeof(*ctx));
    hal->ctx = ctx;
    hal->set_channel = hal_set_channel;
    hal->set_tx_addr = hal_set_tx_addr;
    hal->set_radio_cfg = hal_set_radio_cfg;
    hal->tx_packet = hal_tx_packet;
    hal->tx_idle = hal_tx_idle;
#if !RF24_RECEIVER_OLD
    hal->aes128_ecb_encrypt = hal_aes128_ecb;
    hal->random_bytes = hal_random_bytes;
    hal->store_wipe = hal_store_wipe;
    hal->store_prepare = hal_store_prepare;
#endif
    hal->now_ms = hal_now_ms;
    hal->store_load = hal_store_load;
    hal->store_save = hal_store_save;
    hal->log_event = NULL;
}

void nrf51_hal_system_off(void) {
    NRF_POWER->SYSTEMOFF = POWER_SYSTEMOFF_SYSTEMOFF_Enter;
    __DSB();
    NVIC_SystemReset();
}

#endif
