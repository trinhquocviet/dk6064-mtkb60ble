#ifndef HAL_BOOTLOADER_H
#define HAL_BOOTLOADER_H

void bootloader_jump_uf2(void);
void bootloader_reset_app(void);
void bootmagic_check(void);

#endif
