#include "bond_store.h"

#include <stddef.h>
#include <string.h>

_Static_assert(sizeof(bond_slot_t) == 120U, "bond_slot_t must be 120 bytes");
_Static_assert(sizeof(bond_record_t) == 376U, "bond_record_t must be 376 bytes");
_Static_assert(offsetof(bond_page_t, name) == 376U, "name must follow the bond record");
_Static_assert(sizeof(bond_page_t) == 396U, "bond_page_t must be 396 bytes");

typedef enum {
    FLASH_ST_IDLE = 0,
    FLASH_ST_ERASE_PENDING,
    FLASH_ST_ERASING,
    FLASH_ST_WRITE_PENDING,
    FLASH_ST_WRITING
} flash_state_t;

static bond_page_t s_page;
static bond_page_t s_stage;
static uint8_t s_cur_page = 0U;
static uint8_t s_target_page = 0U;
static uint8_t s_state = (uint8_t)FLASH_ST_IDLE;
static bool s_dirty = false;
static uint8_t s_err_retries = 0U;
static void mark_dirty(void) {
    s_dirty = true;
    s_err_retries = 0U;
}

static void retry_or_drop(void) {
    if (s_err_retries < BOND_STORE_RETRY_LIMIT) {
        s_err_retries++;
        s_dirty = true;
    } else {
        s_dirty = false;
    }
}

static uint32_t calc_crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFUL;
    size_t i;
    uint8_t bit;

    for (i = 0U; i < len; ++i) {
        crc ^= data[i];
        for (bit = 0U; bit < 8U; ++bit) {
            if ((crc & 1UL) != 0UL) {
                crc = (crc >> 1U) ^ 0xEDB88320UL;
            } else {
                crc >>= 1U;
            }
        }
    }
    return crc ^ 0xFFFFFFFFUL;
}

static bool record_valid(const bond_record_t *rec) {
    uint32_t expected_crc;

    if (rec->magic != BOND_STORE_MAGIC || rec->version != BOND_STORE_VERSION) {
        return false;
    }
    if (rec->active_ch >= BOND_SLOTS || rec->seq == 0UL || rec->seq == 0xFFFFFFFFUL) {
        return false;
    }
    expected_crc = calc_crc32((const uint8_t *)rec, offsetof(bond_record_t, crc32));
    return rec->crc32 == expected_crc;
}

#ifndef HOST_TEST
#include "nrf.h"
#include "nrf_error.h"
#include "nrf_soc.h"

static uint32_t hal_flash_page_erase(uint32_t page_num) {
    return sd_flash_page_erase(page_num);
}

static uint32_t hal_flash_write(uint32_t dst_addr, const uint32_t *src, uint32_t words) {
    return sd_flash_write((uint32_t *)(uintptr_t)dst_addr, src, words);
}

static void hal_flash_read(uint8_t page_idx, bond_page_t *out) {
    const volatile uint8_t *src = (const volatile uint8_t *)(uintptr_t)(NV_FLASH_BASE + ((uint32_t)page_idx * NV_PAGE_SIZE));
    uint8_t *dst = (uint8_t *)out;
    size_t i;

    for (i = 0U; i < sizeof(*out); ++i) {
        dst[i] = src[i];
    }
}

static void nvmc_wait(void) {
    while (NRF_NVMC->READY == NVMC_READY_READY_Busy) {
    }
}

static void hal_flash_rewrite_offline(uint32_t addr, const uint32_t *src, uint32_t words) {
    volatile uint32_t *dst = (volatile uint32_t *)(uintptr_t)addr;
    uint32_t i;

    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Een;
    nvmc_wait();
    NRF_NVMC->ERASEPAGE = addr;
    nvmc_wait();
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Wen;
    nvmc_wait();
    for (i = 0UL; i < words; ++i) {
        dst[i] = src[i];
        nvmc_wait();
    }
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Ren;
    nvmc_wait();
}

static void hal_get_device_addr_words(uint32_t *lo, uint32_t *hi) {
    *lo = NRF_FICR->DEVICEADDR[0];
    *hi = NRF_FICR->DEVICEADDR[1];
}

#else

#define NRF_EVT_FLASH_OPERATION_SUCCESS 2U
#define NRF_EVT_FLASH_OPERATION_ERROR 3U
#define NRF_SUCCESS 0UL
#define NRF_ERROR_BUSY 17UL
#define NRF_ERROR_INTERNAL 1UL

static uint8_t s_mock_flash[NV_PAGE_COUNT * NV_PAGE_SIZE];
static uint32_t s_mock_erase_cnt[NV_PAGE_COUNT];
static uint32_t s_mock_ficr_lo = 0x11223344UL;
static uint32_t s_mock_ficr_hi = 0x55667788UL;
static bool s_mock_fail_next = false;
static bool s_mock_sync_fail = false;
static uint8_t s_mock_busy_count = 0U;

