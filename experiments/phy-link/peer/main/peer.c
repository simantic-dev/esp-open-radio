// SPDX-License-Identifier: MIT
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_bt.h"
#include "esp_mac.h"
#include "esp_timer.h"

#if !CONFIG_IDF_TARGET_ESP32C3 || !CONFIG_APP_BUILD_TYPE_RAM || CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE
#error RAM bench only
#endif
/* IDF controller only. Use H4 packets over VHCI. */
static volatile unsigned complete;
static volatile uint8_t status;

static void ready(void) {}

static int receive(uint8_t *p, uint16_t n)
{
    if (n < 3 || p[0] != 4 || p[2] + 3 != n)
        return 0;
    if (n >= 7 && p[1] == 14) {
        status = p[6];
        complete = p[4] | p[5] << 8;
    } else if (n == 7 && p[1] == 15) {
        status = p[3];
        complete = p[5] | p[6] << 8;
    }
    return 0;
}
static const esp_vhci_host_callback_t callbacks = {ready, receive};

static void send_packet(uint8_t *buf, size_t len)
{
    int64_t deadline = esp_timer_get_time() + 1000000;
    while (!esp_vhci_host_check_send_available() && esp_timer_get_time() < deadline)
        vTaskDelay(1);
    ESP_ERROR_CHECK(esp_vhci_host_check_send_available() ? ESP_OK : ESP_ERR_TIMEOUT);
    esp_vhci_host_send_packet(buf, len);
}

static void command(uint8_t *buf, size_t len)
{
    unsigned opcode = buf[1] | buf[2] << 8;
    complete = 0;
    send_packet(buf, len);
    int64_t deadline = esp_timer_get_time() + 1000000;
    while (complete != opcode && esp_timer_get_time() < deadline)
        vTaskDelay(1);
    if (complete != opcode || status)
        printf("HCI opcode=%04x completed=%04x status=%02x\n", opcode, complete, status);
    ESP_ERROR_CHECK(complete == opcode && !status ? ESP_OK : ESP_FAIL);
}
#define CMD(...) do { uint8_t buf[] = {1, __VA_ARGS__}; command(buf, sizeof buf); } while (0)

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(750));
    printf("ROLE 42 %s\n", CONFIG_IDF_TARGET);
    const uint8_t addr[] = {0xc2, 0x76, 0x61, 0x0f, 0x91, 0x33};
    ESP_ERROR_CHECK(esp_iface_mac_addr_set(addr, ESP_MAC_BT));
    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bt_controller_init(&cfg));
    ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_BLE));
    ESP_ERROR_CHECK(esp_vhci_host_register_callback(&callbacks));
    CMD(3, 12, 0);  /* Reset */
    CMD(1, 12, 8, 16, 0, 0, 0, 0, 0, 0, 32);  /* Disconnect and LE Meta */
    CMD(1, 32, 8, 3, 0, 0, 0, 0, 0, 0, 0);    /* Connection and advertising reports */
    CMD(5, 32, 6, 0x33, 0x91, 0x0f, 0x61, 0x76, 0xc2);
    CMD(6, 32, 15, 160, 0, 160, 0, 3, 1, 0, 0, 0, 0, 0, 0, 0, 7, 0);
    uint8_t data[36] = {1, 8, 32, 32, 11, 2, 1, 6, 7, 9, 'R', 'W', 'A', 'I', 'R', '?'};
    command(data, sizeof data);
    CMD(10, 32, 1, 1);
    puts("READY");
    vTaskDelay(pdMS_TO_TICKS(2600));
    CMD(10, 32, 1, 0);
    puts("END duration_ms=2600");
}
