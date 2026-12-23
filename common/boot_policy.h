#pragma once
#include <stdint.h>

#define STICKY_BOOT_REQUEST 0x53544c52u
#define STICKY_BOOT_ACTIVE  0x53544c41u

typedef enum {
    STICKY_RESET_OTHER,
    STICKY_RESET_SOFTWARE,
    STICKY_RESET_DEEP_SLEEP
} sticky_reset_t;

static inline sticky_reset_t sticky_reset_from_reason(int reason)
{
    if (reason == 0x05) return STICKY_RESET_DEEP_SLEEP;
    if (reason == 0x03 || reason == 0x0c) return STICKY_RESET_SOFTWARE;
    return STICKY_RESET_OTHER;
}

static inline int sticky_boot_firmware(sticky_reset_t reason, uint32_t marker,
                                       uint32_t inverse)
{
    if (inverse != ~marker) return 0;
    return (reason == STICKY_RESET_SOFTWARE && marker == STICKY_BOOT_REQUEST) ||
           (reason == STICKY_RESET_DEEP_SLEEP && marker == STICKY_BOOT_ACTIVE);
}
