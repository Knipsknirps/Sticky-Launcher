#include <string.h>
#include "bootloader_init.h"
#include "bootloader_utility.h"
#include "bootloader_common.h"
#include "esp_rom_sys.h"
#include "boot_policy.h"

_Static_assert(RESET_REASON_CORE_DEEP_SLEEP == 0x05, "Unexpected deep sleep reason");
_Static_assert(RESET_REASON_CORE_SW == 0x03 && RESET_REASON_CPU0_SW == 0x0c,
               "Unexpected software reset reason");

void __attribute__((noreturn)) call_start_cpu0(void)
{
    if (bootloader_init() != ESP_OK) bootloader_reset();
    rtc_retain_mem_t *retained = bootloader_common_get_rtc_retain_mem();
    uint32_t state[2];
    memcpy(state, retained->custom, sizeof(state));
    sticky_reset_t reset = sticky_reset_from_reason(esp_rom_get_reset_reason(0));
    int start_app = sticky_boot_firmware(reset, state[0], state[1]);
    state[0] = start_app ? STICKY_BOOT_ACTIVE : 0;
    state[1] = ~state[0];
    memcpy(retained->custom, state, sizeof(state));

    bootloader_state_t partitions = {0};
    if (!bootloader_utility_load_partition_table(&partitions)) bootloader_reset();
    bootloader_utility_load_boot_image(&partitions, start_app ? 0 : FACTORY_INDEX);
}
