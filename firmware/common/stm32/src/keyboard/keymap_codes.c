#include "keyboard/keymap_internal.h"

uint8_t km_mod5_to_hid_mask(uint8_t mod5) {
    uint8_t m = mod5 & 0x0FU;
    if ((mod5 & 0x10U) != 0U) {
        return (uint8_t)(m << 4U);
    }
    return m;
}

uint8_t km_qk_mods_hid_mask(uint16_t kc) {
    uint8_t m = km_mod5_to_hid_mask((uint8_t)(kc >> 8U));
    uint8_t base = (uint8_t)(kc & 0xFFU);
    if (base >= 0xE0U && base <= 0xE7U) {
        m |= (uint8_t)(1U << (base - 0xE0U));
    }
    return m;
}

uint16_t km_consumer_qmk_to_hid(uint8_t qmk_kc) {
    switch (qmk_kc) {
        case 0xA8U: return 0x00E2U;
        case 0xA9U: return 0x00E9U;
        case 0xAAU: return 0x00EAU;
        case 0xABU: return 0x00B5U;
        case 0xACU: return 0x00B6U;
        case 0xADU: return 0x00B7U;
        case 0xAEU: return 0x00CDU;
        case 0xAFU: return 0x0183U;
        case 0xB0U: return 0x00B8U;
        case 0xB1U: return 0x018AU;
        case 0xB2U: return 0x0192U;
        case 0xB3U: return 0x0194U;
        case 0xB4U: return 0x0221U;
        case 0xB5U: return 0x0223U;
        case 0xB6U: return 0x0224U;
        case 0xB7U: return 0x0225U;
        case 0xB8U: return 0x0226U;
        case 0xB9U: return 0x0227U;
        case 0xBAU: return 0x022AU;
        case 0xBBU: return 0x00B3U;
        case 0xBCU: return 0x00B4U;
        case 0xBDU: return 0x006FU;
        case 0xBEU: return 0x0070U;
        case 0xC1U: return 0x029FU;
        case 0xC2U: return 0x02A0U;
        default:    return 0U;
    }
}

uint16_t km_system_qmk_to_hid(uint8_t qmk_kc) {
    switch (qmk_kc) {
        case 0xA5U: return 0x0081U;
        case 0xA6U: return 0x0082U;
        case 0xA7U: return 0x0083U;
        default:    return 0U;
    }
}

bool km_ascii_to_hid(uint8_t ch, uint8_t *kc_out, uint8_t *mods_out) {
    if (ch >= (uint8_t)'a' && ch <= (uint8_t)'z') {
        *kc_out = (uint8_t)(0x04U + (ch - (uint8_t)'a'));
        *mods_out = 0U;
        return true;
    }
    if (ch >= (uint8_t)'A' && ch <= (uint8_t)'Z') {
        *kc_out = (uint8_t)(0x04U + (ch - (uint8_t)'A'));
        *mods_out = 0x02U;
        return true;
    }
    if (ch >= (uint8_t)'1' && ch <= (uint8_t)'9') {
        *kc_out = (uint8_t)(0x1EU + (ch - (uint8_t)'1'));
        *mods_out = 0U;
        return true;
    }
    *mods_out = 0U;
    switch (ch) {
        case '0':   *kc_out = 0x27U; return true;
        case ' ':   *kc_out = 0x2CU; return true;
        case 0x08U: *kc_out = 0x2AU; return true;
        case '\t':  *kc_out = 0x2BU; return true;
        case '\n':  *kc_out = 0x28U; return true;
        case 0x1BU: *kc_out = 0x29U; return true;
        case 0x7FU: *kc_out = 0x4CU; return true;
        case '-':   *kc_out = 0x2DU; return true;
        case '=':   *kc_out = 0x2EU; return true;
        case '[':   *kc_out = 0x2FU; return true;
        case ']':   *kc_out = 0x30U; return true;
        case '\\':  *kc_out = 0x31U; return true;
        case ';':   *kc_out = 0x33U; return true;
        case '\'':  *kc_out = 0x34U; return true;
        case '`':   *kc_out = 0x35U; return true;
        case ',':   *kc_out = 0x36U; return true;
        case '.':   *kc_out = 0x37U; return true;
        case '/':   *kc_out = 0x38U; return true;
        default:    break;
    }
    *mods_out = 0x02U;
    switch (ch) {
        case '!': *kc_out = 0x1EU; return true;
        case '@': *kc_out = 0x1FU; return true;
        case '#': *kc_out = 0x20U; return true;
        case '$': *kc_out = 0x21U; return true;
        case '%': *kc_out = 0x22U; return true;
        case '^': *kc_out = 0x23U; return true;
        case '&': *kc_out = 0x24U; return true;
        case '*': *kc_out = 0x25U; return true;
        case '(': *kc_out = 0x26U; return true;
        case ')': *kc_out = 0x27U; return true;
        case '_': *kc_out = 0x2DU; return true;
        case '+': *kc_out = 0x2EU; return true;
        case '{': *kc_out = 0x2FU; return true;
        case '}': *kc_out = 0x30U; return true;
        case '|': *kc_out = 0x31U; return true;
        case ':': *kc_out = 0x33U; return true;
        case '"': *kc_out = 0x34U; return true;
        case '~': *kc_out = 0x35U; return true;
        case '<': *kc_out = 0x36U; return true;
        case '>': *kc_out = 0x37U; return true;
        case '?': *kc_out = 0x38U; return true;
        default:  *kc_out = 0U; *mods_out = 0U; return false;
    }
}
