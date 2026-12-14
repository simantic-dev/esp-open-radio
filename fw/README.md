# Maintained firmware

Three firmware images the project still builds and uses. They are tools for working on the controller, not
examples of using it (those are in `examples/`), and not one-off experiments (those are in `experiments/`).

| Folder | What it is |
|---|---|
| `selftest` | The open controller, running: one binary that exercises every layer and prints pass or fail. |
| `poke` | A register poke server for measuring a chip, driven from the host by `tools/fw_poke.py`. |
| `probe` | A baseline app that boots, prints and enables no Bluetooth: the known-good image to flash back to. |
