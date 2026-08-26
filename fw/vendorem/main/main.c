/* What does the vendor put IN Exchange Memory when it is actually advertising?
 *
 * fw/replay settled that configuration is not the missing ingredient: the
 * closed controller's entire register state, applied to a clean core, still
 * produces no EM traffic. What every experiment has left out is the memory. The
 * exchange table lives IN EM, and we have only ever filled EM with uniform
 * filler -- so there was never anything for a pre-fetcher to fetch.
 *
 * The vendor's own mapping table names the RAM address behind each EM page, so
 * once the closed controller is running we can simply read those addresses and
 * see the structures it built. Driving it to actually ADVERTISE first means the
 * exchange table contains a real scheduled event, which is exactly the thing we
 * cannot currently construct.
 *
 * Advertising is started over VHCI with raw HCI commands -- public ESP-IDF API,
 * no host stack linked, four standard Bluetooth commands.
 *
 * ON SCOPE. EM contents are hardware-facing structure, not firmware-private
 * state: the silicon itself reads them, and the CS layout at EM 0x400 is
 * already in the inherited map. This is the same tier of observation as every
 * other measurement here, and no decompiler is involved.
 *
 * THIS BINARY LINKS THE VENDOR BLOB ON PURPOSE. Like fw/vendordelta it is a
 * measurement instrument, not part of the controller. Do not run
 * tools/verify_no_bt_link.sh against it; do not reuse it in components/blecore.
 */
#include <inttypes.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_bt.h"

static const char *TAG = "vem";

#define CORE_BASE   0x60031000u
#define BLK_WORDS   256u
#define EM_B0_OFF   0x204u
#define EM_B0_N     48u
#define EM_B1_OFF   0x2e0u
#define EM_B1_N     8u
#define EM_N        (EM_B0_N + EM_B1_N)
#define EM_RAMBASE  0x3fc00000u
#define EM_RAMMASK  0x0003ffffu

static uint32_t idle_regs[BLK_WORDS];
static uint32_t adv_regs[BLK_WORDS];

static inline uint32_t rd(uint32_t o){ return *(volatile uint32_t *)(CORE_BASE + o); }

static void photograph(uint32_t *into)
{
    for (unsigned i = 0; i < BLK_WORDS; i++) { into[i] = rd(i * 4u); }
}

/* ---- VHCI: four standard HCI commands, no host stack ---- */

static volatile bool hci_ready;

static void hci_notify(void) { hci_ready = true; }

static int hci_rx(uint8_t *data, uint16_t len)
{
    printf("  HCI evt:");
    for (unsigned i = 0; i < len && i < 16; i++) { printf(" %02x", data[i]); }
    printf("%s\n", len > 16 ? " ..." : "");
    return 0;
}

static const esp_vhci_host_callback_t vhci_cb = { hci_notify, hci_rx };

static void hci_send(const char *what, const uint8_t *cmd, uint16_t len)
{
    for (unsigned spins = 0; !esp_vhci_host_check_send_available(); spins++) {
        vTaskDelay(pdMS_TO_TICKS(10));
        if (spins > 100) { ESP_LOGE(TAG, "VHCI never became available"); return; }
    }
    ESP_LOGI(TAG, "  -> %s", what);
    esp_vhci_host_send_packet((uint8_t *)cmd, len);
    vTaskDelay(pdMS_TO_TICKS(100));
}

/* ADV_NONCONN_IND, 100 ms interval, all three advertising channels. */
static const uint8_t CMD_RESET[]      = { 0x01, 0x03, 0x0c, 0x00 };
static const uint8_t CMD_ADV_PARAMS[] = {
    0x01, 0x06, 0x20, 0x0f,
    0xa0, 0x00,               /* min interval 0x00a0 = 100 ms */
    0xa0, 0x00,               /* max interval                  */
    0x03,                     /* ADV_NONCONN_IND               */
    0x00, 0x00,               /* own addr public, peer public  */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x07,                     /* all three channels            */
    0x00,                     /* no filtering                  */
};
static const uint8_t CMD_ADV_DATA[]   = {
    0x01, 0x08, 0x20, 0x20,
    0x0c,                                             /* significant length */
    0x02, 0x01, 0x06,                                 /* flags              */
    0x08, 0x09, 'O','P','E','N','B','L','E',          /* complete name      */
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
};
static const uint8_t CMD_ADV_ON[]     = { 0x01, 0x0a, 0x20, 0x01, 0x01 };

/* ---- EM ---- */

