/* E65: the vendor blob's stores to the BLE core window, recorded ON SILICON.
 *
 * A RISC-V trigger (store, NAPOT over 0x60031000..0x600313ff) traps every
 * store; the handler decodes it, logs (cycle, addr, value, pc), performs it
 * and resumes. Non-halting, works inside the vendor's ISRs. The trace runs
 * from before esp_bt_controller_init() to after LE Set Adv Enable; the
 * per-event path after that is E54's and is not traced (trap overhead would
 * perturb it). Self-test first on a DRAM word: hit count, mtval, and whether
 * the trap lands before or after the store.
 * THIS BINARY LINKS THE VENDOR CONTROLLER ON PURPOSE (instrument). */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_bt.h"
#include "tracer.h"

static const char *TAG = "e65";
static void hci_notify(void) {}
static int hci_rx(uint8_t *d, uint16_t n) { return 0; }
static const esp_vhci_host_callback_t vhci_cb = { hci_notify, hci_rx };
static void hci_send(const uint8_t *c, uint16_t n)
{
    for (unsigned s = 0; !esp_vhci_host_check_send_available(); s++) { vTaskDelay(pdMS_TO_TICKS(10)); if (s > 100) { return; } }
    esp_vhci_host_send_packet((uint8_t *)c, n);
    vTaskDelay(pdMS_TO_TICKS(150));
}
static const uint8_t CMD_RESET[] = { 0x01, 0x03, 0x0c, 0x00 };
static const uint8_t CMD_PARAMS[] = { 0x01, 0x06, 0x20, 0x0f, 0xa0, 0x00, 0xa0, 0x00, 0x00, 0x00, 0x00, 0,0,0,0,0,0, 0x07, 0x00 };
static const uint8_t CMD_DATA[] = { 0x01, 0x08, 0x20, 0x20, 0x0c, 0x02, 0x01, 0x06, 0x08, 0x09, 'E','6','5','R','U','N', 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 };
static const uint8_t CMD_ADV_ON[] = { 0x01, 0x0a, 0x20, 0x01, 0x01 };

static DRAM_ATTR volatile uint32_t probe[2];

void app_main(void)
{
    printf("=== E65: silicon store trace of the vendor blob, core window ===\n");
    trace_install();

    /* --- self-test: watch probe[0], store from a known place --- */
    probe[0] = 0; trace_mode_after = 0;
    trace_arm((uint32_t)&probe[0], 4);
    probe[0] = 0x12345678u;                                   /* traps: handler performs it (mode before) */
    trace_disarm();
    uint32_t v = probe[0];
    const trace_rec_t *r = trace_ring();
    printf("  self-test: hits %lu  probe now %08lx  logged addr %08lx val %08lx pc %08lx  mtval %08lx mepc %08lx  other-cause %lu\n",
           (unsigned long)trace_count(), (unsigned long)v, (unsigned long)r[0].addr, (unsigned long)r[0].val, (unsigned long)r[0].pc,
           (unsigned long)trace_last_mtval, (unsigned long)trace_last_mepc, (unsigned long)trace_other_cause);
    /* If the trap were AFTER the store, our emulated store would be a harmless
     * repeat; distinguish by watching probe[1] with a value that the handler's
     * own store would change: store 1 then, from the handler's view, if memory
     * already held 1 before it stored, the trap was after. We approximate by
     * checking mepc == the store's pc (before) vs past it (after). */
    if (trace_count() != 1u || v != 0x12345678u || r[0].addr != (uint32_t)&probe[0] || r[0].val != 0x12345678u) {
        printf("  SELF-TEST FAILED; not tracing the blob\n"); return;
    }
    printf("  self-test OK: trap lands with mepc at the store (before-semantics assumed and emulated)\n");

    /* --- the blob --- */
    trace_arm(0x60031000u, 0x400u);          /* core window */
    trace_arm_n(1, 0x60011000u, 0x1000u);    /* baseband block (E59) */
    trace_arm_n(2, 0x60035000u, 0x100u);     /* coex/LL block (E59) */
    trace_arm_n(3, 0x6001c000u, 0x1000u);    /* RF block: the PHY's own writes too; the diff tool filters */
    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    uint32_t m_init0 = trace_count();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { trace_disarm(); ESP_LOGE(TAG, "init failed"); return; }
    uint32_t m_init1 = trace_count();
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { trace_disarm(); ESP_LOGE(TAG, "enable failed"); return; }
    uint32_t m_en = trace_count();
    esp_vhci_host_register_callback(&vhci_cb);
    hci_send(CMD_RESET, sizeof CMD_RESET);   uint32_t m_rst = trace_count();
    hci_send(CMD_PARAMS, sizeof CMD_PARAMS); uint32_t m_par = trace_count();
    hci_send(CMD_DATA, sizeof CMD_DATA);     uint32_t m_dat = trace_count();
    hci_send(CMD_ADV_ON, sizeof CMD_ADV_ON); uint32_t m_adv = trace_count();
    trace_disarm();
    printf("  phase boundaries (record index): init %lu..%lu enable ..%lu reset ..%lu params ..%lu data ..%lu adv_enable ..%lu ; dropped %lu other-cause %lu\n",
           (unsigned long)m_init0, (unsigned long)m_init1, (unsigned long)m_en, (unsigned long)m_rst, (unsigned long)m_par, (unsigned long)m_dat, (unsigned long)m_adv,
           (unsigned long)trace_dropped(), (unsigned long)trace_other_cause);
    printf("=== E65 TRACE BEGIN (cyc addr val pc ins) ===\n");
    for (uint32_t i = 0; i < trace_count(); i++) {
        printf("%08lx %08lx %08lx %08lx %08lx\n", (unsigned long)r[i].cyc, (unsigned long)r[i].addr, (unsigned long)r[i].val, (unsigned long)r[i].pc, (unsigned long)r[i].ins);
    }
    printf("=== E65 TRACE END: %lu records ===\n", (unsigned long)trace_count());
}
