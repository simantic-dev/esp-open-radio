/* HCI-shaped commands over adv.c. See blecore_hci.h. */
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "blecore.h"
#include "blecore_adv.h"
#include "blecore_hci.h"
#include "esp_phy_init.h"

static uint8_t s_addr[6];
static uint8_t s_data[31], s_len;
static uint32_t s_interval_hs = 320;   /* 100 ms; LE Set Advertising Parameters overrides */
static volatile bool s_on, s_stop;
static TaskHandle_t s_task;

static void adv_task(void *arg)
{
    (void)arg;
    blecore_adv_cfg_t cfg = { .data = s_data, .len = s_len, .interval_hs = s_interval_hs };
    memcpy(cfg.addr, s_addr, 6);
    blecore_adv_program(&cfg);
    uint32_t fire = blecore_adv_arm(s_interval_hs);
    while (!s_stop) {
        if (!blecore_adv_wait_fire(2000000)) { break; }
        blecore_adv_fire(fire);
        vTaskDelay(pdMS_TO_TICKS(20));                /* an ADV_IND on three channels is over well inside 20 ms */
        fire = blecore_adv_end(fire, s_interval_hs);
    }
    s_on = false; s_task = NULL;
    vTaskDelete(NULL);
}

esp_err_t blecore_hci_init(const uint8_t public_addr[6])
{
    memcpy(s_addr, public_addr, 6);
    esp_err_t e = blecore_bringup(); if (e != ESP_OK) { return e; }
    e = blecore_em_init(); if (e != ESP_OK) { return e; }
    blecore_em_map(true);
    esp_phy_enable(PHY_MODEM_BT);
    blecore_core_init();
#ifdef BLECORE_HCI_NULL_MAP
    blecore_em_map(false);                            /* null arm, as examples/scan: the core cannot reach the packet memory */
#endif
    return ESP_OK;
}

static size_t cmd_complete(uint8_t *evt, uint16_t opcode, const uint8_t *ret, size_t n)
{
    evt[0] = 0x04; evt[1] = 0x0e; evt[2] = (uint8_t)(3 + n); evt[3] = 1; evt[4] = (uint8_t)opcode; evt[5] = (uint8_t)(opcode >> 8);
    memcpy(evt + 6, ret, n); return 6 + n;
}

size_t blecore_hci_command(const uint8_t *cmd, size_t len, uint8_t *evt, size_t evt_max)
{
    if (len < 4 || cmd[0] != 0x01 || evt_max < 16) { return 0; }
    uint16_t op = (uint16_t)(cmd[1] | (cmd[2] << 8)); const uint8_t *p = cmd + 4; size_t n = cmd[3];
    uint8_t ok = 0x00, bad = 0x12 /* invalid parameters */;
    switch (op) {
    case 0x0c03:                                    /* Reset */
        s_stop = true; while (s_task) { vTaskDelay(1); } s_stop = false; s_len = 0; s_interval_hs = 320;
        return cmd_complete(evt, op, &ok, 1);
    case 0x1009: {                                  /* Read BD_ADDR */
        uint8_t r[7] = { 0 }; for (int i = 0; i < 6; i++) { r[1 + i] = s_addr[5 - i]; }
        return cmd_complete(evt, op, r, 7);
    }
    case 0x2006: {                                  /* LE Set Advertising Parameters */
        if (n < 15 || p[4] != 0x00 /* ADV_IND only */) { return cmd_complete(evt, op, &bad, 1); }
        uint32_t min_slots = (uint32_t)(p[0] | (p[1] << 8));   /* 0.625 ms units = 2 half-slots */
        if (min_slots < 0x20) { return cmd_complete(evt, op, &bad, 1); }
        s_interval_hs = min_slots * 2u;
        return cmd_complete(evt, op, &ok, 1);
    }
    case 0x2008:                                    /* LE Set Advertising Data */
        if (n < 1 || p[0] > 31) { return cmd_complete(evt, op, &bad, 1); }
        s_len = p[0]; memcpy(s_data, p + 1, s_len);
        return cmd_complete(evt, op, &ok, 1);
    case 0x200a:                                    /* LE Set Advertising Enable */
        if (n < 1) { return cmd_complete(evt, op, &bad, 1); }
        if (p[0] && !s_on) { s_on = true; s_stop = false; xTaskCreate(adv_task, "blecore_adv", 3072, NULL, 10, &s_task); }
        else if (!p[0] && s_on) { s_stop = true; while (s_task) { vTaskDelay(1); } }
        return cmd_complete(evt, op, &ok, 1);
    default: {
        uint8_t st[4] = { 0x01, 1, (uint8_t)op, (uint8_t)(op >> 8) };   /* Command Status: Unknown HCI Command */
        evt[0] = 0x04; evt[1] = 0x0f; evt[2] = 4; memcpy(evt + 3, st, 4); return 7;
    }
    }
}
