/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* ESP32-C5 and ESP32-C6: send a Bluetooth LE advertisement and receive those of
 * other devices with register writes only. No Bluetooth stack, no libbtbb, no
 * libble_app. The registers are described in docs/chips/esp32c5.md and
 * docs/chips/esp32c6.md. */
#include <stdio.h>
#include <string.h>
#include "esp_phy_init.h"
#include "esp_private/esp_modem_clock.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "soc/periph_defs.h"

#define REG(a)   (*(volatile uint32_t *)(a))
#define BTMAC(o) REG(0x600A1000u + (o))
#define BTBB(o)  REG(0x600A2000u + (o))
#if CONFIG_IDF_TARGET_ESP32C5
#define RST_CONF REG(0x600A9C10u)
#else
#define RST_CONF REG(0x600A9810u)
#endif

/* ADV_NONCONN_IND, random address C0:FF:EE:C5:00:01, flags, name "C5-BARE" or "C6-BARE" */
static uint8_t tx[] __attribute__((aligned(4))) = {
    0x42, 18, 0x01, 0x00, 0xC5, 0xEE, 0xFF, 0xC0,       /* header, length, address */
    2, 0x01, 0x06, 8, 0x09, 'C', CONFIG_IDF_TARGET[6], '-', 'B', 'A', 'R', 'E' };
static uint8_t rx[260] __attribute__((aligned(4)));

static void reset(uint32_t bits) { uint32_t v = RST_CONF; RST_CONF = v | bits; RST_CONF = v; }

static bool wait_for(uint32_t event, int us)
{
    while (!BTMAC(event) && us-- > 0) esp_rom_delay_us(1);
    return BTMAC(event);
}

static void radio_init(void)
{
    modem_clock_module_enable(PERIPH_BT_MODULE);
    reset(3u << 17);                                    /* baseband to its defaults, */
    reset(3u << 15);                                    /* then the MAC, both before the PHY */
    esp_phy_enable(PHY_MODEM_BT);                       /* Espressif's closed PHY library */
#if CONFIG_IDF_TARGET_ESP32C5
    BTBB(0x82C)  = 0;                                   /* hear weak senders */
#else
    BTBB(0x008) &= ~(1u << 19);                         /* send at all */
    BTBB(0x00C)  = (BTBB(0x00C) & ~(0x3Fu << 24))       /* receive at all */
                   | 0x3Eu << 24;
    BTBB(0x8C8)  = 0;                                   /* hear weak senders */
#endif
    BTMAC(0x844) = (uint32_t)tx & 0xFFF00000u;          /* megabyte that holds both buffers */
    BTMAC(0x830) = (uint32_t)tx & 0xFFFFFu;             /* packet to send */
    BTMAC(0x834) = (uint32_t)rx & 0xFFFFFu;             /* where a received packet goes */
    BTMAC(0x51C) = 0x8E89BED6u << 8;                    /* access address, low 24 bits */
    BTMAC(0x524) = 0x8E89BED6u >> 24;                   /* and the top byte */
    BTMAC(0x518) = 0x020300FFu;                         /* whitening on */
    BTMAC(0x50C) = 0xF;                                 /* output level */
    BTMAC(0x530) = 1;                                   /* receive on this access address */
    BTMAC(0x854) = 21000;                               /* receive window, about 20 ms */
    BTMAC(0x200) = 1;                                   /* one start runs one whole packet */
}

/* start = 0x000 sends, 0x004 receives; index = 0, 1, 2 for channels 37, 38, 39 */
static bool run(uint32_t start, int index)
{
    static const uint8_t mhz[3] = { 0, 24, 78 };        /* above 2402 MHz */
    BTMAC(0x508) = mhz[index];
    BTMAC(0x554) = 0x40 | (37 + index);                 /* whitening start value */
    BTMAC(0x10C) = 0; BTMAC(0x110) = 0; BTMAC(0x130) = 0;
    BTMAC(start) = 1;
    bool ended = wait_for(0x10C, 30000), good = BTMAC(0x130);
    BTMAC(0x010) = 1;                                   /* off, needed before the next start */
    wait_for(0x110, 100);
    return ended && (start == 0x000 || good);
}

void app_main(void)
{
    nvs_flash_init();                                   /* the PHY calibration is kept there */
    radio_init();
    for (;;) {
        int sent = 0, received = 0;
        for (int n = 0; n < 30; n++) {
            sent += run(0x000, n % 3);
            if (run(0x004, n % 3)) {
                received++;
                if (n == 0) printf("PDU type %d, length %d, address ending %02X:%02X\n",
                                   rx[0] & 15, rx[1], rx[3], rx[2]);
            }
            vTaskDelay(1);
        }
        printf("sent %d, received %d of 30\n", sent, received);
    }
}
