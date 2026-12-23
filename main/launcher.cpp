#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <string>
#include <strings.h>
#include <sys/stat.h>
#include <vector>

#include "boot_policy.h"
#include "profile.h"
#include "bootloader_common.h"
#include "driver/gpio.h"
#include "driver/sdspi_host.h"
#include "driver/spi_master.h"
#include "epaper_panel.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_vfs_fat.h"
#include "font.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"

namespace {
constexpr char TAG[] = "launcher";
constexpr char ROOT[] = "/sdcard/firmware";
constexpr int WIDTH = 800, HEIGHT = 480, STRIDE = WIDTH / 8;
constexpr size_t FRAME_SIZE = STRIDE * HEIGHT;
constexpr size_t MAX_FILES = 128;
constexpr int ROWS = 9;
static_assert(sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) == 32,
              "Unexpected ESP image header layout");
constexpr gpio_num_t OK = GPIO_NUM_4, UP = GPIO_NUM_5, DOWN = GPIO_NUM_6;
seeed_epaper_panel_handle_t panel;
uint8_t *frame;
sdmmc_card_t *card;

void pixel(int x, int y)
{
    if (x < 0 || y < 0 || x >= WIDTH || y >= HEIGHT) return;
    x = WIDTH - 1 - x;
    y = HEIGHT - 1 - y;
    frame[y * STRIDE + x / 8] &= static_cast<uint8_t>(~(0x80u >> (x % 8)));
}

void text(int x, int y, const char *s, int scale = 2)
{
    for (; *s && x + 5 * scale < WIDTH; ++s, x += 6 * scale) {
        const FontGlyph &glyph = font_get_glyph(*s);
        for (int col = 0; col < 5; ++col)
            for (int row = 0; row < 7; ++row)
                if (glyph.columns[col] & (1u << row))
                    for (int dy = 0; dy < scale; ++dy)
                        for (int dx = 0; dx < scale; ++dx)
                            pixel(x + col * scale + dx, y + row * scale + dy);
    }
}

esp_err_t show(const char *title, const std::vector<std::string> &lines,
               const char *footer)
{
    memset(frame, 0xff, FRAME_SIZE);
    text(32, 24, title, 3);
    int y = 90;
    for (const auto &line : lines) {
        text(32, y, line.c_str(), 2);
        y += 34;
    }
    text(32, 442, footer, 2);
    const seeed_epaper_area_t area = {0, 0, WIDTH, HEIGHT};
    esp_err_t err = seeed_epaper_panel_refresh_area(
        panel, &area, frame, STRIDE, SEEED_EPAPER_PIXEL_FORMAT_MONO1_MSB,
        SEEED_EPAPER_REFRESH_FULL);
    if (err != ESP_OK) ESP_LOGE(TAG, "Display refresh: %s", esp_err_to_name(err));
    return err;
}

esp_err_t output(gpio_num_t pin, int value)
{
    gpio_hold_dis(pin);
    ESP_RETURN_ON_ERROR(gpio_set_direction(pin, GPIO_MODE_OUTPUT), TAG, "pin direction");
    return gpio_set_level(pin, value);
}

