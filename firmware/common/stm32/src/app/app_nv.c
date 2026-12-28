#include "app/app.h"
#include "hal/bootloader.h"

void app_mark_nv_dirty(uint32_t now_ms, bool fast) {
    uint32_t req_delay = fast ? 30UL : 300UL;

    if (!g_app.nv_dirty) {
        g_app.nv_dirty = true;
        g_app.nv_dirty_ms = now_ms;
        g_app.nv_min_delay_ms = req_delay;
    } else if (req_delay < g_app.nv_min_delay_ms) {
        g_app.nv_min_delay_ms = req_delay;
    }
}

void app_perform_factory_reset(bool vbus_now) {
    bool safe = app_vbus_is_power_safe_fresh(vbus_now);
    bool saved = false;

    if (safe) {
        (void)flash_store_erase_all();
    }
    g_app.nv = g_app.nv_def;
    keymap_state_init(&g_app.km);
    app_sync_ps_cfg_from_nv();
    if (safe) {
        saved = flash_store_save(&g_app.nv);
    }
    g_app.nv_dirty = false;
    if (!saved) {
        app_mark_nv_dirty(millis(), false);
        g_app.nv_save_retry_pending = true;
        g_app.nv_save_retry_at_ms = millis() + 5000UL;
    } else {
        g_app.nv_save_retry_pending = false;
    }
}

void app_flush_nv_before_reboot(bool vbus_now) {
    if (!g_app.nv_dirty) {
        return;
    }
    if (flash_store_slot_count() < NV_SLOT_COUNT || app_vbus_is_power_safe_fresh(vbus_now)) {
        if (flash_store_save(&g_app.nv)) {
            g_app.nv_dirty = false;
            g_app.nv_save_retry_pending = false;
        }
    }
}

bool app_service_nv_persistence(uint32_t now_ms, bool vbus_now, bool matrix_idle_300ms, bool matrix_idle_1s) {
    bool tx_busy = usb_hid_tx_busy() || uart_ble_tx_busy();
    bool saved = false;

    if (g_app.nv_dirty) {
        bool ceil_hit = (now_ms - g_app.nv_dirty_ms) >= 3000UL;
        bool ready_idle = ((now_ms - g_app.nv_dirty_ms) >= g_app.nv_min_delay_ms)
                       && matrix_idle_300ms
                       && !matrix_any_debounced(&g_app.db)
                       && !tx_busy;
        if ((ceil_hit || ready_idle) && clock_deadline_due(g_app.nv_save_retry_pending, g_app.nv_save_retry_at_ms, now_ms)) {
            bool can_write = (flash_store_slot_count() < NV_SLOT_COUNT) || app_vbus_is_power_safe_fresh(vbus_now);
            if (can_write && flash_store_save(&g_app.nv)) {
                g_app.nv_dirty = false;
                g_app.nv_save_retry_pending = false;
                saved = true;
            } else {
                g_app.nv_save_retry_pending = true;
                g_app.nv_save_retry_at_ms = now_ms + 5000UL;
            }
        }
    } else if (matrix_idle_1s && !matrix_any_debounced(&g_app.db) && !tx_busy) {
        if (flash_store_slot_count() >= (NV_SLOT_COUNT - 1U)
         && clock_deadline_due(g_app.nv_compact_retry_pending, g_app.nv_compact_retry_at_ms, now_ms)) {
            if (app_vbus_is_power_safe_fresh(vbus_now) && flash_store_compact_if_nearly_full(&g_app.nv)) {
                g_app.nv_compact_retry_pending = false;
                saved = true;
            } else {
                g_app.nv_compact_retry_pending = true;
                g_app.nv_compact_retry_at_ms = now_ms + 60000UL;
            }
        }
    }
    return saved;
}