static uint32_t hal_flash_page_erase(uint32_t page_num) {
    uint32_t first_page = NV_FLASH_BASE / NV_PAGE_SIZE;
    uint32_t idx;

    if (page_num < first_page || page_num >= (first_page + NV_PAGE_COUNT)) {
        return 1UL;
    }
    idx = page_num - first_page;
    if (s_mock_busy_count > 0U) {
        s_mock_busy_count--;
        return NRF_ERROR_BUSY;
    }
    if (s_mock_sync_fail) {
        return NRF_ERROR_INTERNAL;
    }
    if (s_mock_fail_next) {
        s_mock_fail_next = false;
        bond_store_on_sys_evt(NRF_EVT_FLASH_OPERATION_ERROR);
        return NRF_SUCCESS;
    }
    memset(&s_mock_flash[idx * NV_PAGE_SIZE], 0xFF, NV_PAGE_SIZE);
    s_mock_erase_cnt[idx]++;
    bond_store_on_sys_evt(NRF_EVT_FLASH_OPERATION_SUCCESS);
    return NRF_SUCCESS;
}

static uint32_t hal_flash_write(uint32_t dst_addr, const uint32_t *src, uint32_t words) {
    uint32_t offset;
    uint32_t bytes = words * 4U;
    uint32_t i;
    const uint8_t *src_b = (const uint8_t *)src;

    if (dst_addr < NV_FLASH_BASE || (dst_addr + bytes) > (NV_FLASH_BASE + ((uint32_t)NV_PAGE_COUNT * NV_PAGE_SIZE))) {
        return 1UL;
    }
    if (s_mock_busy_count > 0U) {
        s_mock_busy_count--;
        return NRF_ERROR_BUSY;
    }
    if (s_mock_sync_fail) {
        return NRF_ERROR_INTERNAL;
    }
    if (s_mock_fail_next) {
        s_mock_fail_next = false;
        bond_store_on_sys_evt(NRF_EVT_FLASH_OPERATION_ERROR);
        return NRF_SUCCESS;
    }
    offset = dst_addr - NV_FLASH_BASE;
    for (i = 0U; i < bytes; ++i) {
        s_mock_flash[offset + i] &= src_b[i];
    }
    bond_store_on_sys_evt(NRF_EVT_FLASH_OPERATION_SUCCESS);
    return NRF_SUCCESS;
}

static void hal_flash_read(uint8_t page_idx, bond_page_t *out) {
    memcpy(out, &s_mock_flash[(uint32_t)page_idx * NV_PAGE_SIZE], sizeof(*out));
}

static void hal_flash_rewrite_offline(uint32_t addr, const uint32_t *src, uint32_t words) {
    uint32_t offset = addr - NV_FLASH_BASE;

    memset(&s_mock_flash[offset], 0xFF, NV_PAGE_SIZE);
    memcpy(&s_mock_flash[offset], src, words * 4U);
    s_mock_erase_cnt[offset / NV_PAGE_SIZE]++;
}

static void hal_get_device_addr_words(uint32_t *lo, uint32_t *hi) {
    *lo = s_mock_ficr_lo;
    *hi = s_mock_ficr_hi;
}

void bond_store_test_reset(bool wipe_flash) {
    if (wipe_flash) {
        memset(s_mock_flash, 0xFF, sizeof(s_mock_flash));
        memset(s_mock_erase_cnt, 0, sizeof(s_mock_erase_cnt));
    }
    s_mock_fail_next = false;
    s_mock_sync_fail = false;
    s_mock_busy_count = 0U;
    s_cur_page = 0U;
    s_target_page = 0U;
    s_state = (uint8_t)FLASH_ST_IDLE;
    s_dirty = false;
    s_err_retries = 0U;
    memset(&s_page, 0, sizeof(s_page));
    memset(&s_stage, 0, sizeof(s_stage));
}

void bond_store_test_set_ficr_addr(uint32_t lo, uint32_t hi) {
    s_mock_ficr_lo = lo;
    s_mock_ficr_hi = hi;
}

void bond_store_test_set_fail_next_op(bool fail) {
    s_mock_fail_next = fail;
}

void bond_store_test_set_sync_fail(bool fail) {
    s_mock_sync_fail = fail;
}

void bond_store_test_set_busy_count(uint8_t count) {
    s_mock_busy_count = count;
}

uint8_t *bond_store_test_flash_ptr(void) {
    return s_mock_flash;
}

uint32_t bond_store_test_erase_count(uint8_t page_idx) {
    return (page_idx < NV_PAGE_COUNT) ? s_mock_erase_cnt[page_idx] : 0UL;
}

uint8_t bond_store_test_current_page(void) {
    return s_cur_page;
}

#endif

