#include <stdio.h>
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

void app_main(void)
{
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_45, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(GPIO_NUM_45, 1));
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_46, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(GPIO_NUM_46, 1));
    gpio_deep_sleep_hold_dis();
    ESP_ERROR_CHECK(gpio_hold_dis(GPIO_NUM_45));
    ESP_ERROR_CHECK(gpio_hold_dis(GPIO_NUM_46));
    printf("Sticky cooperative sample: sleeping for 30 seconds\n");
    vTaskDelay(pdMS_TO_TICKS(1000));
    ESP_ERROR_CHECK(gpio_hold_en(GPIO_NUM_45));
    ESP_ERROR_CHECK(gpio_hold_en(GPIO_NUM_46));
    gpio_deep_sleep_hold_en();
    ESP_ERROR_CHECK(esp_sleep_enable_timer_wakeup(30000000ULL));
    esp_deep_sleep_start();
}
