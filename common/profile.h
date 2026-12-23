#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define STICKY_PROFILE_NAME "sticky_profile_v1"
#define STICKY_FIRMWARE_ADDRESS 0x210000u
#define STICKY_FIRMWARE_SIZE 0x800000u

static inline int sticky_profile_valid(uint8_t image_magic, uint16_t chip_id,
                                       uint32_t descriptor_magic, uint32_t segment_size,
                                       const char project_name[32], size_t size,
                                       size_t descriptor_size)
{
    return image_magic == 0xe9 && chip_id == 9 &&
           descriptor_magic == 0xabcd5432u && segment_size >= descriptor_size &&
           size >= 32u + descriptor_size && size <= STICKY_FIRMWARE_SIZE &&
           strncmp(project_name, STICKY_PROFILE_NAME, 32) == 0;
}
