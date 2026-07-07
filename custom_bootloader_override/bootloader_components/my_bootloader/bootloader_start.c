#include "esp_log.h"
#include "bootloader_init.h"
#include "bootloader_utility.h"

static const char *TAG = "MY_CUSTOM_BOOTLOADER";

// This is the true secondary-stage execution target called by the ROM bootloader
void bootloader_main(void)
{
    // 1. Initialize core system crystal clocks, flash caches, and MMU
    if (bootloader_init() != ESP_OK) {
        return;
    }

    ESP_LOGI(TAG, "==================================================");
    ESP_LOGI(TAG, "  Welcome to Aakash's Secure Custom Bootloader!   ");
    ESP_LOGI(TAG, "==================================================");

    // 2. Parse the physical partitions.csv configuration data from flash
    bootloader_state_t bs = { 0 };
    if (!bootloader_utility_load_partition_table(&bs)) {
        ESP_LOGE(TAG, "Fatal: Partition table structure compilation failed mapping!");
        return;
    }

    // 3. Inspect otadata and find which App Slot is currently designated active
    int selected_slot = bootloader_utility_get_selected_boot_partition(&bs);
    ESP_LOGI(TAG, "Bootloader executing hand-off to Slot Index: %d", selected_slot);

    // 4. Map the chosen partition into CPU Instruction Memory Space and JUMP!
    bootloader_utility_load_boot_image(&bs, selected_slot);
}