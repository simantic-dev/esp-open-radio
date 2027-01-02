// SPDX-License-Identifier: MIT
// Open Radio S3 reference. Emit a finite single-channel test train only on command.
#include <stdio.h>
#include <string.h>
#include "esp_phy_init.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "blecore.h"
#include "blecore_adv.h"

#if !CONFIG_APP_BUILD_TYPE_RAM || CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE || !CONFIG_IDF_TARGET_ESP32S3
#error "S3 RAM only"
#endif

static void trial(unsigned ch, unsigned tag)
{
    uint8_t data[] = {2,1,6,7,8,'O','R','6','-',tag,'A'};
    blecore_adv_cfg_t cfg = {
        .addr = {0xc0,0xff,0xee,0xc6,1,6}, .txadd = true, .type = 3,
        .data = data, .len = sizeof data, .interval_hs = 48
    };
    ESP_ERROR_CHECK(blecore_adv_program(&cfg));
    blecore_em_w16(BLECORE_EM_CS + 0x26, 1u << (ch - 32));
    blecore_em_w16(BLECORE_EM_CS + 0x18, 5);
    uint32_t fire = blecore_adv_arm(cfg.interval_hs);
    for (unsigned i = 0; i < 24; i++) {
        *blecore_em_ptr(0x2400 + sizeof data - 1) = 'A' + i;
        blecore_em_publish();
        if (!blecore_adv_wait_fire(50000)) { puts("FAIL timer"); return; }
        blecore_adv_fire(fire);
        vTaskDelay(pdMS_TO_TICKS(7));
        if (blecore_adv_last_status() != 0x1a) { puts("FAIL event"); return; }
        // Park the timer after the final packet to avoid a stale fire on the next command.
        fire = blecore_adv_end(fire, i == 23 ? 0x100000u : cfg.interval_hs);
    }
    printf("TX %u %c 24\n", ch, tag);
}

void app_main(void)
{
    ESP_ERROR_CHECK(blecore_bringup());
    ESP_ERROR_CHECK(blecore_em_init());
    blecore_em_map(true);
    esp_phy_enable(PHY_MODEM_BT);
    blecore_core_init();
    char line[32];
    unsigned n = 0;
    for (;;) {
        int c = fgetc(stdin);
        if (c == EOF) { vTaskDelay(1); continue; }
        if (c != '\n' && c != '\r') {
            if (n < sizeof line - 1) line[n++] = c;
            continue;
        }
        line[n] = 0;
        if (!strcmp(line, "id")) puts("ID esp32s3 phy");
        else if (n == 7 && !memcmp(line, "air 3", 5) && line[5] >= '7' && line[5] <= '9'
                 && line[6] >= 'A' && line[6] <= 'Z') trial(line[5] - '0' + 30, line[6]);
        fflush(stdout);
        n = 0;
    }
}
