#include "hal/flash_store.h"
#include "hal/clock.h"
#include "hal/image_check.h"
#include <stddef.h>
#include <string.h>

_Static_assert(offsetof(mtkb60ble_nv_config_t, magic) == 0x000U, "magic offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, version) == 0x004U, "version offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, layout_options) == 0x006U, "layout_options offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, light_stop_ms) == 0x008U, "light_stop_ms offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, deep_sleep_sec) == 0x00AU, "deep_sleep_sec offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, ble_wake_ms) == 0x00CU, "ble_wake_ms offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, led_flags) == 0x00EU, "led_flags offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, host_mode) == 0x00FU, "host_mode offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, debounce_ms) == 0x010U, "debounce_ms offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, debounce_flags) == 0x011U, "debounce_flags offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, qsid_01_grave_esc) == 0x012U, "qsid_01 offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, qsid_08_taphold_flags) == 0x013U, "qsid_08 offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, qsid_02_combo_term_ms) == 0x014U, "qsid_02 offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, qsid_07_tapping_term_ms) == 0x016U, "qsid_07 offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, qsid_21_magic) == 0x018U, "qsid_21 offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, qsid_22_permissive_hold) == 0x01CU, "qsid_22 offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, hdr_pad) == 0x01DU, "hdr_pad offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, keymap) == 0x020U, "keymap offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, macro_buf) == 0x30EU, "macro_buf offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, tap_dances) == 0x40EU, "tap_dances offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, combos) == 0x45EU, "combos offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, key_overrides) == 0x4AEU, "key_overrides offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, alt_repeats) == 0x4D6U, "alt_repeats offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, slow_idle_sec) == 0x4EEU, "slow_idle_sec offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, reserved) == 0x4F0U, "reserved offset mismatch");
_Static_assert(offsetof(mtkb60ble_nv_config_t, crc32) == 0x4FCU, "crc32 offset mismatch");

static uint16_t s_cached_slot_count = 0U;
static bool s_slot_count_valid = false;
static bool s_hw_needs_relock = false;

uint32_t flash_store_calc_missed_ms(uint32_t elapsed_ms, uint32_t systick_delta_ms) {
    return (elapsed_ms > systick_delta_ms) ? (elapsed_ms - systick_delta_ms) : 0UL;
}

#ifndef HOST_TEST
#include "stm32f4xx.h"

#define FLASH_KEY1_VAL      0x45670123UL
#define FLASH_KEY2_VAL      0xCDEF89ABUL
#define FLASH_ERASE_TMO_MS  2000UL
#define FLASH_PG_TMO_MS     5UL
#define FLASH_SR_ERRORS  (FLASH_SR_EOP | FLASH_SR_SOP | FLASH_SR_WRPERR | FLASH_SR_PGAERR | FLASH_SR_PGPERR | FLASH_SR_PGSERR | FLASH_SR_RDERR)
#define FLASH_SR_FAULTS  (FLASH_SR_SOP | FLASH_SR_WRPERR | FLASH_SR_PGAERR | FLASH_SR_PGPERR | FLASH_SR_PGSERR | FLASH_SR_RDERR)

static const uint8_t *slot_base_ptr(uint16_t slot) {
    return (const uint8_t *)(uintptr_t)(NV_FLASH_BASE + ((uint32_t)slot * NV_SLOT_SIZE));
}

static bool hw_wait_bsy(uint32_t limit) {
    while ((FLASH->SR & FLASH_SR_BSY) != 0UL) {
        if (limit-- == 0UL) {
            return false;
        }
    }
    return true;
}

typedef struct {
    uint32_t cyc0;
    bool trcena_was_on;
    bool cyccnt_was_on;
} dwt_state_t;

