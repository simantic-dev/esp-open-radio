# Probe output format

The register-probe harness (`experiments/regprobe/components/regprobe/`) prints one line per
address, tab-separated, so a run's output can be diffed or pasted straight
into `docs/measured-behaviour.md` without hand-editing.

## Lines

```
PROBE\t<name>\t<address>\t<width>\t<status>\t<value>
PROBE_DONE\t<count>\t<fault_count>
```

- `name` — the identifier from `experiments/regprobe/components/regprobe/probe_list.c`. No
  spaces or tabs.
- `address` — `0x` + 8 hex digits.
- `width` — byte width of the read: `1`, `2`, or `4`.
- `status` — `OK` or `FAULT`.
- `value` — `0x` + 8 hex digits on `OK`, `-` on `FAULT`.
- `PROBE_DONE`'s `count` is the number of entries in the list; `fault_count`
  is how many of them faulted.

Example, from a sim run of the default placeholder list:

```
PROBE	gpio_out	0x60004004	4	OK	0x00000000
PROBE	gpio_enable	0x60004020	4	OK	0x00000000
PROBE	uart0_status	0x6000001c	4	OK	0xe000c000
PROBE_DONE	3	0
```

## Fault behaviour

A read from an unmapped address takes a fault, which the panic handler
turns into a reboot (`CONFIG_ESP_SYSTEM_PANIC_PRINT_REBOOT` in
`sdkconfig.defaults`). `regprobe_run()` notices this on the next boot (via
`esp_reset_reason()` and state kept in RTC no-init memory, which survives
that reset) and prints a `FAULT` line for the address that caused it before
resuming with the rest of the list. Nothing needs to be caught by hand at
the bench — the probe still needs to survive several full reboots if
several addresses fault, but it recovers and reports every one rather than
hanging on the first.

## Editing the list

Edit `experiments/regprobe/components/regprobe/probe_list.c` — it is the only file that needs to
change. Each entry is `{name, address, width}`; see that file's comments,
including a disabled example entry that exercises the fault path.

## Parsing

Lines are grep/cut friendly by construction — e.g. `grep '^PROBE\t' out.txt`
or split on `\t`. There is no header line and no other output uses the
`PROBE`/`PROBE_DONE` prefixes, so filtering on those prefixes is enough to
recover just the probe records from a full serial capture.
