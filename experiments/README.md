# Experiments

This folder is the lab notebook in firmware form: 60 small programs, each written to answer one question
about the hardware. **None of this is the controller, and none of it is meant to be used in a product.** The
controller is `components/blecore`; the apps to flash are in `examples/`.

The [radio research notes](../docs/radio-research-notes.md) ([PDF](../docs/radio-research-notes.pdf))
preserve the bench procedures, negative results and corrections for five chips. The
[log index](../docs/radio-research-notes.md#j-measurement-log-index) links the early board probes through E272.

The results are written up in [`docs/measured-behaviour.md`](../docs/measured-behaviour.md). Folders named `eNN`
are the firmware for log entry `ENN`. Each folder is its own ESP-IDF project:

```sh
cd experiments/<name>
idf.py set-target esp32c3 build flash monitor
```

Some of these link Espressif's controller on purpose, to observe it; their headers say so. Many were written for
one run and have not been built since. "Used by scripts" marks the ones a tool or the CI workflow still builds.

## Named by log entry

| Folder | Question | Used by scripts |
|---|---|---|
| `e13` | E13: is +0x2cc the thing that actually starts an event? |  |
| `e14` | E14 rung A: re-run the trigger candidates we have already tried, with the sequencer oracle watching. |  |
| `e15` | E15: which of the three +0x2cc channel-block spans (0x0900 -> 0x0901 -> 0x0902, measured in E13/E14 at ~77/28/67 us) is the PDU actually on air. |  |
| `e18` | E18: what status byte does the vendor hand the hardware for a PENDING entry? |  |
| `e48` | E48: does a START in the vendor's own order run the event? |  |
| `e49` | E49: same recipe as E48 (a clean START in the vendor's own order), with two instrument fixes. |  |
| `e50` | E50: same recipe as E49 (a clean START in the vendor's order, at a slot the vendor does not want), but the tail between START and the register-only watch is now bisected instead of run as one block. |  |
| `e51` | E51: bisecting from the only positive (E37) toward the negative (E50). |  |
| `e52` | E52: E51's bisection, with a readout that survives the crash. |  |
| `e53` | E53: the null arm E53 was missing. |  |
| `e54` | E54: the status byte the FIRMWARE writes is 0x02, not 0x0a. |  |
| `e55` | E55/E56: which registers the vendor controller touches when it is enabled and for each parameter, recorded in the simulator. | yes |
| `e57` | E57: replay the vendor's recorded bringup with the vendor CONTROLLER unlinked. | yes |
| `e58o` | E58: full replay of the vendor's recorded bring-up, then a whole-chip dump. | yes |
| `e58v` | E58: the vendor machine's side of the whole-chip diff. | yes |
| `e61` | E61: knock-out on the vendor's machine: count advertising events for 600 ms, apply one perturbation, count again. |  |
| `e65` | E65: the vendor blob's stores to the BLE core window, recorded ON SILICON. | yes |
| `e69` | E69: the receiver for the M1 gate. | yes |
| `e81` | E81: a known advertiser for the scanning work (M3). |  |
| `e86` | E86: a read-only snapshot of the vendor controller while it scans, in the same format as examples/scan SCAN_SNAP, so the two can be diffed word by word. |  |
| `e89` | E89: a read-only snapshot of the vendor controller while it is the peripheral in a connection, in the E86 format so it diffs against the advertising and scanning snapshots. |  |

## Named by question

| Folder | Question | Used by scripts |
|---|---|---|
| `bit30` | Is RWBLECNTL bit 30 the thing that arms the Exchange Memory fetch? |  |
| `bringup` | L0 test: bring the RW-BLE core up ourselves and prove it responds. |  |
| `c6adv` | ESP32-C6 legacy advertising (ADV_IND on channels 37, 38, 39) from our own writes to the Bluetooth MAC block (E230). | yes |
| [`c6bb`](c6bb/) | Which C6 digital clocks let a gain-control write take effect before PHY startup? |  |
| [`c6tone`](c6tone/) | Does the C6 receive path follow an external tone and our frequency word after PHY startup? |  |
| `clkgate` | Sweep 0x60031000..0x6003107c read-only, once with the BT peripheral clock left at its reset default, then again after calling periph_module_enable() on PERIPH_BT_MODULE / PERIPH_WIFI_BT_COMMON_MODULE |  |
| `clockdiff` | L0 diagnostic (INSTRUMENT: links the vendor controller on purpose, exempt from the link check): what does the vendor controller enable that our public bring-up does not? |  |
| `clone` | Clone the vendor's accepted exchange-table entry instead of authoring one. |  |
| `cntlmap` | What is in RWBLECNTL? |  |
| `control` | Control experiment: does an address that the ESP32-C3 TRM's own published "Module/Peripheral Address Mapping" table (Table 3.3-3) marks "Reserved" in a *different*, much larger gap actually fault when read, on this board? |  |
| `counter-check` | Follow-up on the fine sweep: 0x60035000, 0x60035400, 0x60035800, 0x60035c00 all read non-zero, increasing values in the coarse/fine surveys. |  |
| `einit` | Central role, stage 1 (issue "Central role"): does the core send a CONNECT_IND when we program the initiating image of E124? | yes |
| `emhunt` | What does it take to make the core read Exchange Memory? |  |
| `emlive` | Does RWBLECNTL = 0x0010070f make the core read Exchange Memory? |  |
| `emmap` | L1 step 1: what is in the Exchange Memory mapping table after OUR bring-up? |  |
| `emprogram` | Step B: program the Exchange Memory map, and find out whether the hardware reads it. |  |
| `escan` | A variant of `vendorem`; its header was not updated, so the difference is only in the code. |  |
| `evtwatch` | What is the THIRD thing the vendor does when it programs an event? |  |
| `extem` | A variant of `vendorem`; its header was not updated, so the difference is only in the code. |  |
| `fine-bringup` | Closing the loop: fine word-sweep of the newly-discovered 0x60034000 page (found dead at baseline, alive after esp_wifi_bt_power_domain_on() in the coarse survey diff) before and after full bring-up, |  |
| `hijack` | Can WE make the scheduler run an event, on a machine that already works? |  |
| `irq` | Can we take an interrupt from the core, and get out again? |  |
| `ownphy` | Open PHY (issue #52): bringing the C3's radio up with our own register writes, as a baseline for understanding. |  |
| `phytrace` | Open PHY, step 0 (issue #52): bracket the vendor PHY bring-up so a simulator access log can be cut at it. | yes |
| `phyup` | Why does esp_phy_enable() never return, and what does the vendor do first? |  |
| `powerdomain` | Power domain experiment: periph_module_enable() only handles clock enable and reset de-assert. |  |
| `regprobe` | The register-probe harness from the first commit: reads a list of addresses and survives the ones that fault. Output format: `docs/probe-output-format.md`. | yes |
| `regsurvey` | What is at 0x080..0x1FF? |  |
| `replay` | Replay the vendor's register state and see if EM comes alive. |  |
| `s3-core-probe` | E162: bring up the BLE clocks and power domains the way components/blecore/bringup.c does on the C3, then read the core at the C3 base. |  |
| `sanity` | Sanity check: read a known, public, non-zero register (SYSTEM_DATE_REG, DR_REG_SYSTEM_BASE + 0xFFC = 0x600c0ffc, from the public esp-idf soc/system_reg.h header) to prove the read/print pipeline itsel |  |
| `sched` | L4: does a scheduled event make the core read Exchange Memory? |  |
| `survey-baseline` | Coarse peripheral-space survey, baseline state: no Bluetooth/Wi-Fi API called at all, not even esp_wifi_bt_power_domain_on() or esp_phy_enable(). |  |
| `survey-fine` | Fine (0x100-granularity) sweep of the 0x6002E000-0x60039FFF gap, baseline state (no Bluetooth/Wi-Fi API called). |  |
| `survey-phy` | Same 96-page coarse survey again, after esp_wifi_bt_power_domain_on() AND esp_phy_enable(PHY_MODEM_BT) -- our sanctioned PHY/RF boundary call (see README.md, "What 'open' means here, precisely"). |  |
| `survey-powerdomain` | Same 96-page coarse survey as experiments/survey-baseline, but after calling the public esp_wifi_bt_power_domain_on() API first (clears RTC_CNTL_WIFI_FORCE_PD; see docs/measured-behaviour.md, "Experim |  |
| `sweep` | Sweep 0x60031000..0x6003107c read-only and report each offset's value. |  |
| `timebase` | Step A: is the core's timebase running, how do we read it, and at what rate? |  |
| `vendordelta` | Photographs the BLE core's registers before and after the vendor controller is enabled, so the difference names the registers that matter. Links the vendor controller on purpose. |  |
| `vendorem` | What the vendor controller puts in Exchange Memory while it is advertising. Links the vendor controller on purpose. |  |
| `version-probe` | INSTRUMENT: links the vendor controller on purpose (exempt from the link check). |  |