static dwt_state_t dwt_begin(void) {
    dwt_state_t st;

    st.trcena_was_on = (CoreDebug->DEMCR & CoreDebug_DEMCR_TRCENA_Msk) != 0UL;
    if (!st.trcena_was_on) {
        CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
        __DSB();
    }
    st.cyccnt_was_on = st.trcena_was_on && ((DWT->CTRL & DWT_CTRL_CYCCNTENA_Msk) != 0UL);
    if (!st.cyccnt_was_on) {
        DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    }
    st.cyc0 = DWT->CYCCNT;
    return st;
}

static void dwt_end(dwt_state_t st) {
    if (!st.cyccnt_was_on) {
        DWT->CTRL &= ~DWT_CTRL_CYCCNTENA_Msk;
    }
    if (!st.trcena_was_on) {
        CoreDebug->DEMCR &= ~CoreDebug_DEMCR_TRCENA_Msk;
    }
}

static void dwt_compensate_millis(uint32_t start_cyc, uint32_t start_ms, uint32_t mhz) {
    uint32_t elapsed_cyc = DWT->CYCCNT - start_cyc;
    uint32_t cyc_per_ms = (mhz != 0UL) ? (mhz * 1000UL) : 16000UL;
    uint32_t elapsed_ms = elapsed_cyc / cyc_per_ms;
    uint32_t missed_ms = flash_store_calc_missed_ms(elapsed_ms, millis() - start_ms);

    if (missed_ms > 0UL) {
        clock_advance_millis(missed_ms);
    }
}

static void hw_unlock(void) {
    if ((FLASH->CR & FLASH_CR_LOCK) != 0UL) {
        FLASH->KEYR = FLASH_KEY1_VAL;
        FLASH->KEYR = FLASH_KEY2_VAL;
    }
}

static void hw_lock(void) {
    if ((FLASH->SR & FLASH_SR_BSY) != 0UL) {
        s_hw_needs_relock = true;
        return;
    }
    FLASH->CR &= ~(FLASH_CR_PG | FLASH_CR_SER | FLASH_CR_SNB_Msk | FLASH_CR_PSIZE_Msk);
    FLASH->CR |= FLASH_CR_LOCK;
    s_hw_needs_relock = false;
}

static bool hw_ensure_relocked(uint32_t iters) {
    if (!hw_wait_bsy(iters)) {
        return false;
    }
    if (s_hw_needs_relock || (FLASH->CR & FLASH_CR_LOCK) == 0UL) {
        hw_lock();
    }
    return !s_hw_needs_relock;
}

static void hw_flush_dcache(void) {
    uint32_t acr = FLASH->ACR;

    if ((acr & FLASH_ACR_DCEN) != 0UL) {
        FLASH->ACR = acr & ~FLASH_ACR_DCEN;
        FLASH->ACR = (acr & ~FLASH_ACR_DCEN) | FLASH_ACR_DCRST;
        FLASH->ACR = acr & ~FLASH_ACR_DCEN;
        FLASH->ACR = acr;
    }
    __DSB();
    __ISB();
}

static bool hw_erase_sector3(void) {
    uint32_t mhz = clock_sysclk_mhz();
    uint32_t iters = flash_store_bsy_timeout_iters(mhz, FLASH_ERASE_TMO_MS);
    dwt_state_t dwt_st;
    uint32_t m0;
    uint32_t pm;
    bool ok;

    if (!hw_ensure_relocked(iters)) {
        return false;
    }
    m0 = millis();
    dwt_st = dwt_begin();
    pm = __get_PRIMASK();
    __disable_irq();
    FLASH->SR = FLASH_SR_ERRORS;
    hw_unlock();
    FLASH->CR = ((uint32_t)NV_FLASH_SECTOR << FLASH_CR_SNB_Pos) | FLASH_CR_SER;
    FLASH->CR |= FLASH_CR_STRT;
    __DSB();
    __set_PRIMASK(pm);

    ok = hw_wait_bsy(iters);
    pm = __get_PRIMASK();
    __disable_irq();
    if (ok) {
        if ((FLASH->SR & FLASH_SR_FAULTS) != 0UL) {
            ok = false;
        }
        hw_lock();
        hw_flush_dcache();
    } else {
        hw_lock();
    }
    __set_PRIMASK(pm);
    __ISB();
    dwt_compensate_millis(dwt_st.cyc0, m0, mhz);
    dwt_end(dwt_st);
    return ok;
}

