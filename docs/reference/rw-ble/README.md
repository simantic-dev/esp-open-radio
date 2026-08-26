# Public RW-BLE reference datasheets

The ESP32-C3's BLE core is a licensed **RivieraWaves RW-BLE** IP block (now
Ceva-Waves). Espressif did not design it and does not document it, but **other
licensees of the same core publish full register maps in their public
datasheets.**

That makes the register layout available from a source that has nothing to do
with Espressif: no blob, no ROM, no decompiler. It is ordinary public
documentation of a commercial IP block.

## What is here

| File | Part | BT version | Source |
|---|---|---|---|
| `DA14585.pdf` | Dialog/Renesas DA14585, rev 3.4 | 5.0 | [octopart mirror](https://datasheet.octopart.com/DA14585-00000VV2-Integrated-Device-Technology-datasheet-179198607.pdf) |
| `DA14531.pdf` | Dialog/Renesas DA14531, rev 3.6 | 5.1 | [renesas.com](https://www.renesas.com/en/document/dst/da14531-datasheet) |
| `DA14580.pdf` | Dialog DA14580, rev 3.1 | 4.2 | [octopart mirror](https://datasheet.octopart.com/DA14580-01AT2-Dialog-Semiconductor-datasheet-34149398.pdf) |

```
24ec9d64605f68a343b939ca2f44aea3317bd42c0e4f8fcb10c361d6fa642061  DA14531.pdf
2b97e2081b4c1f43ef3352c3e11bc788cab1a825e9b279c9f8f52dcf1fd1830e  DA14580.pdf
c7c9279369f561c4b5246593c6674d62ea98b9619ddc8d6d443a2c599b5607bb  DA14585.pdf
```

**DA14585 is the primary reference** — it documents 54 BLE core registers with
full bitfields (§28.3, "Bluetooth LE Core Registers"). DA14531 agrees with it
offset-for-offset and is a later core revision. DA14580 is the abbreviated
datasheet and carries no register map; it is kept only as a third data point on
the family.

## Not committed

These are third-party copyrighted documents. They are **gitignored** — this
README carries the URLs and checksums so anyone can fetch the same bytes.
Re-download with `./fetch.sh`.

## How this may be used

Reading a public datasheet is not a clean-room violation of any kind; it is the
opposite — it is the specification side of the wall. What we take from it are
**register offsets, names, and bitfield definitions of the RW-BLE IP core.**

What it does **not** tell us, and what we must still measure on our own board:

- the **base address** on the C3 (Dialog maps the core at `0x40000000`; the C3
  does not)
- which registers Espressif's core revision actually implements, and at which
  offsets — the C3 is core `TYP=0x09`, DA14585 is `TYP=0x07`, and the layouts
  are known to diverge above `~0x0B0` (see `../../rw-ble-public-map.md`)
- everything Espressif added around the core: clock and power gating, interrupt
  routing to the RISC-V core, exchange-memory placement, coexistence
