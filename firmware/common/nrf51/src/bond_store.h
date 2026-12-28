#ifndef BOND_STORE_H
#define BOND_STORE_H

#include "nrf51_common.h"

#include <stdbool.h>
#include <stdint.h>

#define BOND_STORE_MAGIC 0x4D54424EU
#define BOND_STORE_VERSION 1U

typedef struct {
    uint8_t valid;
    uint8_t addr_type;
    uint8_t peer_addr[6];
    uint8_t ltk[16];
    uint16_t ediv;
    uint8_t rand[8];
    uint8_t key_size;
    uint8_t enc_flags;
    uint8_t peer_irk[16];
    uint8_t sys_attr_len;
    uint8_t reserved[3];
    uint8_t sys_attr[BOND_SYS_ATTR_MAX];
} bond_slot_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint8_t active_ch;
    uint8_t reserved;
    uint32_t seq;
    bond_slot_t slots[BOND_SLOTS];
    uint32_t crc32;
} bond_record_t;

typedef struct {
    bond_record_t bonds;
    uint8_t name[BLE_NAME_MAX];
    uint32_t name_crc32;
} bond_page_t;

void bond_store_init(void);
void bond_store_poll(void);
void bond_store_on_sys_evt(uint32_t evt_id);
bool bond_store_is_busy(void);

uint8_t bond_store_get_active_ch(void);
void bond_store_set_active_ch(uint8_t ch);
const bond_slot_t *bond_store_get_slot(uint8_t ch);
void bond_store_set_slot(uint8_t ch, const bond_slot_t *slot);
void bond_store_update_sys_attr(uint8_t ch, const uint8_t *data, uint16_t len);
void bond_store_clear_slot(uint8_t ch);
void bond_store_get_channel_addr(uint8_t ch, uint8_t out_addr[6]);
void bond_store_get_channel_addr_salted(uint8_t ch, uint8_t salt, uint8_t out_addr[6]);
uint8_t bond_store_get_salt(uint8_t ch);
uint32_t bond_store_seq(void);
const uint8_t *bond_store_get_name(void);
void bond_store_set_name(const uint8_t name[BLE_NAME_MAX]);
void bond_store_commit_offline(void);

#ifdef HOST_TEST
void bond_store_test_reset(bool wipe_flash);
void bond_store_test_set_ficr_addr(uint32_t lo, uint32_t hi);
void bond_store_test_set_fail_next_op(bool fail);
void bond_store_test_set_busy_count(uint8_t count);
void bond_store_test_set_sync_fail(bool fail);
uint8_t *bond_store_test_flash_ptr(void);
uint32_t bond_store_test_erase_count(uint8_t page_idx);
uint8_t bond_store_test_current_page(void);
#endif

#endif
