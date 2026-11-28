# ESP32-C3 TRM — which sections matter, and where it goes quiet

The BLE core itself is **not in the TRM**. But everything *around* it is: the
address map it sits in, the clocks that must be running, the power domain it
lives in, and the interrupt line it raises. Those chapters are what L0–L3 are
built from.

File: `esp32-c3_technical_reference_manual_en.pdf` (v1.4). Gitignored —
Espressif copyright. Download:
<https://www.espressif.com/sites/default/files/documentation/esp32-c3_technical_reference_manual_en.pdf>

## Read these, in this order

| Layer | Chapter / section | Page | Why |
|---|---|---|---|
| background | **§3.3.1** Address Mapping | 92 | The peripheral address space. Confirms the region our block sits in. |
| background | **§3.3.5.1** Module/Peripheral Address Mapping | 98 | Per-peripheral bases. The BLE core is *absent* — see below. |
| **L0** | **§6.2.4.3** Wi-Fi and Bluetooth LE Clock | **197** | **The one hard prerequisite the TRM states.** |
| **L0** | §6.2.4.2 Peripheral Clock | 195 | How peripheral clock gating works generally. |
| **L0** | §6.1 Reset | 191 | Reset sources and what each one clears. |
| **L0** | **§9.4.1** Power Domain | 226 | The power domains, including the one the radio lives in. |
| **L0** | §9.3.1 Power Management Unit | 221 | What controls those domains. |
| **L0/L3** | §9.3.2 Low-Power Clocks | 222 | Sources for the low-power clock the BT divider feeds from. |
| **L2** | **§8.3.1** Peripheral Interrupt Sources | 203 | The source-number table. Ours is redacted — see below. |
| **L2** | §8.3.3 Allocating a source to a CPU interrupt | 207 | The mechanism `esp_intr_alloc()` drives. |
| **L2** | §1.5 CPU Interrupt Controller | 42 | The RISC-V side: priorities, thresholds, vectoring. |
| reference | **§16** System Registers (SYSREG) | — | Where `SYSTEM_BT_LPCK_DIV_*` and the peripheral clock-enable bits live. |
| later | §4 eFuse Controller | 100 | The factory MAC in BLOCK1 — the BD_ADDR is derived from it. |
| later | §19 AES Accelerator | — | *Not* the BLE core's AES. Different block; useful only as a contrast. |

## The one requirement the TRM does state for us

**§6.2.4.3, page 197, verbatim:**

> "Wi-Fi and Bluetooth LE can only work when CPU_CLK uses PLL_CLK as its clock
> source. Suspending PLL_CLK requires that Wi-Fi and Bluetooth LE have entered
> low-power mode first."

So the CPU clock source is a **precondition of the radio working at all**. IDF's
default configuration satisfies it (PLL at 160 MHz), but a build configured for
XTAL or RC_FAST would fail in a way that looks like dead hardware rather than a
misconfiguration. L0 asserts it rather than assuming it.

The same section names the low-power clock sources (`XTAL32K_CLK`, `XTAL_CLK`,
`RC_FAST_CLK`, `RTC_SLOW_CLK`) used by the radio in low-power mode — which is
what `SYSTEM_BT_LPCK_DIV_INT_REG` / `_FRAC_REG` divide down.

## Where the TRM goes quiet — and it is deliberate

Two redactions matter, and both are worth seeing for yourself:

**1. The BLE core has no address-map entry.** §3.3.5.1 lists every documented
peripheral base. The region containing our block is a Reserved gap. Public
`reg_base.h` in ESP-IDF agrees: nothing is defined between `0x6002D000` (I2S)
and `0x6003A000` (AES) — a 48 KB hole.

**2. The radio interrupt sources are listed as "reserved".** Table 8.3-1
(page 204) enumerates every peripheral interrupt source. **Sources 0 through 14
all read "reserved"**, with the table only becoming informative at source 15
(UHCI0).

Yet Espressif's own Apache-2.0 published source names them, in
`components/soc/esp32c3/include/soc/interrupts.h`:

```
0  ETS_WIFI_MAC_INTR_SOURCE
3  ETS_WIFI_BB_INTR_SOURCE
5  ETS_BT_BB_INTR_SOURCE
7  ETS_RWBT_INTR_SOURCE
8  ETS_RWBLE_INTR_SOURCE      <- ours
```

**Source 8 is the single line every BLE core event arrives on.** The manual
hides it; the vendor's open-source SDK documents it. That is the documentation
situation for this project in miniature — the facts are public, just not in the
place you would look first.

It also independently corroborates the prior effort's finding that the BLE core
aggregates all its events onto "RWBLE, source 8", from a source with no
reverse-engineering in its provenance at all.

## What the TRM will never give us

The BLE core's own registers, the Exchange Memory mechanism, the control
structure layout, and the scheduler. For those, the sources are the public
RivieraWaves licensee datasheets (`../rw-ble/`), the prior measurements
(`../../inherited-hardware-map.md`), and our own bench
(`../../measured-behaviour.md`).