static void start_commit(void) {
    s_target_page = (uint8_t)((s_cur_page + 1U) % NV_PAGE_COUNT);
    s_page.bonds.magic = BOND_STORE_MAGIC;
    s_page.bonds.version = BOND_STORE_VERSION;
    if (s_page.bonds.active_ch >= BOND_SLOTS) {
        s_page.bonds.active_ch = 0U;
    }
    s_page.bonds.seq++;
    if (s_page.bonds.seq == 0UL || s_page.bonds.seq == 0xFFFFFFFFUL) {
        s_page.bonds.seq = 1UL;
    }
    s_page.bonds.crc32 = calc_crc32((const uint8_t *)&s_page.bonds, offsetof(bond_record_t, crc32));
    s_page.name_crc32 = calc_crc32(s_page.name, sizeof(s_page.name));
    s_stage = s_page;
    s_dirty = false;
    s_state = (uint8_t)FLASH_ST_ERASE_PENDING;
}

void bond_store_init(void) {
    bond_page_t tmp;
    uint32_t best_seq = 0UL;
    uint8_t best_page = 0U;
    bool found = false;
    uint8_t i;

    s_state = (uint8_t)FLASH_ST_IDLE;
    s_dirty = false;
    s_err_retries = 0U;

    for (i = 0U; i < NV_PAGE_COUNT; ++i) {
        hal_flash_read(i, &tmp);
        if (record_valid(&tmp.bonds) && (!found || tmp.bonds.seq > best_seq)) {
            s_page = tmp;
            best_seq = tmp.bonds.seq;
            best_page = i;
            found = true;
        }
    }

    if (found) {
        s_cur_page = best_page;
        if (s_page.name_crc32 != calc_crc32(s_page.name, sizeof(s_page.name))) {
            memset(s_page.name, 0, sizeof(s_page.name));
        }
    } else {
        memset(&s_page, 0, sizeof(s_page));
        s_page.bonds.magic = BOND_STORE_MAGIC;
        s_page.bonds.version = BOND_STORE_VERSION;
        s_page.bonds.active_ch = 0U;
        s_page.bonds.seq = 0UL;
        s_cur_page = NV_PAGE_COUNT - 1U;
    }
}

void bond_store_poll(void) {
    uint32_t first_page = NV_FLASH_BASE / NV_PAGE_SIZE;
    uint32_t err;

    if (s_state == (uint8_t)FLASH_ST_IDLE) {
        if (!s_dirty) {
            return;
        }
        start_commit();
    }
    if (s_state == (uint8_t)FLASH_ST_ERASE_PENDING) {
        s_state = (uint8_t)FLASH_ST_ERASING;
        err = hal_flash_page_erase(first_page + (uint32_t)s_target_page);
        if (err == NRF_ERROR_BUSY) {
            s_state = (uint8_t)FLASH_ST_ERASE_PENDING;
        } else if (err != NRF_SUCCESS) {
            s_state = (uint8_t)FLASH_ST_IDLE;
            retry_or_drop();
        }
        return;
    }
    if (s_state == (uint8_t)FLASH_ST_WRITE_PENDING) {
        uint32_t dst = NV_FLASH_BASE + ((uint32_t)s_target_page * NV_PAGE_SIZE);
        s_state = (uint8_t)FLASH_ST_WRITING;
        err = hal_flash_write(dst, (const uint32_t *)&s_stage, (uint32_t)(sizeof(s_stage) / 4U));
        if (err == NRF_ERROR_BUSY) {
            s_state = (uint8_t)FLASH_ST_WRITE_PENDING;
        } else if (err != NRF_SUCCESS) {
            s_state = (uint8_t)FLASH_ST_IDLE;
            retry_or_drop();
        }
    }
}

void bond_store_on_sys_evt(uint32_t evt_id) {
    if (evt_id == NRF_EVT_FLASH_OPERATION_SUCCESS) {
        if (s_state == (uint8_t)FLASH_ST_ERASING) {
            uint32_t dst = NV_FLASH_BASE + ((uint32_t)s_target_page * NV_PAGE_SIZE);
            uint32_t err;
            s_state = (uint8_t)FLASH_ST_WRITING;
            err = hal_flash_write(dst, (const uint32_t *)&s_stage, (uint32_t)(sizeof(s_stage) / 4U));
            if (err == NRF_ERROR_BUSY) {
                s_state = (uint8_t)FLASH_ST_WRITE_PENDING;
            } else if (err != NRF_SUCCESS) {
                s_state = (uint8_t)FLASH_ST_IDLE;
                retry_or_drop();
            }
        } else if (s_state == (uint8_t)FLASH_ST_WRITING) {
            s_cur_page = s_target_page;
            s_state = (uint8_t)FLASH_ST_IDLE;
            s_err_retries = 0U;
        }
    } else if (evt_id == NRF_EVT_FLASH_OPERATION_ERROR) {
        if (s_state == (uint8_t)FLASH_ST_ERASING || s_state == (uint8_t)FLASH_ST_WRITING) {
            s_state = (uint8_t)FLASH_ST_IDLE;
            retry_or_drop();
        }
    }
}