esp_err_t init_hardware()
{
    ESP_RETURN_ON_ERROR(gpio_set_direction(GPIO_NUM_45, GPIO_MODE_OUTPUT), TAG, "preload power hold");
    ESP_RETURN_ON_ERROR(gpio_set_level(GPIO_NUM_45, 1), TAG, "preload power hold level");
    ESP_RETURN_ON_ERROR(gpio_set_direction(GPIO_NUM_46, GPIO_MODE_OUTPUT), TAG, "preload power lock");
    ESP_RETURN_ON_ERROR(gpio_set_level(GPIO_NUM_46, 1), TAG, "preload power lock level");
    gpio_deep_sleep_hold_dis();
    ESP_RETURN_ON_ERROR(output(GPIO_NUM_45, 1), TAG, "power hold");
    ESP_RETURN_ON_ERROR(output(GPIO_NUM_46, 1), TAG, "power lock");
    ESP_RETURN_ON_ERROR(output(GPIO_NUM_15, 1), TAG, "display CS");
    ESP_RETURN_ON_ERROR(output(GPIO_NUM_8, 1), TAG, "SD CS");
    ESP_RETURN_ON_ERROR(output(GPIO_NUM_47, 1), TAG, "display power");
    ESP_RETURN_ON_ERROR(output(GPIO_NUM_10, 0), TAG, "SD power");
    vTaskDelay(pdMS_TO_TICKS(100));

    gpio_config_t keys = {};
    keys.pin_bit_mask = (1ULL << OK) | (1ULL << UP) | (1ULL << DOWN);
    keys.mode = GPIO_MODE_INPUT;
    keys.pull_up_en = GPIO_PULLUP_ENABLE;
    ESP_RETURN_ON_ERROR(gpio_config(&keys), TAG, "buttons");

    spi_bus_config_t bus = {};
    bus.mosi_io_num = 14;
    bus.miso_io_num = 12;
    bus.sclk_io_num = 13;
    bus.quadwp_io_num = bus.quadhd_io_num = -1;
    bus.data4_io_num = bus.data5_io_num = bus.data6_io_num = bus.data7_io_num = -1;
    bus.max_transfer_sz = FRAME_SIZE;
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "SPI bus");
    spi_device_interface_config_t dev = {};
    dev.clock_speed_hz = 10 * 1000 * 1000;
    dev.spics_io_num = 15;
    dev.flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_3WIRE;
    dev.queue_size = 4;
    spi_device_handle_t spi;
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI2_HOST, &dev, &spi), TAG, "display SPI");

    seeed_epaper_panel_config_t cfg = {};
    cfg.spi_handle = spi;
    cfg.pin_cs = GPIO_NUM_15;
    cfg.pin_dc = GPIO_NUM_16;
    cfg.pin_rst = GPIO_NUM_17;
    cfg.pin_busy = GPIO_NUM_18;
    cfg.pin_enable = GPIO_NUM_NC;
    cfg.busy_timeout_ms = 30000;
    cfg.reset_low_ms = 20;
    cfg.reset_high_ms = 10;
    cfg.busy_level_valid = true;
    cfg.enable_level = 1;
    cfg.enable_level_valid = true;
    cfg.mirror_x = true;
    ESP_RETURN_ON_ERROR(seeed_epaper_new_panel(SEEED_EPAPER_PANEL_SSD1677, &cfg, &panel),
                        TAG, "display initialization");
    frame = static_cast<uint8_t *>(heap_caps_malloc(FRAME_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    return frame ? ESP_OK : ESP_ERR_NO_MEM;
}

int button()
{
    while (true) {
        gpio_num_t key = gpio_get_level(UP) == 0 ? UP :
                         gpio_get_level(DOWN) == 0 ? DOWN :
                         gpio_get_level(OK) == 0 ? OK : GPIO_NUM_NC;
        if (key != GPIO_NUM_NC) {
            vTaskDelay(pdMS_TO_TICKS(40));
            if (gpio_get_level(key) == 0) {
                while (gpio_get_level(key) == 0) vTaskDelay(pdMS_TO_TICKS(20));
                vTaskDelay(pdMS_TO_TICKS(40));
                return key;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

esp_err_t mount_card()
{
    if (card) return ESP_OK;
    ESP_RETURN_ON_ERROR(gpio_set_level(GPIO_NUM_10, 1), TAG, "enable SD power");
    vTaskDelay(pdMS_TO_TICKS(100));
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = SPI2_HOST;
    slot.gpio_cs = GPIO_NUM_8;
    esp_vfs_fat_sdmmc_mount_config_t mount = {};
    mount.max_files = 4;
    mount.format_if_mount_failed = false;
    esp_err_t result = esp_vfs_fat_sdspi_mount("/sdcard", &host, &slot, &mount, &card);
    if (result != ESP_OK) {
        esp_err_t power_error = gpio_set_level(GPIO_NUM_10, 0);
        if (power_error != ESP_OK) ESP_LOGE(TAG, "SD power off: %s", esp_err_to_name(power_error));
    }
    return result;
}

bool has_bin_extension(const char *name)
{
    size_t n = strlen(name);
    return n > 4 && strcasecmp(name + n - 4, ".bin") == 0;
}

bool list_files(std::vector<std::string> &files, std::string &error)
{
    DIR *dir = opendir(ROOT);
    if (!dir) {
        error = std::string("Cannot open /firmware: ") + strerror(errno);
        return false;
    }
    errno = 0;
    while (dirent *entry = readdir(dir)) {
        if (!has_bin_extension(entry->d_name)) continue;
        std::string path = std::string(ROOT) + "/" + entry->d_name;
        struct stat st = {};
        if (stat(path.c_str(), &st) != 0) {
            error = std::string("Cannot inspect: ") + entry->d_name;
            closedir(dir);
            return false;
        }
        if (!S_ISREG(st.st_mode)) continue;
        if (files.size() == MAX_FILES) {
            error = "More than 128 files; remove some.";
            closedir(dir);
            return false;
        }
        files.emplace_back(entry->d_name);
        errno = 0;
    }
    int read_error = errno;
    int close_error = closedir(dir);
    if (read_error || close_error) {
        error = "SD directory read failed.";
        return false;
    }
    std::sort(files.begin(), files.end());
    return true;
}

bool unmount_card(std::string &error)
{
    if (!card) return true;
    esp_err_t result = esp_vfs_fat_sdcard_unmount("/sdcard", card);
    card = nullptr;
    if (result != ESP_OK) {
        error = std::string("SD unmount failed: ") + esp_err_to_name(result);
        return false;
    }
    result = gpio_set_level(GPIO_NUM_10, 0);
    if (result != ESP_OK) {
        error = std::string("SD power off failed: ") + esp_err_to_name(result);
        return false;
    }
    return true;
}

bool install(const std::string &name, std::string &error)
{
    const esp_partition_t *target = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, "firmware");
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (!running || running->address != 0x10000 || running->size != 0x200000 ||
        !target || target->address != STICKY_FIRMWARE_ADDRESS ||
        target->size != STICKY_FIRMWARE_SIZE) {
        error = "Unexpected partition layout; refused.";
        return false;
    }
    std::string path = std::string(ROOT) + "/" + name;
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) { error = "Cannot open file."; return false; }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); error = "Cannot seek file."; return false; }
    long length = ftell(f);
    if (length < static_cast<long>(sizeof(esp_image_header_t) +
                                   sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t)) ||
        static_cast<unsigned long>(length) > target->size || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f); error = "Image size invalid or too large."; return false;
    }
    esp_image_header_t header = {};
    esp_image_segment_header_t segment = {};
    esp_app_desc_t desc = {};
    bool valid = fread(&header, 1, sizeof(header), f) == sizeof(header) &&
                 fread(&segment, 1, sizeof(segment), f) == sizeof(segment) &&
                 fread(&desc, 1, sizeof(desc), f) == sizeof(desc) &&
                 sticky_profile_valid(header.magic, header.chip_id, desc.magic_word,
                                      segment.data_len, desc.project_name, length, sizeof(desc));
    if (!valid || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f); error = "Not a sticky_profile_v1 app image."; return false;
    }
    if (show("Installing", {name, "Do not remove power or SD card."}, "Please wait...") != ESP_OK) {
        fclose(f); error = "Display error; installation cancelled."; return false;
    }
    esp_ota_handle_t handle;
    esp_err_t result = esp_ota_begin(target, length, &handle);
    if (result != ESP_OK) {
        fclose(f); error = std::string("Flash begin: ") + esp_err_to_name(result); return false;
    }
    uint8_t buffer[4096];
    long remaining = length;
    unsigned progress = 0;
    while (remaining > 0) {
        size_t want = std::min(static_cast<long>(sizeof(buffer)), remaining);
        size_t count = fread(buffer, 1, want, f);
        if (count != want) { result = ESP_FAIL; break; }
        result = esp_ota_write(handle, buffer, count);
        if (result != ESP_OK) break;
        remaining -= count;
        unsigned percent = static_cast<unsigned>((static_cast<uint64_t>(length - remaining) * 100) / length);
        if (percent >= progress + 20 && remaining > 0) {
            progress = percent;
            char status[32];
            snprintf(status, sizeof(status), "Written: %u%%", percent);
            if (show("Installing", {name, status, "Do not remove power or SD card."},
                     "Please wait...") != ESP_OK) {
                result = ESP_FAIL;
                break;
            }
        }
    }
    if (fclose(f) != 0 && result == ESP_OK) result = ESP_FAIL;
    if (result != ESP_OK) {
        esp_ota_abort(handle);
        error = std::string("Install failed: ") + esp_err_to_name(result);
        return false;
    }
    result = esp_ota_end(handle);
    if (result != ESP_OK) {
        error = std::string("Image verification: ") + esp_err_to_name(result);
        return false;
    }
    return true;
}

