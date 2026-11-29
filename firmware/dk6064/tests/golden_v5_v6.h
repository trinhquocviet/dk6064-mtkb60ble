#ifndef TESTS_GOLDEN_V5_V6_H
#define TESTS_GOLDEN_V5_V6_H

#include <stdint.h>

typedef struct {
    uint16_t v5;
    uint16_t v6;
} golden_v5_v6_t;

/* Golden vectors matching Vial protocol 5 -> protocol 6 keycodes (vial-gui keycodes_v5/v6.py) */
static const golden_v5_v6_t k_golden_v5_v6[] = {
    /* Basic & consumer / system */
    { 0x0000U, 0x0000U }, /* KC_NO */
    { 0x0001U, 0x0001U }, /* KC_TRNS */
    { 0x0004U, 0x0004U }, /* KC_A */
    { 0x00E0U, 0x00E0U }, /* KC_LCTRL */
    { 0x00A5U, 0x00A5U }, /* KC_PWR */
    { 0x00A8U, 0x00A8U }, /* KC_MUTE */
    { 0x00BDU, 0x00BDU }, /* KC_BRIU */
    { 0x00C1U, 0x00C1U }, /* KC_MCTL */
    { 0x00C2U, 0x00C2U }, /* KC_LPAD */

    /* Mouse keys: v5 0xF0..0xFF -> v6 0xCD..0xDF */
    { 0x00F0U, 0x00CDU }, /* KC_MS_U */
    { 0x00F1U, 0x00CEU }, /* KC_MS_D */
    { 0x00F2U, 0x00CFU }, /* KC_MS_L */
    { 0x00F3U, 0x00D0U }, /* KC_MS_R */
    { 0x00F4U, 0x00D1U }, /* KC_BTN1 */
    { 0x00F8U, 0x00D5U }, /* KC_BTN5 */
    { 0x00F9U, 0x00D9U }, /* KC_WH_U */
    { 0x00FCU, 0x00DCU }, /* KC_WH_R */
    { 0x00FDU, 0x00DDU }, /* KC_ACL0 */
    { 0x00FFU, 0x00DFU }, /* KC_ACL2 */

    /* QK_MODS & LT */
    { 0x0104U, 0x0104U }, /* LCTL(KC_A) */
    { 0x01F0U, 0x01CDU }, /* LCTL(KC_MS_U) */
    { 0x4104U, 0x4104U }, /* LT(1, KC_A) */
    { 0x41F4U, 0x41D1U }, /* LT(1, KC_BTN1) */

    /* Layer actions */
    { 0x5010U, 0x5200U }, /* TO(0) */
    { 0x5011U, 0x5201U }, /* TO(1) */
    { 0x5101U, 0x5221U }, /* MO(1) */
    { 0x5202U, 0x5242U }, /* DF(2) */
    { 0x5303U, 0x5263U }, /* TG(3) */
    { 0x5404U, 0x5284U }, /* OSL(4) */
    { 0x5501U, 0x52A1U }, /* OSM(MOD_LCTL) */
    { 0x5804U, 0x52C4U }, /* TT(4) */

    /* Bootloader & EEPROM */
    { 0x5C00U, 0x7C00U }, /* QK_BOOT */
    { 0x5CDFU, 0x7C03U }, /* QK_CLEAR_EEPROM */

    /* Custom USER00..USER15 */
    { 0x5F80U, 0x7E00U }, /* USER00 */
    { 0x5F88U, 0x7E08U }, /* USER08 */
    { 0x5F8FU, 0x7E0FU }, /* USER15 */

    /* Mod-Tap: v5 0x6000..0x7FFF -> v6 0x2000..0x3FFF */
    { 0x6104U, 0x2104U }, /* MT(MOD_LCTL, KC_A) */
    { 0x61F0U, 0x21CDU }, /* MT(MOD_LCTL, KC_MS_U) */

    /* Unmapped v5 -> 0x0000 */
    { 0x5C16U, 0x0000U }, /* KC_GESC */
};

#endif /* TESTS_GOLDEN_V5_V6_H */
