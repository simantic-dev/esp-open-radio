# Link-layer test peers

All peers are one Python script, `tools/conformance_peer.py` (a simulator `Wireless.ScriptedBlePeer` using only its
public API), driven by a `PLAN`. `tools/peers.py` runs a role by hand against an ELF; `tools/conformance.py`,
`tools/fault_matrix.py` and `tools/ll_brute.py` build the same plans in bulk. No peer reads the firmware, and the
verdicts come only from the peer's `EV` lines and the `--frames` air log. Run `tools/peers.py -h` for every knob.
The self-check runs on every call (`python3 tools/peers.py scanner x` runs it and then exits).

| role | what it does | knobs | spec (Vol 6 Part B) | state |
|---|---|---|---|---|
| `central` | connects to the DUT and runs scripted steps: `update`, `param_req`, `chmap`, `pair`, `encrypt`, `ctrl` (any well-formed control PDU), `pdu` (raw bytes, optionally `keep_seq`), `att`, `silent`, `disconnect` | `--attr` CONNECT_IND fields (`conn_interval`, `conn_latency`, `conn_timeout`, `win_size`, `win_offset`, `hop`, `sca`, `channel_map`, `chsel`, `access_address`, `crc_init`), `--step`, `--swallow` (leaves a control opcode unanswered, for the 5.2 procedure timeout) | 2.3.3.1, 4.5, 5.1, 5.2, 5.3 | runs |
| `hostile` | a central that sends an unknown opcode, short and long CtrData, LLID 0, an SN replay (twice), an out-of-order LL_START_ENC_RSP and a 251-octet PDU before any length update | `--crc FRAC` (every CRC bad for FRAC x timeout), `--late US` (one central packet late), plus everything `central` takes | 2.4, 2.4.2, 3.1.1, 4.5.7, 4.5.9, 4.5.10 | runs |
| `peripheral` | a legacy connectable advertiser, for a DUT that scans and initiates (stock `blecent`); the same steps run once the DUT connects | `--attr chsel=true`, `--step`, `--swallow` | 4.4.2, 4.5.5, 5.1 | runs |
| `ext-advertiser` | extended, periodic and AUX-chain advertising, any advertising PDU type, length or TxAdd/RxAdd | - | 2.3, 4.4.2-4.4.5, Table 4.4 | needs hook `raw-adv` (simulator issue 5497) |
| `scanner` | an active scanner that sends SCAN_REQ / AUX_SCAN_REQ | - | 4.4.2.4, 4.4.3.2 | needs hook `scan-req` (simulator issue 5428) |
| wrapper: drift / power | wraps any role: peer clock error, DUT radio clock error, power off/on/reset of the DUT machine or the peer at a time | `--ppm`, `--dut-ppm`, `--power dut:reset@3.5`, `--power peer:off@4` | 4.2.2, 4.5.2, 4.5.7 | runs; powering the DUT also powers the peer (hook `peer-host`, simulator issue 5428) |

Example: open a 7.5 ms link and send LL_PING_REQ at 2 s.

    tools/peers.py central dut.elf --attr conn_interval=6 --step '2000:ctrl:[18,""]'

The hooks each role is missing are in `HOOKS` in `tools/ll_brute.py` and `tools/fault_matrix.py`.