static bool hw_write_slot(uint16_t slot, const uint8_t *data) {
    uint32_t addr = NV_FLASH_BASE + ((uint32_t)slot * NV_SLOT_SIZE);
    uint32_t mhz = clock_sysclk_mhz();
    uint32_t iters = flash_store_bsy_timeout_iters(mhz, FLASH_PG_TMO_MS);
    dwt_state_t dwt_st;
    uint32_t m0;
    uint32_t i;
    bool ok;

    if (!hw_ensure_relocked(iters)) {
        return false;
    }
    m0 = millis();
    dwt_st = dwt_begin();
    ok = true;
    for (i = 0UL; i < NV_SLOT_SIZE; ++i) {
        uint32_t pm = __get_PRIMASK();
        __disable_irq();
        if ((FLASH->SR & FLASH_SR_BSY) != 0UL) {
            s_hw_needs_relock = true;
            __set_PRIMASK(pm);
            ok = false;
            break;
        }
        FLASH->SR = FLASH_SR_ERRORS;
        hw_unlock();
        FLASH->CR = FLASH_CR_PG;
        *(volatile uint8_t *)(uintptr_t)(addr + i) = data[i];
        __DSB();
        __set_PRIMASK(pm);

        if (!hw_wait_bsy(iters)) {
            ok = false;
            pm = __get_PRIMASK();
            __disable_irq();
            hw_lock();
            __set_PRIMASK(pm);
            break;
        }
        pm = __get_PRIMASK();
        __disable_irq();
        if ((FLASH->SR & FLASH_SR_FAULTS) != 0UL) {
            ok = false;
        }
        hw_lock();
        __set_PRIMASK(pm);
        if (!ok) {
            break;
        }
    }
    if (ok) {
        uint32_t pm = __get_PRIMASK();
        __disable_irq();
        hw_flush_dcache();
        __set_PRIMASK(pm);
    }
    __ISB();
    dwt_compensate_millis(dwt_st.cyc0, m0, mhz);
    dwt_end(dwt_st);
    if (!ok) {
        return false;
    }
    return memcmp(slot_base_ptr(slot), data, NV_SLOT_SIZE) == 0;
}

#else

static uint8_t s_sim_flash[NV_FLASH_SIZE];
static bool s_sim_inited = false;
static uint32_t s_sim_erase_count = 0UL;
static bool s_sim_fail_write = false;
static bool s_sim_fail_erase = false;
static bool s_sim_bsy_timeout = false;
static uint32_t s_sim_fail_after_bytes = 0xFFFFFFFFUL;
static uint32_t s_sim_max_masked_bytes = 0UL;
static uint32_t s_sim_erase_stall_ms = 0UL;
static uint32_t s_sim_write_stall_ms = 0UL;
static uint32_t s_sim_systick_during_stall_ms = 0UL;
static uint32_t s_sim_scan_count = 0UL;
static bool s_sim_locked = true;

static void ensure_sim_init(void) {
    if (!s_sim_inited) {
        memset(s_sim_flash, 0xFF, sizeof(s_sim_flash));
        s_sim_inited = true;
    }
}

static const uint8_t *slot_base_ptr(uint16_t slot) {
    ensure_sim_init();
    return &s_sim_flash[(uint32_t)slot * NV_SLOT_SIZE];
}

static void simulate_stall_ms(uint32_t stall_ms) {
    if (stall_ms > 0UL) {
        uint32_t m0 = millis();
        uint32_t tick_adv = (s_sim_systick_during_stall_ms > stall_ms) ? stall_ms : s_sim_systick_during_stall_ms;
        uint32_t missed;
        if (tick_adv > 0UL) {
            clock_advance_millis(tick_adv);
        }
        missed = flash_store_calc_missed_ms(stall_ms, millis() - m0);
        if (missed > 0UL) {
            clock_advance_millis(missed);
        }
    }
}

