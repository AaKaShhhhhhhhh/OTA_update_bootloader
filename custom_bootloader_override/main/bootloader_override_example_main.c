#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_http_client.h"
#include "esp_ota_ops.h"
#include "driver/gpio.h"

// ==========================================
// CONFIGURATION: UPDATE FOR YOUR LAB SETUP
// ==========================================
#define WIFI_SSID                      "JioFiber-udCu5"
#define WIFI_PASS                      "12345678"
#define SERVER_IP                      "192.168.29.143" // Your Debian server IP
#define BLINK_GPIO                     2                // Onboard Blue LED
#define EXTERNAL_RECOVERY_BUTTON_GPIO  4                // Breadboard Button (GPIO4 to GND)
// ==========================================

static const char *TAG = "SMART_COFFEE_MACHINE";

// =================================================================
// CHOOSE YOUR VERSION HERE BEFORE COMPILING:
// =================================================================
#define FIRMWARE_VERSION 1  // Change this to 2 when building the update file!
// =================================================================

static void wifi_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
    if (event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGE(TAG, "Wi-Fi disconnected! Retrying...");
        esp_wifi_connect();
    } else if (event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
        ESP_LOGI(TAG, "Connected successfully! Got IP: " IPSTR, IP2STR(&event->ip_info.ip));
    }
}

void init_wifi(void) {
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg);

    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL);
    esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL);

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASS,
        },
    };
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    esp_wifi_start();
}

void run_ota_update_task(void *pvParameter) {
    ESP_LOGI(TAG, "Waiting 5 seconds for network stabilization...");
    vTaskDelay(pdMS_TO_TICKS(5000));

    char url_buf[128];
    snprintf(url_buf, sizeof(url_buf), "http://%s:8080/coffee_v2.bin", SERVER_IP);
    ESP_LOGI(TAG, "Targeting server update stream: %s", url_buf);

    esp_http_client_config_t http_config = {
        .url = url_buf,
        .timeout_ms = 8000,
        .keep_alive_enable = true,
        .transport_type = HTTP_TRANSPORT_OVER_TCP,
    };

    esp_http_client_handle_t client = esp_http_client_init(&http_config);
    if (esp_http_client_open(client, 0) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to establish TCP link layer connection!");
        esp_http_client_cleanup(client);
        vTaskDelete(NULL);
        return;
    }

    int content_length = esp_http_client_fetch_headers(client);
    if (content_length <= 0) {
        ESP_LOGE(TAG, "Empty or invalid firmware binary file found on server!");
        esp_http_client_cleanup(client);
        vTaskDelete(NULL);
        return;
    }

    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);
    esp_ota_handle_t update_handle = 0;
    
    ESP_LOGI(TAG, "Erasing old partition sectors and preparing Slot B...");
    if (esp_ota_begin(update_partition, OTA_SIZE_UNKNOWN, &update_handle) != ESP_OK) {
        ESP_LOGE(TAG, "Partition unlock failure!");
        esp_http_client_cleanup(client);
        vTaskDelete(NULL);
        return;
    }

    char data_buffer[1024];
    int read_bytes = 0;
    int total_read = 0;

    ESP_LOGI(TAG, "Streaming upgrade file blocks down across network...");
    while ((read_bytes = esp_http_client_read(client, data_buffer, sizeof(data_buffer))) > 0) {
        esp_ota_write(update_handle, (const void *)data_buffer, read_bytes);
        total_read += read_bytes;
        printf(".");
        fflush(stdout);
    }
    printf("\n");

    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    if (esp_ota_end(update_handle) == ESP_OK && esp_ota_set_boot_partition(update_partition) == ESP_OK) {
        ESP_LOGI(TAG, "Update Success (%d bytes)! Rebooting coffee machine...", total_read);
        vTaskDelay(pdMS_TO_TICKS(2000));
        esp_restart();
    } else {
        ESP_LOGE(TAG, "Firmware signature validation failed!");
    }
    vTaskDelete(NULL);
}

void app_main(void) {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    // Initialize Hardware Peripherals
    gpio_reset_pin(BLINK_GPIO);
    gpio_set_direction(BLINK_GPIO, GPIO_MODE_OUTPUT);

    gpio_reset_pin(EXTERNAL_RECOVERY_BUTTON_GPIO);
    gpio_set_direction(EXTERNAL_RECOVERY_BUTTON_GPIO, GPIO_MODE_INPUT);
    gpio_set_pull_mode(EXTERNAL_RECOVERY_BUTTON_GPIO, GPIO_PULLUP_ONLY);

    // =================================================================
    // CORES TRIGGER: THE EMERGENCY HARDWARE BUTTON INTERCEPT
    // =================================================================
    if (gpio_get_level(EXTERNAL_RECOVERY_BUTTON_GPIO) == 0) {
        ESP_LOGE(TAG, "********************************************");
        ESP_LOGE(TAG, "* EXTERNAL BREADBOARD BUTTON DETECTED HELD! *");
        ESP_LOGE(TAG, "* FORCING ROLLBACK -> BOOTING BACK TO SLOT A*");
        ESP_LOGE(TAG, "********************************************");
        
        // Find the factory configuration app slot partition and override target pointers
        const esp_partition_t *factory_part = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
        if (factory_part != NULL) {
            esp_ota_set_boot_partition(factory_part);
            vTaskDelay(pdMS_TO_TICKS(500));
            esp_restart(); // Cold reset back to V1!
        }
    }

    // =================================================================
    // FIRMWARE LOGIC ASSIGNMENTS BASED ON VERSION CHOSEN ABOVE
    // =================================================================
    if (FIRMWARE_VERSION == 1) {
        ESP_LOGI(TAG, "********************************************");
        ESP_LOGI(TAG, "* Coffee Machine Application V1 Active     *");
        ESP_LOGI(TAG, "* Status: Blinking Slowly... Waiting Update *");
        ESP_LOGI(TAG, "********************************************");

        init_wifi();
        xTaskCreate(&run_ota_update_task, "ota_update_task", 8192, NULL, 5, NULL);

        // Version 1 Slow Blink Loop
        while(1) {
            gpio_set_level(BLINK_GPIO, 1);
            vTaskDelay(pdMS_TO_TICKS(1000));
            gpio_set_level(BLINK_GPIO, 0);
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    } 
    else if (FIRMWARE_VERSION == 2) {
        ESP_LOGI(TAG, "********************************************");
        ESP_LOGI(TAG, "* UPGRADE SUCCESSFUL! WELCOME TO VERSION 2 *");
        ESP_LOGI(TAG, "* Status: Blinking RAPIDLY!                *");
        ESP_LOGI(TAG, "********************************************");

        // Version 2 Rapid Blink Loop (No update task loop here to prevent continuous re-downloads)
        while(1) {
            gpio_set_level(BLINK_GPIO, 1);
            vTaskDelay(pdMS_TO_TICKS(50));
            gpio_set_level(BLINK_GPIO, 0);
            vTaskDelay(pdMS_TO_TICKS(50));
        }
    }
}