[[noreturn]] void launch()
{
    uint32_t state[] = {STICKY_BOOT_REQUEST, ~STICKY_BOOT_REQUEST};
    memcpy(bootloader_common_get_rtc_retain_mem()->custom, state, sizeof(state));
    esp_restart();
}
}

extern "C" void app_main()
{
    esp_err_t err = init_hardware();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Hardware initialization: %s", esp_err_to_name(err));
        return;
    }
    for (;;) {
        std::vector<std::string> files;
        std::string error;
        err = mount_card();
        if (err != ESP_OK || !list_files(files, error) || files.empty()) {
            if (err != ESP_OK) error = std::string("SD error: ") + esp_err_to_name(err);
            else if (error.empty()) error = "No .bin files in /firmware.";
            if (!unmount_card(error)) {
                show("Sticky Launcher", {error}, "Reset required");
                return;
            }
            if (show("Sticky Launcher", {error}, "OK: retry") != ESP_OK) return;
            while (button() != OK) {}
            continue;
        }
        size_t selected = 0;
        for (;;) {
            std::vector<std::string> lines;
            size_t first = (selected / ROWS) * ROWS;
            for (size_t i = first; i < std::min(first + ROWS, files.size()); ++i) {
                std::string label = files[i];
                if (label.size() > 57)
                    label = label.substr(0, 35) + "..." + label.substr(label.size() - 19);
                lines.push_back(std::string(i == selected ? "> " : "  ") + label);
            }
            if (show("Choose firmware", lines, "UP/DOWN: select   OK: install") != ESP_OK) return;
            int key = button();
            if (key == UP) selected = selected == 0 ? files.size() - 1 : selected - 1;
            else if (key == DOWN) selected = (selected + 1) % files.size();
            else {
                if (show("Confirm installation", {files[selected], "Current firmware will be replaced."},
                         "OK: install   UP/DOWN: cancel") != ESP_OK) return;
                if (button() != OK) continue;
                if (install(files[selected], error)) {
                    if (show("Installation complete", {files[selected]}, "Starting firmware...") == ESP_OK)
                        launch();
                    error = "Display error; reset to retry.";
                }
                if (show("Installation failed", {error}, "OK: back") != ESP_OK) return;
                while (button() != OK) {}
                break;
            }
        }
    }
}
