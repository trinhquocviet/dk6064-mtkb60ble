#include "rf24_core.h"

#include <string.h>

static bool nv_state_valid(const rf24_nv_state_t *nv) {
    uint32_t expected_crc;

    if (nv == NULL) {
        return false;
    }
    if (nv->magic != RF24_NV_MAGIC || (nv->version != 1U && nv->version != RF24_NV_VERSION)) {
        return false;
    }
    expected_crc = rf24_crc32(nv, offsetof(rf24_nv_state_t, crc32));
    return nv->crc32 == expected_crc;
}

static void build_nv_from_core(const rf24_core_t *core, rf24_nv_state_t *out) {
    memset(out, 0, sizeof(*out));
    out->magic = RF24_NV_MAGIC;
    out->version = RF24_NV_VERSION;
    out->rx_type = (uint8_t)core->rx_type;
    out->mode_rf24 = core->saved_mode_rf24 ? 1U : 0U;
#if !RF24_RECEIVER_OLD
    if (core->unifying.paired) {
        out->paired = 1U;
        memcpy(out->rf_addr, core->unifying.rf_addr, RF24_ADDR_LEN);
        memcpy(out->link_key, core->unifying.link_key, RF24_KEY_LEN);
        memcpy(out->dev_wpid, core->pair_cfg.dev_wpid, 2U);
        memcpy(out->rx_wpid, core->unifying.rx_wpid, 2U);
        out->counter_checkpoint = core->unifying.counter_checkpoint;
    }
#endif
    out->crc32 = rf24_crc32(out, offsetof(rf24_nv_state_t, crc32));
}

static rf24_err_t init_active_backend(rf24_core_t *core, const rf24_nv_state_t *nv) {
#if RF24_RECEIVER_OLD
    (void)nv;
    return legacy_init(&core->legacy, &core->hal);
#else
    return unifying_init(&core->unifying, &core->hal, &core->pair_cfg, nv);
#endif
}

