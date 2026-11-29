#ifndef HAL_BOOTLOADER_H
#define HAL_BOOTLOADER_H

void bootloader_jump_uf2(void) __attribute__((noreturn));
void bootmagic_check(void);

#endif /* HAL_BOOTLOADER_H */