void bond_store_commit_offline(void) {
    if (!bond_store_is_busy()) {
        return;
    }
    start_commit();
    hal_flash_rewrite_offline(NV_FLASH_BASE + ((uint32_t)s_target_page * NV_PAGE_SIZE),
                              (const uint32_t *)&s_stage, (uint32_t)(sizeof(s_stage) / 4U));
    s_cur_page = s_target_page;
    s_state = (uint8_t)FLASH_ST_IDLE;
}

const uint8_t *bond_store_get_name(void) {
    return s_page.name;
}

void bond_store_set_name(const uint8_t name[BLE_NAME_MAX]) {
    if (name == 0 || memcmp(s_page.name, name, sizeof(s_page.name)) == 0) {
        return;
    }
    memcpy(s_page.name, name, sizeof(s_page.name));
    mark_dirty();
}

bool bond_store_is_busy(void) {
    return (s_state != (uint8_t)FLASH_ST_IDLE) || s_dirty;
}

uint8_t bond_store_get_active_ch(void) {
    return (s_page.bonds.active_ch < BOND_SLOTS) ? s_page.bonds.active_ch : 0U;
}

void bond_store_set_active_ch(uint8_t ch) {
    if (ch >= BOND_SLOTS || s_page.bonds.active_ch == ch) {
        return;
    }
    s_page.bonds.active_ch = ch;
    mark_dirty();
}

const bond_slot_t *bond_store_get_slot(uint8_t ch) {
    if (ch >= BOND_SLOTS) {
        return 0;
    }
    return &s_page.bonds.slots[ch];
}

void bond_store_set_slot(uint8_t ch, const bond_slot_t *slot) {
    if (ch >= BOND_SLOTS || slot == 0) {
        return;
    }
    s_page.bonds.slots[ch] = *slot;
    mark_dirty();
}

void bond_store_update_sys_attr(uint8_t ch, const uint8_t *data, uint16_t len) {
    bond_slot_t *slot;

    if (ch >= BOND_SLOTS || data == 0 || len == 0U || len > BOND_SYS_ATTR_MAX) {
        return;
    }
    slot = &s_page.bonds.slots[ch];
    if (slot->valid == 0U) {
        return;
    }
    if (slot->sys_attr_len == (uint8_t)len && memcmp(slot->sys_attr, data, len) == 0) {
        return;
    }
    memset(slot->sys_attr, 0, sizeof(slot->sys_attr));
    memcpy(slot->sys_attr, data, len);
    slot->sys_attr_len = (uint8_t)len;
    mark_dirty();
}

void bond_store_clear_slot(uint8_t ch) {
    if (ch >= BOND_SLOTS) {
        return;
    }
    memset(&s_page.bonds.slots[ch], 0, sizeof(bond_slot_t));
    mark_dirty();
}

uint8_t bond_store_get_salt(uint8_t ch) {
    const bond_slot_t *slot = bond_store_get_slot(ch);

    return (slot != 0) ? slot->reserved[0] : 0U;
}

void bond_store_get_channel_addr(uint8_t ch, uint8_t out_addr[6]) {
    bond_store_get_channel_addr_salted(ch, bond_store_get_salt(ch), out_addr);
}

void bond_store_get_channel_addr_salted(uint8_t ch, uint8_t salt, uint8_t out_addr[6]) {
    uint32_t lo;
    uint32_t hi;
    uint32_t salt_lo;
    uint32_t salt_hi;
    uint8_t c = (ch < BOND_SLOTS) ? ch : 0U;

    if (out_addr == 0) {
        return;
    }
    hal_get_device_addr_words(&lo, &hi);
    salt_lo = (uint32_t)(c + 1U) * 0xA53C5A3CUL;
    salt_hi = (uint32_t)(c + 1U) * 0x13572468UL;
    lo ^= salt_lo;
    hi ^= salt_hi;
    out_addr[0] = (uint8_t)(lo & 0xFFUL);
    out_addr[1] = (uint8_t)((lo >> 8U) & 0xFFUL);
    out_addr[2] = (uint8_t)((lo >> 16U) & 0xFFUL);
    out_addr[3] = (uint8_t)(((lo >> 24U) & 0xFFUL) ^ salt);
    out_addr[4] = (uint8_t)(hi & 0xFFUL);
    out_addr[5] = (uint8_t)(((hi >> 8U) & 0x3FUL) | 0xC0U);
}

uint32_t bond_store_seq(void) {
    return s_page.bonds.seq;
}