static bool hw_erase_sector3(void) {
    ensure_sim_init();
    if (s_hw_needs_relock && !s_sim_bsy_timeout) {
        s_sim_locked = true;
        s_hw_needs_relock = false;
    }
    if (s_sim_bsy_timeout) {
        s_sim_locked = false;
        s_hw_needs_relock = true;
        simulate_stall_ms(s_sim_erase_stall_ms);
        return false;
    }
    if (s_sim_fail_write || s_sim_fail_erase) {
        return false;
    }
    memset(s_sim_flash, 0xFF, sizeof(s_sim_flash));
    s_sim_erase_count++;
    s_sim_locked = true;
    s_hw_needs_relock = false;
    simulate_stall_ms(s_sim_erase_stall_ms);
    return true;
}

static bool hw_write_slot(uint16_t slot, const uint8_t *data) {
    uint8_t *dst;
    uint32_t i;

    ensure_sim_init();
    if (s_hw_needs_relock && !s_sim_bsy_timeout) {
        s_sim_locked = true;
        s_hw_needs_relock = false;
    }
    if (slot >= NV_SLOT_COUNT || s_sim_fail_write) {
        return false;
    }
    if (s_sim_bsy_timeout) {
        s_sim_locked = false;
        s_hw_needs_relock = true;
        simulate_stall_ms(s_sim_write_stall_ms);
        return false;
    }
    dst = &s_sim_flash[(uint32_t)slot * NV_SLOT_SIZE];
    for (i = 0UL; i < NV_SLOT_SIZE; ++i) {
        if (i >= s_sim_fail_after_bytes) {
            s_sim_locked = true;
            s_hw_needs_relock = false;
            simulate_stall_ms(s_sim_write_stall_ms);
            return false;
        }
        dst[i] &= data[i];
        s_sim_max_masked_bytes = 1UL;
    }
    s_sim_locked = true;
    s_hw_needs_relock = false;
    simulate_stall_ms(s_sim_write_stall_ms);
    return memcmp(dst, data, NV_SLOT_SIZE) == 0;
}

void flash_store_test_reset(void) {
    memset(s_sim_flash, 0xFF, sizeof(s_sim_flash));
    s_sim_inited = true;
    s_sim_erase_count = 0UL;
    s_sim_fail_write = false;
    s_sim_fail_erase = false;
    s_sim_bsy_timeout = false;
    s_sim_fail_after_bytes = 0xFFFFFFFFUL;
    s_sim_max_masked_bytes = 0UL;
    s_sim_erase_stall_ms = 0UL;
    s_sim_write_stall_ms = 0UL;
    s_sim_systick_during_stall_ms = 0UL;
    s_sim_scan_count = 0UL;
    s_sim_locked = true;
    s_cached_slot_count = 0U;
    s_slot_count_valid = false;
    s_hw_needs_relock = false;
}

uint8_t *flash_store_test_raw(void) {
    ensure_sim_init();
    return s_sim_flash;
}

uint32_t flash_store_test_erase_count(void) {
    return s_sim_erase_count;
}

void flash_store_test_set_fail(bool fail_write) {
    s_sim_fail_write = fail_write;
}

void flash_store_test_set_erase_fail(bool fail_erase) {
    s_sim_fail_erase = fail_erase;
}

void flash_store_test_set_bsy_timeout(bool timeout) {
    s_sim_bsy_timeout = timeout;
}

void flash_store_test_fail_after_bytes(uint32_t limit) {
    s_sim_fail_after_bytes = limit;
}

uint32_t flash_store_test_max_masked_bytes(void) {
    return s_sim_max_masked_bytes;
}

void flash_store_test_set_sim_stall_ms(uint32_t erase_ms, uint32_t write_ms) {
    s_sim_erase_stall_ms = erase_ms;
    s_sim_write_stall_ms = write_ms;
}

