#ifndef MTKB60BLE_VERSION_H
#define MTKB60BLE_VERSION_H

#include <stdint.h>

#ifndef FW_VERSION_MAJOR
#define FW_VERSION_MAJOR  1U
#endif
#ifndef FW_VERSION_MINOR
#define FW_VERSION_MINOR  0U
#endif
#ifndef FW_VERSION_PATCH
#define FW_VERSION_PATCH  3U
#endif
#ifndef FW_VERSION_STRING
#define FW_VERSION_STRING "1.0.3_cfw"
#endif
#define FW_VERSION_U32    (((uint32_t)FW_VERSION_MAJOR << 16) | \
                           ((uint32_t)FW_VERSION_MINOR << 8)  | \
                           (uint32_t)FW_VERSION_PATCH)
#define FW_USB_BCD        ((uint16_t)(0x9000U | \
                           (FW_VERSION_MAJOR << 8) | \
                           (FW_VERSION_MINOR << 4) | \
                           FW_VERSION_PATCH))

#ifndef FW_GIT_HASH
#define FW_GIT_HASH 0UL
#endif
#ifndef FW_GIT_DIRTY
#define FW_GIT_DIRTY 0U
#endif

_Static_assert(FW_VERSION_MAJOR <= 9U && FW_VERSION_MINOR <= 9U && FW_VERSION_PATCH <= 9U,
               "BCD version parts must be 0..9");

#endif /* MTKB60BLE_VERSION_H */
