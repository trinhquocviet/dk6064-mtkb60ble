#include "hal/bootloader.h"
#include "board_mtkb60ble.h"
#include "hal/clock.h"
#include "hal/gpio.h"
#include "stm32f4xx.h"

void bootloader_jump_uf2(void) {
    __disable_irq();

    /* Disconnect USB DP pull-up if OTG_FS clock is active so host cleanly re-enumerates */
    if (RCC->AHB2ENR & RCC_AHB2ENR_OTGFSEN) {
        USB_OTG_DeviceTypeDef *dev = (USB_OTG_DeviceTypeDef *)(USB_OTG_FS_PERIPH_BASE + USB_OTG_DEVICE_BASE);
        dev->DCTL |= USB_OTG_DCTL_SDIS;
    }

    /* Plum UF2 Bootloader 0.0.1 SRAM magic at 0x2000FC00 */
    *(volatile uint32_t *)MTKB60BLE_UF2_MAGIC_ADDR = MTKB60BLE_UF2_MAGIC_VAL;
    __DSB();
    __ISB();

    NVIC_SystemReset();
    while (1) {}
}

void bootmagic_check(void) {
    /* Quick single-row check on Row 0 (PA1):
     * ESC (r0,c0 = PC13) or 9 (r0,c9 = PC4) held at power-on enters PlumBootloader.
     */
    gpio_cfg(ROW_PIN_0, GPIO_MODE_OUT, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    gpio_write(ROW_PIN_0, false);
    gpio_cfg(COL_PIN_0, GPIO_MODE_IN, GPIO_PULL_UP, GPIO_SPEED_LOW, 0U);
    gpio_cfg(COL_PIN_9, GPIO_MODE_IN, GPIO_PULL_UP, GPIO_SPEED_LOW, 0U);

    delay_us(50U);
    bool esc_held = !gpio_read(COL_PIN_0);
    bool k9_held = !gpio_read(COL_PIN_9);

    /* Restore pin before proceeding */
    gpio_cfg(ROW_PIN_0, GPIO_MODE_IN, GPIO_PULL_UP, GPIO_SPEED_LOW, 0U);

    if (esc_held || k9_held) {
        bootloader_jump_uf2();
    }
}
