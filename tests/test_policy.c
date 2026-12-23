#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "boot_policy.h"
#include "profile.h"

static uint32_t read_le32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int image_has_profile(const char *path)
{
    FILE *file = fopen(path, "rb");
    assert(file);
    unsigned char bytes[288];
    assert(fread(bytes, 1, sizeof(bytes), file) == sizeof(bytes));
    assert(fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    assert(length > 0);
    assert(fclose(file) == 0);
    char project[32];
    memcpy(project, bytes + 80, sizeof(project));
    return sticky_profile_valid(bytes[0], bytes[12] | (uint16_t)bytes[13] << 8,
                                read_le32(bytes + 32), read_le32(bytes + 28),
                                project, (size_t)length, 256);
}

int main(int argc, char **argv)
{
    assert(sticky_reset_from_reason(0x03) == STICKY_RESET_SOFTWARE);
    assert(sticky_reset_from_reason(0x0c) == STICKY_RESET_SOFTWARE);
    assert(sticky_reset_from_reason(0x05) == STICKY_RESET_DEEP_SLEEP);
    assert(sticky_reset_from_reason(0x01) == STICKY_RESET_OTHER);
    assert(sticky_boot_firmware(STICKY_RESET_SOFTWARE, STICKY_BOOT_REQUEST, ~STICKY_BOOT_REQUEST));
    assert(sticky_boot_firmware(STICKY_RESET_DEEP_SLEEP, STICKY_BOOT_ACTIVE, ~STICKY_BOOT_ACTIVE));
    assert(!sticky_boot_firmware(STICKY_RESET_OTHER, STICKY_BOOT_REQUEST, ~STICKY_BOOT_REQUEST));
    assert(!sticky_boot_firmware(STICKY_RESET_SOFTWARE, STICKY_BOOT_ACTIVE, ~STICKY_BOOT_ACTIVE));
    assert(!sticky_boot_firmware(STICKY_RESET_DEEP_SLEEP, STICKY_BOOT_REQUEST, ~STICKY_BOOT_REQUEST));
    assert(!sticky_boot_firmware(STICKY_RESET_SOFTWARE, STICKY_BOOT_REQUEST, 0));
    char name[32] = STICKY_PROFILE_NAME;
    assert(sticky_profile_valid(0xe9, 9, 0xabcd5432, 256, name, 288, 256));
    assert(!sticky_profile_valid(0, 9, 0xabcd5432, 256, name, 288, 256));
    assert(!sticky_profile_valid(0xe9, 0, 0xabcd5432, 256, name, 288, 256));
    assert(!sticky_profile_valid(0xe9, 9, 0, 256, name, 288, 256));
    assert(!sticky_profile_valid(0xe9, 9, 0xabcd5432, 255, name, 288, 256));
    assert(!sticky_profile_valid(0xe9, 9, 0xabcd5432, 256, name, 287, 256));
    assert(!sticky_profile_valid(0xe9, 9, 0xabcd5432, 256, name, STICKY_FIRMWARE_SIZE + 1, 256));
    name[0] = 'x';
    assert(!sticky_profile_valid(0xe9, 9, 0xabcd5432, 256, name, 288, 256));
    if (argc > 1) assert(!image_has_profile(argv[1]));
    if (argc > 2) assert(image_has_profile(argv[2]));
    return 0;
}
