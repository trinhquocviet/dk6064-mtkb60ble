#include "hal/flash_store.h"
#include "keyboard/keymap.h"
#include <string.h>

#ifdef HOST_TEST
static uint8_t s_sim_flash[DK6064_NV_FLASH_SIZE];
static bool s_sim_inited = false;
static const uint8_t *nv_base_ptr(void) {
    if (!s_sim_inited) {
        memset(s_sim_flash, 0xFF, sizeof(s_sim_flash));
        s_sim_inited = true;
    }
    return s_sim_flash;
}
void flash_store_test_reset_backing(void) {
    memset(s_sim_flash, 0xFF, sizeof(s_sim_flash));
    s_sim_inited = true;
}
void flash_store_test_write_raw_slot(uint16_t slot_idx, const dk6064_nv_config_t *raw_slot) {
    memcpy(&s_sim_flash[(uint32_t)slot_idx * sizeof(dk6064_nv_config_t)], raw_slot, sizeof(*raw_slot));
    s_sim_inited = true;
}
#else
#include "stm32f4xx.h"
static const uint8_t *nv_base_ptr(void) {
    return (const uint8_t *)DK6064_NV_FLASH_BASE;
}
#endif

#define NV_SLOT_SIZE   sizeof(dk6064_nv_config_t)
#define NV_SLOT_COUNT  ((uint16_t)(DK6064_NV_FLASH_SIZE / NV_SLOT_SIZE))

uint32_t flash_store_crc32(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFFFFFUL;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint32_t b = 0; b < 8U; b++) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1UL));
            crc = (crc >> 1) ^ (0xEDB88320UL & mask);
        }
    }
    return ~crc;
}

static bool slot_is_valid(const dk6064_nv_config_t *slot) {
    if (slot->magic != DK6064_NV_MAGIC ||
        (slot->version < 1U || slot->version > DK6064_NV_VERSION)) {
        return false;
    }
    uint32_t expected = flash_store_crc32((const uint8_t *)slot, sizeof(*slot) - sizeof(uint32_t));
    return slot->crc32 == expected;
}

static bool slot_is_erased(const uint8_t *raw) {
    for (uint32_t i = 0; i < NV_SLOT_SIZE; i++) {
        if (raw[i] != 0xFFU) return false;
    }
    return true;
}

#ifndef HOST_TEST
static void flash_flush_dcache(void) {
    FLASH->ACR &= ~FLASH_ACR_DCEN;
    FLASH->ACR |= FLASH_ACR_DCRST;
    FLASH->ACR &= ~FLASH_ACR_DCRST;
    FLASH->ACR |= FLASH_ACR_DCEN;
}

static void flash_unlock(void) {
    if (FLASH->CR & FLASH_CR_LOCK) {
        FLASH->KEYR = 0x45670123UL;
        FLASH->KEYR = 0xCDEF89ABUL;
    }
}

static void flash_lock(void) {
    FLASH->CR |= FLASH_CR_LOCK;
}

static void flash_wait_busy(void) {
    while (FLASH->SR & FLASH_SR_BSY) {}
}

static bool hw_erase_sector3(void) {
    flash_wait_busy();
    flash_unlock();
    FLASH->SR = FLASH_SR_EOP | FLASH_SR_SOP | FLASH_SR_WRPERR |
                FLASH_SR_PGAERR | FLASH_SR_PGPERR | FLASH_SR_PGSERR;
    /* PSIZE = 0 (x8 parallelism) works across all VDD down to 1.7V */
    FLASH->CR = (DK6064_NV_FLASH_SECTOR << FLASH_CR_SNB_Pos) | FLASH_CR_SER;
    FLASH->CR |= FLASH_CR_STRT;
    flash_wait_busy();
    bool ok = (FLASH->SR & (FLASH_SR_SOP | FLASH_SR_WRPERR | FLASH_SR_PGAERR | FLASH_SR_PGPERR | FLASH_SR_PGSERR)) == 0U;
    FLASH->CR &= ~(FLASH_CR_SER | FLASH_CR_SNB_Msk);
    flash_lock();
    flash_flush_dcache();
    return ok;
}