static uint32_t ent_off(unsigned i)
{
    return (i < EM_B0_N) ? (EM_B0_OFF + i * 4u) : (EM_B1_OFF + (i - EM_B0_N) * 4u);
}

/* Dump the RAM behind one EM page, skipping all-zero rows so the interesting
 * structure is not buried in padding. */
static void dump_page(unsigned idx, uint32_t em, uint32_t ram)
{
    const uint8_t *p = (const uint8_t *)(uintptr_t)ram;
    unsigned shown = 0;

    printf("  --- entry %u: EM 0x%04x -> RAM 0x%08x ---\n",
           idx, (unsigned)em, (unsigned)ram);
    for (unsigned o = 0; o < 1024u && shown < 24u; o += 16u) {
        bool zero = true;
        for (unsigned k = 0; k < 16u; k++) { if (p[o + k]) { zero = false; break; } }
        if (zero) { continue; }
        printf("    em %04x:", (unsigned)(em + o));
        for (unsigned k = 0; k < 16u; k++) { printf(" %02x", p[o + k]); }
        printf("\n");
        shown++;
    }
    if (!shown) { printf("    (all zero)\n"); }
}

static void dump_em(void)
{
    ESP_LOGI(TAG, "--- Exchange Memory contents, via the vendor's own map ---");
    for (unsigned i = 0; i < EM_N; i++) {
        uint32_t reg = rd(ent_off(i));
        if (reg == 0 || (reg & EM_RAMMASK) == 0) { continue; }
        dump_page(i, (reg >> 18) << 2, ((reg & EM_RAMMASK) << 2) | EM_RAMBASE);
    }
}

/* We have the vendor's registers cold and enabled-idle on record, but never
 * while it is actually advertising -- and a per-event pointer would only be
 * loaded then. Record the whole block, so the hunt for the exchange-table base
 * is against evidence rather than a 15-line summary. */
static void dump_block(const char *what, const uint32_t *b)
{
    ESP_LOGI(TAG, "--- %s ---", what);
    for (unsigned i = 0; i < BLK_WORDS; i += 4) {
        if (b[i] || b[i + 1] || b[i + 2] || b[i + 3]) {
            printf("  +0x%03x: %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                   i * 4u, b[i], b[i + 1], b[i + 2], b[i + 3]);
        }
    }
}

static void diff_regs(void)
{
    ESP_LOGI(TAG, "--- registers that changed when advertising started ---");
    unsigned n = 0;
    for (unsigned i = 0; i < BLK_WORDS; i++) {
        uint32_t off = i * 4u;
        if (off == 0x01c || off == 0x020 || off == 0x010 || off == 0x014) { continue; }
        if (idle_regs[i] == adv_regs[i]) { continue; }
        printf("  +0x%03x: %08" PRIx32 " -> %08" PRIx32 "\n",
               (unsigned)off, idle_regs[i], adv_regs[i]);
        n++;
    }
    ESP_LOGI(TAG, "%u registers differ between idle and advertising", n);
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== vendor EM contents while advertising ===");
    ESP_LOGW(TAG, "this binary LINKS THE VENDOR BLOB on purpose (instrument)");

    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { ESP_LOGE(TAG, "init failed"); return; }
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) {
        ESP_LOGE(TAG, "enable failed"); return;
    }
    ESP_LOGI(TAG, "controller enabled");
    vTaskDelay(pdMS_TO_TICKS(500));

    photograph(idle_regs);

    if (esp_vhci_host_register_callback(&vhci_cb) != ESP_OK) {
        ESP_LOGE(TAG, "VHCI callback registration failed"); return;
    }
    ESP_LOGI(TAG, "--- starting advertising over raw HCI ---");
    hci_send("HCI Reset",                CMD_RESET,      sizeof CMD_RESET);
    hci_send("LE Set Adv Parameters",    CMD_ADV_PARAMS, sizeof CMD_ADV_PARAMS);
    hci_send("LE Set Adv Data",          CMD_ADV_DATA,   sizeof CMD_ADV_DATA);
    hci_send("LE Set Adv Enable",        CMD_ADV_ON,     sizeof CMD_ADV_ON);

    vTaskDelay(pdMS_TO_TICKS(1000));     /* several advertising intervals */
    ESP_LOGI(TAG, "advertising should now be live as \"OPENBLE\"");

    photograph(adv_regs);
    dump_block("the vendor's whole register block WHILE ADVERTISING", adv_regs);
    diff_regs();
    dump_em();

    ESP_LOGI(TAG, "=== done (still advertising; sniff it now if you like) ===");
    while (1) { vTaskDelay(pdMS_TO_TICKS(1000)); }
}