void flash_store_test_set_sim_systick_ms(uint32_t delta_ms) {
    s_sim_systick_during_stall_ms = delta_ms;
}

uint32_t flash_store_test_scan_count(void) {
    return s_sim_scan_count;
}

bool flash_store_test_is_locked(void) {
    return s_sim_locked;
}

#endif

uint32_t flash_store_bsy_timeout_iters(uint32_t sysclk_mhz, uint32_t timeout_ms) {
    uint32_t mhz = (sysclk_mhz != 0UL) ? sysclk_mhz : 16UL;
    return mhz * 250UL * timeout_ms;
}

uint32_t flash_store_crc32(const uint32_t *words, uint32_t word_count) {
    return hw_crc32_mpeg2_words(words, word_count, 0xFFFFFFFFUL, 0xFFFFFFFFUL);
}

uint32_t flash_store_compute_crc(const mtkb60ble_nv_config_t *cfg) {
    uint32_t words[NV_CRC_WORDS];

    if (cfg == 0) {
        return 0UL;
    }
    memcpy(words, cfg, sizeof(words));
    return flash_store_crc32(words, NV_CRC_WORDS);
}

#include "keyboard/keymap_default.h"

void flash_store_fill_defaults(mtkb60ble_nv_config_t *cfg) {
    if (cfg == 0) {
        return;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->magic = NV_MAGIC;
    cfg->version = NV_VERSION;
    cfg->layout_options = NV_DEFAULT_LAYOUT_OPT;
    cfg->light_stop_ms = LIGHT_STOP_MS_DEFAULT;
    cfg->slow_idle_sec = SLOW_IDLE_SEC_DEFAULT;
    cfg->deep_sleep_sec = DEEP_SLEEP_SEC_DEFAULT;
    cfg->ble_wake_ms = BLE_WAKE_MS_DEFAULT;
    cfg->led_flags = NV_DEFAULT_LED_FLAGS;
    cfg->host_mode = ENABLE_VIA ? NV_HOST_VIA : NV_HOST_VIAL;
    cfg->debounce_ms = NV_DEFAULT_DEBOUNCE_MS;
    cfg->debounce_flags = NV_DEFAULT_DEB_FLAGS;
    cfg->qsid_01_grave_esc = 0U;
    cfg->qsid_08_taphold_flags = 0U;
    cfg->qsid_02_combo_term_ms = NV_DEFAULT_COMBO_TERM;
    cfg->qsid_07_tapping_term_ms = NV_DEFAULT_TAP_TERM;
    cfg->qsid_21_magic = NV_DEFAULT_MAGIC_FLAGS;
    cfg->qsid_22_permissive_hold = 0U;
    populate_default_layers(cfg);
    cfg->crc32 = flash_store_compute_crc(cfg);
}

static bool slot_is_erased(const uint8_t *slot) {
    uint32_t i;

    for (i = 0UL; i < NV_SLOT_SIZE; ++i) {
        if (slot[i] != 0xFFU) {
            return false;
        }
    }
    return true;
}

static bool slot_is_valid(const mtkb60ble_nv_config_t *slot) {
    if (slot->magic != NV_MAGIC || slot->version < NV_VERSION_EAGER_DEF || slot->version > NV_VERSION) {
        return false;
    }
    return flash_store_compute_crc(slot) == slot->crc32;
}

static uint16_t scan_slot_count_hw(void) {
    uint16_t i;
    uint16_t used = 0U;

    for (i = 0U; i < NV_SLOT_COUNT; ++i) {
        if (!slot_is_erased(slot_base_ptr(i))) {
            used = (uint16_t)(i + 1U);
        }
    }
    s_cached_slot_count = used;
    s_slot_count_valid = true;
#ifdef HOST_TEST
    s_sim_scan_count++;
#endif
    return used;
}

void flash_store_load(mtkb60ble_nv_config_t *cfg, const mtkb60ble_nv_config_t *defaults) {
    uint16_t i;
    int16_t latest = -1;
    uint16_t used = 0U;

    if (cfg == 0) {
        return;
    }
    for (i = 0U; i < NV_SLOT_COUNT; ++i) {
        mtkb60ble_nv_config_t candidate;
        memcpy(&candidate, slot_base_ptr(i), sizeof(candidate));
        if (!slot_is_erased((const uint8_t *)&candidate)) {
            used = (uint16_t)(i + 1U);
        }
        if (slot_is_valid(&candidate)) {
            latest = (int16_t)i;
        }
    }
    s_cached_slot_count = used;
    s_slot_count_valid = true;
#ifdef HOST_TEST
    s_sim_scan_count++;
#endif
    if (latest >= 0) {
        memcpy(cfg, slot_base_ptr((uint16_t)latest), sizeof(*cfg));
        if (cfg->version == NV_VERSION_EAGER_DEF) {
            cfg->debounce_flags = NV_DEFAULT_DEB_FLAGS;
        }
        if (cfg->version <= NV_VERSION_FLAT_LAYOUT) {
            cfg->layout_options = (uint16_t)NV_MIGRATE_LAYOUT_OPT(cfg->layout_options);
        }
        cfg->version = NV_VERSION;
        return;
    }
    if (defaults != 0) {
        memcpy(cfg, defaults, sizeof(*cfg));
    } else {
        flash_store_fill_defaults(cfg);
    }
}

uint16_t flash_store_slot_count(void) {
    if (!s_slot_count_valid) {
        return scan_slot_count_hw();
    }
    return s_cached_slot_count;
}

static void prepare_save_copy(mtkb60ble_nv_config_t *dst, const mtkb60ble_nv_config_t *src) {
    memcpy(dst, src, sizeof(*dst));
    dst->magic = NV_MAGIC;
    dst->version = NV_VERSION;
    memset(dst->hdr_pad, 0, sizeof(dst->hdr_pad));
    memset(dst->reserved, 0, sizeof(dst->reserved));
    dst->crc32 = flash_store_compute_crc(dst);
}

bool flash_store_save(const mtkb60ble_nv_config_t *cfg) {
    mtkb60ble_nv_config_t stamped;
    uint16_t used;
    uint16_t next;

    if (cfg == 0) {
        return false;
    }
    prepare_save_copy(&stamped, cfg);
    used = flash_store_slot_count();
    next = used;
    if (next >= NV_SLOT_COUNT) {
        if (!hw_erase_sector3()) {
            s_slot_count_valid = false;
            return false;
        }
        s_cached_slot_count = 0U;
        s_slot_count_valid = true;
        next = 0U;
    }
    if (!hw_write_slot(next, (const uint8_t *)&stamped)) {
        s_slot_count_valid = false;
        return false;
    }
    s_cached_slot_count = (uint16_t)(next + 1U);
    s_slot_count_valid = true;
    return true;
}

bool flash_store_compact_if_nearly_full(const mtkb60ble_nv_config_t *cfg) {
    mtkb60ble_nv_config_t stamped;

    if (cfg == 0) {
        return false;
    }
    if (flash_store_slot_count() < (NV_SLOT_COUNT - 1U)) {
        return true;
    }
    if (!hw_erase_sector3()) {
        s_slot_count_valid = false;
        return false;
    }
    s_cached_slot_count = 0U;
    s_slot_count_valid = true;
    prepare_save_copy(&stamped, cfg);
    if (!hw_write_slot(0U, (const uint8_t *)&stamped)) {
        s_slot_count_valid = false;
        return false;
    }
    s_cached_slot_count = 1U;
    s_slot_count_valid = true;
    return true;
}

bool flash_store_erase_all(void) {
    if (!hw_erase_sector3()) {
        s_slot_count_valid = false;
        return false;
    }
    s_cached_slot_count = 0U;
    s_slot_count_valid = true;
    return true;
}