#if RF24_RECEIVER_OLD
rf24_err_t rf24_core_init(rf24_core_t *core,
                          const rf24_hal_t *hal,
                          const void *unused_cfg) {
#else
rf24_err_t rf24_core_init(rf24_core_t *core,
                          const rf24_hal_t *hal,
                          const unifying_pair_cfg_t *pair_cfg) {
#endif
    rf24_nv_state_t nv;
    bool have_nv = false;
    rf24_err_t err;

#if RF24_RECEIVER_OLD
    (void)unused_cfg;
    if (core == NULL || !rf24_hal_valid(hal)) {
        return RF24_ERR_INVALID_ARG;
    }
#else
    if (core == NULL || !rf24_hal_valid(hal) || pair_cfg == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
#endif
    memset(core, 0, sizeof(*core));
    core->hal = *hal;
#if RF24_RECEIVER_OLD
    core->rx_type = RF24_RX_LEGACY;
#else
    core->pair_cfg = *pair_cfg;
    core->rx_type = RF24_RX_LOGITECH_UNIFYING;
#endif

    memset(&nv, 0, sizeof(nv));
    if (core->hal.store_load(core->hal.ctx, &nv) == RF24_OK && nv_state_valid(&nv)) {
        have_nv = true;
        core->saved_mode_rf24 = (nv.version >= 2U && nv.mode_rf24 == 1U);
    } else {
        rf24_secure_zero(&nv, sizeof(nv));
    }

    err = init_active_backend(core, have_nv ? &nv : NULL);
    rf24_secure_zero(&nv, sizeof(nv));
    if (err != RF24_OK) {
        return err;
    }

    core->initialized = true;
    core->backend_ready = true;
    rf24_hal_log(&core->hal, RF24_LOG_INIT, (int32_t)core->rx_type);
    return RF24_OK;
}

rf24_err_t rf24_core_set_saved_mode(rf24_core_t *core, bool mode_rf24) {
    rf24_nv_state_t nv;
    rf24_err_t err;
    bool prev_mode;

    if (core == NULL || !core->initialized) {
        return RF24_ERR_INVALID_STATE;
    }
    if (core->saved_mode_rf24 == mode_rf24) {
        return RF24_OK;
    }

    prev_mode = core->saved_mode_rf24;
    core->saved_mode_rf24 = mode_rf24;
#if !RF24_RECEIVER_OLD
    core->unifying.mode_rf24 = mode_rf24;
#endif
    build_nv_from_core(core, &nv);
    err = core->hal.store_save(core->hal.ctx, &nv);
    rf24_secure_zero(&nv, sizeof(nv));
    if (err != RF24_OK) {
        core->saved_mode_rf24 = prev_mode;
#if !RF24_RECEIVER_OLD
        core->unifying.mode_rf24 = prev_mode;
#endif
        return RF24_ERR_STORAGE;
    }
    rf24_hal_log(&core->hal, RF24_LOG_MODE_SET, mode_rf24 ? 1 : 0);
    return RF24_OK;
}

bool rf24_core_saved_mode(const rf24_core_t *core) {
    if (core == NULL || !core->initialized) {
        return false;
    }
    return core->saved_mode_rf24;
}

rf24_rx_type_t rf24_core_get_rx_type(const rf24_core_t *core) {
    (void)core;
#if RF24_RECEIVER_OLD
    return RF24_RX_LEGACY;
#else
    return RF24_RX_LOGITECH_UNIFYING;
#endif
}

rf24_err_t rf24_core_start_pairing(rf24_core_t *core) {
    if (core == NULL || !core->initialized || !core->backend_ready) {
        return RF24_ERR_INVALID_STATE;
    }
#if RF24_RECEIVER_OLD
    return RF24_ERR_UNSUPPORTED;
#else
    return unifying_start_pairing(&core->unifying);
#endif
}

rf24_err_t rf24_core_cancel_pairing(rf24_core_t *core) {
    if (core == NULL || !core->initialized || !core->backend_ready) {
        return RF24_ERR_INVALID_STATE;
    }
#if RF24_RECEIVER_OLD
    return RF24_OK;
#else
    return unifying_cancel_pairing(&core->unifying);
#endif
}

rf24_err_t rf24_core_poll(rf24_core_t *core) {
    if (core == NULL || !core->initialized || !core->backend_ready) {
        return RF24_ERR_INVALID_STATE;
    }
#if RF24_RECEIVER_OLD
    return RF24_OK;
#else
    return unifying_poll(&core->unifying);
#endif
}

rf24_err_t rf24_core_reconnect(rf24_core_t *core, uint16_t keepalive_ms) {
    if (core == NULL || !core->initialized || !core->backend_ready) {
        return RF24_ERR_INVALID_STATE;
    }
#if RF24_RECEIVER_OLD
    (void)keepalive_ms;
    return RF24_ERR_UNSUPPORTED;
#else
    return unifying_reconnect(&core->unifying, keepalive_ms);
#endif
}

rf24_err_t rf24_core_send_keyboard(rf24_core_t *core, const rf24_kbd_report_t *rep) {
    if (core == NULL || !core->initialized || !core->backend_ready) {
        return RF24_ERR_INVALID_STATE;
    }
    if (rep == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
#if RF24_RECEIVER_OLD
    return legacy_send_keyboard(&core->legacy, rep);
#else
    return unifying_send_keyboard(&core->unifying, rep);
#endif
}

rf24_err_t rf24_core_resend_keyboard(rf24_core_t *core, const rf24_kbd_report_t *rep) {
    if (core == NULL || !core->initialized || !core->backend_ready) {
        return RF24_ERR_INVALID_STATE;
    }
    if (rep == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
#if RF24_RECEIVER_OLD
    return legacy_resend_keyboard(&core->legacy, rep);
#else
    return unifying_resend_keyboard(&core->unifying, rep);
#endif
}

rf24_err_t rf24_core_send_keepalive(rf24_core_t *core, uint16_t timeout_ms) {
    if (core == NULL || !core->initialized || !core->backend_ready) {
        return RF24_ERR_INVALID_STATE;
    }
#if RF24_RECEIVER_OLD
    (void)timeout_ms;
    return RF24_ERR_UNSUPPORTED;
#else
    return unifying_send_keepalive(&core->unifying, timeout_ms);
#endif
}

rf24_err_t rf24_core_set_keepalive(rf24_core_t *core, uint16_t timeout_ms) {
    if (core == NULL || !core->initialized || !core->backend_ready) {
        return RF24_ERR_INVALID_STATE;
    }
#if RF24_RECEIVER_OLD
    (void)timeout_ms;
    return RF24_ERR_UNSUPPORTED;
#else
    return unifying_set_keepalive(&core->unifying, timeout_ms);
#endif
}

rf24_err_t rf24_core_send_media(rf24_core_t *core, uint16_t usage) {
    if (core == NULL || !core->initialized || !core->backend_ready) {
        return RF24_ERR_INVALID_STATE;
    }
#if RF24_RECEIVER_OLD
    return legacy_send_media(&core->legacy, usage);
#else
    return unifying_send_media(&core->unifying, usage, 0U);
#endif
}

rf24_err_t rf24_core_wipe_keys(rf24_core_t *core) {
    if (core == NULL || !core->initialized) {
        return RF24_ERR_INVALID_STATE;
    }
#if RF24_RECEIVER_OLD
    return RF24_ERR_UNSUPPORTED;
#else
    return unifying_wipe_bond(&core->unifying);
#endif
}

bool rf24_core_is_paired(const rf24_core_t *core) {
#if RF24_RECEIVER_OLD
    (void)core;
    return false;
#else
    if (core == NULL || !core->initialized) {
        return false;
    }
    return core->unifying.paired;
#endif
}

bool rf24_core_is_pairing(const rf24_core_t *core) {
#if RF24_RECEIVER_OLD
    (void)core;
    return false;
#else
    if (core == NULL || !core->initialized) {
        return false;
    }
    return core->unifying.pair_state >= UNIFY_PAIR_STEP1_REQ &&
           core->unifying.pair_state <= UNIFY_PAIR_FINAL;
#endif
}

void rf24_core_set_battery_pct(rf24_core_t *core, uint8_t pct) {
#if RF24_RECEIVER_OLD
    (void)core;
    (void)pct;
#else
    uint8_t clamped = (pct > 100U) ? 100U : pct;

    if (core == NULL) {
        return;
    }
    core->pair_cfg.battery_pct = clamped;
    core->unifying.pair_cfg.battery_pct = clamped;
#endif
}

uint32_t rf24_core_counter(const rf24_core_t *core) {
#if RF24_RECEIVER_OLD
    (void)core;
    return 0UL;
#else
    if (core == NULL || !core->initialized) {
        return 0UL;
    }
    return core->unifying.next_counter;
#endif
}

void rf24_core_clear_pending_kbd(rf24_core_t *core) {
#if RF24_RECEIVER_OLD
    (void)core;
#else
    if (core != NULL) {
        unifying_clear_pending_kbd(&core->unifying);
    }
#endif
}