static bool hw_write_slot(uint32_t dst_addr, const dk6064_nv_config_t *slot) {
    const uint8_t *bytes = (const uint8_t *)slot;
    uint32_t byte_count = (uint32_t)sizeof(*slot);
    flash_wait_busy();
    flash_unlock();
    FLASH->SR = FLASH_SR_EOP | FLASH_SR_SOP | FLASH_SR_WRPERR |
                FLASH_SR_PGAERR | FLASH_SR_PGPERR | FLASH_SR_PGSERR;
    /* PSIZE = 0 (x8 parallelism) for full battery voltage range */
    FLASH->CR = FLASH_CR_PG;
    for (uint32_t i = 0; i < byte_count; i++) {
        *(volatile uint8_t *)(dst_addr + i) = bytes[i];
        flash_wait_busy();
    }
    bool ok = (FLASH->SR & (FLASH_SR_SOP | FLASH_SR_WRPERR | FLASH_SR_PGAERR | FLASH_SR_PGPERR | FLASH_SR_PGSERR)) == 0U;
    FLASH->CR &= ~FLASH_CR_PG;
    flash_lock();
    flash_flush_dcache();
    return ok && (memcmp((const void *)dst_addr, slot, sizeof(*slot)) == 0);
}
#else
static bool hw_erase_sector3(void) {
    memset(s_sim_flash, 0xFF, sizeof(s_sim_flash));
    return true;
}
static bool hw_write_slot(uint32_t offset, const dk6064_nv_config_t *slot) {
    memcpy(&s_sim_flash[offset], slot, sizeof(*slot));
    return true;
}
#endif

uint16_t flash_store_slot_count(void) {
    const uint8_t *base = nv_base_ptr();
    uint16_t used = 0U;
    for (uint16_t i = 0; i < NV_SLOT_COUNT; i++) {
        if (!slot_is_erased(base + (uint32_t)i * NV_SLOT_SIZE)) {
            used++;
        }
    }
    return used;
}

void flash_store_load(dk6064_nv_config_t *cfg, const dk6064_nv_config_t *defaults) {
    const uint8_t *base = nv_base_ptr();
    const dk6064_nv_config_t *latest = NULL;

    for (uint16_t i = 0; i < NV_SLOT_COUNT; i++) {
        const dk6064_nv_config_t *slot = (const dk6064_nv_config_t *)(base + (uint32_t)i * NV_SLOT_SIZE);
        if (slot_is_valid(slot)) {
            latest = slot;
        }
    }

    if (latest != NULL) {
        memcpy(cfg, latest, sizeof(*cfg));
        if (cfg->version == 1U) {
            /* v1 -> v2: Fn+CapsLock default KC_CAPS becomes soft-lock command (F15, migrated to USER below) */
            if (cfg->keymap[1][2][0] == 0x0039U) {
                cfg->keymap[1][2][0] = 0x006AU;
            }
            cfg->version = 2U;
        }
        if (cfg->version == 2U) {
            /* v2 -> v3: legacy F-key commands -> v5 USER codes, ISO keys */
            keymap_migrate_nv_v2_to_v3(cfg);
            cfg->version = 3U;
        }
        if (cfg->version == 3U) {
            /* v3 -> v4: Vial 5 -> Vial 6 keycode numbering */
            keymap_migrate_nv_v3_to_v4(cfg);
            cfg->host_mode = 0U;
            cfg->version = DK6064_NV_VERSION;
        }
        if (cfg->host_mode > 1U) {
            cfg->host_mode = 0U;
        }
        if (cfg->version == DK6064_NV_VERSION) {
            cfg->crc32 = flash_store_crc32((const uint8_t *)cfg, sizeof(*cfg) - sizeof(uint32_t));
        }
    } else {
        memcpy(cfg, defaults, sizeof(*cfg));
        cfg->magic = DK6064_NV_MAGIC;
        cfg->version = DK6064_NV_VERSION;
        cfg->host_mode = 0U;
        cfg->reserved2 = 0U;
        cfg->crc32 = flash_store_crc32((const uint8_t *)cfg, sizeof(*cfg) - sizeof(uint32_t));
    }
}

bool flash_store_save(const dk6064_nv_config_t *cfg_in) {
    static dk6064_nv_config_t s_staged;
    memcpy(&s_staged, cfg_in, sizeof(s_staged));
    s_staged.magic = DK6064_NV_MAGIC;
    s_staged.version = DK6064_NV_VERSION;
    if (s_staged.host_mode > 1U) s_staged.host_mode = 0U;
    s_staged.reserved2 = 0U;
    s_staged.crc32 = flash_store_crc32((const uint8_t *)&s_staged, sizeof(s_staged) - sizeof(uint32_t));

    const uint8_t *base = nv_base_ptr();
    int32_t free_idx = -1;
    for (uint16_t i = 0; i < NV_SLOT_COUNT; i++) {
        if (slot_is_erased(base + (uint32_t)i * NV_SLOT_SIZE)) {
            free_idx = (int32_t)i;
            break;
        }
    }

    if (free_idx < 0) {
        if (!hw_erase_sector3()) {
            return false;
        }
        free_idx = 0;
    }

#ifdef HOST_TEST
    uint32_t target = (uint32_t)free_idx * (uint32_t)NV_SLOT_SIZE;
#else
    uint32_t target = DK6064_NV_FLASH_BASE + (uint32_t)free_idx * (uint32_t)NV_SLOT_SIZE;
#endif
    return hw_write_slot(target, &s_staged);
}

bool flash_store_erase_all(void) {
    return hw_erase_sector3();
}
