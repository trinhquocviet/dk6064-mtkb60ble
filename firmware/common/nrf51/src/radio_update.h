#ifndef RADIO_UPDATE_H
#define RADIO_UPDATE_H

#include "radio_image.h"

#include <stdint.h>

uint8_t radio_update_image_state(void);
void radio_update_handle(uint8_t op);
void radio_update_poll(void);

#ifdef HOST_TEST
extern radio_image_record_t radio_update_test_record;
void radio_update_test_reset(void);
#endif

#endif
