# vendordelta -- measurement instrument, NOT part of the controller

This firmware **deliberately links the vendor Bluetooth blob**, which every
other firmware in this tree is forbidden to do. It exists to photograph the BLE
core register block before and after `esp_bt_controller_init()` +
`esp_bt_controller_enable()`, so the delta names the registers that matter.

- **Do not** run `tools/verify_no_bt_link.sh` against this build; it will fail
  by design.
- **Do not** reuse anything here in `components/blecore`.

It runs no decompiler and reads no vendor code. It reads silicon state -- the
value left in a hardware register after the closed firmware configured it --
which is the same method that produced the L0 bring-up sequence recorded in
`docs/measured-behaviour.md`.
